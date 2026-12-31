// BLAS builder (see Blas.h).
// Mesh record (52 B): +0 position handle, +28 bone-weight handle (0 = rigid), +32 index count,
// +36 first index (uint16 units into the #132 pool), +44 vertex count, +48 position scale.
// Handle: slot = v & 0x3FFF (heap index 32768 + slot), offset = (v >> 6) & 0xFFFF00.

#include <SFSE/SFSE.h>  // CommonLibSF must come before any Windows headers

#include "Blas.h"
#include "DeviceHooks.h"
#include "generated/BuildInstancesCS.h"  // compiled from shaders/BuildInstances.hlsl
#include "generated/SkinVerticesCS.h"     // 0.2.32: compiled from shaders/SkinVertices.hlsl
#include "generated/SkinCullStretchedCS.h"  // 0.5.270: same file, entry CullStretched
#include "generated/CopyGeometryCS.h"    // 0.1.34: compiled from shaders/CopyGeometry.hlsl
#include "GpuTimer.h"
#include "Reflections.h"  // 0.2.63: ForgetReflectionInputs
#include "RtShadows.h"    // 0.5.134: PhantomBits
#include "Soak.h"         // 0.5.205: soak monitor
#include "Terrain.h"      // 0.65.0: the drawn ground
#include "StreamlineHooks.h"  // 0.6.76: RequestDlssHistoryReset

#include <wrl/client.h>

#include <array>
#include <algorithm>
#include <cmath>
#include <atomic>
#include <chrono>
#include <fstream>
#include <cstring>
#include <format>
#include <string>
#include <deque>
#include <map>
#include <mutex>
#include <unordered_map>  // 0.5.215
#include <vector>

using Microsoft::WRL::ComPtr;

namespace rt
{
    namespace
    {
        constexpr std::uint32_t kTableMeshes = 5;      // t3 space2
        constexpr std::uint32_t kTablePool = 7;        // t5 space2
        constexpr std::uint32_t kBindlessFirst = 32768;
        constexpr std::uint32_t kMeshStride = 52;
        // frames before releasing replaced GPU buffers. 0.5.5: 30 -> 120. Both 0.5.3/0.5.4 load hangs were a page fault on a
        // just-freed "Starlight buffer" during an acceleration-structure build, ~0.2 s after the TLAS buffers were swapped.
        constexpr std::uint64_t kGraveyardFrames = 120;
        constexpr std::uint32_t kPoolFirstSlot = 14;    // bindless slots 14.. are 16 MB windows of the pool
        constexpr std::uint64_t kPoolWindow = 16ull * 1024 * 1024;

        struct MeshKey
        {
            std::uint32_t posHandle = 0, firstIndex = 0, indexCount = 0, vertexCount = 0;
            bool operator==(const MeshKey&) const = default;
        };

        struct BlasEntry
        {
            MeshKey                key{};
            std::int32_t           page = -1;        // 0.2.7: suballocated from a BLAS page (-1 = none)
            std::uint64_t          offset = 0;
            D3D12_GPU_VIRTUAL_ADDRESS va = 0;
            std::uint64_t          bytes = 0;
            bool                   queued = false;
            bool                   built = false;
            bool                   skipped = false;  // 0.1.27: skipped for this key (pool-only); don't re-queue every scan
            std::uint32_t          gen = 0;          // 0.25.0: counts builds, so a compacted size is only used for the build it measured
            MeshKey                pendingKey{};     // 0.1.34: a new/changed record must stay the same for kSettleFrames
            MeshKey                buildKey{};       // 0.2.9: the record a queued (re)build is for; the old BLAS stays live until then
            std::uint64_t          pendingSince = 0;
        };
        constexpr std::uint64_t kSettleFrames = 30;
        // 0.5.11: outside loads a changed mesh (the game swapping in a closer level of detail) settles for 10 frames, not
        // 30, so it rejoins RT shadows and reflections sooner (pop-in). Loads keep 30: they hung on half-loaded meshes.
        constexpr std::uint64_t kSettleFramesQuiet = 10;
        // 0.5.227: meshes the TLAS build wanted within 60 m but had no BLAS for (BuildInstances.hlsl kWantOff). They are checked
        // every frame and settle for kSettleFramesWanted, then go to the front of the queue. Builds read sanitized copies
        // (CopyGeometry, 0.1.34), so the short settle is safe outside loads; during loads the scan's 30 frames still apply.
        constexpr std::uint64_t kSettleFramesWanted = 3;
        constexpr std::uint32_t kWantOff = 3456, kWantMax = 150, kWantReadback = 7168;
        std::vector<std::uint32_t> g_wanted;
        std::uint64_t              g_wantedQueued = 0;

        BlasSettings                       g_settings;
        std::mutex                         g_lock;
        std::vector<BlasEntry>             g_entries;  // by mesh index
        std::deque<std::uint32_t>          g_queue;
        ComPtr<ID3D12Resource>             g_scratch;
        std::uint64_t                      g_scratchSize = 0;
        std::vector<std::pair<std::uint64_t, ComPtr<ID3D12Resource>>> g_graveyard;
        std::uint64_t                      g_totalBytes = 0, g_built = 0, g_failed = 0, g_skipped = 0;
        std::uint64_t                      g_stale = 0, g_outOfBounds = 0;
        std::uint64_t                      g_retainedStreamed = 0;  // 0.1.31: streamed vertex buffers held for builds
        std::uint64_t                      g_replacements = 0;      // 0.2.9: rebuilds queued for meshes whose record changed
        std::uint64_t                      g_slotReuse = 0;         // 0.2.10: mesh slots reused for a different mesh (retired at once)
        std::uint64_t                      g_lastLog = 0;
        std::size_t                        g_scanNext = 0;      // 0.25.2: first mesh record of the next scan slice
        float                              g_scanMaxMs = 0.0f;  // 0.25.2: longest scan slice since the last log
        D3D12_GPU_VIRTUAL_ADDRESS          g_lastMeshVa = 0;
        std::uint64_t                      g_lastMeshSize = 0;
        // 0.49.2: a loading screen closed and its wait is still running: fewer BLAS builds a frame and no TLAS (load hang
        // 2026-12-19 19:29: GPU hung in the TLAS build 2.3 s after the screen, 20527 builds queued, RT passes still waiting).
        bool g_afterLoad = false;
        std::uint64_t g_afterLoadFrom = 0;
        // 0.64.0 (bRtNearFirst, only without fast return): after a load the queued meshes near the camera are built first and
        // ray tracing returns once they are done; the far ones follow at the same after-load rate while it runs.
        // Wanted: screen closed. Reading: the distance pass is on the GPU. Ordered: queue sorted, far meshes marked.
        enum class Near { Off, Wanted, Reading, Ordered };
        std::atomic<bool>      g_nearFirst{ false };
        Near                   g_near = Near::Off;
        std::uint64_t          g_nearRecorded = 0;
        std::uint32_t          g_nearMeshes = 0;   // entries in the recorded pass
        std::uint32_t          g_nearCapacity = 0;
        ComPtr<ID3D12Resource> g_nearBuf, g_nearRead;
        std::vector<bool>      g_isFar;            // by mesh index, only while Ordered
        bool                   g_nearDone = false; // 0.64.1: the near-done line was written
        constexpr float        kNearMetres = 40.0f;
        // 0.64.4: two GPU hangs as ray tracing returned with far meshes still building (owner, 2026-12-24, one save, 2 of 3
        // loads). Far meshes now wait until it has been back for this long.
        constexpr std::uint64_t kFarHoldMs = 10000;
        std::uint64_t           g_farHoldUntil = 0;  // GetTickCount64; 0 = the hold's end has been logged
        constexpr std::uint64_t kNearDelayFrames = 10;  // let the camera and the record table settle after the screen

        // Queued meshes that still hold ray tracing back.
        std::size_t Backlog()
        {
            if (g_near != Near::Ordered) return g_queue.size();
            std::size_t n = 0;
            for (const auto mi : g_queue) n += !(mi < g_isFar.size() && g_isFar[mi]);
            return n;
        }
        bool                               g_budgetWarned = false;
        // 0.1.27: mesh statistics from the last scan (logged with the BLAS summary).
        struct ScanStats { std::uint32_t used = 0, inPool = 0, outOfPool = 0, skinned = 0, tooBig = 0, settling = 0; } g_scanStats;

        // 0.1.34: staging ring for sanitized geometry (copy pass, then BLAS builds read only our own data).
        constexpr std::uint32_t kStagingRing = 3;
        constexpr std::uint64_t kStagingBytes = 32ull * 1024 * 1024;
        struct Staging
        {
            ComPtr<ID3D12Resource>      buffers[kStagingRing];
            ComPtr<ID3D12RootSignature> rootSig;
            ComPtr<ID3D12PipelineState> pso;
            bool                        failed = false;
        } g_staging;

        ComPtr<ID3D12Resource> CreateGpuBuffer(ID3D12Device* device, std::uint64_t size, D3D12_RESOURCE_STATES state);

        // ---- 0.2.7: BLAS memory pool. One committed resource per BLAS cost a driver allocation per build, which
        // made streaming CPU-heavy (6-7 ms/frame) and limited builds per frame. BLASes now live in 64 MB pages,
        // carved with a best-fit free list (256-byte aligned). Freed ranges wait kGraveyardFrames before reuse.
        constexpr std::uint64_t kPageBytes = 64ull * 1024 * 1024;
        struct BlasPage
        {
            ComPtr<ID3D12Resource>            res;
            D3D12_GPU_VIRTUAL_ADDRESS         va = 0;
            std::uint64_t                     size = 0;
            std::map<std::uint64_t, std::uint64_t> freeRanges;  // offset -> size
            bool                              temp = false;     // 0.25.1: full-size builds waiting to be compacted
            std::uint64_t                     emptySince = 0;   // 0.25.1
        };
        // 0.25.1: a page with nothing in it for this long goes back to the video card (its slot stays: entries hold indices)
        constexpr std::uint64_t kEmptyPageFrames = 300;
        constexpr std::uint64_t kTempPageBytes = 32ull * 1024 * 1024;
        std::vector<BlasPage> g_pages;
        struct PendingFree { std::uint64_t frame; std::int32_t page; std::uint64_t offset, size; };
        std::vector<PendingFree> g_pendingFrees;
        std::uint64_t g_pageBytes = 0;

        void FreeRange(std::map<std::uint64_t, std::uint64_t>& f, std::uint64_t offset, std::uint64_t size)
        {
            auto it = f.emplace(offset, size).first;
            if (it != f.begin()) {  // merge with the previous range
                auto prev = std::prev(it);
                if (prev->first + prev->second == it->first) {
                    prev->second += it->second;
                    f.erase(it);
                    it = prev;
                }
            }
            auto next = std::next(it);
            if (next != f.end() && it->first + it->second == next->first) {
                it->second += next->second;
                f.erase(next);
            }
        }

