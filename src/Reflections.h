#pragma once
#include <filesystem>
// RT reflections (PLAN.md Phase 2). R2: debug views written over the game's probe specular
// (Indirect#0 SV_Target1), right after GatherIndirect's full-screen draw.

#include <Windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>

namespace rt
{
    struct ReflectionSettings
    {
        float debugScale = 1.0f;      // brightness of the debug views
        bool  debugViews = false;     // 0.5.231: [Debug] bReflectionDebugViews: Numpad 0 also cycles the debug views (they hung the GPU in 0.5.230)
        float maxDistance = 3000.0f;  // mirror ray length, world units
        float rtCharacterSoftness = 0.25f;  // 0.91.0: [RT] fRTCharacterShadowSoftness: lamp shadows FROM characters, metres (0 = off)
        bool  glassReasons = false;          // 0.115.3 (P95): bRTRefractionView=2: colour why the glass pass stops at a pixel
        bool  refractionView = false;        // 0.115.0 (P95): [Debug] bRTRefractionView: colour glass by how it is bent
        bool  rtSkinGlow = true;             // 0.115.0 (P93): [RT] bRTSkinGlow: the game's red light through skin, under RT lamps
        float rtSkinSoftness = 0.5f;        // 0.91.0: [RT] fRTSkinSoftness: share of lamp light on skin put through the game's skin blur (0 = off)
        float rtSkinColor = 0.3f;           // 0.107.0: [RT] fRTSkinColor: how much richer skin's colour is under RT light (0 = as the game's)
        bool  rrMirrorRay = true;     // 0.88.0 (P80) benchmark test: false = the RR guides' hit-distance ray meets an empty scene
        float sunIntensity = 1.0f;    // 0.2.26 R3: placeholder hit lighting (R4 calibrates against the game's units)
        float ambient = 0.15f;
        // 0.2.27 (R4)
        bool  startOn = true;         // [RT] iReflections=1: RT reflections on at start (F2 cycles)
        float fadeStart = 0.45f;      // roughness where RT starts fading back to the game's probe reflection (0.2.29: glossy rays)
        float fadeEnd = 0.7f;         // roughness past which only the probe reflection is left
        float blurPx = 10.0f;         // 0.2.29: glossy filter radius in pixels at roughness 1 (x sqrt(roughness))
        float glossRoughScale = 0.46f; // 0.6.63; 0.5.142 (was 0.65); 0.5.24: reflections only (replace-all): roughness x this (lower = sharper, glossier)
        float glossStrength = 1.56f;   // 0.6.63; 0.5.142 (was 0.5, 1.0 from the ini); 0.5.24: reflections only (replace-all): reflection weight x this
        float probeAmbient = 2.5f;    // hit lighting: share of the game's probe radiance used as ambient (0.2.28: was 1.0)
        float minWeight = 0.045f;     // 0.2.28: no ray where the reflection weight is below this
        bool  replaceAll = true;      // 0.2.31: RT at every roughness; the game's cubemap reflection is never shown
        float replaceMinWeight = 0.0f;  // 0.2.31: in replace-all mode, fainter pixels fade out (0.2.34 smooth 0.01; 0.2.37: 0 = trace every pixel)
        int   traceScale = 2;         // 0.2.34: 1 = a ray per pixel, 2 = a ray per 2x2 block
        bool  lampShapeCull = true;   // 0.77.0: tile lamp lists also leave out lamps whose beam misses the tile
        bool  lampGrid = false;       // 0.76.0 (P75): ray hits read a grid of nearby lamps; 0.76.1: off, no gain
        bool  halfRateMoving = false;  // 0.74.1: half rate takes the 4 pixels of a block in turn (as 0.70.0), to compare
        int   samples = 1;            // 0.45.8: glossy rays per cell a frame (trace passes, averaged); the quality level sets it (less noise, more GPU time)
        bool  hitShadows = true;      // 0.2.34: sun shadow ray at each reflection hit
        unsigned smoothGlassTypes = 4;  // 0.2.46: bit n = G-buffer material type n is glass (0.2.47: default type 2 = glass)
        float glassRoughScale = 0.0f;   // 0.2.46: 0 = mirror-smooth glass, 1 = the game's roughness
        int   thinGlass = 1;            // 0.2.51 (G3): RT reflections on thin (see-through) glass: 0 off, 1 on, 2 stage debug view
        float thinGlassStrength = 1.5f; // 0.2.51: scales them (1 = Fresnel of real glass); 0.5.81: default 3 -> 1.5
        bool  thinGlassFallback = true;  // 0.4.10: untagged windows found by "any object in front of the wall"
        bool  thinGlassScoreGate = true; // 0.5.61: only objects the game really draws as glass reflect (smoke filter)
        bool  thinGlassStandoffScore = true;  // 0.5.96: pane-vs-surface test decided per object (stops patch flicker)
        bool  thinGlassScreenColours = true;  // 0.5.95: on-screen hits take last frame's image colour (Shift+Numpad 4)
        float thinGlassBlurPx = 8.0f;   // 0.5.70: blur radius of thin-glass reflections, pixels at 1440p (0 = sharp); 0.5.71: 4 -> 8
        bool  reflShadeCache = true;    // 0.5.75: off-screen reflection hits use each object's learned on-screen correction
        bool  reflSourceView = false;   // 0.5.72: debug: colour reflections by where their colour came from (Alt+Numpad 0)
        bool  reflectSmoke = true;      // 0.5.71: on-screen reflection hits behind smoke take the smoky colour (smoke shows in reflections)
        float thinGlassMinCoverage = 0.001f;  // 0.2.51: OIT optical depth b0 below this = no see-through surface; < 0 = no gate
        bool  localLights = true;       // 0.2.58: light reflection hits with the game's local lights
        bool  offscreenProbeFloor = true;  // 0.5.32: off-screen reflection hits never darker than the game's probe
        float localLightScale = 0.5f;   // 0.2.58: their brightness (0.5.194: 0.5)
        int   localShadowRays = 4;      // 0.2.58: shadow rays per hit (first lights that contribute)
        bool  rtLampSampling = true;    // 0.5.286: [RT] bRTLampSampling: one sampled shadow ray for the other lamps (0.6.0)
        bool  rtLampReuse = true;       // 0.5.287: [RT] bRTLampReuse: that pick carries over to the next frame (temporal reuse)
        float fireFlicker = 0.0f;       // 0.62.13: off (owner; amber lights flickered too). 0.6.60: [RT] fFireFlicker: how much firelight flickers (0 = steady, as the game)
        float fireBrightness = 1.6f;    // 0.6.61: [RT] fFireBrightness: firelight brightness against the game's (1 = the same)
        bool  rtLampSpatial = true;     // 0.5.289: [RT] bRTLampSpatialReuse: and from neighbouring pixels (spatial reuse)
        bool  rtAllLampShadows = true;  // 0.6.74: [RT] bRTAllLampShadows: the game's unshadowed (fill) lamps get shadows too
        int   lampCut = 0;            // 0.74.0: benchmark only: 1 no second soft ray, 2 no grate ray, 4 no lamp shadow rays
        int   lampShadowsSampled = -1;  // 0.5.290: full lamp shadow rays while sampling is on (quality preset; -1 = localShadowRays)
        // 0.3.0: RT diffuse GI (replaces the game's indirect diffuse, GatherIndirect SV_Target0)
        int   giMode = 1;               // 0 off, 1 on, 2 debug: GI light alone on grey surfaces
        float giStrength = 0.85f;       // 0.5.142 (was 1.0); output scale (1 = physical); 0.5.46: was 2 (light surfaces came out white)
        float giBounce = 0.5f;          // share of the game's ambient lighting ray hits (multi-bounce stand-in)
        float giRayLength = 100.0f;     // world units
        float giHistory = 48.0f;        // frames accumulated (more = smoother, slower to react); 0.3.4: 32, 0.4.6: 48
        float giRadius = 6.0f;          // spatial filter radius in trace cells (0.4.6: was 4)
        int   giTraceScale = 2;         // 1 = a ray per pixel, 2 = one per 2x2 pixels
        int   giRays = 1;               // 0.4.8: rays per trace cell (Ultra: 2)
        float screenGlowBoost = 2.0f;   // 0.5.144: GI light from self-lit surfaces (screens, signs) x this ([RT] fScreenGlowBoost)
        bool  giLightCache = true;      // 0.6.3: [RT] bGILightCache: GI hits read a world-space cache of GI light (multi-bounce)
        bool  rtHairLighting = true;    // 0.96.0 (P83): [RT] bRTHairLighting: hair in RT lamps as the game lights it (strand model)
        bool  rtCharacterShadowSide = true;    // 0.100.0 (P87): [RT] bRTCharacterShadowSide: less bounce light on people's shadowed side
        unsigned rtHairShadowDelay = 0;        // 0.104.2: [RT] iRTHairShadowDelay: seconds of RT lamps before hair shadows start (0 = at once)
        bool  rtClothingShadows = true;        // 0.105.0 (P91): [RT] bRTClothingShadows: close clothing too, with darker shadows (needs rtHairShadows)
        bool  rtHairShadows = true;            // 0.103.0 (P90): [RT] bRTHairShadows: hair close to the skin casts soft lamp shadows on it
        bool  rtCharacterCloseShadows = true;  // 0.100.0 (P87): [RT] bRTCharacterCloseShadows: people shadow themselves from about 5 cm (was 20)
        bool  rtLampSkin = true;        // 0.54.0: [RT] bRTLampSkin: skin in RT lamps as the game lights it (two highlights, 0.028)
        bool  terminatorFix = true;     // 0.6.5: [RT] bRTShadowTerminatorFix: lamp shadows skip the object's own facets where light grazes a curved surface
        bool  reflLightCache = true;    // 0.6.5: [RT] bReflectionLightCache: off-screen reflection hits read the GI light cache too
        float giRestirHistory = 16.0f;  // 0.6.14: [RT] iGIRestirHistoryFrames: frames blended while ReSTIR GI is on (faster to react)
        float giRestirMaxBright = 16.0f;  // 0.6.15: [RT] fGIRestirMaxBright: cap on one GI ray's light while ReSTIR GI is on (x exposure white; 4 = old)
        bool  giRestir = true;          // 0.6.13: [RT] bGIRestir: ReSTIR GI (bounce-light rays reuse each other's samples)
        int   giBounces = 1;            // 0.6.142 (P30a): [RT] iGIBounces: 1..3 real bounces for bounce-light rays that land off screen
        bool  giCacheOffscreen = true;  // 0.6.8: [RT] bGICacheOffscreen: GI rays hitting off screen teach the cache (one more bounce ray)
        float screenLightStrength = 2.0f; // 0.6.151: [RT] fScreenLightStrength: how bright screens and signs light things
        bool  screenLightFast = true;   // 0.25.4: [RT] bScreenLightFastShadows: fewer shadow rays where a screen or sign adds little
        bool  screenLights = true;      // 0.6.11: [RT] bScreenLights: screens and glowing signs light their surroundings (RT lamp pass, shadowed)
        float screenLightRange = 60.0f; // 0.6.85: how far from the camera a screen or sign can be and still light things (quality level: Ultra 200 m)
        bool  giCharacters = true;      // 0.55.0: [RT] bGICharacters: bounce light on characters
        bool  giBounceCache = true;     // 0.83.0 (P76): [RT] bBounceCache: off-screen bounce hits reuse recent frames' light
        bool  giHitsUnlit = false;      // 0.82.0 (P76): benchmark only: off-screen bounce hits are not lit (most a cache could save)
        bool  rtao = true;              // 0.57.0: [RT] bRTAO: ray-traced ambient occlusion on bounce light and RT lamp light
        float aoRadius = 1.0f;          // [RT] fRTAORadius: how far a surface looks for things that shade it, metres
        float aoStrength = 1.6f;        // [RT] fRTAOStrength: 1 = as traced, up to 2
        int   aoRays = 2;               // [RT] iRTAORays per cell and frame (1..8)
        int   aoTraceScale = 2;         // [RT] iRTAOTraceScale: 1 = a cell per pixel, 2 = one per 2x2
        bool  giSkyLight = true;        // 0.6.1: [RT] bGISkyLight: escaping GI rays take the sky in their direction (learned from screen)
        float giScreenLight = 1.0f;     // 0.3.3: light taken from last frame's image at GI hits (0 = off, 1 = physical)
        bool  reflTemporal = true;      // 0.3.4: temporal accumulation of RT reflections
        float emissiveScale = 1.0f;     // 0.3.6: material emission at ray hits (0 = off)
        int   emissiveModel = 0;        // 0.3.6: 0 adaptive (2^offset / exposure), 1 luminous emittance (absolute)
        bool  rtLamps = true;           // 0.4.0: the game's lamps are drawn by us with RT shadows (the game's are switched off)
        float rtLampScale = 1.0f;       // 0.4.0: their brightness (1 = the game's)
        float rtLampRadius = 0.25f;     // 0.5.79: lamp size for soft lamp shadows, metres (0 = hard)
        bool  waterReflections = true;  // 0.5.236: [RT] bRTWaterReflections (prototype; runs in the thin-glass pass)
        float waterStrength = 1.0f;     // [RT] fRTWaterStrength
        float waterRough = 0.08f;       // [RT] fRTWaterRoughness (GGX roughness of the reflection, before the blur)
        float waterWaves = 0.15f;       // 0.5.237: [RT] fRTWaterWaves: slope of the animated ripples (0 = flat)
        float waterBase = 0.35f;        // 0.5.239: [RT] fRTWaterReflectivity: reflection weight looking down (rises to 1 at grazing angles)
        float waterBlurPx = 2.5f;       // 0.6.82: [RT] fRTWaterBlurPx: blur radius of the water reflection, pixels at 1440p
        float waterReplace = 0.6f;      // [RT] fRTWaterReplace: how much of the game's own water colour the RT reflection replaces (x Fresnel)
        float rtLampAlphaRadius = 0.012f; // 0.5.234: [RT] fRTLampGrateSoftness: the same for grates, fences, leaves (alpha-tested)
        int   hitLampShadowRays = 0;    // 0.4.5: lamp shadow rays at reflection / GI hits (0 = unshadowed: much less noise)
        int   giLampShadowRays = 2;     // 0.5.136: the same for GI hits only (GI is accumulated over frames, so noise matters less)
    };
    void SetReflectionSettings(const ReflectionSettings& s);

