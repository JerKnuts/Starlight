// 0.110.0 (P7): sun shafts in fog (see SunShafts.h and shaders/SunShafts.hlsl).
#include <SFSE/SFSE.h>  // CommonLibSF must come before any Windows headers
#include "SunShafts.h"

#include "DeviceHooks.h"
#include "Reflections.h"
#include "generated/SunShaftsCS.h"

#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <string>
#include <mutex>

using Microsoft::WRL::ComPtr;

namespace rt
{
    namespace
    {
        std::atomic<int> g_mode{ kShaftsOff };
        std::atomic<int> g_strength{ 3 };

        ComPtr<ID3D12RootSignature> g_sig;
        ComPtr<ID3D12PipelineState> g_pso;
        std::once_flag              g_once;

        // Running counts from the shader, copied out now and then: proof that it ran, and on what.
        constexpr UINT              kStatBytes = 64;
        constexpr std::uint64_t     kStatEvery = 600, kStatWait = 30;
        ComPtr<ID3D12Resource>      g_stats, g_readback;
        const std::uint32_t*        g_statData = nullptr;
        std::uint64_t               g_statFrame = 0;  // when the copy under way was recorded; 0 = none
        std::uint64_t               g_statNext = 0;
        std::uint32_t               g_statLast[3]{};

