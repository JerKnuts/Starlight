#pragma once
// 0.108.0: live comparison of ray tracing off and on in one picture, for recording. Only with an empty "Starlight.showcase" next to the ini (the Showcase mod).
// 0.112.0: a thin white line between the sides (owner), drawn on the upscaled picture; labels are still the video's.
// Every RT pass runs as usual for the whole screen; the points on the "off" side then get the game's own result back
// (Keep before the pass, PutBack after it). docs/ARCHITECTURE.md "Live comparison".
#include <d3d12.h>

namespace rt::compare
{
    enum Mode { kOff, kSplit, kSweep, kModeCount };
    const char* ModeName(int mode);

    void SetMode(int mode);  // from the keys: starts that comparison from its beginning, 0 = back to normal play
    int  CurrentMode();
    bool ToggleSwap();       // which side is ray traced
    bool ToggleHold();       // stops the movement where it is
    float StepSpeed(int dir);  // seconds one pass across takes

    // Once a frame, before the next frame's passes: allowed = ray tracing is fully running and nothing else is in the way.
    void Tick(bool allowed);
    bool On();  // a comparison is on the picture this frame

    enum Slot { kSun, kDiffuse, kSpecular, kDirectA, kDirectB, kGlass, kFog, kSlotCount };
    bool Keep(ID3D12Device* device, ID3D12GraphicsCommandList* list, Slot slot, ID3D12Resource* tex, D3D12_RESOURCE_STATES state);
    void PutBack(ID3D12Device* device, ID3D12GraphicsCommandList* list, Slot slot, ID3D12Resource* tex, D3D12_RESOURCE_STATES state);
    // The game's lamp list copy (LightCopy's slot): its lamps back in, or emptied.
    bool FillLampList(ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* slot, bool lamps);
    // A copy of the lamp shader's space3 table whose shadow data has no sun shadow maps. ptr = 0: not possible.
    D3D12_GPU_DESCRIPTOR_HANDLE SunlessTable(ID3D12Device* device, ID3D12GraphicsCommandList* list, D3D12_GPU_DESCRIPTOR_HANDLE table,
        UINT shadowEntry = 1);  // 0.112.0: the fog pass keeps its shadow data at +3
    void SideConstants(UINT (&out)[3]);  // on, edge, side: for SkinMerge
    // The line between the sides, on the upscaler's output (under the HUD). state = what the picture is in, and stays in.
    void Line(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, D3D12_RESOURCE_STATES state);
    void NoteResult(const char* what);   // the lighting pass's outcome, logged when it changes
}
