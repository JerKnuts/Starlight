#pragma once
// 0.113.0 (P96): glow around neon, added to the upscaler's output (shaders/NeonBloom.hlsl). [RT] fRTNeonBloom, 0 = off.
#include <d3d12.h>

namespace rt::bloom
{
    // Once a frame: 0 while ray tracing is off, paused or being benchmarked.
    void SetStrength(float strength);
    void SetThreshold(float timesAverage);
    bool Wanted();
    // After the upscaler on the same list. state = what the picture is in, and stays in. The caller's root signature,
    // pipeline and descriptor heaps are not restored: the game sets them again after its upscaler.
    void Apply(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, D3D12_RESOURCE_STATES state);
}
