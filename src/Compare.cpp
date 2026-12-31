#include <SFSE/SFSE.h>  // CommonLibSF must come before any Windows headers
#include "Compare.h"
#include "Blas.h"
#include "DeviceHooks.h"
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <mutex>
#include <vector>

#include "generated/CompareKeepCS.h"
#include "generated/CompareLampsCS.h"

namespace rt::compare
{
    using Microsoft::WRL::ComPtr;

    namespace
    {
        // ---------------------------------------------------------------- the picture's sides

        struct Frame
        {
            bool  on = false;
            float edge = 0.0f, side = 1.0f;  // edge = where it is, 0 left .. 1 right; side = +1 ray tracing right of it, -1 left
        };
        std::mutex        g_lock;
        Frame             g_now;
        std::atomic<bool> g_on{ false };
        std::atomic<int>  g_mode{ 0 };
        std::atomic<bool> g_swap{ false }, g_hold{ false };
        std::atomic<float> g_seconds{ 4.0f };
        double            g_phase = 0.0;  // seconds since this comparison started, without pauses
        std::atomic<bool> g_restart{ false };

        constexpr double kRest = 1.5;  // seconds all off, and all on, between the movements

        // 0 = all off .. 1 = all on: rests, moves across, rests, moves back
        float Travel(double phase, double seconds)
        {
            const double t = std::fmod(phase, 2.0 * (kRest + seconds));
            double x = t < kRest ? 0.0 : t < kRest + seconds ? (t - kRest) / seconds : t < 2.0 * kRest + seconds ? 1.0 : 1.0 - (t - 2.0 * kRest - seconds) / seconds;
            x = 0.6 * x + 0.4 * x * x * (3.0 - 2.0 * x);  // eased a little at both ends
            return static_cast<float>((std::clamp)(x, 0.0, 1.0));
        }

        Frame Build(int mode, double phase)
        {
            constexpr float kOut = 0.005f;  // a sweep starts and ends this far outside the picture
            Frame f;
            f.on = mode != kOff;
            f.side = g_swap.load() ? -1.0f : 1.0f;
            f.edge = mode == kSweep ? 1.0f + kOut - Travel(phase, g_seconds.load()) * (1.0f + 2.0f * kOut) : 0.5f;
            return f;
        }

        Frame Now() { const std::lock_guard lock(g_lock); return g_now; }

        // ---------------------------------------------------------------- the game's picture kept and put back

        struct Buffer
        {
            ComPtr<ID3D12Resource> res;
            std::uint64_t          bytes = 0;
        };
        struct Old { ComPtr<ID3D12Resource> res; std::uint64_t ms, frame; };
        struct Plane
        {
            Buffer        kept, now;
            UINT          w = 0, h = 0, d = 1, pitch = 0, bytes = 0;  // 0.112.0: d = slices of a volume (the fog)
            DXGI_FORMAT   format = DXGI_FORMAT_UNKNOWN;
            ID3D12Resource* tex = nullptr;                  // Keep's texture and list: PutBack only follows on the same ones
            ID3D12GraphicsCommandList* list = nullptr;
        };
        std::mutex                  g_gpuLock;
        Plane                       g_plane[kSlotCount];
        Buffer                      g_shadowData;
        Buffer                      g_white;       // the line's pixels (upload memory)
        DXGI_FORMAT                 g_whiteFormat = DXGI_FORMAT_UNKNOWN;
        std::vector<Old>            g_old;
        ComPtr<ID3D12RootSignature> g_sig;
        ComPtr<ID3D12PipelineState> g_keepPso, g_lampsPso;
        bool                        g_failed = false;
        std::atomic<std::uint64_t>  g_count[kSlotCount]{}, g_lampRuns{ 0 };
        std::atomic<const char*>    g_result{ "not run" };

        void Retire(Buffer& b)
        {
            if (b.res) g_old.push_back({ std::move(b.res), GetTickCount64(), LatestRecordedFrame() });
            b = {};
        }

