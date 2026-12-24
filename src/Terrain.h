#pragma once
// 0.65.0 (P65): the drawn planet ground in the RT scene, built on the GPU from the game's terrain height clipmap.
// Sun rays only (instance mask 0x80).

#include <Windows.h>
#include <d3d12.h>

#include <cstdint>

namespace rt
{
    void SetTerrain(bool on);  // [RT] bTerrain
    bool ToggleTerrain();      // 0.66.0: Ctrl+Numpad 9; returns the new state
    bool TerrainOn();

    // From the DrawInstanced hook, on a 2-vertex draw: `perScene` = graphics root table 3, `perDraw` = table 4. Remembers
    // them when they are the terrain's (height texture, patch records, terrain constants).
    void NoteTerrainDraw(D3D12_GPU_DESCRIPTOR_HANDLE perScene, D3D12_GPU_DESCRIPTOR_HANDLE perDraw, std::uint64_t frame);

    // Inside the TLAS build, after the instance descriptors are written. Rebuilds the terrain BLAS when due and gives the
    // buffer holding its one instance descriptor (64 B at offset 0). False = no terrain this frame. Changes the compute
    // root signature and pipeline.
    bool UpdateTerrain(ID3D12Device5* device, ID3D12GraphicsCommandList4* list, D3D12_GPU_VIRTUAL_ADDRESS sceneConstants,
        std::uint64_t frame, ID3D12Resource*& instanceDesc);
}