        // 0.25.1: full-size builds that will be compacted (temp) live in their own pages, so those empty out and can be released
        bool AllocBlas(ID3D12Device* device, std::uint64_t size, bool temp, std::int32_t& page, std::uint64_t& offset)
        {
            size = (size + 255) & ~255ull;
            std::int32_t bestPage = -1;
            std::uint64_t bestOff = 0, bestSize = ~0ull;
            for (std::int32_t i = 0; i < static_cast<std::int32_t>(g_pages.size()); ++i) {
                if (g_pages[i].temp != temp) continue;
                for (const auto& [off, sz] : g_pages[i].freeRanges) {
                    if (sz >= size && sz < bestSize) {
                        bestPage = i; bestOff = off; bestSize = sz;
                        if (sz == size) break;
                    }
                }
            }
            if (bestPage < 0) {
                BlasPage np;
                np.temp = temp;
                np.size = (std::max)(temp ? kTempPageBytes : kPageBytes, size);
                np.res = CreateGpuBuffer(device, np.size, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
                if (!np.res) return false;
                np.va = np.res->GetGPUVirtualAddress();
                np.freeRanges.emplace(0, np.size);
                g_pageBytes += np.size;
                bestPage = 0;
                while (bestPage < static_cast<std::int32_t>(g_pages.size()) && g_pages[bestPage].res) ++bestPage;  // a released slot
                if (bestPage == static_cast<std::int32_t>(g_pages.size())) g_pages.emplace_back();
                bestSize = np.size;
                g_pages[bestPage] = std::move(np);
                bestOff = 0;
            }
            auto& f = g_pages[bestPage].freeRanges;
            f.erase(bestOff);
            if (bestSize > size) f.emplace(bestOff + size, bestSize - size);
            page = bestPage;
            offset = bestOff;
            return true;
        }

        void ReleasePendingFrees(std::uint64_t frame)
        {
            std::erase_if(g_pendingFrees, [frame](const PendingFree& p) {
                if (frame - p.frame <= kGraveyardFrames || !SafeToFree(p.frame)) return false;  // 0.5.203: + GPU completion
                FreeRange(g_pages[p.page].freeRanges, p.offset, p.size);
                return true;
            });
        }

        // 0.25.1: ranges only return to a page once the GPU is done with them, so a wholly free page is safe to release
        void ReleaseEmptyPages(std::uint64_t frame)
        {
            for (auto& p : g_pages) {
                const bool empty = p.res && p.freeRanges.size() == 1 && p.freeRanges.begin()->second == p.size;
                if (!empty) { p.emptySince = 0; continue; }
                if (!p.emptySince) { p.emptySince = frame; continue; }
                if (frame - p.emptySince < kEmptyPageFrames) continue;
                g_pageBytes -= p.size;
                p = BlasPage{};
            }
        }

        ComPtr<ID3D12Resource> CreateGpuBuffer(ID3D12Device* device, std::uint64_t size, D3D12_RESOURCE_STATES state)
        {
            D3D12_HEAP_PROPERTIES heap{ D3D12_HEAP_TYPE_DEFAULT };
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width = (size + 255) & ~std::uint64_t(255);
            desc.Height = 1;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
            ComPtr<ID3D12Resource> r;
            if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&r)))) {
                return nullptr;
            }
            r->SetName(state == D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE ? L"Starlight acceleration structure" : L"Starlight buffer");
            return r;
        }

        // ---- 0.25.0: BLAS compaction. A build reserves the driver's worst-case size. Each build also asks the GPU for the
        // size it really needs; a few frames later, once the GPU is done, the BLAS is copied into a range of that size and the
        // old one is retired like a replaced one. The next TLAS build picks up the new address.
        constexpr std::uint32_t kCompactRing = 8, kCompactPerFrame = 256;
        struct CompactReq { std::uint32_t mesh, gen; };
        struct CompactBatch { std::uint64_t frame = 0; std::vector<CompactReq> reqs; };
        CompactBatch           g_compact[kCompactRing];
        ComPtr<ID3D12Resource> g_compactInfo, g_compactRb;  // 8 bytes per request: GPU-written, then read back
        std::uint64_t*         g_compactSizes = nullptr;
        std::uint64_t          g_compacted = 0, g_compactSaved = 0;
        bool                   g_compactFailed = false;

        bool EnsureCompactBuffers(ID3D12Device* device)
        {
            if (g_compactSizes) return true;
            if (g_compactFailed) return false;
            g_compactFailed = true;
            constexpr std::uint64_t kBytes = std::uint64_t(kCompactRing) * kCompactPerFrame * 8;
            g_compactInfo = CreateGpuBuffer(device, kBytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            D3D12_HEAP_PROPERTIES heap{ D3D12_HEAP_TYPE_READBACK };
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width = kBytes;
            desc.Height = 1;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            void* mapped = nullptr;
            if (!g_compactInfo || FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                    nullptr, IID_PPV_ARGS(&g_compactRb))) || FAILED(g_compactRb->Map(0, nullptr, &mapped)) || !mapped) {
                REX::WARN("Starlight: BLAS compaction buffers failed; meshes stay at full size");
                return false;
            }
            g_compactSizes = static_cast<std::uint64_t*>(mapped);
            g_compactFailed = false;
            return true;
        }

        void Retire(BlasEntry& e, std::uint64_t frame)
        {
            if (e.page >= 0) {
                g_pendingFrees.push_back({ frame, e.page, e.offset, (e.bytes + 255) & ~255ull });
                g_totalBytes -= e.bytes;
            }
            e.page = -1;
            e.va = 0;
            e.bytes = 0;
            e.built = false;
        }

        // Copy the mesh records out of their UPLOAD heap and queue new/changed rigid meshes.
        // 0.25.2: a slice of the records per call (every frame), a whole pass in scanInterval frames. All of them at once took
        // ~28 ms every 10th frame: a visible stutter. Counts are published when a pass ends.
        void ScanMeshes(const BufferView& meshes, D3D12_GPU_DESCRIPTOR_HANDLE table, std::uint64_t frame, bool all)
        {
            static ScanStats stats{};
            if (all) { g_scanNext = 0; stats = {}; }
            const std::size_t n = static_cast<std::size_t>(meshes.sizeBytes / kMeshStride);
            const std::size_t interval = static_cast<std::size_t>((std::max)(g_settings.scanInterval, 1));
            if (g_scanNext >= n) { g_scanNext = 0; stats = {}; }
            const std::size_t begin = g_scanNext;
            const std::size_t end = all ? n : (std::min)(n, begin + (n + interval - 1) / interval);
            if (end <= begin) return;
            void* base = nullptr;
            const std::uint64_t offset = meshes.gpuva - meshes.resource->GetGPUVirtualAddress();
            const D3D12_RANGE readRange{ static_cast<SIZE_T>(offset + begin * kMeshStride), static_cast<SIZE_T>(offset + end * kMeshStride) };
            if (FAILED(meshes.resource->Map(0, &readRange, &base)) || !base) {
                return;
            }
            std::vector<std::uint8_t> recs(static_cast<const std::uint8_t*>(base) + offset + begin * kMeshStride,
                static_cast<const std::uint8_t*>(base) + offset + end * kMeshStride);
            const D3D12_RANGE noWrite{ 0, 0 };
            meshes.resource->Unmap(0, &noWrite);

            if (g_entries.size() < n) {
                g_entries.resize(n);
            }
            for (std::size_t i = begin; i < end; ++i) {
                const auto* r = recs.data() + (i - begin) * kMeshStride;
                std::uint32_t pos, bones, icount, first, vcount;
                std::memcpy(&pos, r + 0, 4);
                std::memcpy(&bones, r + 28, 4);
                std::memcpy(&icount, r + 32, 4);
                std::memcpy(&first, r + 36, 4);
                std::memcpy(&vcount, r + 44, 4);
                auto& e = g_entries[i];
                if (icount && vcount) {
                    ++stats.used;
                    if (bones != 0) ++stats.skinned;
                    else if (vcount > 65536) ++stats.tooBig;
                    else if ((pos & 0x3FFF) >= kPoolFirstSlot && (pos & 0x3FFF) < kPoolFirstSlot + 255) ++stats.inPool;
                    else ++stats.outOfPool;
                }
                const bool usable = icount && vcount && bones == 0 && icount % 3 == 0 && vcount <= 65536;
                if (!usable) {
                    if (e.built || e.queued) {
                        Retire(e, frame);
                        e.key = {};
                        e.buildKey = {};
                        e.queued = false;
                    }
                    continue;
                }
                const MeshKey key{ pos, first, icount, vcount };
                if (e.key == key && (e.built || e.queued || e.skipped)) {
                    continue;
                }
                e.skipped = false;
                // 0.1.34: a record that changed is rebuilt only after it has stayed the same for kSettleFrames, so
                // the game has finished uploading its geometry (save loads hung the GPU on half-loaded meshes).
                // 0.2.9: the old BLAS stays in the TLAS until the replacement is built (no shadow pop-out while the
                // game streams level-of-detail data); BLASes are built from our own copies, so the old one stays valid.
                // 0.2.10: only when the index and vertex counts are unchanged (the same mesh moved in memory). The game
                // also reuses mesh slots for different meshes; keeping the old BLAS then left a wrong, often huge,
                // invisible shape in the scene (a 10,000+ triangle BLAS on a 136-triangle mesh shadowed a whole wall).
                // 0.48.10 (audit S9): a mesh still waiting for its first build has no built key yet; compare with the queued one.
                // Comparing with the empty built key called it a reused slot on every scan and queued it again.
                const MeshKey& known = e.built ? e.key : e.buildKey;
                if ((e.built || e.queued) && (key.indexCount != known.indexCount || key.vertexCount != known.vertexCount)) {
                    Retire(e, frame);
                    e.key = {};
                    e.buildKey = {};
                    e.queued = false;  // a queued entry for the old mesh is dropped by BuildQueued's re-check
                    ++g_slotReuse;
                }
                if (!(e.pendingKey == key)) {
                    e.pendingKey = key;
                    e.pendingSince = frame;
                    ++stats.settling;
                    continue;
                }
                if (frame - e.pendingSince < (SceneSettling() ? kSettleFrames : kSettleFramesQuiet)) {
                    ++stats.settling;
                    continue;
                }
                BufferView vb{};
                if (!LookupHeapIndex(table, kBindlessFirst + (pos & 0x3FFF), vb) || !vb.resource) {
                    ++g_skipped;  // position buffer not tracked (yet)
                    continue;
                }
                e.buildKey = key;
                if (!e.queued) {
                    e.queued = true;
                    g_queue.push_back(static_cast<std::uint32_t>(i));
                    if (e.built) ++g_replacements;
                }
            }
            g_scanNext = end;
            if (end >= n) {
                g_scanStats = stats;
                stats = {};
                g_scanNext = 0;
            }
        }

        // 0.5.227: the fast lane for meshes wanted near the camera (see kSettleFramesWanted). Same rules as ScanMeshes, for only
        // those records. A new object used to wait 10-20 frames (scan interval + settle) with no shadow: 182-185 pop-ins a run.
        void CheckWanted(const BufferView& meshes, D3D12_GPU_DESCRIPTOR_HANDLE table, std::uint64_t frame)
        {
            if (g_wanted.empty()) return;
            std::vector<std::uint32_t> want;
            want.swap(g_wanted);
            if (SceneSettling()) return;
            std::sort(want.begin(), want.end());
            want.erase(std::unique(want.begin(), want.end()), want.end());
            void* base = nullptr;
            const std::uint64_t offset = meshes.gpuva - meshes.resource->GetGPUVirtualAddress();
            const D3D12_RANGE readRange{ static_cast<SIZE_T>(offset), static_cast<SIZE_T>(offset + meshes.sizeBytes) };
            if (FAILED(meshes.resource->Map(0, &readRange, &base)) || !base) return;
            const auto* recs = static_cast<const std::uint8_t*>(base) + offset;
            const std::size_t n = (std::min)(static_cast<std::size_t>(meshes.sizeBytes / kMeshStride), g_entries.size());
            for (const std::uint32_t i : want) {
                if (i >= n) continue;
                std::uint8_t r[kMeshStride];
                std::memcpy(r, recs + std::size_t(i) * kMeshStride, kMeshStride);
                std::uint32_t pos, bones, icount, first, vcount;
                std::memcpy(&pos, r + 0, 4);
                std::memcpy(&bones, r + 28, 4);
                std::memcpy(&icount, r + 32, 4);
                std::memcpy(&first, r + 36, 4);
                std::memcpy(&vcount, r + 44, 4);
                if (!(icount && vcount && bones == 0 && icount % 3 == 0 && vcount <= 65536)) continue;
                auto& e = g_entries[i];
                const MeshKey key{ pos, first, icount, vcount };
                if (e.queued || e.skipped || (e.key == key && e.built)) continue;
                if (e.built && (key.indexCount != e.key.indexCount || key.vertexCount != e.key.vertexCount)) continue;  // slot reuse: the scan retires it
                if (!(e.pendingKey == key)) {
                    e.pendingKey = key;
                    e.pendingSince = frame;
                    continue;
                }
                if (frame - e.pendingSince < kSettleFramesWanted) continue;
                BufferView vb{};
                if (!LookupHeapIndex(table, kBindlessFirst + (pos & 0x3FFF), vb) || !vb.resource) continue;
                e.buildKey = key;
                e.queued = true;
                if (i < g_isFar.size()) g_isFar[i] = false;  // 0.64.4: the camera came near it: no hold
                g_queue.push_front(i);
                ++g_wantedQueued;
            }
            const D3D12_RANGE noWrite{ 0, 0 };
            meshes.resource->Unmap(0, &noWrite);
        }

        bool EnsureStaging(ID3D12Device5* device)
        {
            if (g_staging.pso) return true;
            if (g_staging.failed) return false;
            g_staging.failed = true;
            for (auto& b : g_staging.buffers) {
                b = CreateGpuBuffer(device, kStagingBytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                if (!b) return false;
            }
            D3D12_ROOT_PARAMETER p[4]{};
            p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            p[0].Constants = { 0, 0, 6 };
            p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV; p[1].Descriptor = { 0, 0 };
            p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV; p[2].Descriptor = { 1, 0 };
            p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV; p[3].Descriptor = { 0, 0 };
            for (auto& q : p) q.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
            const D3D12_ROOT_SIGNATURE_DESC desc{ 4, p, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE };
            ComPtr<ID3DBlob> blob, error;
            if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error)) ||
                FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g_staging.rootSig)))) {
                REX::WARN("Starlight: geometry copy root signature failed; BLAS builds disabled");
                return false;
            }
            D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
            pd.pRootSignature = g_staging.rootSig.Get();
            pd.CS = { g_CopyGeometryCS, sizeof(g_CopyGeometryCS) };
            if (FAILED(device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&g_staging.pso)))) {
                REX::WARN("Starlight: geometry copy pipeline failed; BLAS builds disabled");
                return false;
            }
            g_staging.failed = false;
            REX::INFO("Starlight: geometry staging ready ({} x {} MB): BLAS builds read sanitized copies", kStagingRing,
                kStagingBytes / 1048576);
            return true;
        }

        struct BuildJob
        {
            std::uint32_t             mesh;
            D3D12_GPU_VIRTUAL_ADDRESS vertices;   // engine vertex data (256-aligned)
            UINT                      consts[6];  // CopyGeometry.hlsl Params
            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build;
            D3D12_RAYTRACING_GEOMETRY_DESC geom;
            bool scratchBarrier = false;  // 0.2.7: wait for earlier builds before reusing the scratch buffer
            int  sizeSlot = -1;           // 0.25.0: where the GPU writes the compacted size (-1 = not compacted)
        };

        void BuildQueued(ID3D12Device5* device5, ID3D12GraphicsCommandList4* list4, D3D12_GPU_DESCRIPTOR_HANDLE table,
            const BufferView& pool, const std::uint8_t* liveRecords, std::uint64_t liveBytes, std::uint64_t frame)
        {
            if (g_queue.empty() || !EnsureStaging(device5)) return;
            ID3D12Resource* staging = g_staging.buffers[frame % kStagingRing].Get();
            const D3D12_GPU_VIRTUAL_ADDRESS stagingVa = staging->GetGPUVirtualAddress();
            std::uint64_t stagingUsed = 0;
            std::uint64_t scratchUsed = 0;  // 0.2.7: per-build scratch slices
            std::vector<BuildJob> jobs;
            const std::uint64_t budget = std::uint64_t((std::max)(g_settings.budgetMB, 64)) * 1024 * 1024;
            int builds = 0;
            // 0.25.0: this frame's compaction slot (none free = these builds stay at full size)
            CompactBatch* batch = nullptr;
            std::uint32_t batchSlot = 0;
            if (g_settings.compact && EnsureCompactBuffers(device5)) {
                for (std::uint32_t i = 0; i < kCompactRing && !batch; ++i)
                    if (!g_compact[i].frame) { batch = &g_compact[i]; batchSlot = i; }
            }
            const auto perFrame = (g_afterLoad || (g_near == Near::Ordered && g_settings.buildsAfterLoad > 0)) ? (std::min)(g_settings.buildsAfterLoad, g_settings.buildsPerFrame) : g_settings.buildsPerFrame;
            const bool holdFar = g_near == Near::Ordered && (g_afterLoad || GetTickCount64() < g_farHoldUntil);  // 0.64.4
            while (!g_queue.empty() && builds < perFrame) {
                const std::uint32_t mi = g_queue.front();
                if (holdFar && mi < g_isFar.size() && g_isFar[mi]) break;  // near ones are in front (NearStep)
                g_queue.pop_front();
                auto& e = g_entries[mi];
                e.queued = false;
                if (e.built && e.key == e.buildKey) continue;  // duplicate queue entry
                const MeshKey k = e.buildKey;
                // 0.1.12: the queue can be seconds old. Re-check the live record; if the mesh was
                // streamed out or its slot reused, skip it (the next scan re-queues it if needed).
                if (!liveRecords || std::uint64_t(mi + 1) * kMeshStride > liveBytes) {
                    e.buildKey = {};
                    ++g_stale;
                    continue;
                }
                {
                    MeshKey now{};
                    std::uint32_t bones = 0;
                    const auto* r = liveRecords + std::size_t(mi) * kMeshStride;
                    std::memcpy(&now.posHandle, r + 0, 4);
                    std::memcpy(&bones, r + 28, 4);
                    std::memcpy(&now.indexCount, r + 32, 4);
                    std::memcpy(&now.firstIndex, r + 36, 4);
                    std::memcpy(&now.vertexCount, r + 44, 4);
                    if (!(now == k) || bones != 0) {
                        e.buildKey = {};  // changed again; the old BLAS (if any) stays until the next settled record
                        ++g_stale;
                        continue;
                    }
                }
                const std::uint32_t slot = k.posHandle & 0x3FFF;
                const bool inPool = slot >= kPoolFirstSlot && std::uint64_t(slot - kPoolFirstSlot) * kPoolWindow < pool.sizeBytes;
                if (g_settings.poolOnly && !inPool) {
                    ++g_skipped;  // positions in a separate (streamed, freeable) buffer
                    e.skipped = true;
                    continue;
                }
                BufferView vb{};
                ComPtr<ID3D12Resource> vbKeep;  // 0.5.14: a safe reference (see LookupHeapIndexRef)
                if (!LookupHeapIndexRef(table, kBindlessFirst + slot, vb, vbKeep) || !vb.resource) {
                    ++g_skipped;
                    continue;
                }
                // Bounds: R16G16B16A16 at stride 6 reads 8 bytes for the last vertex (2 past the data).
                const std::uint64_t vbOffset = (k.posHandle >> 6) & 0xFFFF00;
                const std::uint64_t vbEnd = vbOffset + ((std::uint64_t(k.vertexCount) * 6 + 2 + 3) & ~3ull);  // copy reads whole dwords
                const std::uint64_t ibEnd = (std::uint64_t(k.firstIndex) + k.indexCount) * 2;
                if (vbEnd > vb.sizeBytes || ibEnd > pool.sizeBytes) {
                    ++g_outOfBounds;
                    e.buildKey = {};
                    continue;
                }
                // 0.1.31: a streamed (out-of-pool) vertex buffer can be released by the game right after this check,
                // while our recorded build has not run on the GPU yet (the game only keeps buffers alive for its own
                // GPU work). Hold a reference for kGraveyardFrames so the build never reads freed memory.
                if (!inPool) {
                    g_graveyard.emplace_back(frame, vbKeep);  // 0.5.14: was ComPtr(vb.resource): an AddRef on a maybe-freed buffer
                    ++g_retainedStreamed;
                }
                // 0.1.34: room in this frame's staging buffer for the sanitized copy.
                const std::uint64_t vBytes = (std::uint64_t(k.vertexCount) * 6 + 2 + 3) & ~3ull;
                const std::uint64_t iBytes = ((std::uint64_t(k.indexCount) + 1) / 2) * 4;
                const std::uint64_t vDst = stagingUsed;
                const std::uint64_t iDst = (vDst + vBytes + 255) & ~255ull;
                const std::uint64_t end = (iDst + iBytes + 255) & ~255ull;
                if (end > kStagingBytes && stagingUsed == 0) {  // 0.48.10: can never fit; waiting for it would block the queue
                    REX::WARN("Starlight: mesh {} needs {} MB to copy, more than the staging buffer; left out of ray tracing", mi, end >> 20);
                    e.key = k;
                    e.skipped = true;
                    continue;
                }
                if (end > kStagingBytes) {
                    g_queue.push_front(mi);  // next frame
                    e.queued = true;
                    break;
                }
                D3D12_RAYTRACING_GEOMETRY_DESC geom{};
                geom.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
                geom.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;  // alpha-tested instances are forced non-opaque in the TLAS
                geom.Triangles.IndexFormat = DXGI_FORMAT_R16_UINT;
                geom.Triangles.VertexFormat = DXGI_FORMAT_R16G16B16A16_SNORM;  // int16 xyz, A16 ignored (stride 6)
                geom.Triangles.IndexCount = k.indexCount;
                geom.Triangles.VertexCount = k.vertexCount;
                geom.Triangles.IndexBuffer = stagingVa + iDst;
                geom.Triangles.VertexBuffer.StartAddress = stagingVa + vDst;
                geom.Triangles.VertexBuffer.StrideInBytes = 6;

                D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs{};
                inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
                inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
                const bool compactThis = batch && batch->reqs.size() < kCompactPerFrame;
                if (compactThis) inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_COMPACTION;
                inputs.NumDescs = 1;
                inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
                inputs.pGeometryDescs = &geom;
                D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
                device5->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
                if (!info.ResultDataMaxSizeInBytes) {
                    ++g_failed;
                    continue;
                }
                if (g_totalBytes + info.ResultDataMaxSizeInBytes > budget) {
                    if (!g_budgetWarned) {
                        REX::WARN("Starlight: BLAS memory budget ({} MB) reached; raise [RT] iBlasBudgetMB", g_settings.budgetMB);
                        g_budgetWarned = true;
                    }
                    e.buildKey = {};  // retry on a later scan if memory frees up
                    e.pendingKey = {};
                    continue;
                }
                // 0.2.7: each build in the batch gets its own scratch slice, so the GPU can overlap them; when
                // the scratch buffer is full, the next build waits for the earlier ones (UAV barrier) and reuses it.
                const std::uint64_t scratchNeed = (info.ScratchDataSizeInBytes + 255) & ~255ull;
                bool scratchBarrier = false;
                if (scratchNeed > g_scratchSize) {
                    if (g_scratch) {
                        g_graveyard.emplace_back(frame, std::move(g_scratch));
                    }
                    g_scratchSize = (std::max<std::uint64_t>)(scratchNeed, 32ull * 1024 * 1024);
                    g_scratch = CreateGpuBuffer(device5, g_scratchSize, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                    scratchUsed = 0;
                    if (!g_scratch) {
                        g_scratchSize = 0;
                        ++g_failed;
                        continue;
                    }
                }
                if (scratchUsed + scratchNeed > g_scratchSize) {
                    scratchBarrier = true;
                    scratchUsed = 0;
                }
                std::int32_t newPage = -1;
                std::uint64_t newOffset = 0;
                if (!AllocBlas(device5, info.ResultDataMaxSizeInBytes, compactThis, newPage, newOffset)) {
                    ++g_failed;
                    continue;
                }
                Retire(e, frame);  // 0.2.9: the old BLAS (if any) is swapped out in the same frame its replacement is built
                e.page = newPage;
                e.offset = newOffset;
                e.va = g_pages[e.page].va + e.offset;
                e.key = k;
                stagingUsed = end;
                BuildJob job{};
                job.mesh = mi;
                job.vertices = vb.gpuva + vbOffset;
                job.consts[0] = static_cast<UINT>(vBytes / 4);
                job.consts[1] = k.indexCount;
                job.consts[2] = k.vertexCount;
                job.consts[3] = k.firstIndex * 2;
                job.consts[4] = static_cast<UINT>(vDst);
                job.consts[5] = static_cast<UINT>(iDst);
                job.geom = geom;
                job.build.Inputs = inputs;
                job.build.DestAccelerationStructureData = e.va;
                job.build.ScratchAccelerationStructureData = g_scratch->GetGPUVirtualAddress() + scratchUsed;
                job.scratchBarrier = scratchBarrier;
                ++e.gen;
                if (compactThis) {
                    job.sizeSlot = static_cast<int>(batchSlot * kCompactPerFrame + batch->reqs.size());
                    batch->reqs.push_back({ mi, e.gen });
                }
                scratchUsed += scratchNeed;
                jobs.push_back(job);
                e.bytes = info.ResultDataMaxSizeInBytes;
                e.built = true;
                g_totalBytes += e.bytes;
                ++g_built;
                ++builds;
            }
            if (jobs.empty()) return;

            // Copy pass: sanitized vertices and clamped indices into the staging buffer.
            list4->SetComputeRootSignature(g_staging.rootSig.Get());
            list4->SetPipelineState(g_staging.pso.Get());
            list4->SetComputeRootShaderResourceView(2, pool.gpuva);
            list4->SetComputeRootUnorderedAccessView(3, stagingVa);
            for (const auto& j : jobs) {
                list4->SetComputeRoot32BitConstants(0, 6, j.consts, 0);
                list4->SetComputeRootShaderResourceView(1, j.vertices);
                const UINT threads = (std::max)(j.consts[0], (j.consts[1] + 1) / 2);
                rt::DredMark(list4, L"SFRT Blas staging #1");
                list4->Dispatch((threads + 63) / 64, 1, 1);
            }
            D3D12_RESOURCE_BARRIER toRead{};
            toRead.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            toRead.Transition = { staging, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE };
            list4->ResourceBarrier(1, &toRead);

            // Builds read only the staging copies.
            D3D12_RESOURCE_BARRIER uavAll{};
            uavAll.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;  // null resource: every UAV write
            for (auto& j : jobs) {
                if (j.scratchBarrier) list4->ResourceBarrier(1, &uavAll);
                j.build.Inputs.pGeometryDescs = &j.geom;
                rt::DredMark(list4, L"SFRT Blas AS build #2");
                if (j.sizeSlot >= 0) {
                    g_compactSizes[j.sizeSlot] = 0;  // stays 0 if this list never runs
                    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC post{};
                    post.InfoType = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_COMPACTED_SIZE;
                    post.DestBuffer = g_compactInfo->GetGPUVirtualAddress() + std::uint64_t(j.sizeSlot) * 8;
                    list4->BuildRaytracingAccelerationStructure(&j.build, 1, &post);
                } else {
                    list4->BuildRaytracingAccelerationStructure(&j.build, 0, nullptr);
                }
            }
            list4->ResourceBarrier(1, &uavAll);  // results complete before the TLAS build and next frame's scratch use
            if (batch && !batch->reqs.empty()) {  // 0.25.0: the sizes into the readback buffer
                D3D12_RESOURCE_BARRIER info{};
                info.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                info.Transition = { g_compactInfo.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                    D3D12_RESOURCE_STATE_COPY_SOURCE };
                list4->ResourceBarrier(1, &info);
                const std::uint64_t at = std::uint64_t(batchSlot) * kCompactPerFrame * 8;
                list4->CopyBufferRegion(g_compactRb.Get(), at, g_compactInfo.Get(), at, batch->reqs.size() * 8);
                std::swap(info.Transition.StateBefore, info.Transition.StateAfter);
                list4->ResourceBarrier(1, &info);
                batch->frame = frame;
            }
            D3D12_RESOURCE_BARRIER back = toRead;
            back.Transition.StateBefore = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
            back.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
            list4->ResourceBarrier(1, &back);
        }
    }

    // ---------------------------------------------------------------- 0.25.0: compaction
    namespace
    {
        bool CompactReady(ID3D12Device5* device5, ID3D12GraphicsCommandList4* list4, std::uint64_t frame)
        {
            bool copied = false;
            for (std::uint32_t s = 0; s < kCompactRing; ++s) {
                auto& b = g_compact[s];
                if (!b.frame || frame - b.frame < 5 || !SafeToFree(b.frame)) continue;
                for (std::size_t i = 0; i < b.reqs.size(); ++i) {
                    const auto [mesh, gen] = b.reqs[i];
                    if (mesh >= g_entries.size()) continue;
                    auto& e = g_entries[mesh];
                    const std::uint64_t size = g_compactSizes[std::size_t(s) * kCompactPerFrame + i];
                    // rebuilt or retired since, or never built (0). Copied even with little to gain, so the temp page can empty
                    if (!e.built || e.gen != gen || e.page < 0 || !size || size > e.bytes) continue;
                    std::int32_t page = -1;
                    std::uint64_t offset = 0;
                    if (!AllocBlas(device5, size, false, page, offset)) continue;
                    const D3D12_GPU_VIRTUAL_ADDRESS to = g_pages[page].va + offset;
                    rt::DredMark(list4, L"SFRT Blas compact copy");
                    list4->CopyRaytracingAccelerationStructure(to, e.va, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_COMPACT);
                    g_compactSaved += e.bytes - size;
                    ++g_compacted;
                    Retire(e, frame);  // the full-size range goes back once the GPU is done with it
                    e.page = page;
                    e.offset = offset;
                    e.va = to;
                    e.bytes = size;
                    e.built = true;
                    g_totalBytes += size;
                    copied = true;
                }
                b.reqs.clear();
                b.frame = 0;
            }
            if (copied) {
                D3D12_RESOURCE_BARRIER all{};
                all.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
                list4->ResourceBarrier(1, &all);
            }
            return copied;
        }
    }

    // ---------------------------------------------------------------- TLAS
    namespace
    {
        bool CreateInstancePipeline(ID3D12Device* device);

        constexpr std::uint32_t kTableInstances = 2;  // t0 space2, 96 B
        constexpr std::uint32_t kTableLods = 4;       // t2 space2, 20 B
        constexpr std::uint32_t kTableMaterials = 11; // t9 space2, CommonMaterialEntry 288 B (0.1.23)
        constexpr std::uint32_t kTableVegMaterials = 13; // t11 space2, vegetation material entry 368 B (0.1.23)
        constexpr std::uint32_t kRing = 5;            // BLAS-address upload buffers in flight (0.5.203: 3 -> 5; reuse also waits for the GPU)
        std::atomic<std::uint32_t> g_watchRecord{ 0 };  // 0.5.172: record + 1 watched by BuildInstances (0 = none)

        struct Tlas
        {
            ComPtr<ID3D12RootSignature> rootSig;
            ComPtr<ID3D12PipelineState> pso;
            bool                        pipelineFailed = false;
            ComPtr<ID3D12Resource>      addrRing[kRing];
            std::uint64_t*              addrMapped[kRing]{};
            std::uint32_t               addrCapacity = 0;  // meshes per ring buffer
            ComPtr<ID3D12Resource>      descs;             // instance descriptors (UAV state between frames)
            ComPtr<ID3D12Resource>      result;
            ComPtr<ID3D12Resource>      scratch;
            std::uint32_t               capacity = 0;      // instances the buffers were sized for
            std::uint64_t               resultBytes = 0, scratchBytes = 0;
            std::uint64_t               builds = 0;
            std::uint32_t               lastInstances = 0;
            // 0.2.2: compaction. The active count is read back kRing frames later and sizes NumDescs.
            ComPtr<ID3D12Resource>      counter;                 // 4-byte UAV
            ComPtr<ID3D12Resource>      lodPrev;                 // 0.5.183: per-record last LOD entry 0 / 1; 0.5.205: + soak journal state (16 B, 8 MB)
            bool                        journal[kRing]{};        // 0.5.205: the soak journal was copied into this read-back slot
            std::uint64_t               blasLive = 0;            // 0.5.205: live BLAS count (counted every 60 frames)
            std::uint64_t               lodSwaps[48]{};          // 0.5.183: summed over 600 frames
            std::uint32_t               lodSwapFrames = 0;
            ComPtr<ID3D12Resource>      counterReadback[kRing];
            std::string                 listWhy[kRing];  // 0.33.0: this slot holds a suspect list
            const std::uint32_t*        counterMapped[kRing]{};
            std::uint32_t               activeCount = 0;         // last read-back active instance count
            std::uint32_t               limit = 0;               // NumDescs this frame
            std::uint64_t               countFrames = 0;         // frames with a counter copy in flight
            std::uint32_t               glassCount = 0;          // 0.2.44: active instances tagged as glass
            std::uint32_t               playerCount = 0;         // 0.2.67: skinned instances tagged as the first-person player
            std::uint32_t               sizeCulled = 0;          // 0.5.100: left out as too small on screen
            std::uint32_t               breakdown[11]{};         // 0.5.101: distance x4, radius x4, alpha, effect, characters
            std::uint32_t               dupMesh = 0, dupPlace = 0;  // 0.5.102: same mesh at the same place; any mesh at a taken place
        } g_tlas;
        std::atomic<D3D12_GPU_VIRTUAL_ADDRESS> g_tlasAddress{ 0 };
        std::atomic<bool>          g_sceneLoading{ false };
        // 0.6.92: the main thread's load poll (main.cpp PollLoadReset, every 20 frames): whether it can see the loading
        // screen at all, and when it last saw a load (loading screen open, teleport or interior change).
        std::atomic<bool>          g_loadPollWorks{ false };
        std::atomic<std::uint64_t> g_loadSignalMs{ 0 };
        std::uint32_t              g_streamBursts = 0;  // settling bursts with no load signal, kept running (log)
        std::atomic<std::uint64_t> g_quietUntil{ 0 };  // 0.3.7: frame until which effects other than shadows wait
        std::atomic<std::uint64_t> g_lastFrame{ 0 };
        // 0.5.103: frames per second (smoothed). The post-load waits were counted in frames, so at 35 fps rendered they
        // lasted 2.6 s (calm) + 5 s (quiet). Now they are the shorter of the old frame count and a fixed time.
        float g_fps = 60.0f;
        std::atomic<std::uint32_t> g_tableDumpReq{ 0 };  // 0.5.111: 0x80000000 | family << 16 | material
        float g_settleSeconds = 1.0f;  // 0.5.106: ini fRtSettleSeconds
        std::atomic<bool> g_menuOnly{ false };  // 0.41.11: the last pause was only a full-screen menu
        constexpr float kMenuFadeSeconds = 0.0f;  // 0.42.0: no fade after a menu (was 0.25 s)
        // 0.42.0 (bRtFastReturn): once a loading screen has lifted, RT starts at once instead of waiting for the game to
        // finish streaming (as it already keeps running through mid-game streaming bursts, 0.6.92). Ray Reconstruction
        // still waits, because the hangs seen right after loads involved it.
        std::atomic<bool>          g_fastReturn{ true };
        std::atomic<bool>          g_screenOpen{ false }, g_quickBack{ false };
        std::atomic<std::uint64_t> g_screenClosedMs{ 0 }, g_rrHoldUntilMs{ 0 };
        float g_fadeSeconds = 3.0f;    // 0.5.106: ini fRtFadeSeconds; 0.48.8: 3 s (was 0.5) to soften the longer wait
        // 0.62.14 (bRtStagedReturn, only without bRtFastReturn): the wait after a load ends once the scene has been ready for
        // kReadyFrames instead of after a fixed time, and the effects then start kStageFrames apart (ReturnStageOpen).
        std::atomic<bool>          g_stagedReturn{ true };
        constexpr std::uint64_t    kReadyFrames = 20, kStageFrames = 6;
        std::atomic<long long> g_settleEndNs{ 0 };  // 0.5.104: steady_clock time when settling last ended (0 = still settling)
        std::uint64_t WaitFrames(std::uint64_t oldFrames, float seconds, std::uint64_t floorFrames)
        {
            const auto timed = static_cast<std::uint64_t>(g_fps * seconds);
            return (std::min)(oldFrames, (std::max)(floorFrames, timed));
        }

        // ---------------------------------------------------------------- 0.2.32: skinned characters
        // Skinned instances (NPCs, the player) near the camera get a slot: every frame a compute pass writes the
        // instance's current object-space positions (shaders/SkinVertices.hlsl) and a fast BLAS is built from them.
        // BuildInstances lists the candidates (read back kRing frames later) and uses a slot's BLAS for its instance.
        // 0.5.11: 64 -> 128 slots (Ultra crowds filled 64 fast: a character is several instances).
        constexpr std::uint32_t kSkinSlotsMax = 256;    // SkinSlots table layout: 256 ids, then 256 addresses at +1024 (0.6.86: was 128)
        constexpr std::uint32_t kSkinAddrOffset = kSkinSlotsMax * 4;  // must match BuildInstances.hlsl
        constexpr std::uint32_t kSkinCandidates = 4096;  // must match BuildInstances.hlsl; 0.42.8: 2048 filled, cut off in GPU order before the nearest-first sort
        constexpr std::uint64_t kSkinCandBytes = 16 + kSkinCandidates * 32;  // 0.62.7: + the part's shape
        constexpr std::uint64_t kSkinStaleFrames = 30;  // a slot whose instance stopped being a candidate is freed after this

        // 0.101.3: where a character buffer lives in g_charBlocks (block -1: a buffer of its own)
        struct CharSlice { std::int32_t block = -1; std::uint64_t offset = 0, size = 0; };

        struct SkinSlot
        {
            std::uint32_t          instance = ~0u, mesh = 0, vcount = 0, icount = 0, firstIndex = 0;
            std::uint64_t          lastSeen = 0;
            ComPtr<ID3D12Resource> vb, ib, blas;  // 0.2.35: ib = own clamped 32-bit indices
            std::uint64_t          vbBytes = 0, ibBytes = 0, blasBytes = 0, scratchBytes = 0, scratchOffset = 0;
            CharSlice              vbAt, ibAt, blasAt;  // 0.101.3
            bool                   builtThisFrame = false;
            // 0.48.0: what the BLAS holds, so a far character's copy can be left as it is for a frame or two
            float                  dist = 0.0f;
            std::uint32_t          builtInstance = ~0u, builtMesh = 0, builtVcount = 0, builtIcount = 0, builtFirst = 0;
            std::uint64_t          builtFrame = 0;
            D3D12_GPU_VIRTUAL_ADDRESS builtVa = 0;
            // 0.81.0 (P72): refit. refittable = the structure was built with ALLOW_UPDATE and the index buffer is untouched since
            bool                   refittable = false, refitNow = false;
            std::uint32_t          refits = 0;
        };

        // 0.48.0: copies farther than this are re-posed every kFarEvery-th frame (their slots staggered). They still move with
        // the character every frame (the TLAS uses the game's current transform); only the pose lags. kFarEvery must stay odd:
        // the shader's history banks alternate by frame parity.
        constexpr float         kFarCharDist = 20.0f;
        constexpr std::uint32_t kFarEvery = 3;
        std::atomic<bool>       g_farCharSkip{ true };  // 0.48.2: on; the benchmark's test step turns it off
        std::uint64_t           g_farSkipped = 0, g_farUpdated = 0;

        struct Skin
        {
            ComPtr<ID3D12RootSignature> rootSig;
            ComPtr<ID3D12PipelineState> pso;
            ComPtr<ID3D12PipelineState> psoCull;  // 0.5.270: SkinVertices.hlsl CullStretched (stretched-triangle guard)
            bool                        failed = false, ready = false;
            SkinSlot                    slots[kSkinSlotsMax];
            ComPtr<ID3D12Resource>      cands;                 // UAV
            ComPtr<ID3D12Resource>      slotState;             // 0.5.50: UAV, 32 B per slot (frozen-pose check)
            ComPtr<ID3D12Resource>      candsReadback[kRing];
            const std::uint32_t*        candsMapped[kRing]{};
            ComPtr<ID3D12Resource>      table[kRing];          // upload: slot ids + BLAS addresses
            std::uint32_t*              tableMapped[kRing]{};
            ComPtr<ID3D12Resource>      scratch;
            std::uint64_t               scratchBytes = 0;
            std::uint64_t               frames = 0;            // frames with a candidate copy in flight
            std::uint64_t               built = 0, lastLog = 0;
        } g_skin;
        std::atomic<bool> g_skinDumpRequested{ false };  // 0.5.52
        std::atomic<std::uint64_t> g_refitCount{ 0 }, g_fullCharBuilds{ 0 };  // 0.81.0
        // 0.81.1: the first condition that forced a full build while refit was on; the last two are counted whatever happened
        enum RefitWhy { kWhyFirst, kWhySchedule, kWhyOther, kWhyShape, kWhyBuffer, kWhyGap, kWhyGuard, kWhyMeshNo, kWhyIndexStart, kWhyCount };
        std::atomic<std::uint64_t> g_refitWhy[kWhyCount]{};
        // 0.5.66: near-camera instance dump (Numpad .): BuildInstances writes it into the counter buffer after +64.
        constexpr std::uint64_t kCounterBytes = 64 + 48 * 64;            // near-camera dump (read back on request)
        constexpr std::uint64_t kDumpOff = 4096 + 2 * (1u << 19) * 4 + 8192 + 16384;  // 0.37.18
        constexpr std::uint64_t kDumpBytes = 16 + 120000ull * 112;
        constexpr std::uint64_t kCounterAllocBytes = kDumpOff + kDumpBytes;  // 0.5.102: + duplicate counts at 4088 and two hash tables; 0.5.205: + soak journal
        constexpr std::uint64_t kJournalOff = 4096 + 2 * (1u << 19) * 4;  // 0.5.205: BuildInstances.hlsl kJournalOff
        constexpr std::uint32_t kJournalMax = 128;
        constexpr std::uint64_t kJournalBytes = 32 + kJournalMax * 48;
        // 0.33.0: the slowdown test's suspect list (BuildInstances.hlsl kListOff) and what it asks for.
        constexpr std::uint64_t kListOff = kJournalOff + 8192;
        constexpr std::uint32_t kListMax = 192, kListReadback = 8192;
        constexpr std::uint64_t kListBytes = 16 + kListMax * 48;
        constexpr std::uint64_t kBigOff = kListOff + kListBytes;  // 0.34.3: BuildInstances.hlsl kBigOff: count, min, max of big objects near the camera
        std::atomic<std::uint32_t> g_testFrom{ 0 }, g_testTo{ 0 }, g_testKinds{ 0 };
        std::atomic<std::uint32_t> g_recordCount{ 0 };
        std::atomic<std::uint32_t> g_bigCount{ 0 }, g_bigMin{ 0 }, g_bigMax{ 0 };  // 0.34.3
        std::atomic<std::uint32_t> g_listCount{ 0 };  // 0.37.2: the suspect list's own count, for the STATE line
        std::atomic<std::uint32_t> g_listWanted{ 0 };  // list bits (8, 16) for the next build
        std::string                g_listWhy;
        std::mutex                 g_listLock;

        void LogSuspects(const std::uint32_t* d, const std::string& why)
        {
            const std::uint32_t total = d[0], n = (std::min)(total, kListMax);
            if (total == 0)  // 0.37.0: what the buffer really held, for the next look at an empty list
                soak::Line("SUSPECT", std::format("  (raw list words {:#x} {:#x} {:#x} {:#x}; the big-object counter read {} this frame)", d[0], d[1], d[2], d[3], g_bigCount.load()));
            soak::Line("SUSPECT", std::format("{}: {} object(s){}; the big-object counter says {} within 60 m, records {} to {}", why, total,
                total > n ? std::format(", first {} listed", n) : std::string(), g_bigCount.load(), g_bigMin.load(), g_bigMax.load()));
            std::map<std::uint64_t, int> places;
            auto place = [](const std::uint32_t* e) {
                float p[3];
                std::memcpy(p, e + 8, 12);
                std::uint64_t h = 0;
                for (float v : p) h = h * 1000003u + static_cast<std::uint64_t>(static_cast<std::int64_t>(std::lround(v)));
                return h;
            };
            for (std::uint32_t i = 0; i < n; ++i) ++places[place(d + 4 + i * 12)];
            for (std::uint32_t i = 0; i < n; ++i) {
                const std::uint32_t* e = d + 4 + i * 12;
                float k, dist, p[3];
                std::memcpy(&k, e + 6, 4);
                std::memcpy(&dist, e + 7, 4);
                std::memcpy(p, e + 8, 12);
                soak::Line("SUSPECT", std::format("  record {} family {} material {} mesh {}: {} tris, {} verts, ~{:.1f} m across, {:.1f} m away at ({:.1f}, {:.1f}, {:.1f}), "
                                                  "mask {:#x}, group {}, flags {:#x}{}, {} listed object(s) at this spot",
                    e[0], e[2] & 0x1F, (e[2] >> 13) & 0x7FFF, e[1], e[3] / 3, e[4], k * 3.4641f, dist, p[0], p[1], p[2], e[5] & 0xFF, (e[5] >> 8) & 0xFF, e[5] >> 16,
                    e[11] ? ", skinned" : "", places[place(e)]));
            }
        }

        // 0.5.100: while local VRAM is nearly full (Jemison soak test: 97% of budget, 90-100 ms frames), shrink the RT scene
        // range and raise the size-on-screen cut, in steps once a second; grow back once there is room again.
        float g_vramScale = 1.0f;
        float VramPressureScale(ID3D12Device* device, std::uint64_t frame)
        {
            static std::uint64_t last = 0;
            if (frame - last < 60) return g_vramScale;
            last = frame;
            const float used = VramUsedFraction(device);
            const float before = g_vramScale;
            if (used > 0.90f)
                g_vramScale = (std::max)(0.4f, g_vramScale * 0.85f);
            else if (used < 0.82f && g_vramScale < 1.0f)
                g_vramScale = (std::min)(1.0f, g_vramScale * 1.1f);
            if (g_vramScale != before)
                REX::INFO("Starlight: VRAM {:.0f}% of budget: RT scene range x{:.2f} (size cut x{:.2f})", used * 100.0f, g_vramScale,
                    1.0f / g_vramScale);
            return g_vramScale;
        }
        std::atomic<bool> g_nearDumpRequested{ false };
        ComPtr<ID3D12Resource> g_nearDumpReadback;
        // 0.37.18: the probe key also writes every record in the RT scene to a file (MAST: ~97,000 after walking in, 10,700
        // after loading there, and the floors are only bad with the many). BuildInstances.hlsl kDumpOff / kDumpMax.
        std::atomic<bool> g_outdoors{ false }, g_dropLeftovers{ false };  // 0.37.20, set by SetWorldState
        ComPtr<ID3D12Resource> g_outdoorBuf;
        // 0.37.22: the indoor leftover detector's bits (64 KB) and counts (RtReflectDebug.hlsl PhantomScan)
        ComPtr<ID3D12Resource> g_leftBits;
        std::atomic<bool> g_objDumpRequested{ false };
        ComPtr<ID3D12Resource> g_objDumpReadback;
        std::uint64_t g_objDumpFrame = 0, g_objDumpTick = 0;
        std::uint64_t g_nearDumpFrame = 0;  // frame the copy was recorded (0 = none pending)

        void LogNearDump(const std::uint32_t* d)
        {
            const std::uint32_t n = d[4];
            REX::INFO("Starlight: [near] {} instance record(s) within 1.5 m of the camera{}", n, n > 48 ? " (first 48 listed)" : "");
            for (std::uint32_t i = 0; i < (std::min)(n, 48u); ++i) {
                const std::uint32_t* e = d + 16 + i * 16;
                float f[9];
                std::memcpy(f, e + 4, sizeof(f));
                const std::uint32_t pk = e[3];
                REX::INFO("Starlight: [near]   record {} mesh {} bones {}: {} {}, hit group {}{}{}{}, half-size {:.2f} m, {:.2f} m from camera, "
                          "camera - origin ({:.2f}, {:.2f}, {:.2f}), rotation ({:.3f}, {:.3f}, {:.3f}, {:.3f})",
                    e[0], e[2], e[1], (pk >> 16) & 1u ? "IN TLAS" : "left out", (pk & 8u) ? "non-opaque" : "opaque", (pk >> 8) & 0xFFu,
                    (pk >> 8) & 0xFFu ? ((pk >> 8) & 0xFFu) == 1u ? " (PLAYER: skipped by reflections)" : " (character)" : "",
                    (pk >> 17) & 1u ? ", game-skinned this frame" : "", (pk >> 18) & 1u ? ", glass" : (pk >> 19) & 1u ? ", effect" : "",
                    f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8]);
            }
        }
        // 0.5.50/0.5.53 SlotState layout (0.6.86: 256 slots; every per-slot bank is kSkinBank = 256 x 32 B):
        // [0, kSkinBank) state A, kSkinLastMove last-move frame, [kSkinRecords, +256 x 176) probe records, state B,
        // then two banks each of bounds, bind-pose bounds and last posed-box centres. Must match SkinVertices.hlsl.
        constexpr std::uint64_t kSkinBank = kSkinSlotsMax * 32;                 // 8192
        constexpr std::uint64_t kSkinLastMove = kSkinBank;                      // 8192
        constexpr std::uint64_t kSkinRecords = kSkinBank + 256;                 // 8448
        constexpr std::uint64_t kSkinStateB = kSkinRecords + kSkinSlotsMax * 176;  // 0.5.200: second state copy (frame parity)
        static_assert(kSkinStateB == 53504, "SkinVertices.hlsl kStateB");
        constexpr std::uint64_t kSkinBoundsOff = kSkinStateB + kSkinBank;       // 0.5.208: SkinVertices.hlsl kBoundsOff
        static_assert(kSkinBoundsOff == 61696, "SkinVertices.hlsl kBoundsOff");
        constexpr std::uint64_t kSkinStateBytes = kSkinBoundsOff + 6 * kSkinBank;  // 0.5.282: + two banks of last posed-box centres;  // + two banks of per-slot bounds (32 B per slot); 0.5.272: + two banks of bind-pose bounds
        // 0.5.208: the soak monitor's read-back of those bounds, one ring slot per frame, with the slot assignment of that frame
        struct SkinBounds
        {
            ComPtr<ID3D12Resource> rb[kRing];
            const std::uint8_t*    mapped[kRing]{};
            std::uint64_t          frame[kRing]{};
            std::uint32_t          inst[kRing][kSkinSlotsMax]{}, mesh[kRing][kSkinSlotsMax]{}, gkey[kRing][kSkinSlotsMax]{};
            float                  dist[kRing][kSkinSlotsMax]{};
            bool                   failed = false;
        } g_skinBounds;
        // 0.5.215: the shadow copy guard's learned boxes, per (instance, mesh): object-space min/max averaged over normal frames.
        struct GuardBox { float mn[3]{}, mx[3]{}; std::uint32_t n = 0; std::uint64_t last = 0;
            float hi = 0.0f; std::uint32_t nHi = 0;  // 0.5.275: + normal size (largest span of good frames, slow decay)
            std::uint64_t lastDrop = 0;             // 0.5.276: last frame the GPU left this copy out (kept out for kDropHold frames)
            std::uint32_t catches = 0;              // 0.6.78: times caught since the last scene reset (kCatchesOut = out until then)
            float pmn[3]{}, pmx[3]{}; std::uint32_t nP = 0; };  // 0.5.280: where its parts normally sit (union of good frames)
        constexpr std::uint32_t kGuardLearn = 10;   // 0.5.276: good frames before the normal size counts (0.5.275: 20)
        // 0.5.276: frames a caught copy stays out. 0.6.78: 30 (~0.5 s) -> 300 (~5 s). The 0.6.77 fight: the guard caught
        // ~900 copy-frames a second, but a broken robot part stays broken, so every 0.5 s it came back, showed its exploded
        // shape for the frames before the next catch, and went out again: shadows flickering all over (owner: "still
        // exploding"). And a copy caught kCatchesOut times stays out until the next scene reset (load).
        constexpr std::uint64_t kDropHold = 300;
        constexpr std::uint32_t kCatchesOut = 4;
        // 0.5.276: constants 10/11 of both skin dispatches: the learned normal size (floored at 2 cm: a part that is normally
        // collapsed to a point, as the hidden damage pieces of a robot, counted as "not learned" in 0.5.275), and the hold flag.
        void GuardConstants(std::uint32_t instance, std::uint32_t mesh, std::uint64_t frame, UINT* c);
        // 0.34.6: the guard's learned boxes are keyed by the copy's geometry (vertex and index count), not the mesh number. The mesh
        // number of a character's copy slides by 9 every few frames (29, 38, 47, 56... in soak 21.35.05: 27 different numbers for one
        // instance), so every slide started the learning again and 85% of the logged copy problems said "no learned box yet".
        inline std::uint32_t GuardKey(std::uint32_t vcount, std::uint32_t icount) { return vcount * 0x9E3779B1u ^ (icount * 0x85EBCA6Bu + 0x1234567u); }
        std::unordered_map<std::uint64_t, GuardBox> g_guardBoxes;
        std::mutex g_guardLock;  // 0.5.281: DescribeGuard (lamp pass log) may run on another thread than UpdateSkinned's learning
        std::uint64_t g_guardPulled = 0, g_guardFrames = 0, g_guardLastLog = 0;
        std::uint64_t g_copiesDropped = 0;  // 0.5.272: copy-frames left out by the exploded-copy check
        std::uint32_t g_copiesBanned = 0;   // 0.6.78: copies caught kCatchesOut times (out until the next scene reset)
        struct SkinDumpRow { std::uint32_t slot, instance, mesh, verts, tris; float dist; };
        struct SkinDump
        {
            ComPtr<ID3D12Resource>   readback;
            std::uint64_t            pendingFrame = 0;
            std::vector<SkinDumpRow> rows;
        } g_skinDump;

        bool CreateSkinResources(ID3D12Device* device)
        {
            // Root signature 1.1 with direct heap indexing: positions and bone weights are bindless engine buffers.
            D3D12_ROOT_PARAMETER1 p[10]{};
            p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            p[0].Constants = { 0, 0, 16 };  // 0.5.50: + slot, 0.5.51: + frame, 0.5.53: + dump; 0.5.215: + guard box (7)
            for (UINT i = 0; i < 5; ++i) {  // t0..t3 records, t4 index pool (0.2.35)
                p[1 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
                p[1 + i].Descriptor = { i, 0, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE };
            }
            for (UINT i = 0; i < 3; ++i) {  // u0 positions, u1 indices (0.2.35), u2 slot state (0.5.50)
                p[6 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
                p[6 + i].Descriptor = { i, 0, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE };
            }
            p[9].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;  // 0.5.50: b1 per-scene rows (camera position)
            p[9].Descriptor = { 1, 0, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE };
            for (auto& q : p) q.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
            D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc{};
            desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
            desc.Desc_1_1 = { 10, p, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED };
            ComPtr<ID3DBlob> blob, error;
            if (FAILED(D3D12SerializeVersionedRootSignature(&desc, &blob, &error)) ||
                FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g_skin.rootSig)))) {
                REX::WARN("Starlight: skinning root signature failed: {}", error ? static_cast<const char*>(error->GetBufferPointer()) : "?");
                return false;
            }
            D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
            pd.pRootSignature = g_skin.rootSig.Get();
            pd.CS = { g_SkinVerticesCS, sizeof(g_SkinVerticesCS) };
            if (FAILED(device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&g_skin.pso)))) {
                REX::WARN("Starlight: skinning pipeline failed");
                return false;
            }
            pd.CS = { g_SkinCullStretchedCS, sizeof(g_SkinCullStretchedCS) };  // 0.5.270: optional (the guard is skipped without it)
            if (FAILED(device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&g_skin.psoCull))))
                REX::WARN("Starlight: stretched-triangle guard pipeline unavailable");
            g_skin.cands = CreateGpuBuffer(device, kSkinCandBytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            if (!g_skin.cands) return false;
            g_skin.slotState = CreateGpuBuffer(device, kSkinStateBytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);  // 0.5.50 (+ last-move frame at 4096, 0.5.51)
            if (!g_skin.slotState) return false;
            D3D12_RESOURCE_DESC rd{};
            rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            rd.Height = rd.DepthOrArraySize = rd.MipLevels = 1;
            rd.SampleDesc.Count = 1;
            rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            for (std::uint32_t i = 0; i < kRing; ++i) {
                D3D12_HEAP_PROPERTIES rb{ D3D12_HEAP_TYPE_READBACK };
                rd.Width = kSkinCandBytes;
                void* m = nullptr;
                if (FAILED(device->CreateCommittedResource(&rb, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                        IID_PPV_ARGS(&g_skin.candsReadback[i]))) || FAILED(g_skin.candsReadback[i]->Map(0, nullptr, &m)) || !m) {
                    return false;
                }
                g_skin.candsMapped[i] = static_cast<const std::uint32_t*>(m);
                D3D12_HEAP_PROPERTIES up{ D3D12_HEAP_TYPE_UPLOAD };
                rd.Width = kSkinAddrOffset + kSkinSlotsMax * 8;
                const D3D12_RANGE none{ 0, 0 };
                m = nullptr;
                if (FAILED(device->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                        IID_PPV_ARGS(&g_skin.table[i]))) || FAILED(g_skin.table[i]->Map(0, &none, &m)) || !m) {
                    return false;
                }
                g_skin.tableMapped[i] = static_cast<std::uint32_t*>(m);
                std::memset(m, 0xFF, kSkinAddrOffset);
                std::memset(static_cast<std::uint8_t*>(m) + kSkinAddrOffset, 0, kSkinSlotsMax * 8);
            }
            REX::INFO("Starlight: skinned-character support ready ({} slots within {} units)",
                (std::min)(static_cast<std::uint32_t>((std::max)(g_settings.skinSlots, 0)), kSkinSlotsMax), g_settings.skinRadius);
            return true;
        }

        // 0.5.185: character events (slot gained / handed over / dropped, mesh changes, bad meshes, characters over the slot
        // limit), kept in memory for 20 s. Alt+Numpad . (mark) writes the last 8 s to the log; a summary is logged every
        // 600 frames. Character shadow glitches are too quick to probe.
        struct CharEvent { std::chrono::steady_clock::time_point at; std::uint64_t frame; std::string text; };
        std::mutex             g_charLock;
        std::deque<CharEvent>  g_charEvents;
        std::atomic<bool>      g_charMarkRequested{ false };
        struct { std::uint32_t gains = 0, handovers = 0, drops = 0, meshChanges = 0, badMesh = 0, allocFails = 0, overCapFrames = 0, maxCands = 0, maxActive = 0; } g_charStats;
        std::uint32_t          g_charLastOver = 0;
        void NoteChar(std::uint64_t frame, std::string text)
        {
            const auto now = std::chrono::steady_clock::now();
            std::lock_guard lock(g_charLock);
            g_charEvents.push_back({ now, frame, std::move(text) });
            while (!g_charEvents.empty() && (now - g_charEvents.front().at > std::chrono::seconds(20) || g_charEvents.size() > 2000))
                g_charEvents.pop_front();
        }

        void GuardConstants(std::uint32_t instance, std::uint32_t mesh, std::uint64_t frame, UINT* c)
        {
            const auto it = g_guardBoxes.find((std::uint64_t(instance) << 32) | mesh);  // mesh = GuardKey since 0.34.6
            if (it == g_guardBoxes.end()) return;
            const GuardBox& gb = it->second;
            if (gb.nHi >= kGuardLearn) {
                const float hi = (std::max)(gb.hi, 0.02f);
                std::memcpy(&c[10], &hi, 4);
            }
            if (gb.lastDrop && (frame <= gb.lastDrop + kDropHold || gb.catches >= kCatchesOut)) {
                const float one = 1.0f;
                std::memcpy(&c[11], &one, 4);
            }
            if (gb.nP >= kGuardLearn) {  // 0.5.280: the learned box, int16 cm pairs (CullStretched: GuardMinZ..GuardMaxZ)
                auto q = [](float m) { return static_cast<std::uint32_t>(static_cast<std::uint16_t>(static_cast<std::int16_t>(std::clamp(m * 100.0f, -32000.0f, 32000.0f)))); };
                c[12] = q(gb.pmn[0]) | (q(gb.pmn[1]) << 16);
                c[13] = q(gb.pmn[2]) | (q(gb.pmx[0]) << 16);
                c[14] = q(gb.pmx[1]) | (q(gb.pmx[2]) << 16);
                c[15] = 1u;
            }
        }

        // Before the instance pass: pick slots from the read-back candidates, skin them and build their BLASes, and
        // fill this frame's slot table. Records compute work (the caller resets the root signature afterwards).
        // 0.101.2: which part of the character step takes the time when many people enter the scene at once (57-59 ms in one frame,
        // 0.101.0 soak). Lap(p) puts the time since the last lap on part p; a step of 10 ms or more writes one line.
        struct SkinClock
        {
            enum Part { kReadBack, kChoose, kSizes, kBlocks, kVertexBuf, kIndexBuf, kStructBuf, kScratchBuf, kRecordSkin, kRecordBuild, kFinish, kParts };
            using Clock = std::chrono::steady_clock;
            std::uint64_t     frame;
            Clock::time_point start = Clock::now(), last = start;
            double            ms[kParts]{};
            std::uint32_t     made[kParts]{}, fresh = 0, copies = 0;
            std::uint64_t     bytes = 0;

            explicit SkinClock(std::uint64_t f) : frame(f) {}
            void Lap(Part p)
            {
                const auto now = Clock::now();
                ms[p] += std::chrono::duration<double, std::milli>(now - last).count();
                last = now;
            }
            void Made(Part p, std::uint64_t size)
            {
                Lap(p);
                ++made[p];
                bytes += size;
            }
            ~SkinClock()
            {
                Lap(kFinish);
                const double total = std::chrono::duration<double, std::milli>(last - start).count();
                static std::uint32_t s_lines = 0;
                const bool many = made[kVertexBuf] + made[kIndexBuf] + made[kStructBuf] >= 30;  // 0.101.3: shows the blocks at work
                if ((total < 10.0 && !many) || s_lines >= 200) return;
                ++s_lines;
                const std::string text = std::format(
                    "frame {}: the character step took {:.1f} ms ({} new, {} copies updated): reading back {:.1f}, choosing people {:.1f}, sizes {:.1f}, "
                    "new memory blocks {:.1f} ({}), new vertex buffers {:.1f} ({}), new index buffers {:.1f} ({}), new structures {:.1f} ({}), scratch {:.1f} ({}), "
                    "recording poses {:.1f}, recording builds {:.1f}, finishing {:.1f}; {:.1f} MB made",
                    frame, total, fresh, copies, ms[kReadBack], ms[kChoose], ms[kSizes], ms[kBlocks], made[kBlocks], ms[kVertexBuf], made[kVertexBuf], ms[kIndexBuf], made[kIndexBuf],
                    ms[kStructBuf], made[kStructBuf], ms[kScratchBuf], made[kScratchBuf], ms[kRecordSkin], ms[kRecordBuild], ms[kFinish],
                    static_cast<double>(bytes) / 1048576.0);
                REX::INFO("Starlight: [skincpu] {}", text);
                soak::Line("SKINCPU", text);
            }
        };

        // 0.101.3: character buffers are placed in a few 64 MB blocks. Each was a committed resource, about 0.17 ms of processor
        // time a piece whatever its size: 576 of them took 96 ms of one frame when 192 people came in at Ultra (0.101.2 run).
        // Every buffer is still a resource of its own, so the state changes around the builds are as before.
        constexpr std::uint64_t kCharBlockBytes = 64ull * 1024 * 1024;
        struct CharBlock { ComPtr<ID3D12Heap> heap; std::map<std::uint64_t, std::uint64_t> freeRanges; };
        struct CharRetired { std::uint64_t frame; ComPtr<ID3D12Resource> res; CharSlice at; };
        std::vector<CharBlock>   g_charBlocks;
        std::vector<CharRetired> g_charRetired;
        bool                     g_charPlaced = false;  // something was placed this frame: one aliasing barrier before its first use

        // Same wait as g_graveyard. Nothing is placed between a range's return and the resource's release at the end of the erase.
        void ReleaseCharBuffers(std::uint64_t frame)
        {
            std::erase_if(g_charRetired, [frame](const CharRetired& r) {
                if (frame - r.frame <= kGraveyardFrames || !SafeToFree(r.frame)) return false;
                if (r.at.block >= 0) FreeRange(g_charBlocks[r.at.block].freeRanges, r.at.offset, r.at.size);
                return true;
            });
        }

        bool FindCharSlice(std::uint64_t size, CharSlice& at)  // best fit
        {
            std::uint64_t best = ~0ull;
            for (std::int32_t i = 0; i < static_cast<std::int32_t>(g_charBlocks.size()); ++i)
                for (const auto& [off, sz] : g_charBlocks[i].freeRanges)
                    if (sz >= size && sz < best) { best = sz; at = { i, off, size }; }
            if (best == ~0ull) return false;
            auto& f = g_charBlocks[at.block].freeRanges;
            f.erase(at.offset);
            if (best > size) f.emplace(at.offset + size, best - size);
            return true;
        }

        // Replaces res by a buffer of size bytes (a multiple of 64 KB, which is also the placement alignment). Null on failure.
        void MakeCharBuffer(ID3D12Device* device, std::uint64_t frame, ComPtr<ID3D12Resource>& res, CharSlice& at, std::uint64_t size,
            D3D12_RESOURCE_STATES state, SkinClock& clock)
        {
            if (res) g_charRetired.push_back({ frame, std::move(res), at });
            res.Reset();
            at = {};
            static bool s_blocksFailed = false;
            if (g_settings.charBlocks && !s_blocksFailed && !FindCharSlice(size, at)) {
                D3D12_HEAP_DESC hd{};
                hd.SizeInBytes = (std::max)(kCharBlockBytes, size);
                hd.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
                hd.Alignment = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
                hd.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
                CharBlock b;
                if (SUCCEEDED(device->CreateHeap(&hd, IID_PPV_ARGS(&b.heap)))) {
                    b.heap->SetName(L"Starlight character memory");
                    b.freeRanges.emplace(0, hd.SizeInBytes);
                    g_charBlocks.push_back(std::move(b));
                    FindCharSlice(size, at);
                    REX::INFO("Starlight: [charmem] memory block {} for character copies ({} MB)", g_charBlocks.size(), hd.SizeInBytes >> 20);
                } else {
                    s_blocksFailed = true;
                    REX::WARN("Starlight: [charmem] no memory block for character copies: each buffer is made on its own from now on");
                }
                clock.Made(SkinClock::kBlocks, 0);
            }
            if (at.block >= 0) {
                D3D12_RESOURCE_DESC desc{};
                desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
                desc.Width = size;
                desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
                desc.SampleDesc.Count = 1;
                desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
                if (SUCCEEDED(device->CreatePlacedResource(g_charBlocks[at.block].heap.Get(), at.offset, &desc, state, nullptr, IID_PPV_ARGS(&res)))) {
                    res->SetName(state == D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE ? L"Starlight acceleration structure" : L"Starlight buffer");
                    g_charPlaced = true;
                    return;
                }
                res.Reset();
                FreeRange(g_charBlocks[at.block].freeRanges, at.offset, at.size);
                at = {};
            }
            res = CreateGpuBuffer(device, size, state);
        }

        void UpdateSkinned(ID3D12Device5* device5, ID3D12GraphicsCommandList4* list4, D3D12_GPU_DESCRIPTOR_HANDLE table,
            const BufferView& meshes, D3D12_GPU_VIRTUAL_ADDRESS perScene, std::uint64_t frame)
        {
            const std::uint32_t ring = static_cast<std::uint32_t>(frame % kRing);
            std::uint32_t* tbl = g_skin.tableMapped[ring];
            soak::CpuScope cpuSkin(soak::kCpuSkin);  // 0.5.208
            SkinClock clock(frame);  // 0.101.2
            if (g_skinBounds.frame[ring] && g_skinBounds.mapped[ring] && FrameDone(g_skinBounds.frame[ring])) {  // 0.5.208: bounds of frame - kRing
                const std::uint64_t f = g_skinBounds.frame[ring];
                const std::uint32_t stamp = static_cast<std::uint32_t>(f + 1);
                const std::uint8_t* bank = g_skinBounds.mapped[ring] + (stamp & 1u) * kSkinBank;
                // 0.5.245: per character, the lowest point of its copy (all its parts) relative to its origin, logged every
                // 600 frames for the nearest 8: if the copy floats above where the game puts its feet, its shadow starts away
                // from them (owner: "feet and shadows still don't meet" after the 0.5.242/0.5.243 contact rays).
                static std::uint64_t s_feetLog = 0;
                const bool feetLog = frame - s_feetLog >= 600;
                std::unordered_map<std::uint32_t, std::pair<float, float>> feet;  // instance -> (lowest z, distance)
                std::unique_lock guardLock(g_guardLock);  // 0.5.281
                for (std::uint32_t s = 0; s < kSkinSlotsMax; ++s) {
                    if (g_skinBounds.inst[ring][s] == ~0u) continue;
                    std::int32_t e[8];
                    std::memcpy(e, bank + s * 32, 32);
                    if (static_cast<std::uint32_t>(e[0]) != stamp) continue;
                    if (e[7] == 0 && (e[1] > e[4] || e[2] > e[5] || e[3] > e[6])) continue;  // frozen (hidden body): no vertices counted
                    const float ext[3] = { (static_cast<float>(e[4]) - e[1]) / 100.0f, (static_cast<float>(e[5]) - e[2]) / 100.0f, (static_cast<float>(e[6]) - e[3]) / 100.0f };
                    const std::uint32_t nonFinite = static_cast<std::uint32_t>(e[7]) & 0xFFFFu, pulled = static_cast<std::uint32_t>(e[7]) >> 16;
                    // 0.5.215: learn the copy's usual box from frames that look normal (finite, not far bigger than usual)
                    {
                        GuardBox& gb = g_guardBoxes[(std::uint64_t(g_skinBounds.inst[ring][s]) << 32) | g_skinBounds.gkey[ring][s]];
                        const float size = (std::max)({ ext[0], ext[1], ext[2] });
                        float typ = 0.0f;
                        for (int a = 0; a < 3; ++a) typ = (std::max)(typ, gb.mx[a] - gb.mn[a]);
                        const bool normal = nonFinite == 0 && (gb.n < 20 || size <= (std::max)(typ * 1.8f, typ + 1.5f));
                        if (normal && e[1] <= e[4]) {
                            const float k = gb.n == 0 ? 1.0f : (gb.n < 20 ? 0.3f : 0.05f);
                            for (int a = 0; a < 3; ++a) {
                                gb.mn[a] += (e[1 + a] / 100.0f - gb.mn[a]) * k;
                                gb.mx[a] += (e[4 + a] / 100.0f - gb.mx[a]) * k;
                            }
                            ++gb.n;
                        }
                        // 0.5.275: the copy's normal size for the exploded-copy check (CullStretched, GuardMinX). The largest span of
                        // its good frames: collapsed frames (small) don't pull it down, as they did to the 0.5.215 box. Frames the GPU
                        // left out, or with broken positions, don't count; once learned, a frame far over it doesn't either.
                        {
                            std::int32_t bnd[8];
                            std::memcpy(bnd, bank + 2 * kSkinBank + s * 32, 32);
                            const bool leftOut = static_cast<std::uint32_t>(bnd[0]) == stamp && bnd[7] != 0;  // 1 caught, 2 held
                            if (leftOut && (bnd[7] & 0xFF) == 1) {
                                // 0.80.2: count episodes, not frames. This answer is kRing (5) frames old, so one bad moment was
                                // caught 5 times before the hold started, past kCatchesOut: 22 copies out until the next load in a
                                // peaceful crowd (Astral Lounge, 2026-12-26). A new episode = the last hold had run out.
                                if (!gb.lastDrop || f > gb.lastDrop + kDropHold) {
                                    const bool out = ++gb.catches == kCatchesOut;
                                    if (out) ++g_copiesBanned;
                                    static std::uint32_t s_lines = 0;
                                    if (s_lines < 80) {
                                        ++s_lines;
                                        static constexpr const char* kWhy[] = { "cloud", "jumped", "random positions", "over its normal size",
                                            "away from where it sits", "below the feet", "over its bind-pose size" };
                                        std::string why;
                                        for (int i = 0; i < 7; ++i)
                                            if (bnd[7] & (0x200 << i)) why += (why.empty() ? "" : ", ") + std::string(kWhy[i]);
                                        REX::INFO("Starlight: [guard] frame {}: instance {} mesh {} ({:.1f} m away) caught: {}; box {:.1f} x {:.1f} x {:.1f} m, "
                                                  "lowest point {:.1f} m, episode {}{}", f, g_skinBounds.inst[ring][s], g_skinBounds.mesh[ring][s],
                                            g_skinBounds.dist[ring][s], why, ext[0], ext[1], ext[2], e[3] / 100.0f, gb.catches,
                                            out ? ": out until the next load" : "");
                                    }
                                }
                                gb.lastDrop = f;
                            }
                            if (!leftOut && nonFinite == 0 && e[1] <= e[4] && size > 0.0f) {
                                if (gb.nHi < kGuardLearn) { gb.hi = (std::max)(gb.hi, size); ++gb.nHi; }
                                else if (size <= gb.hi * 1.5f + 0.5f) gb.hi = (std::max)(gb.hi * 0.998f, size);
                                // 0.5.280: where its parts sit. Learned from frames inside the not-yet-learned column (as the GPU
                                // tests it), then grown only by frames within 0.5 m of the box, so a piece drifting away can't
                                // drag the box along with it.
                                const float pmn[3] = { e[1] / 100.0f, e[2] / 100.0f, e[3] / 100.0f }, pmx[3] = { e[4] / 100.0f, e[5] / 100.0f, e[6] / 100.0f };
                                const bool bindOk = static_cast<std::uint32_t>(bnd[0]) == stamp && bnd[1] <= bnd[4];
                                const float rest = bindOk ? (std::max)({ bnd[4] - bnd[1], bnd[5] - bnd[2], bnd[6] - bnd[3] }) / 100.0f : 0.0f;
                                const bool inColumn = rest > 2.5f || ((std::max)({ std::fabs(pmn[0]), std::fabs(pmx[0]), std::fabs(pmn[1]), std::fabs(pmx[1]) }) <= 3.0f &&
                                                                      pmn[2] >= -1.5f && pmx[2] <= 5.0f);
                                if (gb.nP < kGuardLearn) {
                                    if (inColumn) {
                                        for (int a = 0; a < 3; ++a) {
                                            gb.pmn[a] = gb.nP == 0 ? pmn[a] : (std::min)(gb.pmn[a], pmn[a]);
                                            gb.pmx[a] = gb.nP == 0 ? pmx[a] : (std::max)(gb.pmx[a], pmx[a]);
                                        }
                                        ++gb.nP;
                                    }
                                } else {
                                    bool nearBox = true;
                                    for (int a = 0; a < 3; ++a) nearBox = nearBox && pmn[a] >= gb.pmn[a] - 0.5f && pmx[a] <= gb.pmx[a] + 0.5f;
                                    if (nearBox)
                                        for (int a = 0; a < 3; ++a) { gb.pmn[a] = (std::min)(gb.pmn[a], pmn[a]); gb.pmx[a] = (std::max)(gb.pmx[a], pmx[a]); }
                                }
                            }
                        }
                        gb.last = f;
                        g_guardPulled += pulled;
                        if (pulled) ++g_guardFrames;
                    }
                    if (soak::Enabled() && soak::GetSettings().characterSizes)
                    {
                        // 0.5.272: the bind-pose bounds bank of the same frame; dword 7 = 1 when CullStretched left the copy out
                        std::int32_t bnd[8];
                        std::memcpy(bnd, bank + 2 * kSkinBank + s * 32, 32);
                        const bool bindOk = static_cast<std::uint32_t>(bnd[0]) == stamp && bnd[1] <= bnd[4];
                        const float rest = bindOk ? (std::max)({ bnd[4] - bnd[1], bnd[5] - bnd[2], bnd[6] - bnd[3] }) / 100.0f : -1.0f;
                        if (bindOk && bnd[7] != 0) ++g_copiesDropped;
                        if (static_cast<std::uint32_t>(bnd[0]) == stamp && (bnd[7] == 4 || bnd[7] == 8)) {  // 0.76.2
                            static std::uint64_t held = 0, lost = 0, last = 0;
                            ++(bnd[7] == 4 ? held : lost);
                            if (const auto now = GetTickCount64(); now - last > 5000) {
                                last = now;
                                REX::INFO("Starlight: [charshadow] empty source mesh: last pose kept {} time(s), nothing to keep {} "
                                          "(copy-frames since start)", held, lost);
                            }
                        }
                        soak::NoteCharacterBounds(f, g_skinBounds.inst[ring][s], g_skinBounds.mesh[ring][s], s, g_skinBounds.dist[ring][s],
                            ext, static_cast<std::uint32_t>(e[7]), bindOk && bnd[7] != 0, rest, g_skinBounds.gkey[ring][s]);
                    }
                    if (feetLog && e[1] <= e[4]) {
                        auto [it, added] = feet.try_emplace(g_skinBounds.inst[ring][s], e[3] / 100.0f, g_skinBounds.dist[ring][s]);
                        if (!added) it->second.first = (std::min)(it->second.first, e[3] / 100.0f);
                    }
                }
                if (VerboseLog() && feetLog && !feet.empty()) {  // 0.46.8: verbose log only
                    s_feetLog = frame;
                    std::vector<std::pair<std::uint32_t, std::pair<float, float>>> v(feet.begin(), feet.end());
                    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second.second < b.second.second; });
                    std::string line;
                    for (std::size_t i = 0; i < v.size() && i < 8; ++i)
                        line += std::format(" | inst {} at {:.1f} m: lowest point {:+.3f}", v[i].first, v[i].second.second, v[i].second.first);
                    REX::INFO("Starlight: [chars] copies' lowest point relative to their origin (object units; ~0 = feet at the origin){}", line);
                }
                g_skinBounds.frame[ring] = 0;
                if (g_guardBoxes.size() > 8192)  // characters not seen for a minute
                    std::erase_if(g_guardBoxes, [frame](const auto& kv) { return kv.second.last + 3600 < frame; });
                guardLock.unlock();
                if (frame - g_guardLastLog >= 600 && g_guardPulled) {
                    g_guardLastLog = frame;
                    REX::INFO("Starlight: [chars] shadow copy guard: {} vertices pulled back in / stretched triangles dropped in {} copy-frames so far; "
                              "{} exploded copy-frames left out; {} copies caught {}+ times, out until the next load", g_guardPulled, g_guardFrames, g_copiesDropped,
                              g_copiesBanned, kCatchesOut);
                }
            }
            for (auto& s : g_skin.slots) s.builtThisFrame = false;
            // 0.5.53: log the probe copy once the GPU is surely done with it
            if (g_skinDump.pendingFrame && frame >= g_skinDump.pendingFrame + kRing + 3 && g_skinDump.readback) {
                g_skinDump.pendingFrame = 0;
                void* m = nullptr;
                const D3D12_RANGE rr{ 0, static_cast<SIZE_T>(kSkinStateBytes) };
                if (SUCCEEDED(g_skinDump.readback->Map(0, &rr, &m)) && m) {
                    const auto* d = static_cast<const std::uint8_t*>(m);
                    std::uint32_t lastMove;
                    std::memcpy(&lastMove, d + kSkinLastMove, 4);
                    REX::INFO("Starlight: [skin] probe: {} skinned copies in the RT scene (last pose change at frame {})",
                        g_skinDump.rows.size(), lastMove);
                    std::vector<SkinDumpRow> rows = g_skinDump.rows;
                    std::sort(rows.begin(), rows.end(), [](const SkinDumpRow& a, const SkinDumpRow& b) { return a.dist < b.dist; });
                    for (const auto& r : rows) {
                        std::uint32_t st[5];
                        std::memcpy(st, d + r.slot * 32, 20);
                        const auto* w = reinterpret_cast<const std::uint32_t*>(d + kSkinRecords + r.slot * 176);
                        std::string ins, lod;
                        for (int i = 0; i < 24; ++i) ins += std::format(" {:08x}", w[i]);
                        for (int i = 24; i < 44; ++i) lod += std::format(" {:08x}", w[i]);
                        REX::INFO("Starlight: [skin]   instance {} mesh {} verts {} tris {} dist {:.2f} | frozen-while-others-moved {}{}",
                            r.instance, r.mesh, r.verts, r.tris, r.dist, st[3], st[4] == r.instance ? "" : " (state of another instance)");
                        REX::INFO("Starlight: [skin]     inst{}", ins);
                        REX::INFO("Starlight: [skin]     lod {}", lod);
                    }
                    const D3D12_RANGE none{ 0, 0 };
                    g_skinDump.readback->Unmap(0, &none);
                }
            }
            const std::uint32_t slotCount = (std::min)(static_cast<std::uint32_t>((std::max)(g_settings.skinSlots, 0)), kSkinSlotsMax);
            auto writeTable = [&] {
                for (std::uint32_t i = 0; i < kSkinSlotsMax; ++i) {
                    const auto& s = g_skin.slots[i];
                    const bool use = i < slotCount && s.builtThisFrame && s.blas;
                    tbl[i] = use ? s.instance : ~0u;
                    const std::uint64_t va = use ? s.blas->GetGPUVirtualAddress() : 0;
                    std::memcpy(reinterpret_cast<std::uint8_t*>(tbl) + kSkinAddrOffset + i * 8, &va, 8);
                }
            };
            if (!tbl) return;
            if (slotCount == 0 || g_settings.skinRadius <= 0.0f || SceneLoading()) {
                writeTable();
                return;
            }
            BufferView inst{}, lods{}, pool{}, tr{};
            if (!LookupGpuTable(table, kTableInstances, inst) || !LookupGpuTable(table, kTableLods, lods) ||
                !LookupGpuTable(table, 7, pool) || !pool.raw || !LookupGpuTable(table, 9, tr) || tr.stride != 48 || !meshes.resource) {
                writeTable();
                return;
            }
            const std::uint32_t meshCount = static_cast<std::uint32_t>(meshes.sizeBytes / kMeshStride);

            clock.Lap(SkinClock::kReadBack);
            // Candidates recorded kRing frames ago (instance, mesh, distance), nearest first.
            // 0.6.54: dist is the slot rank (distance, divided by half size / 2 m for skinned props over 2 m: BuildInstances);
            // real is the true distance, for the log.
            struct Cand { std::uint32_t instance, mesh; float dist, real; std::uint32_t icount, first, vcount, seen; };
            std::vector<Cand> cands;
            if (g_skin.frames >= kRing && g_skin.candsMapped[ring]) {
                const std::uint32_t* c = g_skin.candsMapped[ring];
                const std::uint32_t n = (std::min)(c[0], kSkinCandidates);
                cands.reserve(n);
                for (std::uint32_t i = 0; i < n; ++i) {
                    const std::uint32_t* e = c + 4 + i * 8;
                    float d, r;
                    std::memcpy(&d, &e[2], 4);
                    std::memcpy(&r, &e[3], 4);
                    cands.push_back({ e[0], e[1], d, r, e[4], e[5], e[6], e[7] });
                }
                std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.dist < b.dist; });
            }

            // 0.62.7: the shape comes with the candidate (BuildInstances read it in the same frame as the mesh number). Reading
            // the mesh table now, kRing frames later, could return another part's: its copy flickered (SkinVertices).
            auto geometry = [&](const Cand& c, SkinSlot& s) {
                const std::uint32_t icount = c.icount, first = c.first, vcount = c.vcount;
                if (c.mesh >= meshCount || !icount || icount % 3 || !vcount || vcount > 65536) return false;
                if ((std::uint64_t(first) + icount) * 2 > pool.sizeBytes) return false;
                s.mesh = c.mesh;
                s.icount = icount;
                s.firstIndex = first;
                s.vcount = vcount;
                return true;
            };

            // Keep slots whose instance is still a candidate; give free (or stale) slots to the nearest new ones.
            g_charStats.maxCands = (std::max)(g_charStats.maxCands, static_cast<std::uint32_t>(cands.size()));
            std::uint32_t over = 0;
            float overNearest = 0.0f;
            // 0.6.30: every candidate that holds a slot keeps it (refreshed below), and a newcomer with no free slot takes the
            // slot of the farthest holder only if that one is much farther (over 1.5 x + 5 m). Before, the loop stopped at the
            // first candidate without a slot, so farther holders were never refreshed, went stale after 30 frames and were
            // handed to someone else: 119 handovers in 600 frames with 542 characters nearby (0.6.29 soak), each one a
            // character shadow vanishing and another appearing.
            float slotDist[kSkinSlotsMax];
            for (std::uint32_t i = 0; i < slotCount; ++i) slotDist[i] = -1.0f;  // -1: its instance is not a candidate this frame
            // 0.48.15: who holds which slot, looked up once instead of walking all 256 slots for every candidate
            std::unordered_map<std::uint32_t, std::uint32_t> slotOf;
            slotOf.reserve(kSkinSlotsMax * 2);
            for (std::uint32_t i = 0; i < slotCount; ++i)
                if (g_skin.slots[i].instance != ~0u) slotOf.emplace(g_skin.slots[i].instance, i);
            const auto holder = [&](std::uint32_t instance) -> SkinSlot* {
                const auto it = slotOf.find(instance);
                return it != slotOf.end() && g_skin.slots[it->second].instance == instance ? &g_skin.slots[it->second] : nullptr;
            };
            for (const auto& c : cands)
                if (const SkinSlot* s = holder(c.instance)) slotDist[s - g_skin.slots] = c.dist;
            // 0.99.4 (P88; 0.99.3 only in a test): with every slot held by people within about 8 m, someone right in front of the
            // player could not take one (the holder had to be over 1.5 x + 5 m away). Now 1.25 x + 1 m.
            for (const auto& c : cands) {
                SkinSlot* hit = nullptr;
                std::uint32_t prevInst = ~0u;  // 0.5.185
                bool fresh = false;
                hit = holder(c.instance);
                if (!hit) {
                    for (std::uint32_t i = 0; i < slotCount; ++i) {
                        auto& s = g_skin.slots[i];
                        if (s.instance == ~0u || (slotDist[i] < 0.0f && s.lastSeen + kSkinStaleFrames < frame)) {
                            prevInst = s.instance; fresh = true; hit = &s; hit->instance = ~0u; slotDist[i] = c.dist; break;
                        }
                    }
                }
                if (!hit) {
                    std::uint32_t farSlot = ~0u;
                    for (std::uint32_t i = 0; i < slotCount; ++i)
                        if (slotDist[i] > c.dist * 1.25f + 1.0f && (farSlot == ~0u || slotDist[i] > slotDist[farSlot])) farSlot = i;
                    if (farSlot != ~0u) {
                        auto& s = g_skin.slots[farSlot];
                        prevInst = s.instance; fresh = true; hit = &s; hit->instance = ~0u; slotDist[farSlot] = c.dist;
                    }
                }
                if (!hit) {  // all slots busy with instances not much farther
                    if (c.dist >= 1.0e5f) continue;  // 0.64.6: a copy no ray meets (BuildInstances) is not missed
                    if (!over) overNearest = c.dist;
                    ++over;
                    continue;
                }
                const std::uint32_t oldMesh = hit->mesh, oldVerts = hit->vcount, oldIndices = hit->icount;
                const std::uint32_t slotIdx = static_cast<std::uint32_t>(hit - g_skin.slots);
                if (!geometry(c, *hit)) {
                    ++g_charStats.badMesh;
                    soak::CharEvent(soak::kCharBad, c.real);  // 0.5.205; 0.5.207: + distance
                    NoteChar(frame, std::format("instance {} (mesh {}, {:.1f} m): unusable mesh record, no shadow copy{}", c.instance, c.mesh, c.real,
                        fresh ? "" : std::format(" (slot {} lost it)", slotIdx)));
                    hit->instance = ~0u;
                    continue;
                }
                if (fresh) {
                    ++clock.fresh;
                    if (prevInst != ~0u) {
                        ++g_charStats.handovers;
                        soak::CharEvent(soak::kCharHandover, c.real, c.instance, 0, hit->mesh);  // 0.5.205; 0.5.207: + distance; 0.5.210: + who
                        NoteChar(frame, std::format("slot {}: instance {} (mesh {}, {} verts, {:.1f} m) takes over from instance {} (gone for {} frames, or much farther: 0.6.30)",
                            slotIdx, c.instance, hit->mesh, hit->vcount, c.real, prevInst, kSkinStaleFrames));
                    } else {
                        ++g_charStats.gains;
                        soak::CharEvent(soak::kCharGain, c.real, c.instance, 0, hit->mesh);  // 0.5.205; 0.5.207: + distance; 0.5.210: + who
                        NoteChar(frame, std::format("slot {}: instance {} (mesh {}, {} verts, {:.1f} m) gets a shadow copy", slotIdx, c.instance,
                            hit->mesh, hit->vcount, c.real));
                    }
                } else if (oldMesh != hit->mesh && (oldVerts != hit->vcount || oldIndices != hit->icount)) {  // 0.62.6: a new number for the same shape is not a change
                    ++g_charStats.meshChanges;
                    soak::CharEvent(soak::kCharMesh, c.real, c.instance, oldMesh, hit->mesh);  // 0.5.205; 0.5.207: + distance; 0.5.210: + who
                    NoteChar(frame, std::format("slot {}: instance {} mesh {} -> {} ({} verts, {:.1f} m)", slotIdx, c.instance, oldMesh, hit->mesh,
                        hit->vcount, c.real));
                }
                hit->instance = c.instance;
                slotOf[c.instance] = slotIdx;
                hit->lastSeen = frame;
                hit->dist = c.real;
            }
            if (over) ++g_charStats.overCapFrames;
            if (static std::uint64_t s_nearLog = 0; rt::CharDarkOn() && frame - s_nearLog >= 180) {  // 0.99.3: who is close, and has a copy?
                s_nearLog = frame;
                std::vector<const Cand*> close;
                std::uint32_t behind = 0;
                for (const auto& c : cands) {
                    if (c.seen >> 20 & 1u) ++behind;
                    if ((c.seen & 0xFFFFu) < 250u) close.push_back(&c);
                }
                std::sort(close.begin(), close.end(), [](const Cand* a, const Cand* b) { return (a->seen & 0xFFFFu) < (b->seen & 0xFFFFu); });
                std::string line;
                for (std::size_t i = 0; i < close.size() && i < 40; ++i) {
                    const std::uint32_t v = close[i]->seen;
                    line += std::format(" {:.2f}{}{}{}{}{}", (v & 0xFFFFu) / 100.0f, v >> 17 & 1u ? "o" : v >> 16 & 1u ? "w" : "", v >> 18 & 1u ? "d" : "",
                        v >> 19 & 1u ? "" : "t", v >> 20 & 1u ? "b" : "", holder(close[i]->instance) ? "+" : "-");
                }
                REX::INFO("Starlight: [chardark] parts near: {}, slots {}, without {}, sorted behind everyone {}; within 2.5 m sideways of the camera {} "
                          "(metres; o = own body, w = was own body before 0.99.3, d = drawn, t = tilted, b = behind everyone, + has a copy, - none):{}",
                    cands.size(), slotCount, over, behind, close.size(), line);
            }
            if (over != g_charLastOver) {  // 0.5.185: only when the number changes
                NoteChar(frame, over ? std::format("{} character(s) beyond the {} slots get no shadow copy (nearest {:.1f} m)", over, slotCount, overNearest)
                                     : std::string("every nearby character has a shadow copy again"));
                g_charLastOver = over;
            }

            clock.Lap(SkinClock::kChoose);
            // Size buffers for the active slots.
            std::uint64_t scratchTotal = 0;
            std::vector<SkinSlot*> active;
            std::uint32_t skipped = 0;  // 0.48.0: far copies left as they are this frame
            const bool farSkip = g_farCharSkip.load();
            for (std::uint32_t i = 0; i < slotCount; ++i) {
                auto& s = g_skin.slots[i];
                if (s.instance == ~0u) continue;
                if (s.lastSeen + kSkinStaleFrames < frame) {
                    ++g_charStats.drops;
                    soak::CharEvent(soak::kCharDrop, -1.0f);  // 0.5.205; 0.5.207
                    NoteChar(frame, std::format("slot {}: drops instance {} (mesh {}): not near for {} frames", i, s.instance, s.mesh, kSkinStaleFrames));
                    s.instance = ~0u;
                    continue;
                }
                if (farSkip && s.dist > kFarCharDist && s.blas && s.builtVa == s.blas->GetGPUVirtualAddress() && s.builtInstance == s.instance &&
                    s.builtMesh == s.mesh && s.builtVcount == s.vcount && s.builtIcount == s.icount && s.builtFirst == s.firstIndex &&
                    frame - s.builtFrame < kFarEvery && (frame + i) % kFarEvery != 0) {
                    s.builtThisFrame = true;  // stays in the table with last update's BLAS
                    ++skipped;
                    ++g_farSkipped;
                    continue;
                }
                const std::uint64_t vbNeed = std::uint64_t(s.vcount) * 12;
                if (vbNeed > s.vbBytes) {
                    clock.Lap(SkinClock::kSizes);
                    MakeCharBuffer(device5, frame, s.vb, s.vbAt, (vbNeed + 65535) & ~65535ull, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, clock);
                    s.builtInstance = ~0u;  // 0.62.10: a new buffer holds no pose yet
                    s.vbBytes = s.vb ? ((vbNeed + 65535) & ~65535ull) : 0;
                    clock.Made(SkinClock::kVertexBuf, s.vbBytes);
                }
                const std::uint64_t ibNeed = std::uint64_t(s.icount) * 4;
                if (ibNeed > s.ibBytes) {
                    clock.Lap(SkinClock::kSizes);
                    MakeCharBuffer(device5, frame, s.ib, s.ibAt, (ibNeed + 65535) & ~65535ull, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, clock);
                    s.ibBytes = s.ib ? ((ibNeed + 65535) & ~65535ull) : 0;
                    clock.Made(SkinClock::kIndexBuf, s.ibBytes);
                }
                D3D12_RAYTRACING_GEOMETRY_DESC geom{};
                geom.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
                geom.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
                geom.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
                geom.Triangles.VertexCount = s.vcount;
                geom.Triangles.VertexBuffer.StrideInBytes = 12;
                geom.Triangles.IndexFormat = DXGI_FORMAT_R32_UINT;
                geom.Triangles.IndexCount = s.icount;
                D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in{};
                in.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
                in.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
                in.NumDescs = 1;
                in.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
                in.pGeometryDescs = &geom;
                D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
                device5->GetRaytracingAccelerationStructurePrebuildInfo(&in, &info);
                {   // 0.81.0 (P72): room for a build that allows updates and for the update, whether or not refit is on now
                    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO up{};
                    in.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE;
                    device5->GetRaytracingAccelerationStructurePrebuildInfo(&in, &up);
                    info.ResultDataMaxSizeInBytes = (std::max)(info.ResultDataMaxSizeInBytes, up.ResultDataMaxSizeInBytes);
                    info.ScratchDataSizeInBytes = (std::max)({ info.ScratchDataSizeInBytes, up.ScratchDataSizeInBytes, up.UpdateScratchDataSizeInBytes });
                }
                if (info.ResultDataMaxSizeInBytes > s.blasBytes) {
                    clock.Lap(SkinClock::kSizes);
                    const std::uint64_t sz = (info.ResultDataMaxSizeInBytes + 65535) & ~65535ull;
                    MakeCharBuffer(device5, frame, s.blas, s.blasAt, sz, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, clock);
                    s.builtVa = 0;  // 0.101.3: an address can come back, and this one holds nothing yet
                    s.blasBytes = s.blas ? sz : 0;
                    clock.Made(SkinClock::kStructBuf, s.blasBytes);
                }
                if (!s.vb || !s.ib || !s.blas) {
                    ++g_charStats.allocFails;
                    soak::CharEvent(soak::kCharAlloc, -1.0f);  // 0.5.205; 0.5.207
                    NoteChar(frame, std::format("slot {}: instance {}: buffer allocation failed ({} verts), no shadow copy this frame", i, s.instance, s.vcount));
                    continue;
                }
                s.scratchBytes = (info.ScratchDataSizeInBytes + 255) & ~255ull;
                s.scratchOffset = scratchTotal;
                scratchTotal += s.scratchBytes;
                active.push_back(&s);
            }
            clock.Lap(SkinClock::kSizes);
            clock.copies = static_cast<std::uint32_t>(active.size());
            if (scratchTotal > g_skin.scratchBytes) {
                if (g_skin.scratch) g_graveyard.emplace_back(frame, std::move(g_skin.scratch));
                const std::uint64_t sz = (std::max<std::uint64_t>)((scratchTotal + (1ull << 20) - 1) & ~((1ull << 20) - 1), 4ull << 20);
                g_skin.scratch = CreateGpuBuffer(device5, sz, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                g_skin.scratchBytes = g_skin.scratch ? sz : 0;
                clock.Made(SkinClock::kScratchBuf, g_skin.scratchBytes);
            }
            g_charStats.maxActive = (std::max)(g_charStats.maxActive, static_cast<std::uint32_t>(active.size()));
            soak::CharsNow(static_cast<std::uint32_t>(cands.size()), static_cast<std::uint32_t>(active.size() + skipped), slotCount, over);  // 0.5.205
            if (frame % 600 == 0) {  // 0.5.185
                const auto& st = g_charStats;
                if (st.gains || st.handovers || st.drops || st.meshChanges || st.badMesh || st.allocFails || st.overCapFrames)
                    REX::INFO("Starlight: [chars] last 600 frames: {} new shadow copies, {} handed to another character, {} dropped, {} mesh changes, "
                              "{} unusable meshes, {} allocation failures, {} frame(s) with characters over the {} slots; up to {} nearby, {} copies",
                        st.gains, st.handovers, st.drops, st.meshChanges, st.badMesh, st.allocFails, st.overCapFrames, slotCount, st.maxCands, st.maxActive);
                g_charStats = {};
                if (g_farSkipped || g_farUpdated)  // 0.48.0
                    REX::INFO("Starlight: [chars] far copies (over {:.0f} m), last 600 frames: {} updated, {} left as they were", kFarCharDist,
                        g_farUpdated, g_farSkipped);
                g_farSkipped = g_farUpdated = 0;
                static std::uint64_t s_refits = 0;  // 0.81.2: proof that refit runs in play, not only in the benchmark
                if (const std::uint64_t r = g_refitCount.load(); r != s_refits) {
                    s_refits = r;
                    REX::INFO("Starlight: [refit] since start: {} refits, {} full builds; full while on because: first {}, schedule {}, guard {}",
                        r, g_fullCharBuilds.load(), g_refitWhy[kWhyFirst].load(), g_refitWhy[kWhySchedule].load(), g_refitWhy[kWhyGuard].load());
                }
            }
            if (g_charMarkRequested.exchange(false)) {  // 0.5.185: Alt+Numpad . (mark)
                const auto now = std::chrono::steady_clock::now();
                std::lock_guard lock(g_charLock);
                std::uint32_t n = 0;
                for (const auto& e : g_charEvents) if (now - e.at <= std::chrono::seconds(8)) ++n;
                REX::INFO("Starlight: [mark] character events in the last 8 s: {} (frame {}, {} nearby, {} shadow copies)", n, frame, cands.size(), active.size());
                soak::Line("MARK", std::format("character slot events in the last 8 s: {} (frame {}, {} nearby, {} shadow copies)", n, frame, cands.size(), active.size()));
                for (const auto& e : g_charEvents) {
                    if (now - e.at > std::chrono::seconds(8)) continue;
                    REX::INFO("Starlight: [mark]   {:.1f} s ago (frame {}): {}",
                        std::chrono::duration<float>(now - e.at).count(), e.frame, e.text);
                    soak::Line("MARK", std::format("  chars {:.1f} s ago (frame {}): {}", std::chrono::duration<float>(now - e.at).count(), e.frame, e.text));
                }
                for (const auto* s : active) {
                    float d = -1.0f;
                    for (const auto& c : cands) if (c.instance == s->instance) { d = c.real; break; }
                    REX::INFO("Starlight: [mark]   now: slot {} instance {} mesh {} ({} verts) {}", static_cast<std::uint32_t>(s - g_skin.slots),
                        s->instance, s->mesh, s->vcount, d >= 0.0f ? std::format("{:.1f} m", d) : std::string("(not a candidate this frame)"));
                }
            }
            if (active.empty() || !g_skin.scratch) {
                writeTable();
                return;
            }

            // 0.5.53: probe: the skinning pass copies each active copy's instance record (96 B) and LOD record (80 B) to
            // SlotState (the records are in GPU-only memory); read back a few frames later and logged with the slot list.
            bool dumpNow = false;
            if (g_skinDump.pendingFrame == 0 && g_skinDumpRequested.exchange(false)) {
                if (!g_skinDump.readback) {
                    D3D12_HEAP_PROPERTIES rb{ D3D12_HEAP_TYPE_READBACK };
                    D3D12_RESOURCE_DESC rd{};
                    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
                    rd.Width = kSkinStateBytes;
                    rd.Height = rd.DepthOrArraySize = rd.MipLevels = 1;
                    rd.SampleDesc.Count = 1;
                    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                    device5->CreateCommittedResource(&rb, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                        IID_PPV_ARGS(&g_skinDump.readback));
                }
                if (g_skinDump.readback) {
                    dumpNow = true;
                    g_skinDump.pendingFrame = frame;
                    g_skinDump.rows.clear();
                    for (auto* s : active) {
                        float dist = -1.0f;
                        for (const auto& c : cands) if (c.instance == s->instance) { dist = c.real; break; }
                        g_skinDump.rows.push_back({ static_cast<std::uint32_t>(s - g_skin.slots), s->instance, s->mesh, s->vcount, s->icount / 3, dist });
                    }
                }
            }
            clock.Lap(SkinClock::kFinish);  // the logs and probes above
            if (std::exchange(g_charPlaced, false)) {  // 0.101.3: new buffers may lie where a retired one was
                D3D12_RESOURCE_BARRIER ab{};
                ab.Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING;  // null, null: any placed resource
                list4->ResourceBarrier(1, &ab);
            }
            // Skin, then build every active slot's BLAS (each with its own scratch range).
            list4->SetComputeRootSignature(g_skin.rootSig.Get());
            list4->SetPipelineState(g_skin.pso.Get());
            list4->SetComputeRootShaderResourceView(1, inst.gpuva);
            list4->SetComputeRootShaderResourceView(2, lods.gpuva);
            list4->SetComputeRootShaderResourceView(3, meshes.gpuva);
            list4->SetComputeRootShaderResourceView(4, tr.gpuva);
            list4->SetComputeRootShaderResourceView(5, pool.gpuva);
            const UINT transformCount = static_cast<UINT>(tr.sizeBytes / 48);
            list4->SetComputeRootUnorderedAccessView(8, g_skin.slotState->GetGPUVirtualAddress());  // 0.5.50
            list4->SetComputeRootConstantBufferView(9, perScene);
            // 0.48.0: a copy that sat out a frame or more has old bounds in this frame's bank; without a reset the
            // exploded-copy checks (CullStretched) would not run for it. Dump bit 1 = reset only.
            bool anyReset = false;
            for (auto* s : active) {
                if (s->builtInstance != s->instance || frame - s->builtFrame == 1) continue;
                const UINT slot = static_cast<UINT>(s - g_skin.slots);
                UINT c[16] = { s->instance, s->mesh, s->vcount, transformCount, s->icount, s->firstIndex, slot,
                               static_cast<UINT>(frame + 1), 2u | (meshCount << 8) };
                list4->SetComputeRoot32BitConstants(0, 16, c, 0);
                list4->SetComputeRootUnorderedAccessView(6, s->vb->GetGPUVirtualAddress());
                list4->SetComputeRootUnorderedAccessView(7, s->ib->GetGPUVirtualAddress());
                list4->Dispatch(1, 1, 1);
                anyReset = true;
            }
            if (anyReset) {
                D3D12_RESOURCE_BARRIER ub{};
                ub.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
                list4->ResourceBarrier(1, &ub);
            }
            // 0.81.0 (P72): refit this copy, or build it in full? Only the same mesh in the same buffers can be refitted.
            const std::uint32_t refitEvery = static_cast<std::uint32_t>((std::max)(g_settings.refitEvery, 0));
            for (auto* s : active) {
                s->refitNow = false;
                if (!refitEvery) continue;
                // 0.81.1: a copy the guard caught is built in full until a while after its hold: a tree built from collapsed
                // vertices would be useless to refit.
                const auto gb = g_guardBoxes.find((std::uint64_t(s->instance) << 32) | GuardKey(s->vcount, s->icount));
                const bool caught = gb != g_guardBoxes.end() && gb->second.lastDrop &&
                                    (frame <= gb->second.lastDrop + kDropHold + 16 || gb->second.catches >= kCatchesOut);
                // 0.81.1: the game gives the same shape new mesh numbers, so those no longer force a build (the indices are
                // kept from the full build, and the same vertex and index counts mean the same shape).
                if (s->builtInstance == s->instance && s->refittable) {
                    if (s->builtMesh != s->mesh) ++g_refitWhy[kWhyMeshNo];
                    if (s->builtFirst != s->firstIndex) ++g_refitWhy[kWhyIndexStart];
                }
                const int why = !s->refittable ? kWhyFirst
                    : s->builtInstance != s->instance ? kWhyOther
                    : s->builtVcount != s->vcount || s->builtIcount != s->icount ? kWhyShape
                    : s->builtVa != s->blas->GetGPUVirtualAddress() ? kWhyBuffer
                    : frame - s->builtFrame > 8 ? kWhyGap
                    : caught ? kWhyGuard
                    : s->refits + 1 >= refitEvery ? kWhySchedule : -1;
                if (why < 0) s->refitNow = true;
                else ++g_refitWhy[why];
            }
            for (auto* s : active) {
                const UINT slot = static_cast<UINT>(s - g_skin.slots);
                const bool isFar = farSkip && s->dist > kFarCharDist;
                UINT c[16] = { s->instance, s->mesh, s->vcount, transformCount, s->icount, s->firstIndex, slot,
                               static_cast<UINT>(frame + 1), (dumpNow ? 1u : 0u) | (isFar ? 4u : 0u) | (rt::PlayerReflectRaw() >= 2 ? 8u : 0u) |  // 0.62.9: 8 = never collapse an unmoving body
                    (rt::PlayerReflectRaw() == 3 && s->builtInstance == s->instance && s->builtVcount == s->vcount ? 16u : 0u) |  // 0.62.10: 16 = may hold its pose
                    (meshCount << 8) };  // 0.5.51: frame never 0; 0.5.53: dump; 0.48.0: far
                // 0.76.2: 32 = the buffer holds this copy's pose (kept if the source mesh reads empty)
                const bool holdsPose = s->builtInstance == s->instance && s->builtVcount == s->vcount && s->builtMesh == s->mesh;
                if (holdsPose) c[8] |= 32u;
                if (s->refitNow) c[8] |= 64u;  // 0.81.0: keep the indices
                if (g_settings.skinGuard) c[9] = 1u;  // 0.5.215; 0.5.217: the shader takes the box from the mesh's bind-pose size
                if (g_settings.skinGuard) GuardConstants(s->instance, GuardKey(s->vcount, s->icount), frame, c);  // 0.5.275/0.5.276
                list4->SetComputeRoot32BitConstants(0, 16, c, 0);
                list4->SetComputeRootUnorderedAccessView(6, s->vb->GetGPUVirtualAddress());
                list4->SetComputeRootUnorderedAccessView(7, s->ib->GetGPUVirtualAddress());
                rt::DredMark(list4, L"SFRT Blas skin #3");
                list4->Dispatch(((std::max)(s->vcount, s->icount) + 63) / 64, 1, 1);
            }
            // 0.5.270: stretched-triangle guard (CullStretched), after every slot's skinning: robot parts in a firefight
            // exploded into room-sized triangles and every RT pass slowed down 10-20x (see the shader).
            if (g_settings.skinGuard && g_skin.psoCull && !active.empty()) {
                D3D12_RESOURCE_BARRIER ub{};
                ub.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;  // all UAV writes above (positions, indices, slot state)
                list4->ResourceBarrier(1, &ub);
                list4->SetPipelineState(g_skin.psoCull.Get());
                for (auto* s : active) {
                    const UINT slot = static_cast<UINT>(s - g_skin.slots);
                    UINT c[16] = { s->instance, s->mesh, s->vcount, transformCount, s->icount, s->firstIndex, slot,
                                   static_cast<UINT>(frame + 1), meshCount << 8, 1u };
                    if (s->builtInstance == s->instance && s->builtVcount == s->vcount && s->builtMesh == s->mesh) c[8] |= 32u;  // 0.76.2
                    GuardConstants(s->instance, GuardKey(s->vcount, s->icount), frame, c);  // 0.5.275/0.5.276: learned normal size, hold
                    if (refitEvery) c[8] |= 128u;  // 0.81.1: move vertices, leave the indices alone
                    list4->SetComputeRoot32BitConstants(0, 16, c, 0);
                    list4->SetComputeRootUnorderedAccessView(6, s->vb->GetGPUVirtualAddress());
                    list4->SetComputeRootUnorderedAccessView(7, s->ib->GetGPUVirtualAddress());
                    rt::DredMark(list4, L"SFRT Blas skin cull #3b");
                    list4->Dispatch((s->icount / 3 + 63) / 64, 1, 1);
                }
                list4->ResourceBarrier(1, &ub);
            }
            if (dumpNow) {  // 0.5.53
                D3D12_RESOURCE_BARRIER sb{};
                sb.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                sb.Transition = { g_skin.slotState.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                    D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE };
                list4->ResourceBarrier(1, &sb);
                list4->CopyBufferRegion(g_skinDump.readback.Get(), 0, g_skin.slotState.Get(), 0, kSkinStateBytes);
                std::swap(sb.Transition.StateBefore, sb.Transition.StateAfter);
                list4->ResourceBarrier(1, &sb);
            }
            std::vector<D3D12_RESOURCE_BARRIER> bar(active.size() * 2);
            for (std::size_t i = 0; i < bar.size(); ++i) {
                bar[i] = {};
                bar[i].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                bar[i].Transition = { (i & 1 ? active[i / 2]->ib : active[i / 2]->vb).Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                    D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE };
            }
            list4->ResourceBarrier(static_cast<UINT>(bar.size()), bar.data());
            timer::Stamp(list4, timer::kSceneSkinned);  // 0.69.0
            clock.Lap(SkinClock::kRecordSkin);
            for (auto* s : active) {
                D3D12_RAYTRACING_GEOMETRY_DESC geom{};
                geom.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
                geom.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
                geom.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
                geom.Triangles.VertexCount = s->vcount;
                geom.Triangles.VertexBuffer = { s->vb->GetGPUVirtualAddress(), 12 };
                geom.Triangles.IndexFormat = DXGI_FORMAT_R32_UINT;
                geom.Triangles.IndexCount = s->icount;
                geom.Triangles.IndexBuffer = s->ib->GetGPUVirtualAddress();
                D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC b{};
                b.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
                b.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
                b.Inputs.NumDescs = 1;
                b.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
                b.Inputs.pGeometryDescs = &geom;
                b.DestAccelerationStructureData = s->blas->GetGPUVirtualAddress();
                b.ScratchAccelerationStructureData = g_skin.scratch->GetGPUVirtualAddress() + s->scratchOffset;
                if (refitEvery) {  // 0.81.0 (P72)
                    b.Inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE;
                    if (s->refitNow) {
                        b.Inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
                        b.SourceAccelerationStructureData = b.DestAccelerationStructureData;  // in place
                    }
                }
                if (s->refitNow) {
                    ++s->refits;
                    ++g_refitCount;
                } else {
                    // a copy's first build starts its count at its slot number, so the full rebuilds don't all land on one frame
                    s->refits = refitEvery && !s->refittable ? static_cast<std::uint32_t>(s - g_skin.slots) % refitEvery : 0u;
                    ++g_fullCharBuilds;
                }
                s->refittable = refitEvery != 0;
                rt::DredMark(list4, L"SFRT Blas AS build #4");
                list4->BuildRaytracingAccelerationStructure(&b, 0, nullptr);
                s->builtThisFrame = true;
                s->builtInstance = s->instance;
                s->builtMesh = s->mesh;
                s->builtVcount = s->vcount;
                s->builtIcount = s->icount;
                s->builtFirst = s->firstIndex;
                s->builtFrame = frame;
                s->builtVa = s->blas->GetGPUVirtualAddress();
                if (s->dist > kFarCharDist) ++g_farUpdated;
                ++g_skin.built;
            }
            for (auto& b : bar) std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
            list4->ResourceBarrier(static_cast<UINT>(bar.size()), bar.data());
            clock.Lap(SkinClock::kRecordBuild);
            if ((g_settings.skinGuard || (soak::Enabled() && soak::GetSettings().characterSizes)) && !g_skinBounds.failed) {  // 0.5.208; 0.5.215: + guard
                if (!g_skinBounds.rb[ring]) {
                    D3D12_HEAP_PROPERTIES hp{ D3D12_HEAP_TYPE_READBACK };
                    D3D12_RESOURCE_DESC rd{};
                    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
                    rd.Width = 4 * kSkinBank;  // 0.5.272: + bind-pose bounds banks
                    rd.Height = rd.DepthOrArraySize = rd.MipLevels = 1;
                    rd.SampleDesc.Count = 1;
                    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                    void* m = nullptr;
                    if (FAILED(device5->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                            IID_PPV_ARGS(&g_skinBounds.rb[ring]))) || FAILED(g_skinBounds.rb[ring]->Map(0, nullptr, &m)) || !m) {
                        g_skinBounds.rb[ring].Reset();
                        g_skinBounds.failed = true;
                    } else {
                        g_skinBounds.mapped[ring] = static_cast<const std::uint8_t*>(m);
                    }
                }
                if (g_skinBounds.rb[ring]) {
                    D3D12_RESOURCE_BARRIER sb{};
                    sb.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                    sb.Transition = { g_skin.slotState.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                        D3D12_RESOURCE_STATE_COPY_SOURCE };
                    list4->ResourceBarrier(1, &sb);
                    list4->CopyBufferRegion(g_skinBounds.rb[ring].Get(), 0, g_skin.slotState.Get(), kSkinBoundsOff, 4 * kSkinBank);
                    std::swap(sb.Transition.StateBefore, sb.Transition.StateAfter);
                    list4->ResourceBarrier(1, &sb);
                    for (std::uint32_t s = 0; s < kSkinSlotsMax; ++s) g_skinBounds.inst[ring][s] = ~0u;
                    for (const auto* s : active) {
                        const std::uint32_t si = static_cast<std::uint32_t>(s - g_skin.slots);
                        if (si >= kSkinSlotsMax) continue;
                        g_skinBounds.inst[ring][si] = s->instance;
                        g_skinBounds.mesh[ring][si] = s->mesh;
                        g_skinBounds.gkey[ring][si] = GuardKey(s->vcount, s->icount);
                        float d = -1.0f;
                        for (const auto& c : cands) if (c.instance == s->instance) { d = c.real; break; }
                        g_skinBounds.dist[ring][si] = d;
                    }
                    g_skinBounds.frame[ring] = frame;
                }
            }
            writeTable();
            if (frame - g_skin.lastLog >= 600) {
                g_skin.lastLog = frame;
                REX::INFO("Starlight: skinned characters: {} candidates within {} units, {} in the RT scene, {} skinned BLAS builds so far",
                    cands.size(), g_settings.skinRadius, active.size(), g_skin.built);
            }
        }

        bool CreateInstancePipeline(ID3D12Device* device)
        {
            D3D12_ROOT_PARAMETER p[17]{};
            p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            p[0].Constants = { 0, 0, 20 };  // 0.5.100: + MinAngle; 0.5.126: + UseSolidBits; 0.5.134: + UsePhantomBits
            for (UINT i = 0; i < 4; ++i) {
                p[1 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
                p[1 + i].Descriptor = { i, 0 };
            }
            p[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
            p[5].Descriptor = { 0, 0 };
            p[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;  // t4 materials (0.1.23)
            p[6].Descriptor = { 4, 0 };
            p[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;  // t5 vegetation materials (0.1.23)
            p[7].Descriptor = { 5, 0 };
            p[8].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;  // u1 active-instance counter (0.2.2)
            p[8].Descriptor = { 1, 0 };
            p[9].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;  // b1 PerSceneConstants (0.2.3)
            p[9].Descriptor = { 1, 0 };
            p[10].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;  // t6 skin slot table (0.2.32)
            p[10].Descriptor = { 6, 0 };
            p[11].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;  // u2 skinned candidates (0.2.32)
            p[11].Descriptor = { 2, 0 };
            p[12].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;  // u3 drawn-solid bits (0.5.126)
            p[12].Descriptor = { 3, 0 };
            p[13].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;  // u4 phantom bits (0.5.134)
            p[13].Descriptor = { 4, 0 };
            p[14].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;  // u5 last LOD entries per record (0.5.183)
            p[14].Descriptor = { 5, 0 };
            p[15].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;  // u6 what each record held outdoors (0.37.20)
            p[15].Descriptor = { 6, 0 };
            p[16].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;  // t7 the game's instance bounds (0.37.24)
            p[16].Descriptor = { 7, 0 };
            for (auto& q : p) q.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
            const D3D12_ROOT_SIGNATURE_DESC desc{ 17, p, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE };
            ComPtr<ID3DBlob> blob, error;
            if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error)) ||
                FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g_tlas.rootSig)))) {
                REX::WARN("Starlight: TLAS instance root signature failed");
                return false;
            }
            D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
            pd.pRootSignature = g_tlas.rootSig.Get();
            pd.CS = { g_BuildInstancesCS, sizeof(g_BuildInstancesCS) };
            if (FAILED(device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&g_tlas.pso)))) {
                REX::WARN("Starlight: TLAS instance pipeline failed");
                return false;
            }
            // 0.2.2: active-instance counter and its read-back ring.
            g_tlas.counter = CreateGpuBuffer(device, kCounterAllocBytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);  // 0.5.66: + near dump
            D3D12_HEAP_PROPERTIES rb{ D3D12_HEAP_TYPE_READBACK };
            D3D12_RESOURCE_DESC rd{};
            rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            rd.Width = kListReadback + kListBytes;  // 0.5.183: + detail-swap counts at 256; 0.5.205: + soak journal at 512; 0.33.0: + suspect list
            rd.Height = rd.DepthOrArraySize = rd.MipLevels = 1;
            rd.SampleDesc.Count = 1;
            rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            for (std::uint32_t i = 0; i < kRing; ++i) {
                void* m = nullptr;
                if (FAILED(device->CreateCommittedResource(&rb, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                        IID_PPV_ARGS(&g_tlas.counterReadback[i]))) ||
                    FAILED(g_tlas.counterReadback[i]->Map(0, nullptr, &m)) || !m) {
                    REX::WARN("Starlight: TLAS counter read-back failed");
                    return false;
                }
                g_tlas.counterMapped[i] = static_cast<const std::uint32_t*>(m);
            }
            return g_tlas.counter != nullptr;
        }

        bool EnsureAddressRing(ID3D12Device* device, std::uint32_t meshes, std::uint64_t frame)
        {
            if (meshes <= g_tlas.addrCapacity) return true;
            const std::uint32_t cap = (meshes + 4095) & ~4095u;
            D3D12_HEAP_PROPERTIES heap{ D3D12_HEAP_TYPE_UPLOAD };
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width = std::uint64_t(cap) * 8;
            desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            // 0.48.12 (audit S7): make the whole new ring first; on any failure the old one stays as it was.
            ComPtr<ID3D12Resource> fresh[kRing];
            std::uint64_t* mapped[kRing]{};
            for (std::uint32_t i = 0; i < kRing; ++i) {
                if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ,
                        nullptr, IID_PPV_ARGS(&fresh[i])))) {
                    return false;
                }
                const D3D12_RANGE none{ 0, 0 };
                void* p = nullptr;
                if (FAILED(fresh[i]->Map(0, &none, &p))) return false;  // stays mapped (upload heap)
                mapped[i] = static_cast<std::uint64_t*>(p);
            }
            for (std::uint32_t i = 0; i < kRing; ++i) {
                if (g_tlas.addrRing[i]) g_graveyard.emplace_back(frame, std::move(g_tlas.addrRing[i]));
                g_tlas.addrRing[i] = std::move(fresh[i]);
                g_tlas.addrMapped[i] = mapped[i];
            }
            g_tlas.addrCapacity = cap;
            return true;
        }

        std::atomic<bool> g_fastTlas{ false }, g_benchFastTlas{ false };  // 0.71.0 (P71)

        bool EnsureTlasBuffers(ID3D12Device5* device5, std::uint32_t instances, std::uint64_t frame)
        {
            if (instances <= g_tlas.capacity && g_tlas.result) return true;
            const std::uint32_t requested = instances;  // 0.5.124: logged
            // 0.2.30: grow geometrically (x1.5, in 16384-instance steps). During a load the requested count rose 1024 at a
            // time, so the ~110 MB of TLAS buffers were reallocated several times a second while each old set stayed alive
            // for kGraveyardFrames: close to 1 GB in flight right before both load hangs (0.2.22, 0.2.29).
            {
                // 0.5.5: first allocation is already 131072 instances (~60 MB), above the 98304 a Neon load asks for, so the
                // TLAS buffers are no longer swapped in the middle of a load.
                // 0.5.124: 262144 (about 120 MB). Both 0.5.122/0.5.123 Frame Generation hangs came 4-5 s after the TLAS
                // buffers grew 131072 -> 196608 in play (one when a menu opened, one 11 s after a menu closed): the active
                // count plus 25% headroom crossed 131072. Allocating enough up front keeps that swap out of play.
                // 0.44.5: 393216 (about 156 MB). Ebbside's load asks for 310272 instances (244907 active; a normal scene is ~62000),
                // which grew the buffers 262144 -> 393216 in the middle of the load, and the GPU hung in "SFRT Blas tlas" a moment
                // later (21:57:08 -> 21:57:11, the same as 2026-12-14 try 2). Allocating that much up front keeps the swap out of the load.
                constexpr std::uint64_t kFirstTlasCapacity = 393216;
                const std::uint64_t grown = (std::max<std::uint64_t>)((std::max<std::uint64_t>)(instances, std::uint64_t(g_tlas.capacity) * 3 / 2),
                    g_tlas.capacity ? 0 : kFirstTlasCapacity);
                const std::uint64_t cap = (std::max<std::uint64_t>)(static_cast<std::uint64_t>((std::max)(g_settings.tlasMaxInstances, 1024)), instances);
                instances = static_cast<std::uint32_t>((std::min)((grown + 16383) & ~16383ull, cap));
            }
            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs{};
            inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
            inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
            inputs.NumDescs = instances;
            inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
            device5->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
            {   // 0.71.0: the buffers must fit either build flag, so the switch never needs new ones
                inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
                D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO fast{};
                device5->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &fast);
                info.ResultDataMaxSizeInBytes = (std::max)(info.ResultDataMaxSizeInBytes, fast.ResultDataMaxSizeInBytes);
                info.ScratchDataSizeInBytes = (std::max)(info.ScratchDataSizeInBytes, fast.ScratchDataSizeInBytes);
            }
            // 0.3.7: a reallocation soon after a load means the scene is still filling in: keep the effects paused a bit longer.
            if (frame < g_quietUntil.load() + 300) {
                const std::uint64_t until = frame + WaitFrames(90, 1.0f, 30);  // 0.5.103: was 90 frames
                if (until > g_quietUntil.load()) g_quietUntil = until;
            }
            // 0.48.12 (audit S7): make all three before retiring the old ones.
            auto descs = CreateGpuBuffer(device5, std::uint64_t(instances) * sizeof(D3D12_RAYTRACING_INSTANCE_DESC), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            auto result = CreateGpuBuffer(device5, info.ResultDataMaxSizeInBytes, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
            auto scratch = CreateGpuBuffer(device5, info.ScratchDataSizeInBytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            if (!descs || !result || !scratch) {
                REX::WARN("Starlight: TLAS buffer allocation failed ({} instances)", instances);
                g_tlasAddress = 0;  // the old structure is not rebuilt this frame, so nothing may trace it
                return false;
            }
            ComPtr<ID3D12Resource>* old[] = { &g_tlas.descs, &g_tlas.result, &g_tlas.scratch };
            for (auto* r : old) {
                if (*r) g_graveyard.emplace_back(frame, std::move(*r));
            }
            g_tlas.descs = std::move(descs);
            g_tlas.result = std::move(result);
            g_tlas.scratch = std::move(scratch);
            g_tlas.capacity = instances;
            g_tlas.resultBytes = info.ResultDataMaxSizeInBytes;
            g_tlas.scratchBytes = info.ScratchDataSizeInBytes;
            REX::INFO("Starlight: TLAS buffers for {} instances: result {:.1f} MB, scratch {:.1f} MB, descriptors {:.1f} MB (asked for {}, "
                      "{} active at the last count, frame {})", instances, info.ResultDataMaxSizeInBytes / 1048576.0,
                info.ScratchDataSizeInBytes / 1048576.0, instances * 64 / 1048576.0, requested, g_tlas.activeCount, frame);
            return true;
        }

        // 0.64.0: records the distance pass once after a load, and sorts the queue when its result is back.
        bool NearStep(ID3D12Device5* device5, ID3D12GraphicsCommandList4* list4, D3D12_GPU_DESCRIPTOR_HANDLE table,
            const BufferView& meshes, D3D12_GPU_VIRTUAL_ADDRESS perScene, std::uint64_t frame)
        {
            if (g_near == Near::Ordered) {
                // 0.64.1: meshes queued after the sort went to the back, behind every far one, and held ray tracing until the
                // whole queue was built (11 of 13 loads on 0.64.0). Keep everything that isn't far ahead of the far ones.
                const auto isNear = [](std::uint32_t mi) { return !(mi < g_isFar.size() && g_isFar[mi]); };
                std::stable_partition(g_queue.begin(), g_queue.end(), isNear);
                if (!g_nearDone && Backlog() < 200) {
                    g_nearDone = true;
                    REX::INFO("Starlight: [load] near first: near meshes built {} frames after the screen ({} far builds left, {} records "
                              "settling)", frame - g_afterLoadFrom, g_queue.size() - Backlog(), g_scanStats.settling);
                }
                if (!g_afterLoad && g_farHoldUntil && GetTickCount64() >= g_farHoldUntil) {  // 0.64.4
                    g_farHoldUntil = 0;
                    REX::INFO("Starlight: [load] near first: building the far meshes now ({} left)", g_queue.size() - Backlog());
                }
                if (!g_afterLoad && Backlog() == g_queue.size()) {  // no far mesh left in the queue
                    REX::INFO("Starlight: [load] near first: far meshes built, {} frames after the screen", frame - g_afterLoadFrom);
                    g_near = Near::Off;
                    g_isFar.clear();
                }
                return false;
            }
            if (g_near == Near::Reading) {
                if (frame < g_nearRecorded + 3 || !FrameDone(g_nearRecorded)) return false;
                void* mapped = nullptr;
                const D3D12_RANGE range{ 0, std::size_t(g_nearMeshes) * 4 };
                if (FAILED(g_nearRead->Map(0, &range, &mapped)) || !mapped) { g_near = Near::Off; return false; }
                std::vector<float> dist(g_nearMeshes);
                std::size_t used = 0;
                for (std::uint32_t i = 0; i < g_nearMeshes; ++i) {
                    float d = 0.0f;
                    std::memcpy(&d, static_cast<const std::uint32_t*>(mapped) + i, 4);
                    const bool has = static_cast<const std::uint32_t*>(mapped)[i] != ~0u && std::isfinite(d);
                    dist[i] = has ? d : 1.0e9f;  // no record uses it: last
                    used += has;
                }
                const D3D12_RANGE none{ 0, 0 };
                g_nearRead->Unmap(0, &none);
                const auto of = [&](std::uint32_t mi) { return mi < dist.size() ? dist[mi] : 1.0e9f; };
                std::size_t nearCount = 0;
                for (const auto mi : g_queue) nearCount += of(mi) <= kNearMetres;
                if (nearCount < 50) {  // a failed read or a camera that isn't in the scene yet: keep the old order and wait for all
                    REX::INFO("Starlight: [load] near first: not used ({} of {} queued meshes within {:.0f} m, {} meshes in use)",
                        nearCount, g_queue.size(), kNearMetres, used);
                    g_near = Near::Off;
                    return false;
                }
                std::stable_sort(g_queue.begin(), g_queue.end(), [&](std::uint32_t a, std::uint32_t b) { return of(a) < of(b); });
                g_isFar.assign(dist.size(), false);
                for (const auto mi : g_queue)
                    if (mi < dist.size() && dist[mi] > kNearMetres) g_isFar[mi] = true;
                g_near = Near::Ordered;
                g_nearDone = false;
                REX::INFO("Starlight: [load] near first: {} of {} queued meshes within {:.0f} m built first ({} meshes in use; sorted {} frames "
                          "after the screen)", nearCount, g_queue.size(), kNearMetres, used, frame - g_afterLoadFrom);
                return false;
            }
            if (g_near != Near::Wanted || frame < g_afterLoadFrom + kNearDelayFrames) return false;
            BufferView inst{}, lods{}, bounds{};
            const std::uint32_t meshCount = static_cast<std::uint32_t>(meshes.sizeBytes / kMeshStride);
            if (!perScene || !meshCount || !LookupGpuTable(table, kTableInstances, inst) || !LookupGpuTable(table, kTableLods, lods) ||
                inst.stride != 96 || lods.stride != 20) {
                if (frame > g_afterLoadFrom + 120) {
                    g_near = Near::Off;
                    REX::INFO("Starlight: [load] near first: not used (no camera or record table)");
                }
                return false;
            }
            if (!g_tlas.pso && !g_tlas.pipelineFailed) g_tlas.pipelineFailed = !CreateInstancePipeline(device5);
            if (!g_tlas.pso) { g_near = Near::Off; return false; }
            if (meshCount > g_nearCapacity) {
                const std::uint32_t cap = (meshCount + 16383) & ~16383u;
                auto buf = CreateGpuBuffer(device5, std::uint64_t(cap) * 4, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                D3D12_HEAP_PROPERTIES hp{ D3D12_HEAP_TYPE_READBACK };
                D3D12_RESOURCE_DESC bd{};
                bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
                bd.Width = std::uint64_t(cap) * 4;
                bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
                bd.SampleDesc.Count = 1;
                bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                ComPtr<ID3D12Resource> read;
                if (!buf || FAILED(device5->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                        IID_PPV_ARGS(&read)))) {
                    g_near = Near::Off;
                    return false;
                }
                if (g_nearBuf) g_graveyard.emplace_back(frame, std::move(g_nearBuf));
                if (g_nearRead) g_graveyard.emplace_back(frame, std::move(g_nearRead));
                g_nearBuf = std::move(buf);
                g_nearRead = std::move(read);
                g_nearCapacity = cap;
            }
            const std::uint32_t records = static_cast<std::uint32_t>(inst.sizeBytes / 96);
            UINT consts[20]{ records, records, static_cast<UINT>(lods.sizeBytes / 20), meshCount };
            consts[6] = RigidLod1() ? 4u : 0u;
            consts[8] = 3;
            const bool haveBounds = LookupGpuTable(table, 3, bounds) && bounds.resource && bounds.stride == 32 && bounds.sizeBytes / 32 >= records;
            if (haveBounds) consts[6] |= 0x2000u;
            const D3D12_GPU_VIRTUAL_ADDRESS spare = g_tlas.counter->GetGPUVirtualAddress();  // never read or written by passes 3 and 4
            list4->SetComputeRootSignature(g_tlas.rootSig.Get());
            list4->SetPipelineState(g_tlas.pso.Get());
            list4->SetComputeRoot32BitConstants(0, 20, consts, 0);
            list4->SetComputeRootShaderResourceView(1, inst.gpuva);
            list4->SetComputeRootShaderResourceView(2, lods.gpuva);
            list4->SetComputeRootShaderResourceView(3, meshes.gpuva);
            list4->SetComputeRootShaderResourceView(4, inst.gpuva);
            list4->SetComputeRootUnorderedAccessView(5, g_nearBuf->GetGPUVirtualAddress());
            list4->SetComputeRootShaderResourceView(6, lods.gpuva);
            list4->SetComputeRootShaderResourceView(7, lods.gpuva);
            list4->SetComputeRootUnorderedAccessView(8, spare);
            list4->SetComputeRootConstantBufferView(9, perScene);
            list4->SetComputeRootShaderResourceView(10, lods.gpuva);
            for (UINT k = 11; k <= 15; ++k) list4->SetComputeRootUnorderedAccessView(k, spare);
            list4->SetComputeRootShaderResourceView(16, haveBounds ? bounds.gpuva : inst.gpuva);
            rt::DredMark(list4, L"SFRT Blas near clear");
            list4->Dispatch((meshCount + 63) / 64, 1, 1);
            D3D12_RESOURCE_BARRIER uav{};
            uav.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            uav.UAV.pResource = g_nearBuf.Get();
            list4->ResourceBarrier(1, &uav);
            consts[8] = 4;
            list4->SetComputeRoot32BitConstants(0, 1, &consts[8], 8);
            rt::DredMark(list4, L"SFRT Blas near distances");
            list4->Dispatch((records + 63) / 64, 1, 1);
            D3D12_RESOURCE_BARRIER b{};
            b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition = { g_nearBuf.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                D3D12_RESOURCE_STATE_COPY_SOURCE };
            list4->ResourceBarrier(1, &b);
            list4->CopyBufferRegion(g_nearRead.Get(), 0, g_nearBuf.Get(), 0, std::uint64_t(meshCount) * 4);
            std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
            list4->ResourceBarrier(1, &b);
            g_nearMeshes = meshCount;
            g_nearRecorded = frame;
            g_near = Near::Reading;
            return true;
        }

        // 0.115.1: the hang in "SFRT Blas tlas #6" has come back on several PCs, and nothing said what that build was given.
        // Kept for the last few builds and printed after a device removal: a buffer that moved or grew just before shows here.
        struct SceneBuild {
            std::uint64_t frame = 0, inst = 0, lods = 0, meshes = 0, materials = 0, veg = 0, bounds = 0;
            std::uint32_t scan = 0, limit = 0, meshCount = 0, capacity = 0, active = 0, table = 0;
        };
        std::array<SceneBuild, 8> g_sceneBuilds{};
        std::uint64_t g_sceneBuildCount = 0;
        std::mutex g_sceneBuildLock;

        // Records: BLAS address table, instance-descriptor dispatch, TLAS build. Caller restores compute state.
        bool BuildTlas(ID3D12Device5* device5, ID3D12GraphicsCommandList4* list4, D3D12_GPU_DESCRIPTOR_HANDLE table,
            const BufferView& meshes, D3D12_GPU_VIRTUAL_ADDRESS perScene, std::uint64_t frame)
        {
            BufferView inst{}, lods{};
            if (!LookupGpuTable(table, kTableInstances, inst) || !LookupGpuTable(table, kTableLods, lods) ||
                inst.stride != 96 || lods.stride != 20) {
                return false;
            }
            if (!g_tlas.pso && !g_tlas.pipelineFailed) {
                g_tlas.pipelineFailed = !CreateInstancePipeline(device5);
            }
            if (!g_tlas.pso) return false;

            const std::uint32_t meshCount = static_cast<std::uint32_t>(meshes.sizeBytes / kMeshStride);
            const std::uint32_t records = static_cast<std::uint32_t>(inst.sizeBytes / 96);
            const std::uint32_t instances = (std::min)(records, static_cast<std::uint32_t>((std::max)(g_settings.tlasMaxInstances, 1024)));
            // 0.2.3: NumDescs from the active count read back kRing frames ago (+25% and 4096 headroom); the TLAS
            // buffers are sized for that, not for the scan range, and grow when the count does.
            const std::uint32_t slot = static_cast<std::uint32_t>(frame % kRing);
            if (g_tlas.countFrames >= kRing && g_tlas.counterMapped[slot]) {
                g_tlas.activeCount = g_tlas.counterMapped[slot][0];
                g_bigCount = g_tlas.counterMapped[slot][48];  // 0.34.3
                g_bigMin = g_tlas.counterMapped[slot][49];
                g_bigMax = g_tlas.counterMapped[slot][50];
                {  // 0.37.26: what the camera check left out: low half one by one, high half by run
                    static std::uint32_t s_said = 0;
                    static ULONGLONG s_saidMs = 0;
                    const std::uint32_t left = g_tlas.counterMapped[slot][51];
                    if (left != s_said && GetTickCount64() - s_saidMs > 2000) {
                        s_said = left;
                        s_saidMs = GetTickCount64();
                        REX::INFO("Starlight: [leftovers] camera check: {} object(s) left out one by one, {} with their whole run ({} in the scene)",
                            left & 0xFFFFu, left >> 16, g_tlas.counterMapped[slot][0]);
                    }
                }
                g_listCount = g_tlas.counterMapped[slot][kListReadback / 4];  // 0.37.2
                g_tlas.glassCount = g_tlas.counterMapped[slot][1];  // 0.2.44
                g_tlas.playerCount = g_tlas.counterMapped[slot][2];  // 0.2.67
                g_tlas.sizeCulled = g_tlas.counterMapped[slot][3];   // 0.5.100
                for (int b = 0; b < 11; ++b) g_tlas.breakdown[b] = g_tlas.counterMapped[slot][5 + b];  // 0.5.101
                {  // 0.5.227: meshes wanted near the camera with no BLAS (fast lane)
                    const std::uint32_t* w = g_tlas.counterMapped[slot] + kWantReadback / 4;
                    const std::uint32_t wn = (std::min)(w[0], kWantMax);
                    if (g_wanted.size() > 4 * kWantMax) g_wanted.clear();  // not consumed (frames skipped): keep it bounded
                    g_wanted.insert(g_wanted.end(), w + 1, w + 1 + wn);
                }
                if (!g_tlas.listWhy[slot].empty()) {  // 0.33.0
                    LogSuspects(g_tlas.counterMapped[slot] + kListReadback / 4, g_tlas.listWhy[slot]);
                    g_tlas.listWhy[slot].clear();
                }
                g_tlas.dupMesh = g_tlas.counterMapped[slot][16];   // 0.5.102
                g_tlas.dupPlace = g_tlas.counterMapped[slot][17];
                {  // 0.107.4
                    static std::uint32_t s_standIns = 0, s_standInLines = 0;
                    const std::uint32_t n = g_tlas.counterMapped[slot][18];
                    if (n > s_standIns && s_standInLines < 100) {
                        ++s_standInLines;
                        REX::INFO("Starlight: [standin] frame {}: big stand-in object(s) the game doesn't draw left out at once: {} (since start {}, last record {})",
                            frame - kRing, n - s_standIns, n, g_tlas.counterMapped[slot][19]);
                    }
                    s_standIns = n;
                }
                if (soak::Enabled()) {  // 0.5.205: scene counts and the scene journal of frame - kRing
                    soak::SceneStats st;
                    st.instances = g_tlas.activeCount;
                    st.near50 = g_tlas.breakdown[0];
                    st.mid200 = g_tlas.breakdown[1];
                    st.sizeCulled = g_tlas.sizeCulled;
                    st.glass = g_tlas.glassCount;
                    st.characters = g_tlas.breakdown[10];
                    if (frame % 60 == 0) {
                        std::uint64_t live = 0;
                        for (const auto& e : g_entries) live += e.built;
                        g_tlas.blasLive = live;
                    }
                    st.blasLive = g_tlas.blasLive;
                    st.blasBytes = g_totalBytes;
                    st.blasBuiltTotal = g_built;
                    st.blasFailedTotal = g_failed;
                    st.blasQueued = g_queue.size();
                    soak::NoteScene(st);
                    if (g_tlas.journal[slot]) {
                        const std::uint32_t* j = g_tlas.counterMapped[slot] + 128;
                        const std::uint32_t n = kJournalMax;  // 0.5.210: fixed slots; empty ones have kind 0 (skipped below)
                        static std::uint32_t s_headerLogs = 0;  // 0.5.208: the 0.5.207 runs listed no entries though the totals counted
                        if ((j[1] | j[2] | j[3] | j[4] | j[5]) && s_headerLogs < 3 && false) {  // 0.5.210: off (the list no longer uses a count)
                            ++s_headerLogs;
                            soak::Line("DEBUG", std::format("journal header of frame {}: word 0 {}, joined {}, left {}, mesh {}, mask {}, group {}, word 6 {:#x}, listed (word 7) {}; "
                                "first entry {} {} {:#x} {} {} {:#x} {:#x}", frame - kRing, j[0], j[1], j[2], j[3], j[4], j[5], j[6], j[7],
                                j[8], j[9], j[10], j[11], j[12], j[13], j[14]));
                        }
                        std::uint32_t totals[soak::kChangeKinds]{};
                        for (std::uint32_t k = 1; k < soak::kChangeKinds; ++k) totals[k] = j[k];
                        std::vector<soak::Change> changes;
                        changes.reserve(n);
                        for (std::uint32_t i = 0; i < n; ++i) {
                            const std::uint32_t* e = j + 8 + i * 12;
                            if (e[1] == 0 || e[1] >= soak::kChangeKinds) continue;  // empty slot
                            soak::Change& c = changes.emplace_back();
                            c.record = e[0];
                            c.kind = e[1];
                            c.family = e[2] & 0x1F;
                            c.material = (e[2] >> 13) & 0x7FFF;
                            c.oldMesh = e[3];
                            c.newMesh = e[4];
                            c.oldMask = e[5] & 0xFF;
                            c.oldGroup = (e[5] >> 8) & 0xFF;
                            c.prevWhy = (e[5] >> 16) & 0xFF;
                            c.newMask = e[6] & 0xFF;
                            c.newGroup = (e[6] >> 8) & 0xFF;
                            c.why = (e[6] >> 16) & 0xFF;
                            std::memcpy(&c.dist, &e[7], 4);
                            std::memcpy(&c.radius, &e[8], 4);
                            std::memcpy(c.rel, &e[9], 12);
                        }
                        soak::NoteChanges(frame - kRing, changes.data(), static_cast<std::uint32_t>(changes.size()), totals);
                    }
                }
                // 0.5.171 diagnostic (RT03): per-frame scene counts once RT is live, whenever they change (300 lines at
                // most), tagged with the frame they were counted in, to line up with the [mask] samples.
                // 0.5.172: the watched record (the probe's last sun blocker), logged on every change, 400 lines at most.
                if (g_watchRecord.load()) {
                    static std::uint32_t watchLogs = 0;
                    static std::uint32_t lastWatch[16]{};
                    std::uint32_t w[16];
                    std::memcpy(w, g_tlas.counterMapped[slot] + 32, sizeof(w));
                    const std::uint32_t wSlot = w[13];
                    w[13] = 0;  // 0.5.175: the slot changes every frame (GPU packing order); not a change worth a line
                    if (watchLogs < 400 && std::memcmp(w, lastWatch, sizeof(lastWatch)) != 0) {
                        ++watchLogs;
                        std::memcpy(lastWatch, w, sizeof(lastWatch));
                        w[13] = wSlot;
                        float k = 0, tx = 0, ty = 0, tz = 0, sc = 0;
                        std::memcpy(&k, &w[6], 4);
                        std::memcpy(&tx, &w[8], 4);
                        std::memcpy(&ty, &w[9], 4);
                        std::memcpy(&tz, &w[10], 4);
                        std::memcpy(&sc, &w[11], 4);
                        REX::INFO("Starlight: [watch] frame {}: record {} {}: {}, mesh {}, hit group {}, BLAS {:#x}, size {:.1f}, flags {:#x}, "
                                  "at ({:.1f}, {:.1f}, {:.1f}) scale {:.3f}; {}",
                            frame - kRing, g_watchRecord.load() - 1, w[0] ? "seen" : "NOT SEEN", w[1] ? "accepted" : "REJECTED", w[2], w[3],
                            (std::uint64_t(w[5]) << 32) | w[4], k, w[7], tx, ty, tz, sc,
                            w[15] ? std::format("in the scene, mask {:#x}, slot {}", w[12], w[13]) : std::string("not written to the scene"));
                    }
                }
                // 0.5.183: detail-swap census, summed over 600 frames once RT is live; one line per 600 frames, families with
                // any swaps only.
                if (VerboseLog() && RtFadeIn() >= 1.0f) {  // 0.5.201: the census runs only with bVerboseLog
                    const std::uint32_t* sw = g_tlas.counterMapped[slot] + 64;
                    for (int z = 0; z < 48; ++z) g_tlas.lodSwaps[z] += sw[z];
                    if (++g_tlas.lodSwapFrames >= 600) {
                        std::string line;
                        for (int f = 0; f < 16; ++f) {
                            const auto d = g_tlas.lodSwaps[f], u = g_tlas.lodSwaps[16 + f], r = g_tlas.lodSwaps[32 + f];
                            if (d | u | r) line += std::format(" | family {}: {} down, {} up, {} reloaded", f, d, u, r);
                        }
                        REX::INFO("Starlight: [lodswap] last 600 frames, objects within 150 m{}", line.empty() ? std::string(": none") : line);
                        std::memset(g_tlas.lodSwaps, 0, sizeof(g_tlas.lodSwaps));
                        g_tlas.lodSwapFrames = 0;
                    }
                }
                static std::uint32_t logged = 0, lastActive = 0, lastNear = 0, lastSmall = 0;
                const std::uint32_t nearCount = g_tlas.breakdown[0];
                if (logged < 300 && VerboseLog() && RtFadeIn() >= 1.0f &&
                    (g_tlas.activeCount != lastActive || nearCount != lastNear || g_tlas.sizeCulled != lastSmall)) {
                    ++logged;
                    REX::INFO("Starlight: [scene] frame {}: {} instances ({} within 50 m, {} at 50-200 m), {} left out as too small, {} glass",
                        frame - kRing, g_tlas.activeCount, nearCount, g_tlas.breakdown[1], g_tlas.sizeCulled, g_tlas.glassCount);
                    lastActive = g_tlas.activeCount;
                    lastNear = nearCount;
                    lastSmall = g_tlas.sizeCulled;
                }
            }
            std::uint32_t limit = (std::min)(instances, 65536u);
            if (g_tlas.countFrames >= kRing) {
                const std::uint64_t want = std::uint64_t(g_tlas.activeCount) + g_tlas.activeCount / 4 + 4096;
                limit = static_cast<std::uint32_t>((std::min<std::uint64_t>)(instances, (want + 1023) & ~1023ull));
            }
            // 0.5.201: diagnostics (duplicate hashing, the detail-swap census) only with bVerboseLog (audit M3). A census buffer
            // that can't be allocated switches the census off; it never stops the TLAS.
            const bool diag = VerboseLog();
            static bool s_lodPrevFailed = false;  // 0.5.204: one attempt only
            const bool journal = soak::Enabled();  // 0.5.205: soak monitor scene journal (AlphaTest bit 5)
            const bool hold = g_settings.holdScene;  // 0.5.216: scene hold and sticky kind (AlphaTest bit 6)
            if ((diag || journal || hold) && !g_tlas.lodPrev && !s_lodPrevFailed) {  // 0.5.183: census; 0.5.205: + journal; 0.5.216: 32 B per record, + hold
                D3D12_HEAP_PROPERTIES hp{ D3D12_HEAP_TYPE_DEFAULT };
                D3D12_RESOURCE_DESC bd{};
                bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
                bd.Width = (std::uint64_t(1) << 19) * 48;  // 0.5.216: 32 B per record; 0.37.14: + 16 B size settle (24 MB)
                bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
                bd.SampleDesc.Count = 1;
                bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                bd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
                if (FAILED(device5->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr,
                        IID_PPV_ARGS(&g_tlas.lodPrev)))) {
                    g_tlas.lodPrev.Reset();  // 0.5.201: diag stays on for hashing; the census bit is cleared below
                    s_lodPrevFailed = true;  // 0.5.204 (re-audit): no retry every frame
                    REX::WARN("Starlight: per-object state buffer (24 MB) could not be created; scene hold, census and soak journal off");
                } else {
                    g_tlas.lodPrev->SetName(L"Starlight detail-swap census");  // 0.5.204: was called on the null pointer after a failure
                }
            }
            // 0.33.0: while the slowdown test leaves things out the count drops; the limit keeps its normal size, so nothing
            // is cut off when they come back.
            static std::uint32_t s_normalLimit = 0;
            static std::uint64_t s_testedAt = 0;
            const bool testing = g_testKinds.load() != 0 || g_testTo.load() > g_testFrom.load() || (SceneLeaveOut() & 1u) != 0;
            if (testing) s_testedAt = frame;
            if (testing || frame < s_testedAt + 2 * kRing) limit = (std::min)(instances, (std::max)(limit, s_normalLimit));
            else s_normalLimit = limit;
            if (!EnsureAddressRing(device5, meshCount, frame) || !EnsureTlasBuffers(device5, limit + 1, frame)) {  // +1: the terrain
                return false;
            }

            // 0.2.32: skinned characters (their BLAS builds are covered by the UAV barrier below).
            if (!g_skin.ready && !g_skin.failed) {
                g_skin.ready = CreateSkinResources(device5);
                g_skin.failed = !g_skin.ready;
            }
            const bool skinOn = g_skin.ready && perScene != 0;
            timer::Stamp(list4, timer::kSceneStart);  // 0.69.0: the parts of the scene time
            if (skinOn) UpdateSkinned(device5, list4, table, meshes, perScene, frame);
            timer::StampIfMissing(list4, timer::kSceneSkinned);

            // BLAS address per mesh index for this frame.
            std::uint64_t* addr = g_tlas.addrMapped[frame % kRing];
            for (std::uint32_t i = 0; i < meshCount; ++i) {
                addr[i] = (i < g_entries.size() && g_entries[i].built && g_entries[i].va) ? g_entries[i].va : 0;
            }

            D3D12_RESOURCE_BARRIER all{};
            all.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;  // null = every UAV write, including this frame's BLAS builds
            list4->ResourceBarrier(1, &all);
            timer::Stamp(list4, timer::kSceneCharBlas);

            // 0.1.23: materials decide which instances are alpha tested.
            BufferView materials{};
            const bool haveMaterials = LookupGpuTable(table, kTableMaterials, materials) && materials.resource && materials.stride == 288;
            const UINT materialCount = haveMaterials ? static_cast<UINT>(materials.sizeBytes / 288) : 0;
            BufferView veg{};
            const bool haveVeg = LookupGpuTable(table, kTableVegMaterials, veg) && veg.resource && veg.stride == 368;
            const UINT vegCount = haveVeg ? static_cast<UINT>(veg.sizeBytes / 368) : 0;
            g_tlas.limit = limit;
            g_recordCount = instances;
            const bool objDump = !g_objDumpFrame && g_objDumpRequested.exchange(false) && GetTickCount64() - g_objDumpTick > 3000;
            const float cull = perScene ? static_cast<float>((std::max)(g_settings.tlasCullDistance, 0)) : 0.0f;
            UINT consts[20]{ instances, records, static_cast<UINT>(lods.sizeBytes / 20), meshCount, 0, materialCount,
                (g_settings.alphaTest ? 1u : 0u) | (g_settings.glassSeparate ? 2u : 0u) | (RigidLod1() ? 4u : 0u) |
                    (diag && g_tlas.lodPrev ? 8u : 0u) | (journal && g_tlas.lodPrev ? 32u : 0u) | (hold && g_tlas.lodPrev ? 64u : 0u) | (SceneLeaveOut() << 7) | (rt::ThirdPersonView() ? 0x80000000u : static_cast<UINT>(rt::PlayerReflectTest()) << 29), vegCount, 0u, limit, 0u, 0u,
                skinOn ? (std::min)(static_cast<UINT>((std::max)(g_settings.skinSlots, 0)), static_cast<UINT>(kSkinSlotsMax)) : 0u };
            std::memcpy(&consts[10], &cull, 4);
            const float skinRadius = skinOn ? g_settings.skinRadius : 0.0f;
            std::memcpy(&consts[11], &skinRadius, 4);
            const float maxExtent = static_cast<float>((std::max)(g_settings.tlasMaxExtent, 1));
            std::memcpy(&consts[4], &maxExtent, 4);
            if (g_tlas.builds % 600 == 0) {
                REX::INFO("Starlight: materials: standard (+{}) {} entries{}, vegetation (+{}) {} entries{}, alpha test {}",
                    kTableMaterials, materialCount, haveMaterials ? "" : " (NOT FOUND)", kTableVegMaterials, vegCount,
                    haveVeg ? "" : " (NOT FOUND)", g_settings.alphaTest ? "on" : "off");
            }
            list4->SetComputeRootSignature(g_tlas.rootSig.Get());
            list4->SetPipelineState(g_tlas.pso.Get());
            // 0.5.100: size-on-screen cull, tightened (with the range) while VRAM is nearly full.
            const float pressure = VramPressureScale(device5, frame);
            const float minAngle = perScene && g_settings.tlasMinAngle > 0.0f ? g_settings.tlasMinAngle / pressure : 0.0f;
            std::memcpy(&consts[13], &minAngle, 4);
            if (pressure < 1.0f) {
                const float cullP = cull * pressure;
                std::memcpy(&consts[10], &cullP, 4);
            }
            const D3D12_GPU_VIRTUAL_ADDRESS solidBits = GlassSolidBits();  // 0.5.126
            consts[14] = (solidBits ? 1u : 0u) | (g_watchRecord.load() << 1);  // 0.5.172: watched record + 1 in bits 1+
            const D3D12_GPU_VIRTUAL_ADDRESS phantomBits = PhantomBits();  // 0.5.134
            consts[15] = phantomBits ? PhantomMode() : 0u;  // 0.5.153: 1 all, 2 family 12 only
            // 0.33.0: the slowdown test
            const std::uint32_t listBits = g_listWanted.exchange(0);
            consts[16] = g_testFrom.load();
            consts[17] = g_testTo.load();
            consts[18] = g_testKinds.load() | listBits;
            consts[19] = 0u;  // spare (0.104.3)
            g_tlas.listWhy[slot].clear();
            if (listBits) {
                std::lock_guard lock(g_listLock);
                g_tlas.listWhy[slot] = g_listWhy;
            }
            // 0.37.20: bit 10 = note what is outdoors (not while a loading screen is up), bit 11 = indoors, leave it out
            if (g_outdoorBuf) {
                static std::uint32_t s_since = 0;
                // 0.37.21: every 30 builds, and also while streaming: 0.37.20 missed ~5,000 records (lists: the ones reflected)
                if (g_outdoors.load() && ++s_since >= 30) {
                    s_since = 0;
                    consts[6] |= 0x400u;
                } else if (g_dropLeftovers.load()) {
                    consts[6] |= 0x800u;
                }
            }
            // 0.37.24: the game's instance bounds (+3) carry its "never drawn" flag
            BufferView bounds{};
            const bool haveBounds = LookupGpuTable(table, 3, bounds) && bounds.resource && bounds.stride == 32 &&
                                    bounds.sizeBytes / 32 >= instances;
            if (haveBounds) consts[6] |= 0x2000u;
            static int s_boundsSaid = -1;
            if (s_boundsSaid != (haveBounds ? 1 : 0)) {
                s_boundsSaid = haveBounds ? 1 : 0;
                REX::INFO("Starlight: [leftovers] the game's instance bounds are {} (stride {}, {} of {} records)",
                    haveBounds ? "read" : "NOT usable", bounds.stride, bounds.stride ? bounds.sizeBytes / bounds.stride : 0, records);
            }
            list4->SetComputeRootShaderResourceView(16, haveBounds ? bounds.gpuva : inst.gpuva);  // never read when 0x2000 is clear
            list4->SetComputeRootUnorderedAccessView(13, phantomBits ? phantomBits : g_tlas.counter->GetGPUVirtualAddress());  // never read when 0
            list4->SetComputeRootUnorderedAccessView(12, solidBits ? solidBits : g_tlas.counter->GetGPUVirtualAddress());  // never read when 0
            list4->SetComputeRootConstantBufferView(9, perScene ? perScene : inst.gpuva);  // never read when cull is 0
            list4->SetComputeRootShaderResourceView(1, inst.gpuva);
            list4->SetComputeRootShaderResourceView(2, lods.gpuva);
            list4->SetComputeRootShaderResourceView(3, meshes.gpuva);
            list4->SetComputeRootShaderResourceView(4, g_tlas.addrRing[frame % kRing]->GetGPUVirtualAddress());
            list4->SetComputeRootUnorderedAccessView(5, g_tlas.descs->GetGPUVirtualAddress());
            list4->SetComputeRootShaderResourceView(6, haveMaterials ? materials.gpuva : lods.gpuva);  // never read when count is 0
            list4->SetComputeRootShaderResourceView(7, haveVeg ? veg.gpuva : lods.gpuva);
            list4->SetComputeRootUnorderedAccessView(8, g_tlas.counter->GetGPUVirtualAddress());
            if (!g_outdoorBuf) {  // 0.37.20: zero-filled as created, and 0 never matches (hashes are odd)
                ComPtr<ID3D12Device> dev;
                if (SUCCEEDED(g_tlas.counter->GetDevice(IID_PPV_ARGS(&dev))))
                    g_outdoorBuf = CreateGpuBuffer(dev.Get(), (1u << 19) * 8ull, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            }
            // 0.37.22: indoors after walking in, the indoor detector's bits stand in for the sun pass's, for every rigid object
            static bool s_wasDropping = false;
            bool clearLeft = false;
            if (g_dropLeftovers.load() && !g_leftBits) {
                ComPtr<ID3D12Device> dev;
                if (SUCCEEDED(g_tlas.counter->GetDevice(IID_PPV_ARGS(&dev))))
                    g_leftBits = CreateGpuBuffer(dev.Get(), 65536 + (1u << 19) * 4ull + 2 * 65536 + 16384 + 4096 /* 0.37.25: + votes */, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            }
            const bool dropping = g_dropLeftovers.load() && g_leftBits;
            if (dropping) {
                list4->SetComputeRootUnorderedAccessView(13, g_leftBits->GetGPUVirtualAddress());
                consts[15] = 1u;
                clearLeft = !s_wasDropping;
                consts[6] |= 0x4000u;  // 0.37.25: u4 holds the run votes
                if (clearLeft) consts[6] |= 0x1000u;
            }
            s_wasDropping = dropping;
            // 0.37.26: upload after everything that writes consts. Since 0.37.22 this stood above the leftover block, so its
            // settings (all kinds, clear on walk-in, run votes) never reached the shader.
            list4->SetComputeRoot32BitConstants(0, 20, consts, 0);
            list4->SetComputeRootUnorderedAccessView(15, g_outdoorBuf ? g_outdoorBuf->GetGPUVirtualAddress() : g_tlas.counter->GetGPUVirtualAddress());
            list4->SetComputeRootUnorderedAccessView(14, g_tlas.lodPrev ? g_tlas.lodPrev->GetGPUVirtualAddress()
                                                                        : g_tlas.counter->GetGPUVirtualAddress());  // 0.5.183; never read without diag
            // 0.2.32: skinned slots and candidates (stand-ins when skinning is unavailable: never read with 0 slots / radius 0).
            list4->SetComputeRootShaderResourceView(10, g_skin.ready ? g_skin.table[frame % kRing]->GetGPUVirtualAddress() : lods.gpuva);
            list4->SetComputeRootUnorderedAccessView(11, g_skin.ready ? g_skin.cands->GetGPUVirtualAddress() : g_tlas.counter->GetGPUVirtualAddress());
            D3D12_RESOURCE_BARRIER cuav{};
            cuav.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            // Pass 0: reset the counter (0.5.102: and clear the duplicate hash tables). Pass 1: pack active instances.
            // Pass 2: null the tail up to the limit.
            {   // 0.115.1
                const std::scoped_lock lock(g_sceneBuildLock);
                g_sceneBuilds[g_sceneBuildCount++ % g_sceneBuilds.size()] = { frame, inst.gpuva, lods.gpuva, meshes.gpuva,
                    haveMaterials ? materials.gpuva : 0, haveVeg ? veg.gpuva : 0, haveBounds ? bounds.gpuva : 0, instances, limit,
                    meshCount, g_tlas.capacity, g_tlas.activeCount, rt::HeapIndexOf(table) };
            }
            rt::DredMark(list4, L"SFRT Blas tlas #5");
            list4->Dispatch(diag && g_tlas.lodPrev ? (2 * (1u << 19)) / 64 : clearLeft ? (1u << 19) / 64 : 1u, 1, 1);  // 0.5.201: the hash clear only with diagnostics
            list4->ResourceBarrier(1, &cuav);
            consts[8] = 1;
            list4->SetComputeRoot32BitConstants(0, 1, &consts[8], 8);
            rt::DredMark(list4, L"SFRT Blas tlas #6");
            list4->Dispatch((instances + 63) / 64, 1, 1);
            list4->ResourceBarrier(1, &cuav);
            consts[8] = 2;
            list4->SetComputeRoot32BitConstants(0, 1, &consts[8], 8);
            rt::DredMark(list4, L"SFRT Blas tlas #7");
            list4->Dispatch((limit + 63) / 64, 1, 1);
            list4->ResourceBarrier(1, &cuav);
            // Copy this frame's active count for the CPU (read kRing frames later).
            D3D12_RESOURCE_BARRIER ctr{};
            ctr.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            ctr.Transition = { g_tlas.counter.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                D3D12_RESOURCE_STATE_COPY_SOURCE };
            list4->ResourceBarrier(1, &ctr);
            list4->CopyBufferRegion(g_tlas.counterReadback[slot].Get(), 0, g_tlas.counter.Get(), 0, 64);  // 0.2.44 glass, 0.2.67 player, 0.5.100 size-culled, 0.5.101 breakdown
            list4->CopyBufferRegion(g_tlas.counterReadback[slot].Get(), 64, g_tlas.counter.Get(), 4088, 8);  // 0.5.102 duplicates
            list4->CopyBufferRegion(g_tlas.counterReadback[slot].Get(), 72, g_tlas.counter.Get(), 4072, 8);  // 0.107.4 big stand-ins (kStandInOff)
            list4->CopyBufferRegion(g_tlas.counterReadback[slot].Get(), 128, g_tlas.counter.Get(), 3200, 64);  // 0.5.172 watched record
            list4->CopyBufferRegion(g_tlas.counterReadback[slot].Get(), 256, g_tlas.counter.Get(), 3264, 192);  // 0.5.183 detail swaps
            list4->CopyBufferRegion(g_tlas.counterReadback[slot].Get(), 192, g_tlas.counter.Get(), kBigOff, 16);  // 0.34.3 big objects near the camera
            list4->CopyBufferRegion(g_tlas.counterReadback[slot].Get(), kWantReadback, g_tlas.counter.Get(), kWantOff, 4 + kWantMax * 4);  // 0.5.227
            list4->CopyBufferRegion(g_tlas.counterReadback[slot].Get(), kListReadback, g_tlas.counter.Get(), kListOff, kListBytes);  // 0.33.0; 0.37.0: every frame
            g_tlas.journal[slot] = journal && g_tlas.lodPrev;
            if (g_tlas.journal[slot])
                list4->CopyBufferRegion(g_tlas.counterReadback[slot].Get(), 512, g_tlas.counter.Get(), kJournalOff, kJournalBytes);  // 0.5.205
            if (g_nearDumpFrame && frame >= g_nearDumpFrame + kRing + 3 && g_nearDumpReadback) {  // 0.5.66
                g_nearDumpFrame = 0;
                void* m = nullptr;
                const D3D12_RANGE rr{ 0, kCounterBytes };
                if (SUCCEEDED(g_nearDumpReadback->Map(0, &rr, &m)) && m) {
                    LogNearDump(static_cast<const std::uint32_t*>(m));
                    const D3D12_RANGE none{ 0, 0 };
                    g_nearDumpReadback->Unmap(0, &none);
                }
            }
            if (!g_nearDumpFrame && g_nearDumpRequested.exchange(false)) {
                if (!g_nearDumpReadback) {
                    D3D12_HEAP_PROPERTIES hp{ D3D12_HEAP_TYPE_READBACK };
                    D3D12_RESOURCE_DESC bd{};
                    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
                    bd.Width = kCounterBytes;
                    bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
                    bd.SampleDesc.Count = 1;
                    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                    device5->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                        IID_PPV_ARGS(&g_nearDumpReadback));
                }
                if (g_nearDumpReadback) {
                    list4->CopyBufferRegion(g_nearDumpReadback.Get(), 0, g_tlas.counter.Get(), 0, kCounterBytes);
                    g_nearDumpFrame = (std::max)(frame, std::uint64_t(1));
                }
            }
            if (objDump) {  // 0.37.18
                if (!g_objDumpReadback) {
                    D3D12_HEAP_PROPERTIES hp{ D3D12_HEAP_TYPE_READBACK };
                    D3D12_RESOURCE_DESC bd{};
                    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
                    bd.Width = kDumpBytes;
                    bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
                    bd.SampleDesc.Count = 1;
                    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                    device5->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                        IID_PPV_ARGS(&g_objDumpReadback));
                }
                if (g_objDumpReadback) {
                    // 0.37.19: the count is the active-instance counter at 0 (what the scene uses), records by slot
                    list4->CopyBufferRegion(g_objDumpReadback.Get(), 0, g_tlas.counter.Get(), 0, 16);
                    list4->CopyBufferRegion(g_objDumpReadback.Get(), 16, g_tlas.counter.Get(), kDumpOff + 16, kDumpBytes - 16);
                    g_objDumpFrame = (std::max)(frame, std::uint64_t(1));
                    g_objDumpTick = GetTickCount64();
                }
            } else if (g_objDumpFrame && frame >= g_objDumpFrame + kRing + 3) {
                g_objDumpFrame = 0;
                void* m = nullptr;
                const D3D12_RANGE rr{ 0, static_cast<SIZE_T>(kDumpBytes) };
                if (SUCCEEDED(g_objDumpReadback->Map(0, &rr, &m)) && m) {
                    const std::uint32_t count = (std::min)(*static_cast<const std::uint32_t*>(m), 120000u);
                    if (const auto dir = SFSE::log::log_directory()) {
                        SYSTEMTIME now{};  // 0.37.21: by the clock, so a new game session doesn't overwrite the last one's lists
                        GetLocalTime(&now);
                        const auto name = std::format("Objects {:02}.{:02}.{:02}.bin", now.wHour, now.wMinute, now.wSecond);
                        std::ofstream out(*dir / "Starlight Logs" / name, std::ios::binary);
                        if (!out) out = std::ofstream(*dir / name, std::ios::binary);
                        out.write(static_cast<const char*>(m), 16 + static_cast<std::streamsize>(count) * 112);
                        const auto* words = static_cast<const std::uint32_t*>(m);
                        std::uint32_t filled = 0;
                        for (std::uint32_t i = 0; i < count; ++i) filled += words[4 + i * 28 + 3] ? 1u : 0u;  // mask word
                        REX::INFO("Starlight: [objects] {} object(s) in the RT scene ({} listed with data, soak monitor needed) written to {}",
                            count, filled, name);
                    }
                    const D3D12_RANGE none{ 0, 0 };
                    g_objDumpReadback->Unmap(0, &none);
                }
            }
            ctr.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
            ctr.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
            list4->ResourceBarrier(1, &ctr);
            ++g_tlas.countFrames;
            if (skinOn) {  // 0.2.32: this frame's skinned candidates, for slot assignment kRing frames later
                D3D12_RESOURCE_BARRIER sc{};
                sc.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                sc.Transition = { g_skin.cands.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                    D3D12_RESOURCE_STATE_COPY_SOURCE };
                list4->ResourceBarrier(1, &sc);
                list4->CopyBufferRegion(g_skin.candsReadback[slot].Get(), 0, g_skin.cands.Get(), 0, kSkinCandBytes);
                std::swap(sc.Transition.StateBefore, sc.Transition.StateAfter);
                list4->ResourceBarrier(1, &sc);
                ++g_skin.frames;
            }

            // 0.65.0 (P65): the terrain goes in one slot past the compacted range.
            ID3D12Resource* terrainDesc = nullptr;
            const bool terrain = limit < g_tlas.capacity && UpdateTerrain(device5, list4, perScene, frame, terrainDesc);
            D3D12_RESOURCE_BARRIER toRead{};
            toRead.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            toRead.Transition = { g_tlas.descs.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE };
            if (terrain) {
                D3D12_RESOURCE_BARRIER toCopy = toRead;
                toCopy.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
                list4->ResourceBarrier(1, &toCopy);
                list4->CopyBufferRegion(g_tlas.descs.Get(), std::uint64_t(limit) * sizeof(D3D12_RAYTRACING_INSTANCE_DESC), terrainDesc, 0,
                    sizeof(D3D12_RAYTRACING_INSTANCE_DESC));
                toRead.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
            }
            list4->ResourceBarrier(1, &toRead);
            timer::Stamp(list4, timer::kSceneList);

            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build{};
            build.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
            const bool fastBuild = g_fastTlas.load() || g_benchFastTlas.load();  // 0.71.0 (P71)
            static bool s_fastSaid = false;
            if (fastBuild != s_fastSaid) {
                s_fastSaid = fastBuild;
                REX::INFO("Starlight: TLAS build flag -> {}", fastBuild ? "PREFER_FAST_BUILD" : "PREFER_FAST_TRACE");
            }
            build.Inputs.Flags = fastBuild ? D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD
                                           : D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
            build.Inputs.NumDescs = limit + (terrain ? 1u : 0u);  // 0.2.2: only the compacted range; 0.65.0: + the terrain
            build.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
            build.Inputs.InstanceDescs = g_tlas.descs->GetGPUVirtualAddress();
            build.DestAccelerationStructureData = g_tlas.result->GetGPUVirtualAddress();
            build.ScratchAccelerationStructureData = g_tlas.scratch->GetGPUVirtualAddress();
            rt::DredMark(list4, L"SFRT Blas AS build #8");
            list4->BuildRaytracingAccelerationStructure(&build, 0, nullptr);

            D3D12_RESOURCE_BARRIER after[2]{};
            after[0].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            after[0].UAV.pResource = g_tlas.result.Get();
            after[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            after[1].Transition = { g_tlas.descs.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                D3D12_RESOURCE_STATE_UNORDERED_ACCESS };
            list4->ResourceBarrier(2, after);
            timer::Stamp(list4, timer::kSceneTlas);

            g_tlasAddress = g_tlas.result->GetGPUVirtualAddress();
            g_tlas.lastInstances = limit;
            ++g_tlas.builds;
            return true;
        }
    }

    void SetFastTlasBuild(bool on) { g_fastTlas = on; }  // 0.71.0
    void SetBenchFastTlas(bool on) { g_benchFastTlas = on; }
    void SetFarCharacterSkip(bool on) { g_farCharSkip = on; }
    D3D12_GPU_VIRTUAL_ADDRESS GetTlasAddress() { return g_tlasAddress.load(); }

    // 0.5.203 (audit H1): GPU completion markers (see Blas.h).
    namespace
    {
        std::mutex                   g_markLock;
        ComPtr<ID3D12Resource>       g_markBuf;      // readback heap (always COPY_DEST), persistently mapped
        std::atomic<const volatile std::uint32_t*> g_marks{ nullptr };  // 0.5.204: atomic (read outside g_markLock)
        std::atomic<bool>            g_markOff{ false };                // 0.5.204: markers unsupported or failed
        std::atomic<std::uint32_t>   g_markStuckLogs{ 0 };
        std::atomic<std::uint64_t>   g_markWaitFrom[kMarkSlots]{};  // 0.5.211: newest recorded frame when the GPU last made progress on the slot
        std::atomic<std::uint64_t>   g_markSeen[kMarkSlots]{};      // 0.5.211: the GPU value then
        std::atomic<std::uint64_t>   g_markRec[kMarkSlots]{};  // newest frame recorded per slot (CPU side)
        std::atomic<std::uint64_t>   g_markWaits{ 0 };
        constexpr std::uint64_t      kMarkStuck = 300;  // a slot this far behind (a list never executed) stops counting
    }

    void MarkRecorded(ID3D12GraphicsCommandList* list, std::uint32_t slot, std::uint64_t frame)
    {
        if (!list || slot >= kMarkSlots || frame == 0 || g_markOff.load()) return;
        ComPtr<ID3D12GraphicsCommandList2> l2;
        if (FAILED(list->QueryInterface(IID_PPV_ARGS(&l2)))) return;
        {
            std::lock_guard lock(g_markLock);
            if (!g_markBuf) {
                ComPtr<ID3D12Device> dev;
                if (FAILED(list->GetDevice(IID_PPV_ARGS(&dev)))) return;
                // 0.5.204 (re-audit): immediate writes must be supported on direct lists; otherwise keep the old delays
                D3D12_FEATURE_DATA_D3D12_OPTIONS3 o3{};
                if (FAILED(dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS3, &o3, sizeof(o3))) ||
                    !(o3.WriteBufferImmediateSupportFlags & D3D12_COMMAND_LIST_SUPPORT_FLAG_DIRECT)) {
                    g_markOff = true;
                    REX::WARN("Starlight: GPU completion markers not supported on direct command lists: falling back to frame/time delays");
                    return;
                }
                D3D12_HEAP_PROPERTIES hp{ D3D12_HEAP_TYPE_READBACK };
                D3D12_RESOURCE_DESC bd{};
                bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
                bd.Width = 256;
                bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
                bd.SampleDesc.Count = 1;
                bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                void* m = nullptr;
                if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&g_markBuf))) ||
                    FAILED(g_markBuf->Map(0, nullptr, &m)) || !m) {
                    g_markBuf.Reset();
                    g_markOff = true;
                    REX::WARN("Starlight: GPU completion markers unavailable: falling back to frame/time delays");
                    return;
                }
                std::memset(m, 0, 256);
                g_marks.store(static_cast<const volatile std::uint32_t*>(m));
                REX::INFO("Starlight: GPU completion markers ready (resource reuse waits for the GPU)");
            }
        }
        D3D12_WRITEBUFFERIMMEDIATE_PARAMETER p{ g_markBuf->GetGPUVirtualAddress() + slot * 4, static_cast<UINT>(frame) };
        const D3D12_WRITEBUFFERIMMEDIATE_MODE mode = D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_OUT;
        l2->WriteBufferImmediate(1, &p, &mode);
        std::uint64_t prev = g_markRec[slot].load();
        // 0.5.211: if the GPU had finished everything recorded for this slot (or nothing was recorded yet), the wait for this
        // record starts now. Before, after a pause (a load: no pass recorded for 800 frames) the first new record was
        // 800 frames ahead of the GPU value and was judged "never executed" at once, so buffers could be freed while the GPU
        // could still be using them, for the first few frames after every load.
        if (const volatile std::uint32_t* marks = g_marks.load()) {
            std::uint64_t gpu = prev ? ((prev & ~0xFFFFFFFFull) | marks[slot]) : 0;
            if (prev && gpu > prev) gpu -= 0x100000000ull;
            if (!prev || gpu >= prev) {
                g_markWaitFrom[slot] = frame;
                g_markSeen[slot] = gpu;
            }
        }
        while (frame > prev && !g_markRec[slot].compare_exchange_weak(prev, frame)) {}
    }

    std::uint64_t LatestRecordedFrame()
    {
        std::uint64_t m = 0;
        for (const auto& r : g_markRec) m = (std::max)(m, r.load());
        return m;
    }

    std::string MarkStates()  // 0.102.1: for the report after a device removal
    {
        static constexpr const char* kNames[] = { "scene", "sun", "reflections", "GI", "lamps", "RR guides", "glass", "image capture" };
        const volatile std::uint32_t* marks = g_marks.load();
        std::string s;
        for (std::uint32_t i = 0; i < std::size(kNames); ++i)
            s += std::format("{}{} {} / {}", s.empty() ? "" : ", ", kNames[i], g_markRec[i].load(), marks ? marks[i] : 0u);
        return s;
    }

    static bool LaterWorkFinished(std::uint32_t stuckSlot, std::uint64_t stuckFrame)  // 0.48.15
    {
        const volatile std::uint32_t* marks = g_marks.load();
        if (!marks) return false;
        for (std::uint32_t s = 0; s < kMarkSlots; ++s) {
            const std::uint64_t rec = g_markRec[s].load();
            if (s == stuckSlot || rec <= stuckFrame) continue;
            std::uint64_t gpu = (rec & ~0xFFFFFFFFull) | marks[s];
            if (gpu > rec) gpu -= 0x100000000ull;
            if (gpu > stuckFrame) return true;
        }
        return false;
    }

    static bool MarksPassed(std::uint64_t frame, bool forFree)
    {
        const volatile std::uint32_t* marks = g_marks.load();
        if (!marks) return true;  // no tracking: callers keep their frame/time delays
        bool any = false;
        for (std::uint32_t s = 0; s < kMarkSlots; ++s) {
            const std::uint64_t rec = g_markRec[s].load();
            if (!rec) continue;
            any = true;
            // the GPU wrote the low 32 bits of the frame number; extend against the recorded frame
            std::uint64_t gpu = (rec & ~0xFFFFFFFFull) | marks[s];
            if (gpu > rec) gpu -= 0x100000000ull;
            if (gpu >= rec) continue;  // all done
            // 0.5.211: stuck only when the GPU value hasn't moved while 300+ newer frames were recorded (a list never executed),
            // not merely when it is far behind the newest record (the first record after a long pause)
            std::uint64_t latest = 0;
            for (const auto& r : g_markRec) latest = (std::max)(latest, r.load());
            if (g_markSeen[s].load() != gpu) {
                g_markSeen[s] = gpu;
                g_markWaitFrom[s] = latest;
            }
            // 0.48.15 (audit S6): a timeout alone never frees memory. For a free, a pass recorded after this one must also
            // have finished on the GPU, which shows the queue has moved past the missing list.
            if (latest - g_markWaitFrom[s].load() >= kMarkStuck && (!forFree || LaterWorkFinished(s, rec))) {
                // A pass whose marker is 300+ frames behind: a command list the game never executed (dropped). Waiting on it
                // would stop RT for good, so it no longer counts. Logged, since it is also the one case without proof.
                if (g_markStuckLogs.fetch_add(1) < 10)
                    REX::WARN("Starlight: [gpu] marker slot {} is {} frames behind (recorded {}, GPU {}): treated as never executed", s, rec - gpu, rec, gpu);
                continue;
            }
            if (gpu < frame) {
                g_markWaits.fetch_add(1);
                return false;  // this pass hasn't finished `frame` yet
            }
        }
        (void)any;
        return true;
    }
    bool FrameDone(std::uint64_t frame) { return MarksPassed(frame, false); }
    bool SafeToFree(std::uint64_t frame) { return MarksPassed(frame, true); }
    namespace { std::atomic<std::uint32_t> g_leaveOut{ 0 }; }  // 0.5.271: bit 0 characters, bit 1 character-linked rigid objects, 0.26.0 bit 2 screens
    std::uint32_t SceneLeaveOut() { return g_leaveOut.load(std::memory_order_relaxed) & 7u; }
    void SetSceneLeaveOut(std::uint32_t bits) { g_leaveOut.store(bits); }
    bool ToggleSceneLeaveOut(std::uint32_t bit) { return (g_leaveOut.fetch_xor(bit) & bit) == 0; }
    void SetSceneTest(std::uint32_t from, std::uint32_t to, std::uint32_t kinds)
    {
        g_testFrom = from;
        g_testTo = to;
        g_testKinds = kinds;
    }
    void RequestSuspectList(bool bigNear, const std::string& why)
    {
        std::lock_guard lock(g_listLock);
        g_listWhy = why;
        g_listWanted = bigNear ? 8u : 16u;
    }
    std::uint32_t SceneRecordCount() { return g_recordCount.load(); }
    void SceneBigObjects(std::uint32_t& count, std::uint32_t& lowest, std::uint32_t& highest)  // 0.34.3
    {
        count = g_bigCount.load();
        lowest = g_bigMin.load();
        highest = g_bigMax.load();
    }
    std::uint32_t SceneActiveCount() { return g_tlas.activeCount; }

    // 0.35.3: triangle and vertex count of a mesh, for the soak CHANGE lines (what is that flipping family 12 record?).
    bool MeshShape(std::uint32_t mesh, std::uint32_t& triangles, std::uint32_t& vertices)
    {
        std::unique_lock lock(g_lock, std::try_to_lock);
        if (!lock.owns_lock() || mesh >= g_entries.size()) return false;
        const auto& e = g_entries[mesh];
        const MeshKey& k = e.built ? e.key : (e.pendingKey.indexCount ? e.pendingKey : e.buildKey);
        if (!k.indexCount) return false;
        triangles = k.indexCount / 3;
        vertices = k.vertexCount;
        return true;
    }

    // 0.35.0: for the soak STATE line at every load: how much state the scene builder holds, so growth over many loads shows.
    std::string StateSummary()
    {
        std::size_t guards = 0;
        {
            std::lock_guard lock(g_guardLock);
            guards = g_guardBoxes.size();
        }
        std::uint32_t slots = 0;
        for (const auto& s : g_skin.slots) if (s.instance != ~0u) ++slots;
        std::uint32_t big = 0, lo = 0, hi = 0;
        SceneBigObjects(big, lo, hi);
        return std::format("scene records {}, in the RT scene {}, big objects near you {} (suspect list {}), skinned copy slots {}, learned character boxes {}, copies banned until load {}",
            g_recordCount.load(), g_tlas.activeCount, big, g_listCount.load(), slots, guards, g_copiesBanned);
    }

    // 0.5.281: for the [charshadow] far-hit line: every learned box of this instance (one per mesh). Called on the render
    // thread, as UpdateSkinned, so no lock.
    std::string DescribeGuard(std::uint32_t instance)
    {
        std::string out;
        std::lock_guard lock(g_guardLock);
        for (const auto& [key, gb] : g_guardBoxes) {
            if (static_cast<std::uint32_t>(key >> 32) != instance) continue;
            out += std::format("{}geometry {:08x}: normal size {:.2f} m ({} frames), parts sit in ({:.2f}, {:.2f}, {:.2f})..({:.2f}, {:.2f}, {:.2f}) ({} frames{}), last left out frame {}",
                out.empty() ? "" : " | ", static_cast<std::uint32_t>(key), gb.hi, gb.nHi, gb.pmn[0], gb.pmn[1], gb.pmn[2], gb.pmx[0], gb.pmx[1], gb.pmx[2],
                gb.nP, gb.nP >= kGuardLearn ? ", learned" : ", not learned", gb.lastDrop);
            if (gb.catches) out += std::format(" (caught {}x{})", gb.catches, gb.catches >= kCatchesOut ? ", out until the next load" : "");
        }
        return out.empty() ? "no copy of it known (not a skinned copy, or its slot is gone)" : out;
    }
    namespace { std::atomic<bool> g_rigidLod1{ true }; }  // 0.5.184
    bool RigidLod1() { return g_rigidLod1.load(std::memory_order_relaxed); }

    bool AlphaTestOn() { return g_settings.alphaTest; }
    void RefitCounts(std::uint64_t& refits, std::uint64_t& fullBuilds)
    {
        refits = g_refitCount.load();
        fullBuilds = g_fullCharBuilds.load();
    }
    std::string RefitReasons()
    {
        const auto n = [](int i) { return g_refitWhy[i].load(); };
        return std::format("full because: first build {}, schedule {}, another character {}, other shape {}, new buffer {}, not updated lately {}, "
                           "caught by the guard {}; mesh number changed {}, index start changed {}",
            n(kWhyFirst), n(kWhySchedule), n(kWhyOther), n(kWhyShape), n(kWhyBuffer), n(kWhyGap), n(kWhyGuard), n(kWhyMeshNo), n(kWhyIndexStart));
    }
    std::uint32_t AlphaTestedInstances() { return g_tlas.breakdown[8]; }  // 0.79.0: instances the last TLAS forced non-opaque

    void RequestTableDump(std::uint32_t family, std::uint32_t material)
    {
        g_tableDumpReq = 0x80000000u | ((family & 0x1Fu) << 16) | (material & 0x7FFFu);
    }

    bool SceneLoading() { return g_sceneLoading.load(); }
    namespace { std::atomic<bool> g_rtOff{ false }; }
    void SetRtOff(bool off) { g_rtOff = off; }  // 0.83.1
    // 0.37.6: the star map is another scene while the RT scene still holds the player's surroundings: everything that
    // waits out a load waits this out too.
    namespace { std::atomic<bool> g_mapOpen{ false }; }
    void SetStarMapOpen(bool open) { g_mapOpen = open; }
    bool MenuPaused() { return g_mapOpen.load() || DlssJustSwitchedOff(); }  // 0.55.2; 0.57.7: and as DLSS goes off
    void SetWorldState(bool outdoors, bool dropLeftovers) { g_outdoors = outdoors; g_dropLeftovers = dropLeftovers; }  // 0.37.20
    std::uint64_t LeftoverBits() { return g_dropLeftovers.load() && g_leftBits ? g_leftBits->GetGPUVirtualAddress() : 0; }
    void SetFastReturn(bool on) { g_fastReturn = on; }
    void SetNearFirst(bool on) { g_nearFirst = on; }
    void SetStagedReturn(bool on) { g_stagedReturn = on; }
    // Counted from the frame the wait ended. g_lastFrame stands still while the GPU is behind (BlasFrameUpdate returns early),
    // so the next effect also waits for the GPU. A menu pause leaves g_quietUntil alone: nothing is staggered after a menu.
    bool ReturnStageOpen(int stage)  // 0.62.14
    {
        if (!g_stagedReturn.load() || g_fastReturn.load()) return true;
        const std::uint64_t until = g_quietUntil.load();
        return until == 0 || g_lastFrame.load() >= until + kStageFrames * static_cast<std::uint64_t>(stage);
    }
    bool RrHeldAfterReturn() { return GetTickCount64() < g_rrHoldUntilMs.load(); }
    void NoteLoadPoll(bool works, bool loadSeen, bool screenOpen)  // 0.6.92
    {
        if (g_screenOpen.exchange(screenOpen) && !screenOpen) g_screenClosedMs = GetTickCount64();
        g_loadPollWorks = works;
        if (loadSeen) g_loadSignalMs = GetTickCount64();
    }
    bool SceneSettling() { return g_sceneLoading.load() || MenuPaused() || g_lastFrame.load() < g_quietUntil.load(); }

    void MarkCharacterEvents() { g_charMarkRequested = true; }  // 0.5.185

    // 0.30.1: two requests, so a full wipe still waiting to run is not downgraded by the lighter one that follows it
    namespace { std::atomic<const char*> g_resetWhy{ nullptr }, g_forgetWhy{ nullptr }; }  // 0.6.65
    void RequestSceneReset(const char* why, bool keepMeshes) { (keepMeshes ? g_forgetWhy : g_resetWhy) = why; }

    namespace
    {
        // 0.6.65: visuals went wrong the longer a session ran and the more loads it had (owner). The game reuses object and
        // mesh slots, and what we learned about a slot stayed. Start over: every BLAS, the per-object state, the
        // characters' state and the reflection / GI / glass memory. Old memory is freed only once the GPU is done with it.
        // keepMeshes (0.30.1): forget what was learned but keep the BLASes (built behind the loading screen).
        void ApplySceneReset(ID3D12Device* device, std::uint64_t frame, const char* why, bool keepMeshes)
        {
            std::uint32_t dropped = 0;
            if (!keepMeshes) {
                for (auto& e : g_entries) {
                    dropped += e.built ? 1u : 0u;
                    Retire(e, frame);
                    e.key = {};
                    e.buildKey = {};
                    e.pendingKey = {};
                    e.queued = false;
                    e.skipped = false;
                }
                g_queue.clear();
                g_near = Near::Off;  // 0.64.0
                g_isFar.clear();
            }
            if (g_tlas.lodPrev) g_graveyard.emplace_back(frame, std::move(g_tlas.lodPrev));  // made again by BuildTlas
            if (g_leftBits) g_graveyard.emplace_back(frame, std::move(g_leftBits));  // 0.81.4: no indoor-leftover state from before the load
            if (g_skin.slotState) {
                if (auto fresh = CreateGpuBuffer(device, kSkinStateBytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS)) {
                    g_graveyard.emplace_back(frame, std::move(g_skin.slotState));
                    g_skin.slotState = std::move(fresh);
                }
            }
            ResetLearnedState();
            // 0.6.76: + the shadow copy guard's learned sizes and part boxes. They are keyed by (instance, mesh), both slots
            // the game reuses after a load, so a character in the next cell inherited what was learned about another
            // object: in the 0.6.75 fight a robot copy (113348, mesh 18005) counted 19-21 m as its normal size, every
            // exploded frame passed, and characters blocked lamps at 33-49 M pixel-lamps/s, mostly from parts 4+ m off
            // the body (owner: worse the more loads; Alt+Numpad 6 stops it).
            std::size_t guards = 0;
            {
                std::lock_guard guardLock(g_guardLock);
                guards = g_guardBoxes.size();
                g_guardBoxes.clear();
                g_copiesBanned = 0;
            }
            REX::INFO("Starlight: [reset] character shadow guard: {} learned copy sizes forgotten", guards);
            // 0.6.76: every character copy starts over too (slots are handed out afresh; their buffers are reused)
            std::uint32_t slots = 0;
            for (auto& sl : g_skin.slots) {
                if (sl.instance != ~0u) ++slots;
                sl.instance = ~0u;
                sl.mesh = 0;
                sl.lastSeen = 0;
            }
            ResetSunMemory();
            RequestDlssHistoryReset();
            REX::INFO("Starlight: [reset] {} character copies released; sun memory and DLSS history reset requested", slots);
            REX::INFO("Starlight: [reset] RT scene {} ({}): {} BLASes dropped, learned object data cleared",
                keepMeshes ? "forgotten, meshes kept" : "wiped", why, dropped);
        }
    }

    void LogSceneBuilds()  // 0.115.1
    {
        const std::unique_lock lock(g_sceneBuildLock, std::try_to_lock);  // the crash report never waits
        if (!lock.owns_lock()) return;
        const std::uint64_t kept = (std::min<std::uint64_t>)(g_sceneBuildCount, g_sceneBuilds.size());  // 0.115.2: all (was 4): the GPU can be kRing (5) frames behind
        for (std::uint64_t i = g_sceneBuildCount - kept; i < g_sceneBuildCount; ++i) {
            const SceneBuild& s = g_sceneBuilds[i % g_sceneBuilds.size()];
            REX::INFO("Starlight: scene build recorded for frame {}: {} records scanned, limit {} (capacity {}, {} active), {} meshes, "
                      "table at heap index {}; instances {:#x}, lods {:#x}, meshes {:#x}, materials {:#x}, vegetation {:#x}, bounds {:#x}",
                s.frame, s.scan, s.limit, s.capacity, s.active, s.meshCount, s.table, s.inst, s.lods, s.meshes, s.materials, s.veg, s.bounds);
        }
    }

    void WatchInstanceRecord(std::uint32_t record)  // 0.5.172
    {
        if (g_watchRecord.exchange(record + 1) != record + 1)
            REX::INFO("Starlight: [watch] now watching instance record {} (the probe's sun blocker)", record);
    }

    float RtFadeIn()
    {
        if (SceneSettling()) return 0.0f;
        const long long end = g_settleEndNs.load();
        if (end == 0) return 0.0f;
        const long long now = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        const float fade = g_menuOnly.load() ? (std::min)(g_fadeSeconds, kMenuFadeSeconds) : g_fadeSeconds;
        return (std::clamp)(static_cast<float>(now - end) / ((std::max)(fade, 0.01f) * 1e9f), 0.0f, 1.0f);
    }

    void SetLoadTiming(float settleSeconds, float fadeSeconds)
    {
        g_settleSeconds = (std::clamp)(settleSeconds, 0.0f, 3.0f);
        g_fadeSeconds = (std::clamp)(fadeSeconds, 0.0f, 10.0f);
    }

    bool ToggleGlassSeparate()
    {
        std::lock_guard lock(g_lock);
        g_settings.glassSeparate = !g_settings.glassSeparate;
        return g_settings.glassSeparate;
    }

    bool ToggleAlphaTest()
    {
        g_settings.alphaTest = !g_settings.alphaTest;
        return g_settings.alphaTest;
    }

    void RequestSkinDump() { g_skinDumpRequested = true; g_nearDumpRequested = true; g_objDumpRequested = true; }  // 0.5.66: + near-camera dump

    void SetBlasSettings(const BlasSettings& s)
    {
        std::lock_guard lock(g_lock);
        g_settings = s;
    }

    bool BlasFrameUpdate(ID3D12Device* device, ID3D12GraphicsCommandList* list, D3D12_GPU_DESCRIPTOR_HANDLE table,
        D3D12_GPU_VIRTUAL_ADDRESS perScene, std::uint64_t frame)
    {
        std::lock_guard lock(g_lock);
        if (!g_settings.enabled || !device || !list || !table.ptr || !DeviceHooksReady()) {
            return false;
        }
        // Release buffers retired long enough ago that the GPU can no longer be using them.
        std::erase_if(g_graveyard, [frame](const auto& g) { return frame - g.first > kGraveyardFrames && SafeToFree(g.first); });  // 0.5.203
        ReleaseCharBuffers(frame);   // 0.101.3
        ReleasePendingFrees(frame);  // 0.2.7: BLAS ranges retired long enough ago go back to their page
        ReleaseEmptyPages(frame);    // 0.25.1
        // 0.5.203 (audit H1): this frame reuses the ring slots of frame - kRing (TLAS address upload, counter read-back, skin
        // table and candidates). Only once the GPU has finished that frame; otherwise skip the build (last frame's TLAS stays).
        if (frame >= kRing && !FrameDone(frame - kRing)) {
            soak::Count(soak::kGpuSkip);  // 0.5.205
            static std::uint64_t s_waitLog = 0;
            if (frame - s_waitLog >= 600) {
                s_waitLog = frame;
                REX::INFO("Starlight: [gpu] frame {}: the GPU hasn't finished frame {} yet: scene build skipped this frame", frame, frame - kRing);
                soak::Event("GPU", std::format("frame {}: the GPU hasn't finished frame {} yet: scene build skipped (logged once per 600 frames)", frame, frame - kRing));
            }
            return false;
        }

        const char* wipe = g_resetWhy.exchange(nullptr);  // 0.6.65
        const char* forget = g_forgetWhy.exchange(nullptr);
        if (wipe) ApplySceneReset(device, frame, wipe, false);
        else if (forget) ApplySceneReset(device, frame, forget, true);

        BufferView meshes{}, pool{};
        if (!LookupGpuTable(table, kTableMeshes, meshes) || !LookupGpuTable(table, kTablePool, pool) || !meshes.resource || !pool.resource || meshes.stride != kMeshStride) {
            return false;
        }
        const bool meshBufferChanged = meshes.gpuva != g_lastMeshVa || meshes.sizeBytes != g_lastMeshSize;
        {
            const auto t0 = std::chrono::steady_clock::now();
            ScanMeshes(meshes, table, frame, meshBufferChanged);  // a new or grown table is read whole, at once
            if (!meshBufferChanged)
                g_scanMaxMs = (std::max)(g_scanMaxMs, std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count());
            g_lastMeshVa = meshes.gpuva;
            g_lastMeshSize = meshes.sizeBytes;
        }
        CheckWanted(meshes, table, frame);  // 0.5.227

        // 0.5.111: scene table dump for an unknown material family (requested by the crosshair probe).
        if (const std::uint32_t req = g_tableDumpReq.exchange(0); req & 0x80000000u) {
            const std::uint32_t family = (req >> 16) & 0x1Fu, material = req & 0x7FFFu;
            REX::INFO("Starlight: [tables] family {} material {}: entry {} of every CPU-readable structured buffer in the scene table",
                family, material, material);
            for (std::uint32_t slot = 0; slot < 64; ++slot) {
                BufferView v{};
                if (!LookupGpuTableAny(table, slot, v)) continue;
                if (v.cbv || !v.resource) {
                    REX::INFO("Starlight: [tables]   +{}: {} ({} bytes)", slot, v.cbv ? "CBV" : "texture or null", v.sizeBytes);
                    continue;
                }
                const std::uint32_t stride = v.stride ? v.stride : 0u;
                std::string words;
                bool mapped = false;
                if (stride && std::uint64_t(material + 1) * stride <= v.sizeBytes) {
                    void* m = nullptr;
                    const std::uint64_t base = v.gpuva - v.resource->GetGPUVirtualAddress() + std::uint64_t(material) * stride;
                    const std::uint32_t n = (std::min)(stride, 160u) / 4;
                    const D3D12_RANGE rr{ static_cast<SIZE_T>(base), static_cast<SIZE_T>(base + n * 4) };
                    if (SUCCEEDED(v.resource->Map(0, &rr, &m)) && m) {
                        mapped = true;
                        const auto* w = reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(m) + base);
                        for (std::uint32_t i = 0; i < n; ++i) words += std::format("{}{:08x}", i ? " " : "", w[i]);
                        const D3D12_RANGE none{ 0, 0 };
                        v.resource->Unmap(0, &none);
                    }
                }
                REX::INFO("Starlight: [tables]   +{}: stride {}, {} bytes ({} entries){}{}", slot, stride, v.sizeBytes,
                    stride ? v.sizeBytes / stride : 0, mapped ? ": " : (stride ? " (not CPU-readable or too small)" : " (raw)"), words);
            }
        }

        bool recorded = false;
        ComPtr<ID3D12Device5> device5;
        ComPtr<ID3D12GraphicsCommandList4> list4;
        if (FAILED(device->QueryInterface(IID_PPV_ARGS(&device5))) || FAILED(list->QueryInterface(IID_PPV_ARGS(&list4)))) {
            return false;
        }
        // 0.48.5: while the loading screen is open, record no GPU work at all: no BLAS builds or compaction, no skinning,
        // no TLAS (every effect pass already waits). The builds read the game's vertex / index buffers while the game is
        // swapping them out; load hangs kept coming with RT only "paused" (2026-12-18 21:56: page fault on a read).
        // 0.83.1: all of RT off (F8) holds the same way, and resumes the same way.
        const bool off = g_rtOff.load();
        const bool hold = off || (g_loadPollWorks.load() && g_screenOpen.load());
        {
            static std::uint32_t s_heldFrames = 0;
            static bool s_heldOff = false;
            if (off && !s_heldOff) {
                s_heldOff = true;
                REX::INFO("Starlight: [off] ray tracing off: no scene (BLAS / TLAS) GPU work until it is back on");
            }
            if (hold) {
                if (!s_heldFrames++ && !off) REX::INFO("Starlight: [load] loading screen open: no ray tracing GPU work until it closes");
                g_tlasAddress = 0;  // no pass may trace the old scene; the first build after the screen sets it again
            } else if (s_heldFrames) {
                // 0.48.6: a changed or retired mesh has its queued flag cleared but stays in the queue, and is queued again.
                // Harmless while the queue drains every frame; held for a whole load it reached 204,794 entries (0.48.5,
                // hung as work resumed). Keep the first entry of each mesh.
                const std::size_t before = g_queue.size();
                std::vector<bool> seen(g_entries.size(), false);
                std::deque<std::uint32_t> unique;
                for (const auto mi : g_queue) {
                    if (mi >= seen.size() || seen[mi]) continue;
                    seen[mi] = true;
                    g_entries[mi].queued = true;
                    unique.push_back(mi);
                }
                g_queue.assign(unique.begin(), unique.end());
                if (s_heldOff) {
                    // No loading screen started a wait, so start one here: no TLAS and no effects while the backlog builds.
                    s_heldOff = false;
                    g_quietUntil = frame + WaitFrames(180, g_settleSeconds, 45);
                    REX::INFO("Starlight: [off] ray tracing back on: waiting and rebuilding as after a load");
                }
                REX::INFO("Starlight: [load] loading screen closed: GPU work resumes ({} frames held, {} BLAS builds queued, {} repeats removed)",
                    s_heldFrames, g_queue.size(), before - g_queue.size());
                s_heldFrames = 0;
                if (g_settings.buildsAfterLoad > 0) {  // 0.49.2
                    g_afterLoad = true;
                    g_afterLoadFrom = frame;
                    REX::INFO("Starlight: [load] until the wait ends: {} BLAS builds a frame, no scene (TLAS) build", g_settings.buildsAfterLoad);
                    g_near = g_nearFirst.load() && !g_fastReturn.load() ? Near::Wanted : Near::Off;  // 0.64.0
                    g_isFar.clear();
                }
            }
        }
        if (!hold) recorded |= CompactReady(device5.Get(), list4.Get(), frame);  // 0.25.0: before this frame's builds and TLAS
        if (!hold) recorded |= NearStep(device5.Get(), list4.Get(), table, meshes, perScene, frame);  // 0.64.0
        if (!hold && !g_queue.empty()) {
            void* mapped = nullptr;
            const std::uint64_t offset = meshes.gpuva - meshes.resource->GetGPUVirtualAddress();
            const D3D12_RANGE readRange{ static_cast<SIZE_T>(offset), static_cast<SIZE_T>(offset + meshes.sizeBytes) };
            if (SUCCEEDED(meshes.resource->Map(0, &readRange, &mapped)) && mapped) {
                const std::uint64_t before = g_built;
                BuildQueued(device5.Get(), list4.Get(), table, pool, static_cast<const std::uint8_t*>(mapped) + offset, meshes.sizeBytes, frame);
                recorded |= g_built != before;
                const D3D12_RANGE noWrite{ 0, 0 };
                meshes.resource->Unmap(0, &noWrite);
            }
        }
        // 0.2.12: the scene counts as loading while many BLASes are queued or records are settling.
        // 0.2.23: with hysteresis. Loading starts above 1000 queued/settling, but only ends once both stay under 200
        // and the TLAS has not had to grow for 90 frames in a row (0.2.22 hung 0.4 s after resuming at 984 queued,
        // with the TLAS still growing every few frames).
        {
            // 0.5.103: frame rate for the waits below, and how long RT effects were off after each load.
            {
                using clock = std::chrono::steady_clock;
                static clock::time_point s_prev{};
                const auto now = clock::now();
                if (s_prev.time_since_epoch().count() != 0) {
                    const float dt = std::chrono::duration<float>(now - s_prev).count();
                    if (dt > 0.0f && dt < 0.5f) g_fps += (1.0f / dt - g_fps) * 0.05f;
                }
                s_prev = now;
                static bool s_wasSettling = false;
                static clock::time_point s_offSince{};
                const bool settling = SceneSettling();
                if (settling && !s_wasSettling) s_offSince = now;
                // 0.41.11: a full-screen menu alone changes nothing in the scene, so RT comes straight back after it
                static bool s_sawLoad = false;
                if (settling && !s_wasSettling) s_sawLoad = false;
                if (settling && (g_sceneLoading.load() || frame < g_quietUntil.load())) s_sawLoad = true;
                if (!settling && s_wasSettling) g_menuOnly = g_quickBack.exchange(false) || !s_sawLoad;  // 0.42.0
                static bool s_staging = false;  // 0.62.14
                const bool staging = !settling && !ReturnStageOpen(kReturnLast);
                if (s_staging && !staging && !settling)
                    REX::INFO("Starlight: [resume] every effect has started; fading in ({} BLAS builds queued)", g_queue.size());
                s_staging = staging;
                if (settling || staging) g_settleEndNs = 0;  // 0.5.104; 0.62.14: the fade starts with the last effect
                else if (s_wasSettling || g_settleEndNs.load() == 0)
                    g_settleEndNs = (std::max)(1ll, static_cast<long long>(std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count()));
                if (!settling && s_wasSettling)
                    REX::INFO("Starlight: RT effects back after {:.1f} s (loading and settling, {:.0f} fps rendered)",
                        std::chrono::duration<float>(now - s_offSince).count(), g_fps);
                s_wasSettling = settling;
            }
            static std::uint64_t s_calmSince = 0;
            static std::uint32_t s_lastCapacity = 0;
            // 0.6.92: a burst of over 1000 changed meshes counts as a load only with a load signal from the last 3 s, or
            // when it is huge. Walking through a big dungeon (Lair of the Mantis, 0.6.91 log 20:37-20:41) the game streamed
            // 1000-1800 mesh changes every 10-20 s with no loading screen, and RT went off for 5-11 s each time (14 times in
            // 4 minutes). Real loads open the loading screen within a second and climb to ~20000 settling records.
            const std::size_t backlog = Backlog();  // 0.64.0: far meshes after a load don't count
            const std::size_t streaming = (std::max)(static_cast<std::size_t>(g_scanStats.settling), backlog);
            const bool loadSignal = !g_loadPollWorks.load() || GetTickCount64() - g_loadSignalMs.load() < 3000;
            // 0.42.0: for 15 s after a loading screen lifts, only a huge burst still counts as loading
            const bool afterScreen = g_fastReturn.load() && g_loadPollWorks.load() && !g_screenOpen.load() &&
                                     g_screenClosedMs.load() != 0 && GetTickCount64() - g_screenClosedMs.load() < 15000;
            const bool busy = streaming > 5000 || (streaming > 1000 && loadSignal && !afterScreen);
            {
                static bool s_inBurst = false;
                const bool burst = streaming > 1000 && !busy && !g_sceneLoading.load();
                if (burst && !s_inBurst) ++g_streamBursts;
                s_inBurst = burst;
            }
            const bool calm = backlog < 200 && g_scanStats.settling < 200 && g_tlas.capacity == s_lastCapacity;
            s_lastCapacity = g_tlas.capacity;
            if (!calm) s_calmSince = frame;
            bool loading = g_sceneLoading.load();
            if (busy) loading = true;
            else if (loading && (afterScreen || frame - s_calmSince >= WaitFrames(45, 0.5f, 20))) loading = false;  // 0.5.103: was 90 frames; 0.41.11: 1 s -> 0.5 s
            {
                // 0.48.4: an open loading screen is still a load, however quiet the streaming is. RT used to switch back on
                // in such a lull (2026-12-18 21:44: resumed under the screen, GPU hang 0.55 s later).
                static bool s_held = false;
                const bool screen = g_loadPollWorks.load() && g_screenOpen.load();
                if (screen && !loading && !s_held)
                    REX::INFO("Starlight: loading screen still open: ray tracing stays paused until it closes");
                s_held = screen && (s_held || !loading);
                if (screen) loading = true;
            }
            {
                // 0.49.0 (P45), log only: when the scene already looks ready although the fixed wait after a load is still
                // running. Ready = nothing loading, few builds left, the table size steady, the GPU caught up.
                static std::uint64_t s_readyLogged = 0;
                const std::uint64_t until = g_quietUntil.load();
                if (!loading && !g_sceneLoading.load() && calm && frame < until && s_readyLogged != until && frame >= kRing && FrameDone(frame - kRing)) {
                    s_readyLogged = until;
                    REX::INFO("Starlight: [resume] the scene looks ready {} frames before the fixed wait ends ({} builds queued, {} records settling, "
                              "{:.0f} fps); nothing changes (log only)", until - frame, g_queue.size(), g_scanStats.settling, g_fps);
                }
            }
            // 0.62.14: end the wait as soon as the scene is ready. "Ready" is what the line above has logged since 0.49.0, held for
            // kReadyFrames: in 13 loads it came at the very start of the 180-frame wait.
            if (g_stagedReturn.load() && !g_fastReturn.load() && !loading && !g_sceneLoading.load() && frame < g_quietUntil.load() &&
                calm && frame - s_calmSince >= kReadyFrames && frame >= kRing && FrameDone(frame - kRing)) {
                REX::INFO("Starlight: [resume] scene ready: the wait ends {} frames early; effects start {} frames apart",
                    g_quietUntil.load() - frame, kStageFrames);
                g_quietUntil = frame;
            }
            g_lastFrame = frame;
            if (afterScreen && !loading && !g_sceneLoading.load() && frame < g_quietUntil.load()) {
                g_quietUntil = frame;  // 0.42.0: the settle wait was still running when the screen lifted
                g_quickBack = true;
                g_rrHoldUntilMs = GetTickCount64() + 3000;
            }
            if (loading != g_sceneLoading.exchange(loading)) {
                ForgetReflectionInputs();  // 0.2.63: inputs remembered from before (or during) the load point at freed buffers
                g_quietUntil = frame + (!loading && afterScreen ? 0 : WaitFrames(180, g_settleSeconds, 45));  // 0.3.7: 180 frames; 0.5.103: at most 2 s (at least 45 frames); 0.5.106: ini
                if (!loading && afterScreen) {
                    g_quickBack = true;
                    g_rrHoldUntilMs = GetTickCount64() + 3000;
                }
                REX::INFO("Starlight: scene {} ({} BLAS builds queued, {} records settling): RT shadows {}", loading ? "loading" : "ready",
                    g_queue.size(), g_scanStats.settling, loading ? "paused" : "resumed");
            }
        }
        timer::Stamp(list4.Get(), timer::kAfterBlas);
        if (g_afterLoad && !hold && !SceneSettling()) {  // 0.49.2
            g_afterLoad = false;
            g_farHoldUntil = GetTickCount64() + kFarHoldMs;  // 0.64.4
            REX::INFO("Starlight: [load] wait over after {} frames: building the scene ({} BLAS builds still queued)", frame - g_afterLoadFrom, g_queue.size());
        }
        if (g_afterLoad) g_tlasAddress = 0;
        if (g_settings.tlasEnabled && !hold && !g_afterLoad) {
            soak::CpuScope cpuTlas(soak::kCpuTlas);  // 0.5.208
            recorded |= BuildTlas(device5.Get(), list4.Get(), table, meshes, perScene, frame);
        }
        timer::Stamp(list4.Get(), timer::kAfterTlas);

        if (frame - g_lastLog >= 600) {  // about every 10 s
            g_lastLog = frame;
            if (g_streamBursts) {  // 0.6.92
                REX::INFO("Starlight: scene streaming: {} burst(s) of over 1000 changed meshes with no loading screen, teleport or "
                          "interior change in the last 10 s; RT kept running (before 0.6.92 each paused RT for ~5 s)", g_streamBursts);
                g_streamBursts = 0;
            }
            std::size_t live = 0;
            for (const auto& e : g_entries) live += e.built;
            REX::INFO("Starlight: BLAS: {} live ({:.1f} MB), {} built total, {} queued, {} failed, {} skipped, {} stale, "
                      "{} out of bounds, scratch {:.1f} MB, mesh table {} slots, {} fast-laned (wanted near the camera)",
                live, g_totalBytes / 1048576.0, g_built, g_queue.size(), g_failed, g_skipped, g_stale, g_outOfBounds,
                g_scratchSize / 1048576.0, meshes.sizeBytes / kMeshStride, g_wantedQueued);
            REX::INFO("Starlight: BLAS pool: {} pages, {:.0f} MB reserved, {:.1f} MB in use; {} in-place replacements, {} slot reuses",
                std::count_if(g_pages.begin(), g_pages.end(), [](const BlasPage& p) { return p.res != nullptr; }), g_pageBytes / 1048576.0, g_totalBytes / 1048576.0, g_replacements, g_slotReuse);
            if (g_settings.compact)
                REX::INFO("Starlight: BLAS compaction: {} meshes shrunk since start, {:.1f} MB saved on them", g_compacted, g_compactSaved / 1048576.0);
            REX::INFO("Starlight: meshes: {} in use: {} with positions in the pool, {} in separate buffers ({}), {} skinned, {} over 65536 vertices; {} settling; {} streamed-buffer builds held",
                g_scanStats.used, g_scanStats.inPool, g_scanStats.outOfPool, g_settings.poolOnly ? "SKIPPED: bBlasPoolOnly=1" : "built",
                g_scanStats.skinned, g_scanStats.tooBig, g_scanStats.settling, g_retainedStreamed);
            REX::INFO("Starlight: mesh scan: longest slice {:.1f} ms over the last 600 frames", g_scanMaxMs);
            g_scanMaxMs = 0.0f;
            if (g_settings.tlasEnabled) {
                REX::INFO("Starlight: TLAS: {} builds, {} active instances ({} glass{}, {} first-person player parts; {} left out as too small on screen, VRAM range x{:.2f}), {} descriptors built (capacity {}), result {:.1f} MB, gpuva {:#x}",
                    g_tlas.builds, g_tlas.activeCount, g_tlas.glassCount, g_settings.glassSeparate ? ", skipped by reflection rays" : ", separation off",
                    g_tlas.playerCount, g_tlas.sizeCulled, g_vramScale,
                    g_tlas.lastInstances, g_tlas.capacity, g_tlas.resultBytes / 1048576.0, g_tlasAddress.load());
                const auto& b = g_tlas.breakdown;
                REX::INFO("Starlight: TLAS breakdown: distance <50 m {} | 50-200 {} | 200-1000 {} | 1000+ {}; radius <0.5 m {} | 0.5-2 {} | 2-10 {} | 10+ {}; alpha-tested {}, effect meshes {}, characters {}; duplicates (bVerboseLog only, else 0): {} same mesh at the same place, {} sharing a place with another object",
                    b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], g_tlas.dupMesh, g_tlas.dupPlace);
            }
        }
        return recorded;
    }
}
