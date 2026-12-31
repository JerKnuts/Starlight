#pragma once
// Bottom-level acceleration structures built directly from Starfield's own GPU geometry.
// See RT_FINDINGS.md "Record layouts" for the data this reads.

#include <Windows.h>
#include <d3d12.h>

#include <cstdint>
#include <string>

namespace rt
{
    struct BlasSettings
    {
        bool enabled = true;
        int  buildsPerFrame = 128;   // BLAS builds recorded per frame at most
    int  buildsAfterLoad = 128;  // 0.49.2: [RT] iBlasBuildsAfterLoad: the same between a loading screen and the end of its wait; 0 = off
        bool skinGuard = true;       // 0.5.215: [RT] bCharacterShadowGuard: keep character shadow copies inside their usual box
        bool holdScene = true;       // 0.5.216: [RT] bHoldSceneChanges: keep an object's last mesh until the new one's BLAS is ready; sticky kind
        int  budgetMB = 2048;       // total BLAS memory cap
        bool compact = true;        // 0.25.0: [RT] bCompactBlas: copy each static BLAS into its compacted size after building
        int  scanInterval = 10;     // frames between mesh-record scans (0.5.11: 60 -> 10, less pop-in)
        bool poolOnly = false;      // 0.1.27: default off (1 = only meshes whose positions live in the persistent geometry pool)
        bool tlasEnabled = true;
        int  tlasMaxInstances = 262144;  // TLAS instance slots (instance records beyond this are ignored)
        int  tlasMaxExtent = 1000;       // leave out instances larger than this (world units half-extent): sky/planet shells
        bool alphaTest = true;
        bool charBlocks = true;          // 0.106.1: [RT] bCharacterMemoryBlocks: people's memory cut from 64 MB blocks (0.101.3); off = one piece each
        int  refitEvery = 8;             // 0.81.0 (P72); 0.83.3 on: refit character BLASes, full rebuild every N updates (0 = off)
        bool glassSeparate = true;       // 0.2.44; 0.2.50: on, only reflection rays skip the tagged see-through materials: glass (material flags +108 bit 0 clear) gets instance mask 0x02, solid 0x01
        float skinRadius = 20.0f;        // 0.2.32: skinned characters within this distance join the RT scene (0 = none)
        int   skinSlots = 32;            // 0.2.32: at most this many skinned instances (max 128; a character is several)
        float tlasMinAngle = 0.002f;     // 0.5.100: rigid objects smaller than this on screen (bounding radius / distance) are left out (0 = off)
        int  tlasCullDistance = 1500;    // 0.2.3: instances farther than this from the camera are left out (0 = off)           // 0.1.23: alpha-test materials with an opacity texture (leaves, grass, fences)
    };

    // GPU address of the most recently built TLAS (0 until the first build).
    // 0.71.0 (P71): build the per-frame TLAS with PREFER_FAST_BUILD instead of PREFER_FAST_TRACE: the player's switch and
    // the benchmark's own steps.
    void SetFastTlasBuild(bool on);
    void SetBenchFastTlas(bool on);
    void SetFarCharacterSkip(bool on);  // 0.48.0 (off only in the benchmark's test step)
    D3D12_GPU_VIRTUAL_ADDRESS GetTlasAddress();
    // 0.5.203 (audit H1): GPU completion tracking. Each pass that records plugin work ends with MarkRecorded(list, slot, frame):
    // a WriteBufferImmediate (marker-out: written once everything before it in the list has finished on the GPU) of the
    // frame number into a mapped readback slot. FrameDone(f) = every plugin pass of frame f and earlier has finished (true
    // when tracking isn't available, so the old time-based delays still apply). LatestRecordedFrame() = newest frame marked.
    enum MarkSlot : std::uint32_t { kMarkScene = 0, kMarkSun, kMarkReflections, kMarkGi, kMarkLamps, kMarkRrGuides, kMarkGlass,
                                    kMarkGiCapture, kMarkSlots = 16 };
    std::string MarkStates();  // 0.102.1: per effect: last frame recorded / finished by the GPU
    void MarkRecorded(ID3D12GraphicsCommandList* list, std::uint32_t slot, std::uint64_t frame);
    bool FrameDone(std::uint64_t frame);
    // 0.48.15 (audit S6): FrameDone for freeing memory: a marker that never arrives is given up on only after later work finished.
    bool SafeToFree(std::uint64_t frame);
    std::uint64_t LatestRecordedFrame();
    // 0.5.184: every rigid object uses its LOD entry 1 mesh (stable while the game swaps detail). a key until 0.107.2 toggles.
    // The TLAS build and every ray pass read it in the same frame (BuildInstances AlphaTest bit 2, sun AlphaFlags bit 9,
    // reflection Flags bit 21, probe ProbeFlags bit 0).
    bool RigidLod1();
    // 0.5.271: firefight diagnostics (BuildInstances AlphaTest bits 7-8): 1 = characters left out of the RT scene
    // (Alt+Numpad 6), 2 = rigid objects next to a character copy in the record list left out (Alt+Numpad 9).
    std::uint32_t SceneLeaveOut();
    void SetSceneLeaveOut(std::uint32_t bits);  // 0.26.0
    bool ToggleSceneLeaveOut(std::uint32_t bit);  // returns the new state of that bit
    // 0.33.0: the automatic slowdown test (BuildInstances Leave* constants): leave out records [from, to) and / or kinds
    // (1 big near, 2 alpha-tested, 4 untraced); list suspects into the soak log (SUSPECT lines); records scanned.
    void SetSceneTest(std::uint32_t from, std::uint32_t to, std::uint32_t kinds);
    void RequestSuspectList(bool bigNear, const std::string& why);  // false = the records of the current test range
    std::uint32_t SceneRecordCount();
    void SceneBigObjects(std::uint32_t& count, std::uint32_t& lowest, std::uint32_t& highest);  // 0.34.3
    std::uint32_t SceneActiveCount();
    bool MeshShape(std::uint32_t mesh, std::uint32_t& triangles, std::uint32_t& vertices);  // 0.35.3: from the BLAS scan's last record of that mesh
    std::string StateSummary();  // 0.35.0: sizes of the scene builder's own state (STATE line at every load)
    std::string DescribeGuard(std::uint32_t instance);  // 0.5.281: the copy guard's state for a character instance (log)