        void Create(ID3D12Device* device)
        {
            constexpr auto kVolatile = static_cast<D3D12_DESCRIPTOR_RANGE_FLAGS>(
                D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE | D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE);
            const auto range = [](D3D12_DESCRIPTOR_RANGE_TYPE type, UINT reg, UINT space, UINT at) {
                return D3D12_DESCRIPTOR_RANGE1{ type, 1, reg, space, kVolatile, at };
            };
            constexpr auto kCbv = D3D12_DESCRIPTOR_RANGE_TYPE_CBV;
            constexpr auto kSrv = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            // Offsets from the root signature stored with the game's shader (all 384 variants of the pass share it).
            const D3D12_DESCRIPTOR_RANGE1 shared[] = { range(kCbv, 0, 2, 0) };
            const D3D12_DESCRIPTOR_RANGE1 scene[] = { range(kCbv, 0, 3, 0), range(kCbv, 1, 3, 3), range(kCbv, 2, 3, 4) };
            const D3D12_DESCRIPTOR_RANGE1 fog[] = { range(kSrv, 0, 4, 0), range(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 0, 4, 1), range(kSrv, 1, 4, 2),
                range(kCbv, 1, 4, 4), range(kCbv, 2, 4, 5), range(kSrv, 3, 4, 7), range(kCbv, 3, 4, 8) };
            D3D12_ROOT_PARAMETER1 p[6]{};
            p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            p[0].Constants = { 0, 7, 4 };
            p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
            p[1].Descriptor = { 0, 7, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE };
            p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
            p[2].Descriptor = { 0, 7, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE };
            const auto table = [&p](int i, const D3D12_DESCRIPTOR_RANGE1* ranges, UINT count) {
                p[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
                p[i].DescriptorTable = { count, ranges };
            };
            table(3, shared, static_cast<UINT>(std::size(shared)));
            table(4, scene, static_cast<UINT>(std::size(scene)));
            table(5, fog, static_cast<UINT>(std::size(fog)));
            D3D12_STATIC_SAMPLER_DESC samplers[2]{};
            for (UINT i = 0; i < 2; ++i) {  // the game's s14 and s15
                auto& s = samplers[i];
                s.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
                s.AddressU = s.AddressV = s.AddressW = i == 0 ? D3D12_TEXTURE_ADDRESS_MODE_WRAP : D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
                s.MaxAnisotropy = 1;
                s.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
                s.MaxLOD = D3D12_FLOAT32_MAX;
                s.ShaderRegister = 14 + i;
                s.RegisterSpace = 2;
            }
            D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc{};
            desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
            // the cloud, terrain and noise textures are picked straight from the game's descriptor heap, as its shader does
            desc.Desc_1_1 = { static_cast<UINT>(std::size(p)), p, 2, samplers, D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED };
            ComPtr<ID3DBlob> blob, error;
            if (FAILED(D3D12SerializeVersionedRootSignature(&desc, &blob, &error)) ||
                FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g_sig)))) {
                REX::WARN("Starlight: [shafts] root signature failed: {}", error ? static_cast<const char*>(error->GetBufferPointer()) : "?");
                return;
            }
            D3D12_RESOURCE_DESC bd{};
            bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            bd.Width = kStatBytes;
            bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
            bd.SampleDesc.Count = 1;
            bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            const D3D12_HEAP_PROPERTIES back{ D3D12_HEAP_TYPE_READBACK }, card{ D3D12_HEAP_TYPE_DEFAULT };
            void* data = nullptr;
            if (FAILED(device->CreateCommittedResource(&back, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&g_readback))) ||
                FAILED(g_readback->Map(0, nullptr, &data)) || !data) {
                REX::WARN("Starlight: [shafts] count buffer failed");
                return;
            }
            bd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
            if (FAILED(device->CreateCommittedResource(&card, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&g_stats)))) {
                REX::WARN("Starlight: [shafts] count buffer failed");
                return;
            }
            g_statData = static_cast<const std::uint32_t*>(data);
            D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
            d.pRootSignature = g_sig.Get();
            d.CS = { g_SunShaftsCS, sizeof(g_SunShaftsCS) };
            const ULONGLONG t0 = GetTickCount64();
            if (FAILED(device->CreateComputePipelineState(&d, IID_PPV_ARGS(&g_pso)))) {
                REX::WARN("Starlight: [shafts] pipeline unavailable");
                return;
            }
            REX::INFO("Starlight: [shafts] pipeline ready ({} ms)", GetTickCount64() - t0);
        }

        void LogCounts(const SunShaftInputs& in)
        {
            std::uint32_t v[kStatBytes / 4];
            std::memcpy(v, g_statData, sizeof(v));
            const std::uint32_t cells = v[0] - g_statLast[0], rays = v[1] - g_statLast[1], blocked = v[2] - g_statLast[2];
            std::memcpy(g_statLast, v, sizeof(g_statLast));
            float dir[3], colour[4];
            std::memcpy(dir, v + 4, sizeof(dir));
            std::memcpy(colour, v + 8, sizeof(colour));
            const float dot = (std::clamp)(dir[0] * in.sun[0] + dir[1] * in.sun[1] + dir[2] * in.sun[2], -1.0f, 1.0f);
            // 0.110.1: all zeros = the RT sun pass hasn't given its direction yet (it read as "90.0 deg" before)
            const bool known = in.sun[0] != 0.0f || in.sun[1] != 0.0f || in.sun[2] != 0.0f;
            const std::string apart = known ? std::format("{:.1f} deg from the RT sun shadows'", std::acos(dot) * 57.29578f)
                                            : std::string("not compared with the RT sun shadows' yet");
            if (!rays) {
                REX::INFO("Starlight: [shafts] one frame: no fog cells lit by the sun here");
                return;
            }
            REX::INFO("Starlight: [shafts] one frame: {} fog cells, {} rays, {:.1f}% blocked | toward the fog's sun ({:.3f}, {:.3f}, {:.3f}), "
                      "{} | colour ({:.3g}, {:.3g}, {:.3g}) x {:.3g}, flags {:#x}, strength {}x",
                cells, rays, 100.0f * static_cast<float>(blocked) / static_cast<float>(rays), dir[0], dir[1], dir[2], apart,
                colour[0], colour[1], colour[2], colour[3], v[7], g_strength.load());
        }
    }

    void SetSunShaftStrength(int times) { g_strength = (std::clamp)(times, 1, 16); }
    int  SunShaftStrength() { return g_strength.load(); }
    void SetSunShafts(int mode) { g_mode = (std::clamp)(mode, 0, static_cast<int>(kShaftsFull)); }
    int  SunShaftsMode() { return g_mode.load(); }
    const char* SunShaftsName(int mode)
    {
        static constexpr const char* kNames[kShaftModes] = { "off", "on, one ray per 4 cells", "on, one ray per cell", "blocked sun shown red" };
        return mode >= 0 && mode < kShaftModes ? kNames[mode] : "?";
    }

    const char* RecordSunShafts(ID3D12Device* device, ID3D12GraphicsCommandList* list, const SunShaftInputs& in)
    {
        const int mode = g_mode.load();
        if (mode == kShaftsOff) return "off";
        if (!device || !list || !in.tlas || !in.shared.ptr || !in.scene.ptr || !in.fog.ptr) return "skipped: missing inputs";
        std::call_once(g_once, Create, device);
        if (!g_pso) return "skipped: pipeline unavailable";

        static std::mutex lock;  // the counts; the fog pass runs once a frame, but on any thread
        std::lock_guard guard(lock);
        if (g_statFrame && in.frame > g_statFrame + kStatWait) {
            LogCounts(in);
            g_statFrame = 0;
        }
        const bool count = !g_statFrame && in.frame >= g_statNext;

        const struct { UINT frame, flags; float maxDistance; float strength; } c{ static_cast<UINT>(in.frame),
            (mode != kShaftsShared ? 1u : 0u) | (mode == kShaftsRed ? 2u : 0u) | (count ? 4u : 0u), in.maxDistance, static_cast<float>(g_strength.load()) };
        D3D12_RESOURCE_BARRIER uav{};
        uav.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;  // no resource: the game's writes before us, and ours before what follows
        list->ResourceBarrier(1, &uav);
        list->SetComputeRootSignature(g_sig.Get());
        list->SetPipelineState(g_pso.Get());
        list->SetComputeRoot32BitConstants(0, 4, &c, 0);
        list->SetComputeRootShaderResourceView(1, in.tlas);
        list->SetComputeRootUnorderedAccessView(2, g_stats->GetGPUVirtualAddress());
        list->SetComputeRootDescriptorTable(3, in.shared);
        list->SetComputeRootDescriptorTable(4, in.scene);
        list->SetComputeRootDescriptorTable(5, in.fog);
        DredMark(list, L"SFRT sun shafts");
        PassTimerBegin(13, device, list);
        list->Dispatch(32, 24, 24);  // 256 x 192 x 96 cells, 8 x 8 x 4 per group
        PassTimerEnd(13, list, true);
        list->ResourceBarrier(1, &uav);
        if (count) {
            D3D12_RESOURCE_BARRIER b{};
            b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition = { g_stats.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE };
            list->ResourceBarrier(1, &b);
            list->CopyBufferRegion(g_readback.Get(), 0, g_stats.Get(), 0, kStatBytes);
            std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
            list->ResourceBarrier(1, &b);
            g_statFrame = in.frame;
            g_statNext = in.frame + kStatEvery;
        }
        return "applied";
    }
}
