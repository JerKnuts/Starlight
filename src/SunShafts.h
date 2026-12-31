#pragma once
// 0.110.0 (P7): sun shafts in fog. Takes the sunlight out of the game's fog cells that the sun can't reach.

#include <Windows.h>
#include <d3d12.h>

#include <cstdint>

namespace rt
{
    enum : int { kShaftsOff, kShaftsShared, kShaftsFull, kShaftsRed, kShaftModes };  // red = full, blocked sun shown red

    void        SetSunShafts(int mode);  // [RT] iRTSunShafts
    int         SunShaftsMode();
    void        SetSunShaftStrength(int times);  // 0.110.1: [RT] iRTSunShaftsStrength, 1..16
    int         SunShaftStrength();
    const char* SunShaftsName(int mode);

    struct SunShaftInputs
    {
        D3D12_GPU_VIRTUAL_ADDRESS   tlas = 0;
        D3D12_GPU_DESCRIPTOR_HANDLE shared{}, scene{}, fog{};  // the game's compute tables 1, 3 and 4 in its fog light pass
        float                       maxDistance = 1500.0f;  // the RT scene's own reach
        float                       sun[3]{};  // the direction RT sun shadows use, for the log's check
        std::uint64_t               frame = 0;
    };
    // Right after VolumetricLightingProcessLights, on its command list. Changes the compute root signature and pipeline when
    // it gives "applied". Nothing is created until it is first asked for.
    const char* RecordSunShafts(ID3D12Device* device, ID3D12GraphicsCommandList* list, const SunShaftInputs& in);
}