    void SetBlasSettings(const BlasSettings& s);
    void RequestSkinDump();  // 0.5.52: log the game's records of every skinned character copy (Numpad . probe)

    // 0.1.23: live alpha-test on/off (hotkey). Returns the new state.
    bool ToggleAlphaTest();
    std::uint32_t AlphaTestedInstances();
    void RefitCounts(std::uint64_t& refits, std::uint64_t& fullBuilds);  // 0.81.0: character BLASes since start
    std::string RefitReasons();  // 0.81.1: why copies were built in full while refit was on, since start
    bool AlphaTestOn();
    bool ToggleGlassSeparate();  // 0.2.44

    // 0.2.12: true while the scene is still filling in after a load (many BLAS builds queued or records settling).
    void SetRtOff(bool off);  // 0.83.1: all of RT is off (F8): no scene work either
    bool SceneLoading();
    void SetFastReturn(bool on);    // 0.42.0: bRtFastReturn
    void SetStagedReturn(bool on);  // 0.62.14: bRtStagedReturn
    void SetNearFirst(bool on);     // 0.64.0: bRtNearFirst
    // 0.62.14: after a load the effects start one after another, not all in one frame. The scene, characters and sun shadows
    // come first. Lamps are last: the game's own lamps go off when ours start, and the fade-in starts then too.
    enum ReturnStage { kReturnReflections = 1, kReturnGi = 2, kReturnGlass = 3, kReturnRr = 4, kReturnLamps = 5, kReturnLast = 5 };
    bool ReturnStageOpen(int stage);
    bool RrHeldAfterReturn();      // 0.42.0: Ray Reconstruction waits a little after a fast return
    void NoteLoadPoll(bool works, bool loadSeen, bool screenOpen);  // 0.6.92: from the main thread's load poll (loading screen, teleport, interior change)
    // 0.3.7: true while loading and for ~3 s after the scene reports ready (extended by TLAS reallocations in that
    // window). Every save-load GPU hang so far happened in the first second after "ready", in a reflection/glass/GI pass.
    bool SceneSettling();
    void SetWorldState(bool outdoors, bool dropLeftovers);  // 0.37.20: indoors, records unchanged since outdoors are left out
    std::uint64_t LeftoverBits();  // 0.37.22: the indoor leftover detector's buffer, 0 when it isn't wanted
    bool MenuPaused();  // 0.55.2: a full-screen menu is open
    void SetStarMapOpen(bool open);  // 0.37.6: counts as settling while open (RT passes and tweaks paused)
    // 0.5.104: 0 while settling, then rises to 1 over about 0.75 s (reflections, GI and thin glass fade in after a load).
    float RtFadeIn();
    void WatchInstanceRecord(std::uint32_t record);  // 0.5.172 diagnostic
    // 0.115.1: for the GPU crash report: what the last few scene-list builds ("SFRT Blas tlas") were given to work on.
    void LogSceneBuilds();
    // 0.5.185: Alt+Numpad . (mark): log the character events of the last 8 seconds on the next frame.
    // 0.6.65: throw away everything learned about objects (BLASes, per-object state, caches); applied on the next frame.
    void RequestSceneReset(const char* why, bool keepMeshes = false);
    void MarkCharacterEvents();
    // 0.5.174: [Debug] bVerboseLog (defined in main.cpp). The RT03 diagnostics ([mask], [scene], [watch], [sun],
    // [shadowmaps]) only run with it on.
    bool VerboseLog();
    // 0.5.111: dump entry `material` of every CPU-readable structured buffer in the global scene table (slots 0..63) on
    // the next frame. For finding the material tables of families other than 0 (standard) and 3 (vegetation).
    void RequestTableDump(std::uint32_t family, std::uint32_t material);
    // 0.5.106: [RT] fRtSettleSeconds (wait after the scene is ready) and fRtFadeSeconds (fade-in length).
    void SetLoadTiming(float settleSeconds, float fadeSeconds);

    // Once per frame, on an engine command list that is about to run compute work.
    // `globalTable` is the scene root table (compute root parameter 1, space 2).
    // Returns true if it recorded any commands (the caller must then restore compute bindings).
    // 0.2.3: perScene = PerSceneConstants CBV (camera position for distance culling; 0 = no culling).
    bool BlasFrameUpdate(ID3D12Device* device, ID3D12GraphicsCommandList* list, D3D12_GPU_DESCRIPTOR_HANDLE globalTable,
        D3D12_GPU_VIRTUAL_ADDRESS perScene,
        std::uint64_t frame);
}