    // Hotkey: cycles off -> RT reflections (5) -> debug views: world normal (1), mirror hit (2), roughness (3),
    // RT reflection colour (4) -> off. Returns the new mode.
    void PrewarmPipelines(ID3D12Device* device);  // 0.6.55: build the RT pipelines in the background at the main menu
    bool PipelinesReady();  // 0.6.88: the background pipeline build has finished (RT passes can run)
    bool LampPipelineReady();  // 0.6.88: the RT lamp shader (built on its own, ~1 minute cold) is ready
    // Benchmark test steps: these paths as they were before their change (0 = everything current)
    inline constexpr unsigned kOldBounce = 1u, kOldSigns = 2u, kOldLamps = 4u, kOldShare = 8u, kOldRate = 16u;
    void SetTestOld(unsigned paths);
    int  CycleReflectionDebug();
    int  ReflectionDebugMode();
    // 0.2.28: live brightness of reflected objects (PageUp / PageDown): multiplies the probe light by `factor`.
    float AdjustReflectionBrightness(float factor);
    // 0.5.28: baseline (everything off) setters.
    void SetReflectionModeRaw(int mode);  // 0 = off (the game's reflections), 5 = RT reflections
    void SetGiModeRaw(int mode);          // 0 off, 1 on, 2 debug
    void SetDirectLightsRaw(int mode);    // 0 = the game's lamps, 1 = RT lamps
    void SetThinGlassMode(int mode);      // 0 off, 1 on, 2 debug colours
    int  ThinGlassMode();                 // 0.5.77 (F8 master switch)
    void SetWaterReflections(bool on);    // 0.31.0: the Water Reflections setting
    // 0.5.126: GPU address of the "glass-tagged but drawn solid" bits (1 per instance record), or 0. Always a UAV.
    D3D12_GPU_VIRTUAL_ADDRESS GlassSolidBits();
    // 0.5.87: GPU time of a recorded call, averaged and logged every 600 frames as "PERF <name>". Channels:
    // 0 GI, 1 RT lamps, 2 thin glass, 3 last-frame image capture, 4 RR guide images. counted = the call recorded work.
    void PassTimerBegin(int channel, ID3D12Device* device, ID3D12GraphicsCommandList* list);
    void PassTimerEnd(int channel, ID3D12GraphicsCommandList* list, bool counted);
    void SetReflectionLook(float gloss, float strength);
    // 0.5.24: live art controls for RT reflections. Each returns the new value (delta 0 = just read it).
    std::uint64_t LoadSkips();                    // 0.45.2: thumbnail / light-copy passes skipped while a save loaded
    float AdjustReflectionGloss(float delta);     // roughness scale, 0.2..1 (lower = sharper)
    float AdjustReflectionStrength(float delta);  // weight scale, 0.5..3
    const char* ReflectionDebugName(int mode);

