// 0.6.52: offline check that the GPU driver can compile the reflection-family compute shaders (same root signature as
// Reflections.cpp CreatePipeline). A driver crash while creating a pipeline kills the game at its first RT frame after a
// load; this reproduces it outside the game. Prints the name before each pipeline, so the last line names the culprit.
// Build: cd tools/pso_test; xmake f -p windows -a x64 -m release -y; xmake -y. Run: build/windows/x64/release/pso_test.exe
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <chrono>
#include <cstdio>
#include "../../src/generated/RtReflectDebugCS.h"
#include "../../src/generated/RtReflectResolveCS.h"
#include "../../src/generated/RtReflectTraceCS.h"
#include "../../src/generated/RtGlassCS.h"
#include "../../src/generated/RtGlassScoreCS.h"
#include "../../src/generated/RtGlassCompositeCS.h"
#include "../../src/generated/RtGiTraceCS.h"
#include "../../src/generated/RtGiTemporalCS.h"
#include "../../src/generated/RtEmitterUpdateCS.h"
#include "../../src/generated/RtGiRestirTCS.h"
#include "../../src/generated/RtGiRestirSCS.h"
#include "../../src/generated/RtGiResolveCS.h"
#include "../../src/generated/RtGiCaptureCS.h"
#include "../../src/generated/RtReflTemporalCS.h"
#include "../../src/generated/RtDlCullCS.h"
#include "../../src/generated/RtDlShadeCS.h"
#include "../../src/generated/RtDlShade4CS.h"
#include "../../src/generated/RtLightCopyCS.h"
#include "../../src/generated/RtRrGuidesCS.h"
#include "../../src/generated/RtAoTraceCS.h"
#include "../../src/generated/RtAoTemporalCS.h"
#include "../../src/generated/RtAoApplyCS.h"
using Microsoft::WRL::ComPtr;

int main()
{
    ComPtr<ID3D12Device> device;
    if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_12_1, IID_PPV_ARGS(&device)))) { std::puts("no device"); return 1; }
    D3D12_DESCRIPTOR_RANGE1 range{ D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 14, 0, 4,
        D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE | D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE, 0 };
    D3D12_ROOT_PARAMETER1 p[21]{};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[0].Constants = { 1, 0, 25 };
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; p[1].Descriptor = { 0, 0, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE };
    p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV; p[2].Descriptor = { 0, 1, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE };
    p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; p[3].DescriptorTable = { 1, &range };
    p[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV; p[4].Descriptor = { 0, 0, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE };
    for (UINT i = 0; i < 7; ++i) { p[5 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV; p[5 + i].Descriptor = { 1 + i, 1, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE }; }
    p[12].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; p[12].Descriptor = { 2, 0, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE };
    p[13].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV; p[13].Descriptor = { 8, 1, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE };
    p[14].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV; p[14].Descriptor = { 1, 0, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE };
    for (UINT i = 0; i < 2; ++i) { p[15 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV; p[15 + i].Descriptor = { 9 + i, 1, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE }; }
    p[17].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; p[17].Descriptor = { 3, 0, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE };
    p[18].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV; p[18].Descriptor = { 11, 1, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE };
    p[19].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV; p[19].Descriptor = { 12, 1, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE };
    p[20].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV; p[20].Descriptor = { 2, 0, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE };
    for (auto& q : p) q.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_STATIC_SAMPLER_DESC samplers[2]{};
    for (UINT i = 0; i < 2; ++i) {
        auto& s = samplers[i];
        s.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        s.AddressU = s.AddressV = s.AddressW = i == 0 ? D3D12_TEXTURE_ADDRESS_MODE_WRAP : D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        s.MaxLOD = D3D12_FLOAT32_MAX; s.ShaderRegister = i; s.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    }
    D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc{};
    desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
    desc.Desc_1_1 = { 21, p, 2, samplers, D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED };
    ComPtr<ID3DBlob> blob, error;
    ComPtr<ID3D12RootSignature> sig;
    if (FAILED(D3D12SerializeVersionedRootSignature(&desc, &blob, &error)) ||
        FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&sig)))) {
        std::puts("root signature failed"); return 1;
    }
    struct S { const char* name; const void* code; size_t size; };
#define E(n) { #n, n, sizeof(n) }
    const S shaders[] = { E(g_RtReflectDebugCS), E(g_RtReflectTraceCS), E(g_RtReflectResolveCS), E(g_RtGlassCS), E(g_RtGlassScoreCS), E(g_RtGlassCompositeCS),
        E(g_RtGiTraceCS), E(g_RtGiTemporalCS), E(g_RtEmitterUpdateCS), E(g_RtGiRestirTCS), E(g_RtGiRestirSCS), E(g_RtGiResolveCS),
        E(g_RtGiCaptureCS), E(g_RtReflTemporalCS), E(g_RtDlCullCS), E(g_RtDlShadeCS), E(g_RtDlShade4CS), E(g_RtLightCopyCS), E(g_RtRrGuidesCS),
        E(g_RtAoTraceCS), E(g_RtAoTemporalCS), E(g_RtAoApplyCS) };
    int failed = 0;
    for (const auto& s : shaders) {
        std::printf("%-22s ", s.name); std::fflush(stdout);
        D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
        pd.pRootSignature = sig.Get();
        pd.CS = { s.code, s.size };
        ComPtr<ID3D12PipelineState> pso;
        const auto t0 = std::chrono::steady_clock::now();
        const HRESULT hr = device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&pso));
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::printf("%s (0x%08lx) %.0f ms\n", SUCCEEDED(hr) ? "ok" : "FAILED", static_cast<unsigned long>(hr), ms); std::fflush(stdout);
        if (FAILED(hr)) ++failed;
    }
    std::printf("done: %d failed\n", failed);
    return failed;
}