        bool Ensure(ID3D12Device* device, Buffer& b, std::uint64_t bytes)
        {
            if (b.res && b.bytes >= bytes) return true;
            Retire(b);
            const D3D12_HEAP_PROPERTIES hp{ D3D12_HEAP_TYPE_DEFAULT };
            D3D12_RESOURCE_DESC d{};
            d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            d.Width = bytes;
            d.Height = d.DepthOrArraySize = d.MipLevels = 1;
            d.SampleDesc.Count = 1;
            d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
            if (FAILED(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&b.res)))) return false;
            b.bytes = bytes;
            return true;
        }

        bool Pipelines(ID3D12Device* device)
        {
            if (g_keepPso && g_lampsPso) return true;
            if (g_failed) return false;
            D3D12_ROOT_PARAMETER p[3]{};
            p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            p[0].Constants = { 0, 0, 6 };
            p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
            p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
            const D3D12_ROOT_SIGNATURE_DESC desc{ 3, p, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE };
            ComPtr<ID3DBlob> blob, error;
            D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
            bool ok = SUCCEEDED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error)) &&
                      SUCCEEDED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g_sig)));
            if (ok) {
                pd.pRootSignature = g_sig.Get();
                pd.CS = { g_CompareKeepCS, sizeof(g_CompareKeepCS) };
                ok = SUCCEEDED(device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&g_keepPso)));
                pd.CS = { g_CompareLampsCS, sizeof(g_CompareLampsCS) };
                ok = ok && SUCCEEDED(device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&g_lampsPso)));
            }
            g_failed = !ok;
            REX::INFO("Starlight: [compare] pipelines {}", ok ? "ready" : "unavailable");
            return ok;
        }

        D3D12_RESOURCE_BARRIER Change(ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
        {
            D3D12_RESOURCE_BARRIER b{};
            b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition = { r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to };
            return b;
        }

        DXGI_FORMAT Typed(DXGI_FORMAT f)
        {
            switch (f) {
            case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
            case DXGI_FORMAT_R16G16_TYPELESS: return DXGI_FORMAT_R16G16_UNORM;
            case DXGI_FORMAT_R8_TYPELESS: return DXGI_FORMAT_R8_UNORM;
            case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
            default: return f;
            }
        }

        UINT PixelBytes(DXGI_FORMAT f)
        {
            switch (f) {
            case DXGI_FORMAT_R8_UNORM: return 1;
            case DXGI_FORMAT_R11G11B10_FLOAT:
            case DXGI_FORMAT_R8G8B8A8_UNORM:
            case DXGI_FORMAT_R16G16_UNORM: return 4;
            case DXGI_FORMAT_R16G16B16A16_FLOAT: return 8;
            default: return 0;
            }
        }

        D3D12_TEXTURE_COPY_LOCATION InTexture(ID3D12Resource* tex)
        {
            D3D12_TEXTURE_COPY_LOCATION l{};
            l.pResource = tex;
            l.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            return l;
        }

        D3D12_TEXTURE_COPY_LOCATION InBuffer(ID3D12Resource* buf, const Plane& p)
        {
            D3D12_TEXTURE_COPY_LOCATION l{};
            l.pResource = buf;
            l.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            l.PlacedFootprint = { 0, { p.format, p.w, p.h, p.d, p.pitch } };
            return l;
        }
    }

    const char* ModeName(int mode)
    {
        static constexpr const char* kNames[kModeCount] = { "off", "left and right", "sweep across" };
        return mode >= 0 && mode < kModeCount ? kNames[mode] : "?";
    }

    int  CurrentMode() { return g_mode.load(); }
    bool On() { return g_on.load(std::memory_order_relaxed); }
    bool ToggleSwap() { return g_swap = !g_swap.load(); }
    bool ToggleHold() { return g_hold = !g_hold.load(); }

    float StepSpeed(int dir)
    {
        static constexpr float kSteps[] = { 1.5f, 2.5f, 4.0f, 6.0f, 10.0f };
        int i = 0;
        while (i < 4 && kSteps[i] < g_seconds.load() - 0.01f) ++i;
        i = (std::clamp)(i + dir, 0, 4);
        g_seconds = kSteps[i];
        g_restart = true;
        return kSteps[i];
    }

    void SetMode(int mode)
    {
        g_mode = (std::clamp)(mode, 0, kModeCount - 1);
        g_hold = false;
        g_restart = true;
    }

    void Tick(bool allowed)
    {
        static std::uint64_t last = 0, offSince = 0;
        static int counted = 0;
        LARGE_INTEGER c{}, q{};
        QueryPerformanceCounter(&c);
        QueryPerformanceFrequency(&q);
        const double step = last ? (std::clamp)(static_cast<double>(c.QuadPart - last) / static_cast<double>(q.QuadPart), 0.0, 0.1) : 0.0;
        last = c.QuadPart;
        const int mode = g_mode.load();
        const bool on = mode != kOff && allowed;
        if (g_restart.exchange(false)) g_phase = 0.0;
        else if (on && !g_hold.load()) g_phase += step;
        const Frame f = Build(on ? mode : 0, g_phase);
        {
            const std::lock_guard lock(g_lock);
            g_now = f;
        }
        if (g_on.exchange(on) != on) REX::INFO("Starlight: [compare] {}", on ? std::format("on: {}", ModeName(mode)) : std::string("off"));
        const std::uint64_t now = GetTickCount64();
        if (on) {
            offSince = 0;
            if (++counted % 600 == 60)  // proof it runs
                REX::INFO("Starlight: [compare] the game's picture put back: sun {}, bounce {}, reflections {}, lamps {}, glass {}, fog {} times; lamp shader run twice {} times ({})",
                    g_count[kSun].load(), g_count[kDiffuse].load(), g_count[kSpecular].load(), g_count[kDirectA].load(), g_count[kGlass].load(), g_count[kFog].load(), g_lampRuns.load(), g_result.load());
        } else if (!offSince) {
            offSince = now;
        }
        if (mode == kOff && offSince && (now - offSince) > 5000) {  // give the video memory back
            const std::lock_guard lock(g_gpuLock);
            for (auto& p : g_plane) { Retire(p.kept); Retire(p.now); }
            Retire(g_white);
            offSince = now;
        }
        const std::lock_guard lock(g_gpuLock);
        if (!g_old.empty()) std::erase_if(g_old, [now](const Old& o) { return now - o.ms > 3000 && SafeToFree(o.frame); });
    }

    bool Keep(ID3D12Device* device, ID3D12GraphicsCommandList* list, Slot slot, ID3D12Resource* tex, D3D12_RESOURCE_STATES state)
    {
        if (!On() || !device || !list || !tex) return false;
        const std::lock_guard lock(g_gpuLock);
        Plane& p = g_plane[slot];
        p.list = nullptr;
        const D3D12_RESOURCE_DESC d = tex->GetDesc();
        const DXGI_FORMAT format = Typed(d.Format);
        const UINT bytes = PixelBytes(format);
        const bool volume = d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D;
        if ((d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D && !volume) || !bytes || !Pipelines(device)) {
            static std::atomic<int> said{ 0 };
            if (said.fetch_add(1) < 4) REX::WARN("Starlight: [compare] part {} can't be split (format {}, dimension {})", static_cast<int>(slot), static_cast<int>(d.Format), static_cast<int>(d.Dimension));
            return false;
        }
        p.w = static_cast<UINT>(d.Width);
        p.h = d.Height;
        p.d = volume ? d.DepthOrArraySize : 1u;
        p.bytes = bytes;
        p.format = format;
        p.pitch = (p.w * bytes + 255u) & ~255u;
        const std::uint64_t need = std::uint64_t(p.pitch) * p.h * p.d;
        if (!Ensure(device, p.kept, need) || !Ensure(device, p.now, need)) return false;
        p.tex = tex;
        p.list = list;
        const auto to = InBuffer(p.kept.res.Get(), p), from = InTexture(tex);
        const D3D12_RESOURCE_BARRIER in[2] = { Change(tex, state, D3D12_RESOURCE_STATE_COPY_SOURCE),
            Change(p.kept.res.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST) };
        list->ResourceBarrier(2, in);
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        const D3D12_RESOURCE_BARRIER out[2] = { Change(tex, D3D12_RESOURCE_STATE_COPY_SOURCE, state),
            Change(p.kept.res.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON) };
        list->ResourceBarrier(2, out);
        return true;
    }

    void PutBack(ID3D12Device* device, ID3D12GraphicsCommandList* list, Slot slot, ID3D12Resource* tex, D3D12_RESOURCE_STATES state)
    {
        const std::lock_guard lock(g_gpuLock);
        Plane& p = g_plane[slot];
        if (!device || !list || p.list != list || p.tex != tex || !p.kept.res || !p.now.res) return;
        p.list = nullptr;
        const Frame f = Now();
        if (!f.on) return;
        ID3D12Resource *kept = p.kept.res.Get(), *now = p.now.res.Get();
        const auto buf = InBuffer(now, p), image = InTexture(tex);
        const D3D12_RESOURCE_BARRIER b0[2] = { Change(tex, state, D3D12_RESOURCE_STATE_COPY_SOURCE), Change(now, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST) };
        list->ResourceBarrier(2, b0);
        list->CopyTextureRegion(&buf, 0, 0, 0, &image, nullptr);
        const D3D12_RESOURCE_BARRIER b1[3] = { Change(tex, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST),
            Change(now, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
            Change(kept, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE) };
        list->ResourceBarrier(3, b1);
        // An 8-byte pixel goes through as two 4-byte ones (the side depends only on how far across it is); a volume's slices lie one
        // after another, so they are just more rows.
        const UINT per = p.bytes == 8 ? 2u : 1u, width = p.w * per, rows = p.h * p.d, unit = p.bytes == 8 ? 4u : p.bytes;
        const struct { UINT w, h, pitch, bytes; float edge, side; } consts{ width, rows, p.pitch, unit, f.edge, f.side };
        list->SetComputeRootSignature(g_sig.Get());
        list->SetPipelineState(g_keepPso.Get());
        list->SetComputeRoot32BitConstants(0, 6, &consts, 0);
        list->SetComputeRootShaderResourceView(1, kept->GetGPUVirtualAddress());
        list->SetComputeRootUnorderedAccessView(2, now->GetGPUVirtualAddress());
        DredMark(list, L"SFRT compare");
        const UINT words = unit == 1 ? (width + 3) / 4 : width;
        list->Dispatch((words + 7) / 8, (rows + 7) / 8, 1);
        const D3D12_RESOURCE_BARRIER b2 = Change(now, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->ResourceBarrier(1, &b2);
        list->CopyTextureRegion(&image, 0, 0, 0, &buf, nullptr);
        const D3D12_RESOURCE_BARRIER b3[3] = { Change(tex, D3D12_RESOURCE_STATE_COPY_DEST, state),
            Change(now, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON),
            Change(kept, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON) };
        list->ResourceBarrier(3, b3);
        g_count[slot].fetch_add(1);
    }

    bool FillLampList(ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* slot, bool lamps)
    {
        if (!device || !list || !slot) return false;
        const std::lock_guard lock(g_gpuLock);
        if (!Pipelines(device)) return false;
        // the state CaptureLocalLights leaves its copies in
        constexpr auto kRead = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_COPY_SOURCE;
        const D3D12_RESOURCE_BARRIER in = Change(slot, kRead, D3D12_RESOURCE_STATE_UNORDERED_ACCESS), out = Change(slot, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kRead);
        list->ResourceBarrier(1, &in);
        const UINT mode = lamps ? 0u : 1u;
        list->SetComputeRootSignature(g_sig.Get());
        list->SetPipelineState(g_lampsPso.Get());
        list->SetComputeRoot32BitConstants(0, 1, &mode, 0);
        list->SetComputeRootUnorderedAccessView(2, slot->GetGPUVirtualAddress());
        list->SetComputeRootShaderResourceView(1, slot->GetGPUVirtualAddress());  // not read in this mode
        list->Dispatch(1, 1, 1);
        list->ResourceBarrier(1, &out);
        if (lamps) g_lampRuns.fetch_add(1);
        return true;
    }

    D3D12_GPU_DESCRIPTOR_HANDLE SunlessTable(ID3D12Device* device, ID3D12GraphicsCommandList* list, D3D12_GPU_DESCRIPTOR_HANDLE table, UINT shadowEntry)
    {
        constexpr UINT kEntries = 16, kRing = 16;
        const UINT kShadow = shadowEntry;  // SceneShadowData: lamp shader space3 +1, fog pass +3 (docs/RT_FINDINGS.md)
        BufferView shadow{};
        if (!device || !list || !table.ptr || !LookupGpuTableAny(table, kShadow, shadow) || !shadow.cbv || shadow.sizeBytes != 1280) {
            NoteResult("the game's sun shadow data was not found: its shadow maps stay on both sides");
            return {};
        }
        const std::lock_guard lock(g_gpuLock);
        if (!Pipelines(device) || !Ensure(device, g_shadowData, 1280)) return {};
        static UINT ring = 0;
        const UINT first = (ring++ % kRing) * kEntries;
        D3D12_GPU_DESCRIPTOR_HANDLE out{};
        for (UINT k = 0; k < kEntries; ++k) {
            D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
            D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
            if (!SpareDescriptor(table, first + k, cpu, gpu)) {
                NoteResult("no room in the game's descriptor heap: its shadow maps stay on both sides");
                return {};
            }
            if (k == 0) out = gpu;
            BufferView v{};
            const bool have = LookupGpuTableAny(table, k, v);
            if (k == kShadow) {
                const D3D12_CONSTANT_BUFFER_VIEW_DESC d{ g_shadowData.res->GetGPUVirtualAddress(), 1280 };
                device->CreateConstantBufferView(&d, cpu);
            } else if (have && v.cbv) {
                const D3D12_CONSTANT_BUFFER_VIEW_DESC d{ v.gpuva, static_cast<UINT>(v.sizeBytes) };
                device->CreateConstantBufferView(&d, cpu);
            } else if (have && v.texture && !v.uav) {  // 0.112.0: a picture in the table (the fog pass's may have some)
                D3D12_SHADER_RESOURCE_VIEW_DESC d{};
                d.Format = v.format;
                d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                d.ViewDimension = static_cast<D3D12_SRV_DIMENSION>(v.viewDim);
                if (v.viewDim == D3D12_SRV_DIMENSION_TEXTURE2D) d.Texture2D.MipLevels = UINT(-1);
                else if (v.viewDim == D3D12_SRV_DIMENSION_TEXTURE2DARRAY) { d.Texture2DArray.MipLevels = UINT(-1); d.Texture2DArray.ArraySize = v.texDepthOrArray; }
                else if (v.viewDim == D3D12_SRV_DIMENSION_TEXTURE3D) d.Texture3D.MipLevels = UINT(-1);
                else if (v.viewDim == D3D12_SRV_DIMENSION_TEXTURECUBE) d.TextureCube.MipLevels = UINT(-1);
                else { NoteResult("a picture of an unknown kind in the shadow table: its shadow maps stay on both sides"); return {}; }
                device->CreateShaderResourceView(v.texture, &d, cpu);
            } else {
                D3D12_SHADER_RESOURCE_VIEW_DESC d{};
                d.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
                d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                const bool usable = have && v.resource && !v.uav && v.gpuva && (v.raw || v.stride);
                const std::uint32_t unit = usable && !v.raw ? v.stride : 4u;
                d.Format = usable && !v.raw ? DXGI_FORMAT_UNKNOWN : DXGI_FORMAT_R32_TYPELESS;
                if (usable) {
                    d.Buffer.FirstElement = (v.gpuva - v.resource->GetGPUVirtualAddress()) / unit;
                    d.Buffer.NumElements = static_cast<UINT>(v.sizeBytes / unit);
                }
                d.Buffer.StructureByteStride = usable && !v.raw ? v.stride : 0;
                d.Buffer.Flags = usable && !v.raw ? D3D12_BUFFER_SRV_FLAG_NONE : D3D12_BUFFER_SRV_FLAG_RAW;
                device->CreateShaderResourceView(usable ? v.resource : nullptr, &d, cpu);
            }
        }
        {
            static std::atomic<bool> said{ false };
            if (!said.exchange(true)) {
                std::string text;
                for (UINT k = 0; k < kEntries; ++k) {
                    BufferView v{};
                    if (LookupGpuTableAny(table, k, v))
                        text += std::format(" +{}:{} {} B stride {}", k, v.cbv ? "CBV" : v.texture ? "texture" : v.uav ? "UAV" : "SRV", v.sizeBytes, v.stride);
                }
                REX::INFO("Starlight: [compare] lamp shader's space3 table:{}", text);
            }
        }
        ID3D12Resource* data = g_shadowData.res.Get();
        const D3D12_RESOURCE_BARRIER in = Change(data, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        list->ResourceBarrier(1, &in);
        const UINT mode = 2;
        list->SetComputeRootSignature(g_sig.Get());
        list->SetPipelineState(g_lampsPso.Get());
        list->SetComputeRoot32BitConstants(0, 1, &mode, 0);
        list->SetComputeRootShaderResourceView(1, shadow.gpuva);
        list->SetComputeRootUnorderedAccessView(2, data->GetGPUVirtualAddress());
        list->Dispatch(2, 1, 1);
        const D3D12_RESOURCE_BARRIER done = Change(data, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
        list->ResourceBarrier(1, &done);  // reading it as constants promotes it from here
        return out;
    }

    void Line(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, D3D12_RESOURCE_STATES state)
    {
        const Frame f = Now();
        if (!f.on || !list || !picture || f.edge <= 0.0f || f.edge >= 1.0f) return;
        const D3D12_RESOURCE_DESC d = picture->GetDesc();
        if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.Width < 640) return;
        DXGI_FORMAT format = d.Format == DXGI_FORMAT_R10G10B10A2_TYPELESS ? DXGI_FORMAT_R10G10B10A2_UNORM
                           : d.Format == DXGI_FORMAT_B8G8R8A8_TYPELESS ? DXGI_FORMAT_B8G8R8A8_UNORM
                           : d.Format == DXGI_FORMAT_R16G16B16A16_TYPELESS ? DXGI_FORMAT_R16G16B16A16_FLOAT : Typed(d.Format);
        std::uint64_t pixel = 0;
        UINT bytes = 4;
        switch (format) {
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_R10G10B10A2_UNORM: pixel = 0xFFFFFFFFull; break;
        case DXGI_FORMAT_R11G11B10_FLOAT: pixel = 0x781E03C0ull; break;  // 1.0 in each
        case DXGI_FORMAT_R16G16B16A16_FLOAT: pixel = 0x3C003C003C003C00ull; bytes = 8; break;
        default: {
            static std::atomic<bool> said{ false };
            if (!said.exchange(true)) REX::INFO("Starlight: [compare] no line: the upscaled picture's format {} is not handled", static_cast<int>(d.Format));
            return;
        }
        }
        const UINT w = static_cast<UINT>(d.Width), h = d.Height;
        const UINT thick = (std::max)(2u, w / 1000u), pitch = (thick * bytes + 255u) & ~255u;
        const std::lock_guard lock(g_gpuLock);
        const std::uint64_t need = std::uint64_t(pitch) * h;
        if (!g_white.res || g_white.bytes < need || g_whiteFormat != format) {
            Retire(g_white);
            ComPtr<ID3D12Device> device;
            if (FAILED(picture->GetDevice(IID_PPV_ARGS(&device)))) return;
            const D3D12_HEAP_PROPERTIES hp{ D3D12_HEAP_TYPE_UPLOAD };
            D3D12_RESOURCE_DESC bd{};
            bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            bd.Width = need;
            bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
            bd.SampleDesc.Count = 1;
            bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            if (FAILED(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&g_white.res)))) return;
            std::uint8_t* at = nullptr;
            if (FAILED(g_white.res->Map(0, nullptr, reinterpret_cast<void**>(&at))) || !at) { g_white.res.Reset(); return; }
            for (std::uint64_t i = 0; i < need; i += bytes) std::memcpy(at + i, &pixel, bytes);
            g_white.res->Unmap(0, nullptr);
            g_white.bytes = need;
            g_whiteFormat = format;
            REX::INFO("Starlight: [compare] line between the sides: {}x{}, format {}, {} px", w, h, static_cast<int>(d.Format), thick);
        }
        const UINT x = static_cast<UINT>((std::clamp)(f.edge * static_cast<float>(w) - 0.5f * thick, 0.0f, static_cast<float>(w - thick)));
        D3D12_TEXTURE_COPY_LOCATION from{};
        from.pResource = g_white.res.Get();
        from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        from.PlacedFootprint = { 0, { format, thick, h, 1, pitch } };
        const auto to = InTexture(picture);
        const D3D12_RESOURCE_BARRIER in = Change(picture, state, D3D12_RESOURCE_STATE_COPY_DEST), out = Change(picture, D3D12_RESOURCE_STATE_COPY_DEST, state);
        if (state != D3D12_RESOURCE_STATE_COPY_DEST) list->ResourceBarrier(1, &in);
        list->CopyTextureRegion(&to, x, 0, 0, &from, nullptr);
        if (state != D3D12_RESOURCE_STATE_COPY_DEST) list->ResourceBarrier(1, &out);
    }

    void SideConstants(UINT (&out)[3])
    {
        const Frame f = Now();
        out[0] = f.on ? 1u : 0u;
        out[1] = std::bit_cast<UINT>(f.edge);
        out[2] = std::bit_cast<UINT>(f.side);
    }

    void NoteResult(const char* what)
    {
        static std::atomic<int> lines{ 0 };
        if (g_result.exchange(what) != what && lines.fetch_add(1) < 30) REX::INFO("Starlight: [compare] game lighting: {}", what);
    }
}