    struct ReflectionInputs
    {
        D3D12_GPU_DESCRIPTOR_HANDLE gbufferTable{};  // GatherIndirect root table 4 (space4: t1 normal, t2 material, t6 depth)
        D3D12_GPU_VIRTUAL_ADDRESS   perScene = 0;     // PerSceneConstants CBV
        D3D12_GPU_VIRTUAL_ADDRESS   tlas = 0;
        ID3D12Resource*             target = nullptr; // Indirect#0 SV_Target1 (probe specular), in RENDER_TARGET state
        // 0.2.26 (R3): scene records from the global scene table (GatherIndirect root table 1) and the sun direction.
        D3D12_GPU_VIRTUAL_ADDRESS   instances = 0, lods = 0, meshes = 0, tints = 0, indexPool = 0, materials = 0, textureSets = 0;
        std::uint32_t               materialCount = 0;
        D3D12_GPU_VIRTUAL_ADDRESS   vegMaterials = 0, alphaParams = 0;  // 0.2.49: alpha test for reflection rays
        std::uint32_t               vegMaterialCount = 0, alphaParamsCount = 0;
        D3D12_GPU_VIRTUAL_ADDRESS   contactData = 0;  // contact-shadow Data CBV (row 5 = sun direction, camera space)
        std::uint64_t               gameFrame = 0;    // 0.96.0: to tell whether the hair capture is from this frame
    };

