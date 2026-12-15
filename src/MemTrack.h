#pragma once
// 0.33.0: who holds the video memory (soak monitor). Every committed resource and heap in video memory is counted under
// the module that made it, and taken off again when D3D destroys it. VMEM lines in the soak log.

#include <Windows.h>
#include <d3d12.h>

#include <string>
#include <vector>

namespace rt::memtrack
{
    void Enable();
    bool Enabled();
    void NoteCommitted(ID3D12Device* device, IUnknown* resource, const D3D12_HEAP_PROPERTIES& heap, const D3D12_RESOURCE_DESC& desc, void* caller);
    void NoteHeap(IUnknown* heap, const D3D12_HEAP_DESC& desc, void* caller);
    // Totals per owner, the largest kinds, and what grew or shrank since the last call.
    std::vector<std::string> Report();
}
