// 0.65.0 (P65): the drawn ground in the RT scene (see Terrain.h and RT_FINDINGS "Terrain geometry").

#include <SFSE/SFSE.h>  // CommonLibSF must come before any Windows headers

#include "Terrain.h"
#include "DeviceHooks.h"
#include "generated/TerrainMeshCS.h"  // compiled from shaders/TerrainMesh.hlsl

#include <wrl/client.h>

#include <atomic>
#include <cstring>
#include <mutex>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace rt
{
    namespace
    {
        constexpr std::uint32_t kLevels = 5, kQuads = 256, kSide = kQuads + 1;
        constexpr std::uint32_t kVertices = kLevels * kSide * kSide;
        // level 0 whole, levels 1..4 without the middle half (quads 64..191 both ways)
        constexpr std::uint32_t kTriangles = 2 * (kLevels * kQuads * kQuads - (kLevels - 1) * (kQuads / 2) * (kQuads / 2));
        constexpr std::uint64_t kRebuildFrames = 8;     // follows the camera and the game's streaming
        constexpr std::uint32_t kHeightOffset = 1;      // perDraw table: height (R16, 1024^2 x 5)
        constexpr std::uint32_t kPatchOffset = 7;       // perDraw table: patch records (36 B)
        constexpr std::uint32_t kConstantsOffset = 4;   // perScene table: the terrain's 176 B constants

        struct Note
        {
            D3D12_GPU_DESCRIPTOR_HANDLE height{};  // one-descriptor table: the game's own height SRV
            D3D12_GPU_VIRTUAL_ADDRESS   constants = 0;
            ID3D12Resource*             texture = nullptr;
            std::uint64_t               frame = 0;
        };

        std::atomic<bool>          g_on{ true };
        std::atomic<std::uint64_t> g_notedFrame{ ~0ull };
        std::mutex                 g_noteLock;
        Note                       g_note;

        // only touched from the TLAS build (under Blas.cpp's lock)
        ComPtr<ID3D12RootSignature> g_rootSig;
        ComPtr<ID3D12PipelineState> g_pso;
        ComPtr<ID3D12Resource>      g_vertices, g_indices, g_blas, g_scratch, g_instance;
        bool          g_failed = false;
        std::uint64_t g_builtFrame = 0, g_lastUsed = 0, g_builds = 0, g_stale = 0;

        ComPtr<ID3D12Resource> Buffer(ID3D12Device* device, std::uint64_t size, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state, const wchar_t* name)
        {
            D3D12_HEAP_PROPERTIES heap{ type };
            D3D12_RESOURCE_DESC   desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width = (size + 255) & ~std::uint64_t(255);
            desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            desc.Flags = type == D3D12_HEAP_TYPE_DEFAULT ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE;
            ComPtr<ID3D12Resource> r;
            if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&r)))) return nullptr;
            r->SetName(name);
            return r;
        }

        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS Inputs(const D3D12_RAYTRACING_GEOMETRY_DESC& geometry)
        {
            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in{};
            in.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
            in.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
            in.NumDescs = 1;
            in.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
            in.pGeometryDescs = &geometry;
            return in;
        }

        D3D12_RAYTRACING_GEOMETRY_DESC Geometry()
        {
            D3D12_RAYTRACING_GEOMETRY_DESC g{};
            g.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
            g.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
            g.Triangles.IndexFormat = DXGI_FORMAT_R32_UINT;
            g.Triangles.IndexCount = kTriangles * 3;
            g.Triangles.IndexBuffer = g_indices->GetGPUVirtualAddress();
            g.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
            g.Triangles.VertexCount = kVertices;
            g.Triangles.VertexBuffer = { g_vertices->GetGPUVirtualAddress(), 12 };
            return g;
        }

        bool Create(ID3D12Device5* device)
        {
            D3D12_DESCRIPTOR_RANGE range{ D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0 };
            D3D12_ROOT_PARAMETER p[4]{};
            p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            p[0].Descriptor.ShaderRegister = 0;
            p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            p[1].Descriptor.ShaderRegister = 1;
            p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            p[2].DescriptorTable = { 1, &range };
            p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
            const D3D12_ROOT_SIGNATURE_DESC desc{ 4, p, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE };
            ComPtr<ID3DBlob> blob, error;
            if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error)) ||
                FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g_rootSig))))
                return false;
            D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
            pd.pRootSignature = g_rootSig.Get();
            pd.CS = { g_TerrainMeshCS, sizeof(g_TerrainMeshCS) };
            if (FAILED(device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&g_pso)))) return false;

            // the indices never change: written once into an upload buffer
            std::vector<std::uint32_t> indices;
            indices.reserve(std::size_t(kTriangles) * 3);
            for (std::uint32_t level = 0; level < kLevels; ++level) {
                for (std::uint32_t y = 0; y < kQuads; ++y) {
                    for (std::uint32_t x = 0; x < kQuads; ++x) {
                        if (level && x >= kQuads / 4 && x < kQuads * 3 / 4 && y >= kQuads / 4 && y < kQuads * 3 / 4) continue;
                        const std::uint32_t v = level * kSide * kSide + y * kSide + x;
                        // front faces up (cross of the edges points to +z)
                        for (const std::uint32_t i : { v, v + 1, v + kSide, v + 1, v + kSide + 1, v + kSide }) indices.push_back(i);
                    }
                }
            }
            g_indices = Buffer(device, indices.size() * 4, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, L"Starlight terrain indices");
            g_vertices = Buffer(device, std::uint64_t(kVertices) * 12, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, L"Starlight terrain vertices");
            g_instance = Buffer(device, sizeof(D3D12_RAYTRACING_INSTANCE_DESC), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, L"Starlight terrain instance");
            if (!g_indices || !g_vertices || !g_instance) return false;
            void* m = nullptr;
            const D3D12_RANGE none{ 0, 0 };
            if (FAILED(g_indices->Map(0, &none, &m))) return false;
            std::memcpy(m, indices.data(), indices.size() * 4);
            g_indices->Unmap(0, nullptr);

            const D3D12_RAYTRACING_GEOMETRY_DESC geometry = Geometry();
            const auto in = Inputs(geometry);
            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
            device->GetRaytracingAccelerationStructurePrebuildInfo(&in, &info);
            g_blas = Buffer(device, info.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, L"Starlight terrain BLAS");
            g_scratch = Buffer(device, info.ScratchDataSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, L"Starlight terrain scratch");
            if (!g_blas || !g_scratch) return false;

            D3D12_RAYTRACING_INSTANCE_DESC inst{};
            inst.Transform[0][0] = inst.Transform[1][1] = inst.Transform[2][2] = 1.0f;
            inst.InstanceID = 0xFFFFFF;  // not an instance record (shaders that look records up skip it)
            inst.InstanceMask = 0x80;    // sun rays (0x83) see it; reflections, bounce and lamp rays (0x01 / 0x09) don't
            inst.AccelerationStructure = g_blas->GetGPUVirtualAddress();
            if (FAILED(g_instance->Map(0, &none, &m))) return false;
            std::memcpy(m, &inst, sizeof(inst));
            g_instance->Unmap(0, nullptr);
            REX::INFO("Starlight: [terrain] ready: {} triangles, BLAS {:.1f} MB", kTriangles, info.ResultDataMaxSizeInBytes / 1048576.0);
            return true;
        }

        D3D12_RESOURCE_BARRIER Transition(ID3D12Resource* r, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
        {
            D3D12_RESOURCE_BARRIER b{};
            b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition = { r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after };
            return b;
        }

        // The game's height SRV is still what it was when the draw was recorded.
        bool HeightView(D3D12_GPU_DESCRIPTOR_HANDLE table, std::uint32_t offset, BufferView& v)
        {
            return LookupGpuTableAny(table, offset, v) && v.texture && !v.uav && v.viewDim == D3D12_SRV_DIMENSION_TEXTURE2DARRAY &&
                   v.texWidth == 1024 && v.texHeight == 1024 && v.texDepthOrArray == kLevels &&
                   (v.format == DXGI_FORMAT_R16_UNORM || v.texFormat == DXGI_FORMAT_R16_TYPELESS);
        }
    }

    void SetTerrain(bool on) { g_on = on; }
    bool TerrainOn() { return g_on.load(); }
    bool ToggleTerrain()
    {
        const bool on = !g_on.load();
        g_on = on;
        return on;
    }

    void NoteTerrainDraw(D3D12_GPU_DESCRIPTOR_HANDLE perScene, D3D12_GPU_DESCRIPTOR_HANDLE perDraw, std::uint64_t frame)
    {
        if (!g_on.load(std::memory_order_relaxed) || !perScene.ptr || !perDraw.ptr || g_notedFrame.load() == frame) return;
        BufferView height{}, patches{}, constants{};
        if (!HeightView(perDraw, kHeightOffset, height)) return;
        if (!LookupGpuTable(perDraw, kPatchOffset, patches) || patches.stride != 36) return;
        if (!LookupGpuTable(perScene, kConstantsOffset, constants) || !constants.cbv || constants.sizeBytes != 256) return;
        {
            std::lock_guard lock(g_noteLock);
            g_note = { { perDraw.ptr + std::uint64_t(kHeightOffset) * DescriptorIncrement() }, constants.gpuva, height.texture, frame };
        }
        g_notedFrame = frame;
        static std::atomic<bool> said{ false };
        if (!said.exchange(true))
            REX::INFO("Starlight: [terrain] the game's terrain draw found (height {}x{} x{}, frame {})", height.texWidth, height.texHeight,
                height.texDepthOrArray, frame);
    }

    bool UpdateTerrain(ID3D12Device5* device, ID3D12GraphicsCommandList4* list, D3D12_GPU_VIRTUAL_ADDRESS sceneConstants,
        std::uint64_t frame, ID3D12Resource*& instanceDesc)
    {
        if (!g_on.load(std::memory_order_relaxed) || g_failed || !sceneConstants) return false;
        Note note;
        {
            std::lock_guard lock(g_noteLock);
            note = g_note;
        }
        // the game records its passes on several threads, so the draw noted can be this frame's or the last one's
        if (!note.constants || frame > note.frame + 1) return false;
        BufferView now{};
        if (!HeightView(note.height, 0, now) || now.texture != note.texture) {  // the slot was rewritten since
            if ((++g_stale & (g_stale - 1)) == 0) REX::INFO("Starlight: [terrain] the height view changed before the build: skipped ({} so far)", g_stale);
            return false;
        }
        if (!g_pso || !g_blas) {
            if (!Create(device)) {
                g_failed = true;
                REX::WARN("Starlight: [terrain] pipeline unavailable or buffers failed; the ground stays as before");
                return false;
            }
        }
        // rebuild every few frames, and at once after a gap (travel, coming out of an interior)
        if (!g_builds || frame >= g_builtFrame + kRebuildFrames || frame > g_lastUsed + 1) {
            list->SetComputeRootSignature(g_rootSig.Get());
            list->SetPipelineState(g_pso.Get());
            list->SetComputeRootConstantBufferView(0, note.constants);
            list->SetComputeRootConstantBufferView(1, sceneConstants);
            list->SetComputeRootDescriptorTable(2, note.height);
            list->SetComputeRootUnorderedAccessView(3, g_vertices->GetGPUVirtualAddress());
            list->Dispatch((kSide + 7) / 8, (kSide + 7) / 8, kLevels);
            const auto toRead = Transition(g_vertices.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            list->ResourceBarrier(1, &toRead);

            const D3D12_RAYTRACING_GEOMETRY_DESC geometry = Geometry();
            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build{};
            build.Inputs = Inputs(geometry);
            build.DestAccelerationStructureData = g_blas->GetGPUVirtualAddress();
            build.ScratchAccelerationStructureData = g_scratch->GetGPUVirtualAddress();
            list->BuildRaytracingAccelerationStructure(&build, 0, nullptr);

            D3D12_RESOURCE_BARRIER after[2]{};
            after[0].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            after[0].UAV.pResource = g_blas.Get();
            after[1] = Transition(g_vertices.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            list->ResourceBarrier(2, after);
            g_builtFrame = frame;
            if (++g_builds == 1 || g_builds % 600 == 0)
                REX::INFO("Starlight: [terrain] mesh built {} time(s), frame {} (draw from frame {})", g_builds, frame, note.frame);
        }
        g_lastUsed = frame;
        instanceDesc = g_instance.Get();
        return true;
    }
}