    // Records the debug view on `list` (caller restores compute state and the PSO). Returns a reason string.
    const char* RecordReflectionDebug(ID3D12Device* device, ID3D12GraphicsCommandList* list, const ReflectionInputs& in);

    // 0.2.51 (G3): RT reflections on thin glass, right after CompositeMomentBasedOIT. `target` is the HDR scene target
    // (R11G11B10, RENDER_TARGET state); depthIndex / momentIndex are heap indices of the composite's depth and b0 SRVs.
    // Uses the inputs of this frame's reflection pass. Caller restores compute state and the PSO when it returns "applied".
    const char* RecordGlassReflections(ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* target,
        std::uint32_t depthIndex, std::uint32_t momentIndex, D3D12_GPU_VIRTUAL_ADDRESS tlas,
        D3D12_GPU_VIRTUAL_ADDRESS perSceneNow = 0);  // 0.5.83: this frame's PerScene (0 = the reflection pass's)
    int ToggleThinGlass();  // 0.2.55: cycles on -> debug -> off -> on

    // 0.3.0: RT diffuse GI into the game's indirect diffuse target (GatherIndirect RT0, R11G11B10, RENDER_TARGET state),
    // with the same inputs as the reflection pass. Caller restores compute state when it returns "applied".
    const char* RecordGi(ID3D12Device* device, ID3D12GraphicsCommandList* list, const ReflectionInputs& in, ID3D12Resource* target);
    int GiMode();
    int CycleGi();  // on -> debug (GI light alone) -> off -> on
    const char* GiModeName(int mode);
    // 0.4.0: RT direct lighting from the game's local lamps, added into GatherIndirect RT0 (diffuse) / RT1 (specular).
    // While it runs, the game's own tiled lighting skips its lamps (see CaptureLocalLights).
    const char* RecordDirectLights(ID3D12Device* device, ID3D12GraphicsCommandList* list, const ReflectionInputs& in,
        ID3D12Resource* rt0, ID3D12Resource* rt1);
    int DirectLightsMode();
    // 0.57.0: ray-traced ambient occlusion, after GI and RT lamps: darkens RT0 near other geometry. Live test controls.
    const char* RecordAo(ID3D12Device* device, ID3D12GraphicsCommandList* list, const ReflectionInputs& in, ID3D12Resource* rt0);
    void  SetAoMenuOff(bool off);  // 0.62.0: the menu's RT Ambient Occlusion switch (and its benchmark step)
    // 0.5.7: RR raw mode (reflections and GI unfiltered while DLSS Ray Reconstruction runs). Toggle returns the new state.
    void SetRrRaw(int mode);  // 0.5.149: 0 filters, 1 raw, 2 mixed
    // 0.5.13: Ctrl+Numpad 4: the untagged-window fallback of the thin-glass pass on/off. Returns the new state.
    bool ToggleThinGlassFallback();
    bool ToggleThinGlassScoreGate();  // 0.5.61: a key until 0.107.2
    bool ToggleThinGlassScreenColours();  // 0.5.95: Shift+Numpad 4
    bool ToggleReflectSmoke();        // 0.5.71: a key until 0.107.2
    bool ToggleReflSourceView();      // 0.5.72: Alt+Numpad 0
    bool ToggleReflShadeCache();      // 0.5.75: a key until 0.107.2
    float AdjustThinGlassStrength(float factor);  // 0.5.81: a key until 0.107.2; returns the new fThinGlassStrength
    int CycleRrRaw();
    // 0.5.0: DLSS Ray Reconstruction guide images at the DLSS input size, written on `list` (caller restores compute state
    // when it returns "applied"). GetRrGuides: diffuse albedo, specular albedo, normal+roughness, specular hit distance,
    // in PIXEL|NON_PIXEL_SHADER_RESOURCE state.
    const char* RecordRrGuides(ID3D12Device* device, ID3D12GraphicsCommandList* list, const ReflectionInputs& in, UINT width, UINT height);
    bool GetRrGuides(ID3D12Resource* out[4], std::uint32_t& width, std::uint32_t& height);
    // 0.5.23: the game's lit image from just before transparencies, for DLSS-RR (kBufferTypeColorBeforeTransparency).
    void NoteColorBeforeTransparency(ID3D12Resource* tex);
    Microsoft::WRL::ComPtr<ID3D12Resource> GetColorBeforeTransparency();
    void SetColorBeforeTransparency(bool on);
    bool ToggleColorBeforeTransparency();  // a key until 0.107.2; returns the new state
    int ToggleDirectLights();
    // 0.3.3: after the OIT composite: keep this frame's lit image (HDR target, RENDER_TARGET state) and per-pixel distance
    // (depth SRV heap index) for next frame's GI. Caller restores compute state when it returns "applied".
    const char* RecordGiCapture(ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* target, std::uint32_t depthIndex,
        std::uint32_t momentIndex, D3D12_GPU_VIRTUAL_ADDRESS perSceneNow = 0, std::uint64_t frame = 0);  // 0.5.208: + frame (soak thumbnails)  // 0.3.9: OIT optical depth: covered pixels are not used

