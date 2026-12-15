// 0.33.0: see MemTrack.h.

#include <SFSE/SFSE.h>  // CommonLibSF must come before any Windows headers

#include "MemTrack.h"

#include <d3dcommon.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cwctype>
#include <format>
#include <map>
#include <mutex>

namespace rt::memtrack
{
    namespace
    {
        struct Tally { long long count = 0, bytes = 0, bytesBefore = 0; };
        std::atomic<bool>             g_on{ false };
        std::mutex                    g_lock;
        std::map<std::string, Tally>  g_kinds;  // "owner | what"

        struct Note { std::string key; long long bytes; };

        void CALLBACK Gone(void* data)
        {
            Note* n = static_cast<Note*>(data);
            {
                std::lock_guard lock(g_lock);
                Tally& t = g_kinds[n->key];
                --t.count;
                t.bytes -= n->bytes;
            }
            delete n;
        }

        std::string ModuleOf(void* address)
        {
            HMODULE m = nullptr;
            if (!address || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    static_cast<LPCWSTR>(address), &m) || !m)
                return {};
            wchar_t path[MAX_PATH]{};
            GetModuleFileNameW(m, path, MAX_PATH);
            std::wstring file = path;
            file = file.substr(file.find_last_of(L"\\/") + 1);
            std::string name;
            for (wchar_t c : file) name += static_cast<char>(towlower(c));
            return name;
        }

        // 0.34.2: the module that called the hooked create call (its return address). Streamline's proxy device and D3D itself
        // sit in between for some calls: then the first module on the stack that is none of those. (0.33.0 used the stack
        // alone, which always started inside the hook, so everything was counted as starlight.dll.)
        std::string Owner(void* caller)
        {
            auto passThrough = [](const std::string& n) { return n.empty() || n == "d3d12.dll" || n == "d3d12core.dll" || n == "sl.interposer.dll"; };
            std::string name = ModuleOf(caller);
            if (!passThrough(name)) return name;
            void* frames[16]{};
            const USHORT n = CaptureStackBackTrace(1, 16, frames, nullptr);
            for (USHORT i = 0; i < n; ++i) {
                std::string m = ModuleOf(frames[i]);
                if (passThrough(m) || m == "starlight.dll") continue;
                return m;
            }
            return name.empty() ? "unknown" : name;
        }

        void Track(IUnknown* object, long long bytes, const std::string& what, void* caller)
        {
            Microsoft::WRL::ComPtr<ID3DDestructionNotifier> notifier;
            if (!object || bytes <= 0 || FAILED(object->QueryInterface(IID_PPV_ARGS(&notifier)))) return;
            Note* n = new Note{ Owner(caller) + " | " + what, bytes };
            {
                std::lock_guard lock(g_lock);
                Tally& t = g_kinds[n->key];
                ++t.count;
                t.bytes += bytes;
            }
            UINT id = 0;
            if (FAILED(notifier->RegisterDestructionCallback(&Gone, n, &id))) Gone(n);
        }

        bool InVideoMemory(const D3D12_HEAP_PROPERTIES& p)
        {
            return p.Type == D3D12_HEAP_TYPE_DEFAULT || (p.Type == D3D12_HEAP_TYPE_CUSTOM && p.MemoryPoolPreference == D3D12_MEMORY_POOL_L1);
        }

        double Mb(long long bytes) { return bytes / 1048576.0; }
    }

    void Enable() { g_on = true; }
    bool Enabled() { return g_on.load(std::memory_order_relaxed); }

    void NoteCommitted(ID3D12Device* device, IUnknown* resource, const D3D12_HEAP_PROPERTIES& heap, const D3D12_RESOURCE_DESC& desc, void* caller)
    {
        if (!Enabled() || !device || !InVideoMemory(heap)) return;
        const D3D12_RESOURCE_ALLOCATION_INFO info = device->GetResourceAllocationInfo(0, 1, &desc);
        if (info.SizeInBytes == ~0ull) return;
        const std::string what = desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER
            ? std::format("buffer {:.1f} MB", Mb(static_cast<long long>(desc.Width)))
            : std::format("texture {}x{}x{} format {}", desc.Width, desc.Height, desc.DepthOrArraySize, static_cast<int>(desc.Format));
        Track(resource, static_cast<long long>(info.SizeInBytes), what, caller);
    }

    void NoteHeap(IUnknown* object, const D3D12_HEAP_DESC& desc, void* caller)
    {
        if (!Enabled() || !InVideoMemory(desc.Properties)) return;
        Track(object, static_cast<long long>(desc.SizeInBytes), std::format("heap {:.0f} MB", Mb(static_cast<long long>(desc.SizeInBytes))), caller);
    }

    std::vector<std::string> Report()
    {
        std::vector<std::string> out;
        std::lock_guard lock(g_lock);
        std::map<std::string, long long> owners;
        long long total = 0;
        std::vector<std::pair<std::string, Tally>> kinds;
        for (auto& [key, t] : g_kinds) {
            owners[key.substr(0, key.find(" | "))] += t.bytes;
            total += t.bytes;
            kinds.push_back({ key, t });
            t.bytesBefore = t.bytes;
        }
        std::string line = std::format("counted {:.0f} MB:", Mb(total));
        for (const auto& [owner, bytes] : owners)
            if (bytes > 1048576) line += std::format(" {} {:.0f} MB;", owner, Mb(bytes));
        out.push_back(line);
        std::sort(kinds.begin(), kinds.end(), [](const auto& a, const auto& b) {
            return a.second.bytes - a.second.bytesBefore > b.second.bytes - b.second.bytesBefore;
        });
        for (std::size_t i = 0; i < kinds.size() && i < 8; ++i) {
            const Tally& t = kinds[i].second;
            if (t.bytes - t.bytesBefore < 16 * 1048576) break;
            out.push_back(std::format("  grew {:+.0f} MB: {} (now {} x, {:.0f} MB)", Mb(t.bytes - t.bytesBefore), kinds[i].first, t.count, Mb(t.bytes)));
        }
        std::sort(kinds.begin(), kinds.end(), [](const auto& a, const auto& b) { return a.second.bytes > b.second.bytes; });
        for (std::size_t i = 0; i < kinds.size() && i < 12; ++i)
            out.push_back(std::format("  largest: {} (now {} x, {:.0f} MB)", kinds[i].first, kinds[i].second.count, Mb(kinds[i].second.bytes)));
        return out;
    }
}
