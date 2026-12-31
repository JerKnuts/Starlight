#include <SFSE/SFSE.h>  // CommonLibSF must come before any Windows headers
#include "Bloom.h"
#include "Blas.h"
#include "Compare.h"
#include "DeviceHooks.h"
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <vector>

#include "generated/NeonAddCS.h"
#include "generated/NeonBrightCS.h"
#include "generated/NeonDownCS.h"
#include "generated/NeonUpCS.h"

namespace rt::bloom
{
    using Microsoft::WRL::ComPtr;

    namespace
    {
        constexpr UINT kLevels = 10, kGlows = 6, kPasses = kLevels + 2 * kGlows + 2, kSets = 8, kPerPass = 3;
        constexpr auto kRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, kWrite = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        constexpr DXGI_FORMAT kOwn = DXGI_FORMAT_R16G16B16A16_FLOAT;

        std::atomic<float> g_strength{ 0.0f }, g_threshold{ 5.0f };

        struct Tex
        {
            ComPtr<ID3D12Resource> res;
            UINT w = 0, h = 0;
        };
        struct Old { ComPtr<ID3D12Resource> res; std::uint64_t ms, frame; };

        std::mutex                  g_lock;
        std::vector<Tex>            g_down, g_glow;  // shrunk pictures; glow sizes. Kept in the write state.
        std::vector<Old>            g_old;
        UINT                        g_w = 0, g_h = 0;
        ComPtr<ID3D12RootSignature> g_sig;
        ComPtr<ID3D12PipelineState> g_downPso, g_brightPso, g_upPso, g_addPso;
        ComPtr<ID3D12DescriptorHeap> g_heap;
        bool                        g_failed = false;
        UINT                        g_set = 0;
        std::uint64_t               g_runs = 0;