    // 0.2.58: the game's local-light buffer (TiledDeferredLight cb2 space4, 64 KB) and its index ranges (t0 space4, 48 B),
    // captured when the main view's lighting pass binds them. 0.2.60: copied into our own buffer on that pass's command
    // list (`list`), so reflections read a stable copy. Returns false if the source buffers aren't known upload buffers.
    // 0.4.3: records a GPU copy of them on `list` (changes its compute state: the caller restores it) and returns the
    // slot buffer; switchOff = point the game's ranges descriptor at the slot's emptied copy (byte 65760) now.
    bool IsLightCopySlot(ID3D12Resource* resource);  // 0.49.8: one of our lamp copies
    ID3D12Resource* CaptureLocalLights(ID3D12Device* device, ID3D12GraphicsCommandList* list, D3D12_GPU_VIRTUAL_ADDRESS lightCb,
        D3D12_GPU_VIRTUAL_ADDRESS counts, D3D12_GPU_DESCRIPTOR_HANDLE table, bool& switchOff);
    bool ToggleLocalLights();
    float CycleLocalLights();  // 0.5.192: Numpad 5, 100% -> 50% -> 25% -> off
    float LocalLightScaleNow();
    void SetFillLamps(int mode);  // 0.6.101: [RT] iGameFillLamps
    // 0.6.114 (P7): RT lamp shadows in the game's fog volume and on steam, on by default (0.6.115). Ctrl+Numpad - goes
    // on -> off -> on with blocked light shown red (test). CycleAirShadows returns 0 off, 1 on, 2 red.
    // 0.6.142: a key until 0.107.2 steps the bounces 1 -> 2 -> 3 over the ini value; the benchmark clears it.
    void SetCoverCheck(bool on);  // 0.24.13: run the roof check
    int CameraRoofHits();         // how many of 9 rays up from the camera hit something (-1 = no recent answer)
    int  GlassRefractionMode();  // 0.44.2
    void SetPiloting(bool piloting);    // 0.110.9: glass refraction is left out while piloting a ship
    void SetGlassRefraction(int mode);  // 0.6.137: [RT] iGlassRefraction: 0 off, 1 window pane, 2 thick glass
    void ClearGiBouncesKey();
    bool SetAirShadows(bool on);  // 0.6.122 (benchmark): returns whether they were on
    bool AirShadowsWanted();
    const char* RecordFogShadow(ID3D12Device* device, ID3D12GraphicsCommandList* list, D3D12_GPU_VIRTUAL_ADDRESS tlas,
        D3D12_GPU_VIRTUAL_ADDRESS perScene, D3D12_GPU_VIRTUAL_ADDRESS fogData, D3D12_GPU_DESCRIPTOR_HANDLE uavTable);
    struct SteamInputs
    {
        D3D12_GPU_VIRTUAL_ADDRESS   tlas, perScene, list, index, particles, emitters, transforms;
        D3D12_GPU_DESCRIPTOR_HANDLE uavTable;       // the game's descriptor for the particle light texture
        UINT                        constants[4];   // the game pass's first root constants
        UINT                        level;          // 0..3
        ID3D12CommandSignature*     signature;      // the pass's own indirect dispatch, replayed
        UINT                        maxCount;
        ID3D12Resource*             args;
        UINT64                      argOffset;
        ID3D12Resource*             count;
        UINT64                      countOffset;
    };
    const char* RecordSteamShadow(ID3D12Device* device, ID3D12GraphicsCommandList* list, const SteamInputs& in);
    void ClearScreenLightsKey();
    int PlayerReflectTest();  // 0.62.9: dev test in first person: 0 off, 1 the first-person body in reflections, 2 the third-person one
    int PlayerReflectRaw();  // 0.62.10: the mode, in any view (3 = third-person body with its last pose held)
    bool ThirdPersonView();  // 0.62.5: for the TLAS build (the hidden first-person rig)
    void SetThirdPersonView(bool third);  // 0.53.8: third person or photo mode (lamp shadow rules on characters)
    int CycleLampTestView();  // 0.29.0: lamp test views 0 normal, 1 no shadows, 2 no light, 3 overloaded tiles red (Ctrl+Numpad 6)
    void SetScreenLearning(bool on);  // 0.107.2: video screens teach their glow from the camera view
    bool CharDarkOn();        // 0.99.3: that key was pressed (Blas.cpp logs who is near and has a copy)
    void NoteStrandSource(D3D12_GPU_DESCRIPTOR_HANDLE table, std::uint64_t gameFrame);  // the game's lamp shader's table, from its capture
    bool SkinBlurOn();
    void NoteSkinDeepen(float k);  // 0.106.2: the game's skin colour setting, from the root constants of its lamp shader
    // 0.89.0: called at a SeparableSSS draw with its two input textures (both in shader-resource state). Adds the skin light
    // the last lamp pass set aside. Returns what happened; "applied" = the caller restores pipeline state.
    const char* MergeSkinLight(ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* lum, ID3D12Resource* chroma);
    // 0.102.2: developer (probe key): the middle of every picture the game's skin blur reads, on one frame, as raw files in
    // `folder` (tools/skin_dump.py turns them into PNGs). For the wall sign on people's faces.
    void RequestSkinPictures(const std::filesystem::path& folder);
    bool SkinPicturesWanted(int pass);                     // pass 0 = across, 1 = down
    void NoteSkinPictureTarget(ID3D12Resource* lum);       // 0.110.2: the direct light the blur will write back
    ID3D12Resource* FinalPictureTarget();                  // that texture, while the draw that reads it next is still wanted
    void FinalPicturesTaken();
    void SkinPicture(ID3D12Device* device, ID3D12GraphicsCommandList* list, const char* name, ID3D12Resource* texture);  // in shader-resource state
    void SkinPicturesPassDone(int pass);
    void SkinPicturesTick();                               // once a frame: writes the files when the GPU is done
    bool ToggleOffscreenProbeFloor();  // 0.5.32: a key until 0.107.2
    // 0.2.62: F8: the next thin-glass pass logs what it hits at the screen centre (instance + material record).
    void RequestGlassDump();
    // 0.2.63: drop the remembered reflection inputs and the light copy (call while the scene loads: the buffers they
    // point at are freed and reallocated, and the glass pass must not reuse them on the first frame afterwards).
    void ForgetReflectionInputs();
    void ReleaseRtBuffers();      // 0.81.4: free the per-resolution RT buffers while all of RT is off
    void SweepRetiredBuffers();   // 0.81.4: free retired buffers the GPU is done with (once in a while, whatever is on)
    void ResetLearnedState();  // 0.6.65: fresh, empty glass scores, caches and histories
}