        bool Pipelines(ID3D12Device* device)
        {
            if (g_addPso) return true;
            if (g_failed) return false;
            g_failed = true;
            D3D12_DESCRIPTOR_RANGE ranges[2]{};
            ranges[0] = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0 };
            ranges[1] = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 2 };
            D3D12_ROOT_PARAMETER p[2]{};
            p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            p[0].Constants = { 0, 0, 10 };
            p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            p[1].DescriptorTable = { 2, ranges };
            D3D12_STATIC_SAMPLER_DESC s{};
            s.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
            s.AddressU = s.AddressV = s.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            s.MaxLOD = D3D12_FLOAT32_MAX;
            const D3D12_ROOT_SIGNATURE_DESC desc{ 2, p, 1, &s, D3D12_ROOT_SIGNATURE_FLAG_NONE };
            ComPtr<ID3DBlob> blob, error;
            if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error)) ||
                FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g_sig))))
                return false;
            auto make = [&](const void* code, SIZE_T size, ComPtr<ID3D12PipelineState>& out) {
                D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
                pd.pRootSignature = g_sig.Get();
                pd.CS = { code, size };
                return SUCCEEDED(device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&out)));
            };
            D3D12_DESCRIPTOR_HEAP_DESC hd{ D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kSets * kPasses * kPerPass, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 };
            const bool ok = make(g_NeonDownCS, sizeof(g_NeonDownCS), g_downPso) && make(g_NeonBrightCS, sizeof(g_NeonBrightCS), g_brightPso) &&
                            make(g_NeonUpCS, sizeof(g_NeonUpCS), g_upPso) && SUCCEEDED(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g_heap))) &&
                            make(g_NeonAddCS, sizeof(g_NeonAddCS), g_addPso);
            REX::INFO("Starlight: [bloom] pipelines {}", ok ? "ready" : "unavailable");
            g_failed = !ok;
            return ok;
        }

        bool Textures(ID3D12Device* device, UINT w, UINT h)
        {
            if (w == g_w && h == g_h && !g_down.empty()) return true;
            for (auto* chain : { &g_down, &g_glow }) {
                for (auto& t : *chain) g_old.push_back({ std::move(t.res), GetTickCount64(), LatestRecordedFrame() });
                chain->clear();
            }
            auto make = [&](std::vector<Tex>& chain, UINT tw, UINT th) {
                const D3D12_HEAP_PROPERTIES hp{ D3D12_HEAP_TYPE_DEFAULT };
                D3D12_RESOURCE_DESC d{};
                d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
                d.Width = tw;
                d.Height = th;
                d.DepthOrArraySize = d.MipLevels = 1;
                d.Format = kOwn;
                d.SampleDesc.Count = 1;
                d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
                Tex t{ {}, tw, th };
                if (FAILED(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, kWrite, nullptr, IID_PPV_ARGS(&t.res)))) return false;
                t.res->SetName(L"Starlight neon bloom");
                chain.push_back(std::move(t));
                return true;
            };
            // a quarter of the picture, then halves until a handful of points are left (their average is the picture's)
            for (UINT tw = (std::max)(w / 4, 1u), th = (std::max)(h / 4, 1u); g_down.size() < kLevels; tw = (std::max)(tw / 2, 1u), th = (std::max)(th / 2, 1u)) {
                if (!make(g_down, tw, th)) return false;
                if ((std::min)(tw, th) <= 4) break;
            }
            for (UINT i = 0; i < kGlows && i < g_down.size(); ++i)
                if (!make(g_glow, g_down[i].w, g_down[i].h)) return false;
            g_w = w;
            g_h = h;
            return true;
        }

        void Barrier(ID3D12GraphicsCommandList* list, ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
        {
            D3D12_RESOURCE_BARRIER b{};
            if (from == to) {
                b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
                b.UAV.pResource = r;
            } else {
                b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                b.Transition = { r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to };
            }
            list->ResourceBarrier(1, &b);
        }
    }

    void SetStrength(float strength) { g_strength = strength; }
    void SetThreshold(float timesAverage) { g_threshold = timesAverage; }
    bool Wanted() { return g_strength.load(std::memory_order_relaxed) > 0.0f; }

    void Apply(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, D3D12_RESOURCE_STATES state)
    {
        const float strength = g_strength.load();
        if (strength <= 0.0f || !list || !picture) return;
        const D3D12_RESOURCE_DESC d = picture->GetDesc();
        const DXGI_FORMAT format = d.Format == DXGI_FORMAT_R16G16B16A16_TYPELESS ? DXGI_FORMAT_R16G16B16A16_FLOAT : d.Format;
        if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.Width < 640 || !(d.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) ||
            (format != DXGI_FORMAT_R11G11B10_FLOAT && format != DXGI_FORMAT_R16G16B16A16_FLOAT)) {
            static std::atomic<bool> said{ false };
            if (!said.exchange(true)) REX::INFO("Starlight: [bloom] not applied: the upscaled picture (format {}, flags {:#x}) can't be written", static_cast<int>(d.Format), static_cast<int>(d.Flags));
            return;
        }
        ComPtr<ID3D12Device> device;
        if (FAILED(picture->GetDevice(IID_PPV_ARGS(&device)))) return;
        const std::lock_guard lock(g_lock);
        const std::uint64_t now = GetTickCount64();
        if (!g_old.empty()) std::erase_if(g_old, [now](const Old& o) { return now - o.ms > 3000 && SafeToFree(o.frame); });
        if (!Pipelines(device.Get()) || !Textures(device.Get(), static_cast<UINT>(d.Width), d.Height)) return;

        const UINT size = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        const D3D12_CPU_DESCRIPTOR_HANDLE cpu0 = g_heap->GetCPUDescriptorHandleForHeapStart();
        const D3D12_GPU_DESCRIPTOR_HANDLE gpu0 = g_heap->GetGPUDescriptorHandleForHeapStart();
        const UINT set = g_set++ % kSets;
        UINT pass = 0;
        UINT side[3];
        compare::SideConstants(side);

        ID3D12DescriptorHeap* heap = g_heap.Get();
        list->SetDescriptorHeaps(1, &heap);
        list->SetComputeRootSignature(g_sig.Get());
        DredMark(list, L"SFRT neon bloom");

        auto run = [&](ID3D12PipelineState* pso, ID3D12Resource* src, DXGI_FORMAT srcFormat, ID3D12Resource* avg, ID3D12Resource* dst,
                       DXGI_FORMAT dstFormat, UINT w, UINT h, UINT mode) {
            const UINT at = (set * kPasses + pass++) * kPerPass;
            ID3D12Resource* in[2] = { src, avg ? avg : src };
            for (UINT i = 0; i < 2; ++i) {
                D3D12_SHADER_RESOURCE_VIEW_DESC v{};
                v.Format = i == 0 ? srcFormat : (avg ? kOwn : srcFormat);
                v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                v.Texture2D.MipLevels = 1;
                device->CreateShaderResourceView(in[i], &v, { cpu0.ptr + SIZE_T(at + i) * size });
            }
            D3D12_UNORDERED_ACCESS_VIEW_DESC u{};
            u.Format = dstFormat;
            u.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
            device->CreateUnorderedAccessView(dst, nullptr, &u, { cpu0.ptr + SIZE_T(at + 2) * size });
            const struct { UINT w, h, mode; float strength, threshold, levels; UINT on, pad, edge, side; } c{  // pad: a float2 starts a new row
                w, h, mode, strength, g_threshold.load(), static_cast<float>(g_glow.size()), side[0], 0, side[1], side[2] };
            list->SetPipelineState(pso);
            list->SetComputeRoot32BitConstants(0, 10, &c, 0);
            list->SetComputeRootDescriptorTable(1, { gpu0.ptr + UINT64(at) * size });
            list->Dispatch((w + 7) / 8, (h + 7) / 8, 1);
        };

        // the picture, shrunk
        Barrier(list, picture, state, kRead);
        for (std::size_t i = 0; i < g_down.size(); ++i) {
            ID3D12Resource* src = i ? g_down[i - 1].res.Get() : picture;
            run(g_downPso.Get(), src, i ? kOwn : format, nullptr, g_down[i].res.Get(), kOwn, g_down[i].w, g_down[i].h, i ? 0u : 1u);
            Barrier(list, g_down[i].res.Get(), kWrite, kRead);
        }
        // what glows, then smaller and wider
        run(g_brightPso.Get(), g_down[0].res.Get(), kOwn, g_down.back().res.Get(), g_glow[0].res.Get(), kOwn, g_glow[0].w, g_glow[0].h, 0);
        for (std::size_t i = 1; i < g_glow.size(); ++i) {
            Barrier(list, g_glow[i - 1].res.Get(), kWrite, kRead);
            run(g_downPso.Get(), g_glow[i - 1].res.Get(), kOwn, nullptr, g_glow[i].res.Get(), kOwn, g_glow[i].w, g_glow[i].h, 0);
            Barrier(list, g_glow[i - 1].res.Get(), kRead, kWrite);
        }
        for (std::size_t i = g_glow.size() - 1; i > 0; --i) {
            Barrier(list, g_glow[i].res.Get(), kWrite, kRead);
            Barrier(list, g_glow[i - 1].res.Get(), kWrite, kWrite);
            run(g_upPso.Get(), g_glow[i].res.Get(), kOwn, nullptr, g_glow[i - 1].res.Get(), kOwn, g_glow[i - 1].w, g_glow[i - 1].h, 0);
            Barrier(list, g_glow[i].res.Get(), kRead, kWrite);
        }
        // onto the picture
        Barrier(list, g_glow[0].res.Get(), kWrite, kRead);
        Barrier(list, picture, kRead, kWrite);
        run(g_addPso.Get(), g_glow[0].res.Get(), kOwn, nullptr, picture, format, static_cast<UINT>(d.Width), d.Height, 0);
        Barrier(list, picture, kWrite, kWrite);
        if (state != kWrite) Barrier(list, picture, kWrite, state);
        Barrier(list, g_glow[0].res.Get(), kRead, kWrite);
        for (auto& t : g_down) Barrier(list, t.res.Get(), kRead, kWrite);
        if (++g_runs % 3600 == 1)  // proof it runs
            REX::INFO("Starlight: [bloom] glow added to the {}x{} picture (format {}), strength {:.2f}, {} times", d.Width, d.Height, static_cast<int>(d.Format), strength, g_runs);
    }
}
