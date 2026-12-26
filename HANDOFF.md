# Handoff

The page a new developer or AI assistant reads first. **Keep it short and current:** replace "Current state" with every
version bump (AGENTS.md); older notes go to [docs/HISTORY.md](docs/HISTORY.md), per-version detail to [CHANGELOG.md](CHANGELOG.md).

_Last updated: 2026-12-23, version 0.64.2._

## Current state (0.64.2)

Release testing (2026-12-23, owner): new game OK, AO keybind (including the settings menu key) OK, loads OK, DLSS off and on OK. The release zip works in a clean MO2 profile. Not tested: AMD (needs a tester). Post: NEXUS UPDATE 0.64.2 (BBCode).txt.

Owner's run on 0.64.2 (2026-12-23, log of 21:57): RT back 0.5-2.5 s after the loading screen closed on 11 loads (was 7-8 s), with thousands of far builds still queued on 10, no load hang. AO pictures look good to the owner. The 50 s without frames at the end of the session was quitting: the owner says it closed fine.

AO preview pictures added (`Nexus Images/Ambient Occlusion`, `@ao` in tools/make_previews.py); not viewed in game.

## Fork patch status (Sonic1SVK/Starlight, `fix/blocker-vram-photo-leftovers`, 2026-12-26)

**Verified:** Windows Release build (`xmake -y`) on this branch/fork.

### Fixes implemented
- **Deferred RT resource cleanup / VRAM leak fix:** `SweepRetired()` added across GI, RR guides, direct lights, AO, and glass reflection passes (`src/Reflections.cpp`) so per-size resources are actually released after menu/resolution/size changes.
- **Photo Mode / Alt+Tab temporal stability:** `PhotoModeMenu` included in pause detection (`PollMenuPause()`), and window focus loss (`GetForegroundWindow()` / process focus + `IsIconic()`) pauses RT passes. On resume/focus restore, call `rt::RequestDlssHistoryReset()` + `rt::ResetSunMemory()` to resync temporal history.
- **Full scene reset cleanup:** `g_leftBits` is retired on full `ApplySceneReset(..., keepMeshes=false)` (`src/Blas.cpp`).
- **<=12 GB VRAM adapter budget scaling (startup):** on adapters with `<= 13 GB` dedicated VRAM, default BLAS budget capped to `384 MB`, TLAS max instances to `196608`, and skinned copies to `16` (when defaults/large values are in use). Runtime VRAM pressure threshold lowered to `82%` with stronger scene-range shrink and eviction of up to 64 built non-queued BLAS entries per check.
- **F8 RT-off VRAM reclaim:** when RT is toggled off (F8/master off / baseline off), pause BLAS build queueing and release per-resolution RT buffers + sun shadow history (`ReleaseRtBuffers()`, `ResetSunMemory()`).
- **Streamline / OptiScaler RR compatibility:** missing `nvngx_dlssd.dll` no longer hard-blocks RR attempt when `sl.dlss_d.dll` is present (OptiScaler/AMD NR path); mixed Streamline DLL versions warn but do not block. RR evaluate/init failures fall back gracefully to DLSS-SR/built-in denoiser (no crash/spam/forced manual toggle each session).
- **Non-NVIDIA / AMD RDNA2 safe-start preset caps (`bNonNvidiaSafeStart=1`):** keep RT reflections sharp (native/preset `traceScale`, forced to `1` on Medium+) and RT sun shadows enabled; default GI/RT lamps/Glass Reflections/AO/glass refraction off for AMD/no-RR safety and VRAM/quality (manual hotkey/OSF toggle still possible; next preset apply re-applies safe defaults; `bNonNvidiaSafeStart=0` disables).
- **Benchmark UX:** live on-screen countdown refreshed every ~2.5s and on step transitions (`Benchmark running (step X/Y, ~Xm YYs left): hands off — ... Alt+F11 to cancel`) + clear finished/cancelled messages. GI is benchmarked with AMD-safe caps when safe-start is active; RT Lamps remain off in AMD safe-start benchmark (RDNA2 cost).

### AMD Radeon RX 6700 XT (RDNA 2, 12 GB VRAM, 2560x1440) real-world test report & remaining findings
Test context: New Atlantis, 2560x1440, AMD Radeon RX 6700 XT (12 GB, ~10058 MB DXGI budget), no DLSS Ray Reconstruction.

**Measured (benchmark / owner test):**
- Base (RT off): ~33 FPS.
- RT Reflections: ~7.1 ms (acceptable, keep sharp at `traceScale 1`).
- GI (Bounce Lighting): ~7.8 ms (acceptable with AMD-safe caps, but no-RR denoising limits close-up quality).
- Glass: ~3.7 ms.
- AO: ~1.2 ms.
- RT Lamps: ~33.5 ms (361 ms frame-1 spike) — dominant RDNA2 bottleneck; defaulted off in AMD safe-start.

**Remaining AMD DXR 1.1 issues (need owner work / design decision):**
- **Temporal ghosting / smearing behind moving NPCs without DLSS-RR:** without AI Ray Reconstruction (RDNA 2 lacks FSR-RR), the built-in temporal filter leaves visible motion trails/smearing on glossy floors behind walking NPCs. Disabling GI/RTAO fixed static NPC face smudging, but moving-character reflection trails remain (needs a better non-RR temporal/motion-vector rejection path for reflections).
- **Glass/glossy-wall flicker / black-white triangles in New Atlantis (even with ThinGlass off):** `bHideGameGlassReflections=true` / `[G2] glass swap` swaps probe cubemaps on glass/glossy walls (e.g. The Viewport facade and door frames). On RDNA2 this causes visible flickering and triangular z-fighting when `ThinGlass` is off or during camera movement. Needs an AMD-safe way to hide game cubemaps without G2 swap artifacts (or disable G2 swap by default on non-NVIDIA when ThinGlass is off).
- **VRAM pressure in heavy texture modlists:** base game can consume ~9.5 GB before RT; with BLAS/TLAS/RT targets the process hit the 12.0 GB physical ceiling before this patch. The new 384 MB/196608 caps + 82% eviction reduce spillover risk but should be validated in the same heavy modlist.

## Previous state (0.64.1)

**Near-first queue order fixed, not run in game.** 0.64.0: 13 loads, no hang, but RT ran while meshes were still building on only 2 (the other 11 waited for the whole queue: 3.3 to 7.3 s from screen close). So the risky path is barely load-tested: 0.64.1 needs the 15 loads again.

## Previous state (0.64.0)

**Near-first mesh building after loads, not run in game** (`bRtNearFirst`, default 1; `NearStep` in Blas.cpp, passes 3/4 in BuildInstances.hlsl; 40 m). Ships to players by default, so it must pass the load test before release; if loads hang, set `bRtNearFirst=0` first to tell it apart from 0.62.14.

## Previous state (0.63.1)

**Safer load settings are now the public default** (`bRtFastReturn=0`, settle 3, 32 builds after load; ini files and code). Not run in game. Release is waiting on the owner's test list: about 15 loads, new game, menus and DLSS off/on, benchmark, then the release zip in a clean MO2 profile.

## Previous state (0.63.0)

**RT AO on Numpad / in every copy** (`iAOKey`, OSF `aoKey`), not run in game. Release blockers still open: run the test list for 0.62.14, and decide the public load default (still instant return, which hung for the owner).

## Previous state (0.62.14)

**Faster, staged return after a load, not run in game.** `bRtStagedReturn` (default 1, ignored with fast return): the wait ends when the scene is ready (`[resume]` lines in the log), then `ReturnStageOpen` starts the effects 6 frames apart, lamps last. Needs about 15 clean loads.
The owner's ini is `bRtFastReturn=0`, `fRtSettleSeconds=3`, `iBlasBuildsAfterLoad=32`. **These are deliberate (three load hangs on 2026-12-22 with instant return); do not change them.** They were wrongly switched to instant return for a short time on 2026-12-23 and restored.
Next if it holds: build nearby meshes first and return RT when they are done (Neon Core dump: 12,005 meshes built, 6,430 used in the scene, 3,879 within 40 m, 2,079 within 20 m), then make this the public default. Risk: the RT scene would run while meshes still build, as in the 0.49.1 hang.

## Previous state (0.62.13)

**Fire flicker off by default** (`fFireFlicker=0`; code kept). To revisit: tell real fires from amber lamps.

## Previous state (0.62.12)

**Soak picture capture off by default** (suspect in load hangs; dev ini keeps it on). Gulskar's amber airlock flicker is probably our fire flicker rule; awaiting their test with fFireFlicker=0.

## Previous state (0.62.11)

**AMD safety** (Boscorodac's freeze): benchmark skips GI and lamps on non-NVIDIA, slow-frame guard at 10 fps, safe start on by default. Not run in game. Still open: why lamps are slow on RDNA3, and whether the hang in dlShadePso is a timeout or a bad access (there was also a page fault).

## Previous state (0.62.10)

**P64 held pose, not run in game.** Mode 3 of Ctrl+Alt+Numpad 4: SkinVertices (Dump 16) does not overwrite the vertices of an unskinned upright body at the camera, so the copy keeps its third-person pose. Unknown: whether the head returns, whether the same slot survives the view switch.

## Previous state (0.62.9)

**P64 test key, not run in game.** Ctrl+Alt+Numpad 4 in first person: reflections may hit the player's body (Flags bit 15 of the reflection pass); BuildInstances keeps only the rig (mode 1) or the upright third-person body (mode 2, AlphaTest bits 29-30); SkinVertices never collapses the unmoving body in mode 2 (Dump 8). Owner to report: does 2 T-pose, how bad is 1 without a head. Result: 1 = arms and hands only, 2 = T-pose, head missing or warped. Proposed next: in first person don't overwrite the third-person copy's vertices (hold the last third-person pose).

## Previous state (0.62.8)

**Test build.** Owner: the body shadow flicker happens while moving; RT Lamps off and "no lamp shadows" stop it; character-casters modes 1/2 don't. Lead (unproven): the copy trails the drawn body while moving, PixelOnCharacter fails there, and its own copy shadows it. Mode 3 (Ctrl+Alt+Numpad 8) drops character blockers on every pixel. If it stops the flicker, fix the recognition / find the lag; if not, the blocker is not a character. PAUSED: the owner could not reproduce it after installing 0.62.8, so mode 3 is untried; continue when they see it again.

## Previous state (0.62.7)

**Not run in game.** 0.62.6's CPU read of the Lods table failed (Map: "0 read" in the log), so it changed nothing. 0.62.7: skin candidates are 32 B (+ icount, first, vcount from BuildInstances' frame) and SkinVertices resolves the current mesh from Lods (+24 or +4, shape must match). The 23:07 mark showed instance 62883 swinging 680 / 2312 / 15370 verts: expect no "[mark] ... mesh a -> b" lines now; if they still appear, records themselves are being reassigned. Still flickering on 0.62.6; arm shadows on the ground gone on 0.62.6 (owner), reason unknown. 0.62.7 run (23:11): 0 mesh changes, no bad copies, so the swap fix works, but the body still flickers. Waiting for the owner's Ctrl+Alt+Numpad 8 result.

## Previous state (0.62.6, the CPU read never ran)

**Root cause candidate for the character shadow flicker, fixed, not run in game.** The owner's mark (22:58) showed 9 player parts switching mesh number every frame (M <-> M+256), numbers moving between parts (same number, other vertex count). Skin candidates are kRing = 5 frames old; UpdateSkinned now reads Lods (+24 stable detail, else +4) for the current number. It assumes the Lods table is CPU-mappable and current: check the log's "[chars] current mesh numbers" line. If absent, Map failed. Full character shadows are the default again. 0.62.5's first-person rig drop also untested. Owner: first-person arm shadows still flicker on 0.62.5, so that drop was not the fix; the old mesh numbers may explain it too.

## Previous state (0.62.5)

**0.62.5:** third person drops drawn tilted rigs 1.5-6 m from the camera (BuildInstances, AlphaTest bit 31), for first-person arm shadows on the ground (owner: all view angles, gone with F8). That the game marks the rig skinned on some frames is an unproven assumption. Not run in game. 0.62.4 and 0.62.5 both need the owner's test.

## Previous state (0.62.4)

**Flicker fix to test.** Owner on 0.62.3: flicker stops only with "no character shadows on characters", so character blockers past 20 cm cause it. 0.62.4: on character pixels only other parts 4-20 cm away cast (`kCharPartReach`). Why far parts are unstable is not known: the log shows about 8 character-copy mesh changes per frame (`[chars] ... mesh changes`), worth investigating (the CPU reads candidates a few frames late). Not run in game.

## Previous state (0.62.3)

**Chasing the third-person shadow flicker.** Owner: RT Lamps off stops it, lamp test view "no lamp shadows" stops it, sampled lamp shadows off does not. Probes showed character parts (hit group 2) blocking at 0.21-0.45 m, differing between probes. 0.62.3 adds Ctrl+Alt+Numpad 8 (dev): normal / character gap 20 cm / no character shadows on characters. Waiting for the owner's result. Not run in game.

## Previous state (0.62.2)

**0.62.2:** lamp shadows between a character's own parts from 4 cm (`kCharPartGap`, `g_partSelf` in RtReflectDebug.hlsl; was 20 cm for everything, so helmets threw almost none). DlShade only. Pipelines pass pso_test. Not run in game. If NPC faces get blotches, raise `kCharPartGap`. The helmet flicker of recording 222320 stopped by itself (owner).

## Previous state (0.62.1)

**0.62.1:** RT AO is soak GPU channel `kGpuAo`, so it counts in benchmark "RT ms" (CSV column "AO ms"). Not run. Astral Lounge benchmark on 0.62.0 is about level with 0.48.2 (Ultra 34.4 fps, High 40.8). Neon Core on 0.62.1: Medium 42.6 vs 45.6 (bounce 3.0 -> 4.5 ms). **Owner decided (2026-12-22): keep 2 bounce rays on Medium.**

## Previous state (0.62.0)

**0.62.0:** RT Ambient Occlusion On / Off in OSF Settings and Gameplay Options (`kMeAo`; new esm ids 0x01000824/25, pex recompiled). Non-NVIDIA cards now start with GI and RT Lamps **on** (owner; `bNonNvidiaSafeStart` default 0; slow-frame guard still active). Not run in game; AMD speed not measured since 0.53.7.

## Previous state (0.61.4)

**0.61.4:** `NameGuarded` in main.cpp (no `GetFullName` on an object without a vtable) and no place lookup on loading screens. For NOMKAZ's new-game endless load (Dump Diver: AV at Starlight.dll+0x16a192 reading 0x60); inferred, no 0.49.7 symbols, and probably not the cause of the hang. Not run in game.

## Previous state (0.61.3)

**0.61.3:** playback no longer freezes the world (`tfc`, not `tfc 1`), owner's choice.

Owner ran playback on 0.61.0 (console setup, bob): "all looked good"; 24 s track, 0.000 m off; RT-on take 19 fps on Ultra. 0.61.2 installed, not run.

**0.61.2:** playback presses E on the achievements message box (`MessageBoxMenu`, name not confirmed in game).

**0.61.1:** Alt+Page Down during a recording ends it (it was silently ignored).

**0.61.0:** walking bob on track playback (`AddBob`, `kBobUp` 3.5 cm, `kBobSide` 2.2 cm). 0.59.0 playback was run by the owner: finished, 0.000 m off the track. 0.60.0 (console automation) and the bob are not run yet.

## Previous state (0.60.0)

**0.60.0:** track playback types `tfc 1` + `tm` into the console itself and undoes both at the end (SendInput; checks the Console menu is open). Not run in game yet.

## Previous state (0.59.0)

**0.59.0:** camera tracks (`src/CamPath.cpp`): Alt+Page Up records the camera while walking, Alt+Page Down (in `tfc`) replays it with RT off then on. Offsets from the 0.58.0 flight: state +0x70 pos, +0x7C pitch, +0x80 yaw; node +0x80 rotation, +0xB0 position. Probe removed. Not run in game yet: check the log's "off the track" distance and whether FreeWalk (state 13, what `tfc` gives) fights the written height.

## Previous state (0.58.0)

**0.58.0:** camera tracks for the YouTube video (owner asked). Step 1: `PollCameraProbe` in main.cpp logs the camera state index, 0x180 bytes of the state and 0x140 of the camera node while flying (`[campath]`). Next: read the offsets from the owner's run, then record / replay (RT off, then on, timed by the clock, `tfc 1` to freeze the world) and remove the probe. Shot list: `VIDEO SHOT LIST.txt`.

## Previous state (0.57.8)

**0.57.8:** Insane bounce rays 4 -> 2 per pixel (owner). Not run in game. If still too heavy: one cell per 2x2 on Insane, or the other Insane settings.

## Previous state (0.57.7)

**0.57.7:** safety net for the menu hang (Gulskar, 0.53.4): `DlssJustSwitchedOff` is part of `MenuPaused` / `SceneSettling`, so no RT GPU work from the moment the game switches DLSS off until it is back on (3 s at most). Owner run: 18 DLSS switch-offs, no hang.

## Previous state (0.57.6)

**0.57.6:** Medium bounce light 1 -> 2 rays (`kGiRays`), after 0.57.5's smoothing was not enough. Owner: "better. good for now". Cost not measured: benchmark it before release. If still splotchy, the other Medium/High differences are hit shadows and lamp shadow count (2 vs 4).

## Previous state (0.57.5)

**0.57.5:** owner: 0.57.4 removed the dots behind people; Low and Medium still splotchy, High+ fine. 1-ray levels now get history 32 and a 1.5x wider, 28-tap filter. Not seen in game. If still splotchy: 2 rays on Medium (measure cost).

## Previous state (0.57.4)

**0.57.4:** firefly cap in `GiTemporal` and character cells also by G-buffer type, for the dots on and behind walking people (only Bounce Lighting off removed them; 0.53.4 had them too). Not seen in game. If dots remain: ReSTIR (`fGIRestirMaxBright` 16, helped a little when off) and the reuse radius are next.

## Previous state (0.57.3)

**0.57.3:** AO default strength 1.6 (owner). **Open:** bounce light splotchy / ghosting / sparkling (owner, 0.57.2); AO off does not remove it.

## Previous state (0.57.2)

**0.57.2:** AO also on clothes (type 4) and hair (type 8); skin (1, 3) and eyes stay out (`AoSkip`: type 4 with baked AO < 0.1 or skin within 3 cm on screen). The eye test is not checked in game. Type 1 may be hair (RT_FINDINGS "Skin and eyes"); it is left out to be safe.

## Previous state (0.57.1)

**0.57.1:** AO default strength 1.3 (owner tested 0.57.0: "looks good", a little stronger). 0.57.0 run log: AO 0.77-0.84 ms GPU at 3440x1440, 10-16% of rays hit, no [W]/[E] lines. Not yet seen at 1.3.

## Previous state (0.57.0)

**0.57.0: ray-traced ambient occlusion (P60), on by default.** `RecordAo` (Reflections.cpp) runs after GI and RT lamps and multiplies RT0: `AoTrace` / `AoTemporal` / `AoApply` in RtReflectDebug.hlsl, same root signature and constants as GI, timer channel 12, `[AO]` log line every 10 s. Alt+Numpad / * - +. All pipelines pass `tools/pso_test` (build it with `xmake -P .`, plain `xmake` there builds the parent project). Built and installed, **not run in game**. Next: owner looks at it; tune radius / strength; benchmark cost. Watch for LOD rings (same self-hit skips as GiTrace).

Also from the 0.56.0 run log: the light cache answered only 1-2% of lookups by 22:09:10 in a busy spot.

## Previous state (0.56.0, removed)

**0.56.0: four bounce light test switches for missing dark spots, all off** (Alt+Numpad / * - +, `bGITightReuse`, `bGITightBlur`, `bGILessFill`, `bGIHitShadows`; GI pass Flags bits 10, 11, 12, 18; benchmark steps "TEST: ..."). Built and installed, not run in game. The owner's installed ini was left alone (missing keys = off). Next: owner A/Bs them; keep what helps, then consider short-range contact AO (P60). Research: the game's Composite applies min(baked AO, sampled AO x k + 0.1) to indirect diffuse, ours included.

## Previous state (0.55.2)

**0.55.2 (test): no plugin GPU work in full-screen menus, pause menu included** (`PollMenuPause` each frame; `rt::MenuPaused` gates the BLAS/TLAS build and the lamp copy). For the Nexus menu crash (therealfluffybutt). Owner tested: working, 25 menu openings, no crash.

## Previous state (0.55.1)

**0.55.1: little reflection history on characters** (`ReflCharacterCell` in ReflTemporal; mark = top bit of the history normal, read by TraceGlossy). Not run in game. TraceGlossy was edited: watch for GPU hangs (see 0.37.32).

## Previous state (0.55.0)

**0.55.0: bounce light on characters (P61)** (GiTrace: 8 fixed rays on hit group 2 cells; GiResolve keeps the game's value on type 4 only; Flags bit 14, `bGICharacters`). Not run in game. Risks: facets or patches from only 8 directions, self-shadow from the morph-less copy, GPU cost close up.

## Previous state (0.54.0)

**0.54.0: skin shading in RT Lamps** (type 3: F0 0.028, two highlights from albedo alpha; DlShade, Flags bit 10 = off, `bRTLampSkin`). Not run in game. Check with a probe on a cheek: `skin shading there: used`, and an alpha that is not 0 or 255.

## Previous state (0.53.11)

**0.53.11: slow-frame guard holds at start-up, main menu, loading and full-screen menus** (`g_guardHold`, set in `PollLoadReset`). Not run in game. Check: no `[slow frames]` line on a normal start.

## Previous state (0.53.10)

**0.53.10: character lamp diffuse goes to RT1** (DlShade, types 1/3/4/8), so Composite's AO term no longer darkens it. Installed, not run in game. Compare faces and eyes with RT Lamps on/off. If skin still looks wrong, the next step is to read the game's skin path in TiledDeferredLight (PSO 11809): RT lamps use plain Lambert + GGX with no subsurface.

## Previous state (0.53.9)

**0.53.9: black eyes fixed in `GiResolve`** (RtReflectDebug.hlsl): G-buffer types 1/3/4/8 keep the game's indirect value. Eye pixels have baked AO near zero, and resolve multiplied by it. Not run in game. Check: eyes and faces match Bounce Lighting off; nothing else lost bounce light (leaves are type 2, not excluded). RT Lamps still dims eye whites and reddens skin a little (open issue).

## Previous state (0.53.8)

**0.53.8: third-person lamp shadows on characters** (AleGR93). `kCharOwnLightGap` / `kCharCamLampDist` are off when the camera is third person or photo mode (DL pass `Flags` bit 9, set from `PlayerCamera` in `PollLoadReset`). Owner confirmed the shadow shows (2026-12-21); robot shooting not reported. Check: `[camera]` log lines follow the view; close lamps shadow the character; no huge flickering shadow when shooting a robot in third person. Characters still get no RT bounce light (P61).

## Previous state (0.53.7)

**0.53.7: GI trace calls `ShadeHit` once** (RtReflectDebug.hlsl `GiTrace`: job loop; `GiBounceTrace`, `GiCacheLearnTrace` only trace now). RDNA3 scratch 15648 -> 4240 bytes a thread, 804 -> 150 KB (Radeon GPU Analyzer, gfx1101). Built and installed, not run in game. Check: bounce light unchanged on NVIDIA (including Insane, screens, signs), bounce ms, `[gicache]` figures; then a tester run on AMD. Lamps (~4.5x slow on AMD, little scratch) are still unexplained. **Keep GiTrace at one ShadeHit call.**

## Previous state (0.53.6)

**0.53.6: slow-frame guard** (main.cpp, thread next to the GPU crash watchdog, `bSlowFrameGuard`): under 4 fps for 8 s switches GI off, then RT Lamps; skipped while loading, game not in front, benchmark running (`g_quietMessages`), master off. Not tested in game. AMD: GI is ~12x a 5080 per pixel (not 100x); measured with Radeon GPU Analyzer: the GI trace shader needs 15.6 KB scratch per thread from ShadeHit inlined x6 (1.9 KB with one call). Next: rework GiTrace to one ShadeHit call; see "AMD SLOW PATH" in OPEN ISSUES.

## Previous state (0.53.5)

**0.53.5: AMD safe start** (main.cpp, frame 30 hook, `bNonNvidiaSafeStart`): non-NVIDIA cards start with GI and RT Lamps off. Reason and numbers: OPEN ISSUES "FIRST AMD LOGS" (Boscorodac). Still to do: find the slow GI/lamp path on RDNA3, a slow-frame watchdog. The menu still shows GI/Lamps On (its first read does nothing), the key or Off then On turns them on.

## Previous state (0.53.4)

**0.53.4: default quality Medium (2)** in: OSF schema (`quality` default "medium"), `tools/make_options_esm.py` (QUALITY_DEFAULT, ESM regenerated), main.cpp (`g_iniReflQuality`/`g_iniShadowQuality` and the ini read defaults), SettingsPage.h, `dist/Starlight.ini`, `dist/Starlight.release.ini`, README and the Nexus description files. The Tester zip now also starts at Medium (`setv` in make_tester.py). 0.53.3 (cache cell life) is still waiting for a run.

## Previous state (0.53.3)

**0.53.3 (not yet run): light cache cells live 1800 frames (fade 300) instead of 600 / 200** (`kCacheLife`, `kCacheFade` in RtReflectDebug.hlsl). Cause of the owner's black squares in the reflection of a desk back: off-screen cells expired; looking at the surface relearned them. If it is not enough: the table is only 2^18 slots (4 MB; layout also in Reflections.cpp 1621/1796 and RtReflectDebug.hlsl GiPrevOffset ~4777), "cache answered" fell to 4-33% in a crowded spot, so capacity may be the next suspect (resize all three together), and a brighter fallback than `ambient` when coverage is low.

## Previous state (0.53.2)

**0.53.2:** `make_release.py` also drops the whole "Debug keys" group from the Nexus schema. Release OSF page = Keys (RT on/off, benchmark), Effect keys (Numpad 0-9, probe).

## Previous state (0.53.1)

**0.53.1:** `tools/make_release.py` strips `overlayKey` from the schema it puts in the Nexus zip (owner: no info panel key in the release). Everything else as 0.53.0 below.

## Previous state (0.53.0)

**0.53.0:** (1) All 17 keys are OSF key settings (`rt::osf::kKeyNames` in SettingsPage.h = schema keys, order matches the `kMap` table in `PollGameOptions`; menu value wins unless left at the menu default, then the ini value stays). Release labels: Numpad 0 Reflections, 1 GI, 2 Lamps, 3 Sun, 4 Glass Reflections, 5 RR, 6 Water, 7 Refraction, 8 Reflection Amount, 9 Quality, '.' probe. (2) `tools/make_release.py` now builds the Nexus ini from `dist/Starlight.release.ini` (hand-written, ~100 lines); when you add a player-facing setting, add it there too. Defaults of omitted settings equal the full ini except iSunShadows=2, bDLSSRayReconstruction=1, bProfiler=1 (written in the short ini). Tester zip and dev copy keep the full ini.

## Previous state (0.52.0)

**0.52.0: keys in the OSF Settings menu.** Schema `dist/SFSE/Plugins/OSF/Settings/schemas/starlight.json` has a "Keys" group (type `key`, allowUnbound): masterToggleKey F8, overlayKey F7, benchmarkKey F11. `SettingsPage.cpp` reads them with `GetKey` (0xFF = unbound = 0) into `Values`; `PollGameOptions` applies them (menu value wins unless left at its default, then the ini value stays). Overlay got `SetKey`. Untested in game: check the OSF menu shows the three key rows and the `[keys] from OSF Settings` log line.

## Previous state (0.51.0)

**0.51.0: key names in the ini.** `ReadKey` in main.cpp (before `LoadSettingsAndTools`) parses names ("F9", "Numpad3", "Insert", "None") or numbers for every `i...Key` setting (17 reads). Asked for by SkyBorik (F8 clashes with quickload). Not done: in-game rebinding menu. Overland now loads together with Starlight (0.50.2 chains onto its D3D12CreateDevice hook; 0.50.3 `[audit]` log lines show it patches device slots 8 and 14); owner reported the earlier invisible-deformation problem did not come back, cause unknown.

## Previous state (0.50.3)

**0.50.3: `[audit]` diagnostic only.** Overland now coexists (0.50.2 chains onto its D3D12CreateDevice hook, RT works) but its deformation texture is invisible with Starlight loaded, even with F8 off (vehicle physics fine). Its DLL strings include "TEXTURE02 DX12 initialization unavailable, deformation only". The new `rt::AuditVtable` logs per-module ownership of device and command-list vtable slots at install, +20 s, +90 s. Next: read those lines, find what Overland patches and what our hooks overwrite or break.

## Previous state (0.50.2)

**0.50.2: Overland (Starfield Offroad) conflict fix.** Its plugin redirects the `D3D12CreateDevice` IAT slot before us; the old exact-match check skipped all device hooks, so no heap tracking, no scene table, no TLAS (log: "import mismatch", heap index 4294967295, plugin GPU 0.00). `InstallDeviceCreationHook` now chains on top of any executable redirect and logs the owning module. Needs a run with Overland to confirm; read the log for "chaining on top of it" and RT passes actually running. Overland also replaces `shaderspc_dx12_105.fxp` (not the cause).


**0.50.1 (measured: Ultra lamps 8.3-8.6 ms, keep; High 9.5 then 9.2 in two launches vs 8.3 on 0.49.13, cause not isolated): P50 removed** (`kLampHist` 3 again), finished test steps removed (switches stay in the code, unused). Compare Neon lamp pass with 8.0 ms (0.49.13) and 9.3-9.7 (0.50.0).

**0.50.0 (benchmarked in Neon: switches confirmed, no visible difference, lamps +~1.4 ms vs 0.49.13; suspect P50 arrays): P49/P50, P52, P54; R2 and R3 active for the first time** (their switch bit was overwritten by the fade-in; flag bits 24-29 are the fade now, 30/31 test switches, `rt::kOld*`). After the benchmark, check the log for `[test] ... switches sent` and compare each step. P53 not built (needs previous lamp state).

**0.49.13 (its benchmark was old against old, see 0.50.0): R3/P51**, `EmPick` picks by area from `kEmTris`=4 candidates (flag bit 30 in the lamp dispatch = old). R2 from 0.49.12 is also still unmeasured. Benchmark has a step for each.

**0.49.12 (not yet run): R2**, `GiRestirSpatial` Jacobian un-inverted (flag bit 30 = old, benchmark step only). Look at indirect light; compare the pictures of the two steps.

**0.49.11 (measured, keep): P48**, lamps 15.8 -> 11.2 ms at Ultra, pictures match. Next build: fix the "GPU load %" CSV header. P48, `RtDlShade4CS` (`DL_EXACT=4`) chosen per dispatch when the preset asks for <=4 shadowed lamps; 8-slot fallback. Benchmark test step forces the 8-slot one.

**0.49.10 (not yet run): benchmark records card clocks, power, temperature, load** (`src/GpuStats.h`, NVML). Purpose: explain Ultra steps differing between launches (OPEN ISSUES). Compare them next time benchmarks run.

**0.49.9 (not yet run): P47**, unused lamp scoring removed from `DlCull` (only `RtDlCullCS.h` changed). Gain not measured.

**0.49.8 (not yet run): two fixes from the 0.49.5 research report** (lamp copy skips our own edited table entry; `RrGuides` ray flags). Next from the report: GI spatial weight (R2, looks inverted), P47 leaner lamp culling, one at a time with picture and frame time comparison.

**0.49.7 (owner): 1 s fade after a load** (`fRtFadeSeconds=1`).

**0.49.6 (owner): instant return after loads in every build** (settle 0, fade 0, fast return 1, `iBlasBuildsAfterLoad` 0). The load hang is not fixed. Open: two hangs as a full-screen menu opened (OPEN ISSUES); fix idea declined for now.

**0.49.5 (confirmed by the owner): black dashes on off-screen walls in reflections.** The 0.5.193/0.5.222 off-screen cap now allows 1.5x the object's screen level (`LevelOf`).

**0.49.4 (confirmed): grain while moving.** Reflection cells hold roughness8 + hit distance8 (`ReflPackRoughHit`); `ReflTemporal` reprojects the reflected image on smooth surfaces and keeps 80% while moving. 0.49.3 removed the ghosting (owner).

**0.49.3 (not yet run): reflection ghosting.** The trace pass blended last frame at the same screen cell with no reprojection (`ReflScreenMotion` now gates it). Still open if ghosting remains: `ReflTemporal` follows the surface, not the reflected image (needs the hit distance stored per cell).

**0.49.2 (not yet run): load hang test.** From a loading screen closing until its wait ends: `iBlasBuildsAfterLoad=32` builds a frame and no TLAS (`Blas.cpp`, `g_afterLoad`). Log: `[load] until the wait ends` / `[load] wait over`. Cause of the hang still unknown.

**0.49.1 (not yet run): dead bodies losing shadows up close** fixed in `BuildInstances.hlsl` (player tag: `Upright`, `NoRoll`). Not explained yet: a gun-shaped shadow on the floor in the same recording, probably the own weapon.

**0.49.0 (not yet run): audit batch 3** (CHANGELOG): proof-based GPU frees (`rt::SafeToFree`, S6; no queue-submission fence), `[Debug] bHitNoGameBuffers` (S11), lamp and CPU speed changes (not measured), benchmark percentiles, `tools/compare_pictures.py`, `[resume]` log line. Left: P40, P41, P42 (each needs design work and in-game comparison), S10.

**0.48.14:** overlay CPU use and load-screen warning spam fixed (CHANGELOG). The 0.48.12 run of 01:46 reached the game and ran 13 minutes with no load hang and no error lines; findings are at the top of OPEN ISSUES.

**0.48.13:** the overlay opens vertically centred at the right edge (`src/Overlay.cpp`). The dev mod folder is now `C:\GTS\mods\[NoDelete] Starlight Dev`.

**0.48.12 (in test): S5, S7, S12, water clock, small items** (CHANGELOG). Not done from the audit's batch 2: S10 (counting invalid rays needs GPU counters in several shaders). `FREEZE` lines on loading screens were left in on purpose while the load hang is open. S5 covers the lamp pass only; reflection, GI and glass passes still bind the TLAS address for missing records.

**0.48.11 (in test): S4** (miss check in `LampShadowHit`). **Shader compiler pinned:** DXC 1.8.2502.8 in `C:\Users\knuts\Desktop\Starfield Modding\dxc-1.8.2502` (outside git; official GitHub v1.8.2502 zip). The shipped headers were built with 1.8.2502.11; .8 gives the same instructions for all 34. After a shader change, restore headers whose instructions did not change. The water ripple speed fix is no longer blocked.

**0.48.10 (in test): quick audit fixes** S2, S3, S8, S9 and small ones (CHANGELOG).

**[0.49.5 timing and hang analysis](docs/Starlight-0.49.5-Ray-Tracing-Research.md), 2026-12-19.** Both guide resizes preceded menu-open. P58-P59 parked per owner. Leave the load settings as set. The 0.49.7 DLL still contains the incompatible RR guide flags. Lamps, GI and reflections accounted for 85.7% of measured RT pass time in the selected 0.49.5 windows. No runtime changes from this review.

**Ray tracing research, 2026-12-18.** [Findings and tests](docs/Starlight-0.48.9-Ray-Tracing-Research.md). The installed RR guide combines incompatible DXR flags. The GI spatial weight appears inverted. Both scratch alternatives compiled. Test each separately from the ongoing profiler trial. No link to the hangs established. P47-P57 recorded. No runtime changes.


**0.48.9 (in test): the profiler resolves only the timestamps it wrote** (`rt::timer::EndFrame`, GpuTimer.cpp). Audit finding S1 / A1; not shown to explain the load hang. Test: ordinary loads with the profiler on and the Aftermath monitor off. Audits: `docs/AUDIT_2026-12-18_COMBINED.md` (S2-S12 still open, including the automatic slowdown test, S8).

**Engineering review, 2026-12-18.** [Report and tests](docs/Starlight-0.48.8-Engineering-Audit.md). A CPU mock reproduced the profiler resolving unwritten queries and one unchanged mesh entering the queue 70 times. First isolate the scene/sun profiler with the load settings held fixed. Neither defect is proven to explain the hangs. The latest reviewed play logs were 0.48.6. No runtime or INI changes from this review.

**Where things are (2026-12-18)**
- 0.48.3 is committed and pushed (`d110de1` on `main`), with a GitHub pre-release v0.48.3 carrying the Nexus zip (`build/release/Starlight Ray Tracing.zip`). The owner was updating the Nexus page (https://www.nexusmods.com/starfield/mods/19006); the upload is not confirmed.
- Installed: 0.48.12 in `C:\GTS\mods\[NoDelete] Starlight Dev` (then 0.48.14) (don't overwrite its ini). `C:\GTS\mods\Starlight Ray Tracing` still holds 0.46.8.
- Uncommitted: P39 (easier install) in `OPEN ISSUES.txt` and `docs/PLAN.md`, and this handoff. Never commit or push unless the owner says so.
- Untracked on purpose: `DISCORD POST.txt`, `REDDIT POST.txt`, `NEXUS STICKY POST (BBCode).txt`, `NEXUS UPDATE 0.48.3 (BBCode).txt`, `Nexus Images/` (keep out of git). The Discord and Reddit drafts still give 0.46 fps. r/starfieldmods bans AI-written posts: write no posts or replies for it.
- Benchmarks: `C:\GTS\profiles\RT Clean\StarfieldPrefs.ini` is at its normal 3440x1409. For a benchmark set iSize 2560x1440 with the game closed (the owner sets Windows too), and switch back after.

- Release tools: `py -3 tools/make_release.py` (Nexus zip), `tools/make_tester.py` (after every build), `tools/make_dev.py`; `tools/make_previews.py` (menu pictures). Public keys: F8 all off/on, Alt+F11 benchmark, Numpad 0-9 the menu settings, Numpad . probe. Other older notes moved to `docs/HISTORY.md`.

**What changed since the released 0.46.8**
- Reflections trace once a frame (the extra passes repeated one ray); mirrors are traced again.
- Character copies over 20 m update every third frame (`kFarCharDist`, `kFarEvery` in Blas.cpp; keep kFarEvery odd). Benchmark test step: "TEST: far characters updated every frame".
- Menu, ini, README and preview-picture fps figures from five places.
- Measured (RTX 5080, 2560x1440, DLSS Quality, same five places, 0.46.2 -> 0.48): Low 53 -> 60, Medium 41 -> 50, High 37 -> 44, Ultra 33 -> 40, off 106. Chart: `Nexus Images/Performance/01 Average fps by quality level - 0.48 vs 0.46.png`.

**Open**
- **GPU hang on loading** (6 on 2026-12-17, on 0.46.10 to 0.48.2; last passes differ; Windows logged GPU resets daily since at least 12-09). Not shown to be caused or not caused by the mod. The PC was restarted 12-18 18:44 (first time since 12-16). Owner: loads without Starlight worked every time (number not stated). A 0.48.3 run at 18:47 (4.7 min) also loaded with no hang and no errors. Then with 0.48.3 enabled: 3 loads fine (21:24-21:27), the 4th hung at 21:30:16, so the restart did not fix it and Starlight is now the main suspect. New finding: the Windows log (nvlddmkm event 13) shows shader **MMU faults** at that second (a shader touched unmapped memory); the 12-17 21:43 load hang has them too, as did the Ebbside crash (our bug, fixed 0.44.5). Last pass "SFRT Blas skin #3", 0.6 s after RT resumed; not proof it is the faulting one. Aftermath dump of the 21:44 hang (`analysis/aftermath/starfield-49124-20261218_214410.nv-gpudmp`): **DMA page fault** (a copy, not a shader; no event 13 this time), no shader running; the two executing commands have only Starfield.exe / D3D12Core frames (a tail-calling hook of ours could be hidden). Lead from the logs: `loading` in Blas.cpp (~line 2879) does not check `g_screenOpen`, so RT resumed twice **while the loading screen was still up** (21:44:02.89, 09.87), the hang 0.55 s after the second. **Built and installed as 0.48.4** (not proven): stays paused while the screen is open. **It did not stop the hang** (21:48:23 on 0.48.4: paused the whole screen, hung 0.66 s after RT resumed; dump `starfield-47388-...214823`, DMA page fault again; its Starlight frames are only our H_ExecuteIndirect pass-through of the game's calls). All three timed hangs today fit "fault within about a second of RT resuming" (21:30 by the driver event time 21:30:16; FG had just switched on in two of them, off in one). Next proposed (`bRtFastReturn=0`, `fRtSettleSeconds=3`, ini restored afterwards). **Result: hung at 21:56:31 with RT still paused under the loading screen**, so RT resuming is not the trigger. Dump `starfield-19636-...215631`: page fault, **Read of 0x8888b8d000, address not translatable**, graphics engine, no resource known for it; last pass the TLAS build. While paused Starlight still builds BLASes (from the game's vertex/index buffers, Blas.cpp ~702) and the TLAS every frame. **0.48.5 (built, installed, in test)** records no Starlight GPU work while the loading screen is open. **First run hung (22:00:10), and 0.48.5 has a bug of its own:** the hold worked (gpu_rt 0 under the screen), but the BLAS queue was not drained and filled with duplicates (204,794 entries for a 16k-slot mesh table; Blas.cpp ~341 / ~361 clear `e.queued` without removing the entry), and the hang came 0.4 s after work resumed. This dump differs: device state "Hung", no page fault. So this run says nothing about the hold. **0.48.6 (built, installed, in test)** removes the duplicates when the screen closes. **Result: 5 runs loaded, the 6th hung (22:10:51).** Queue now 6,514 at close (223,546 repeats removed). No hang under the screen in any of them; this one came 1.6 s after close, 0.4 s after RT resumed, the backlog of ~6,500 BLASes having been built in about a second; last pass GI trace; dump `starfield-22076-...221051`: "Hung" (timeout), no page fault, Starlight work executing. Next proposed (ini): `bRtFastReturn=0`, `fRtSettleSeconds=3` again, now with nothing running under the screen (**set in the owner's Dev ini, in test; keep them: they are the defaults since 0.48.7**). So far 6 logged loads (22:16 to 22:26), RT back about 4.2 s after the screen closed, none hung; the 22:26 run ended about 1 s after RT came back. Not enough yet (the previous setting ran 5 clean before hanging); more loads wanted before building it in. Owner ran more (22:30 to 22:38): none hung; at least 12 delayed loads on record with no hang (older run logs rotate away). All with the Aftermath monitor on, which changes timing: confirm with it off. **0.48.7 (built, installed)** makes the two values the defaults in code and dist ini; to test with the monitor off (Reset to Default first). 0.48.8 only lengthens the fade-in (fRtFadeSeconds 3). Owner wants RT back sooner after a load: find a way that does not bring the hang back. No load batches: the owner plays normally and reports hangs (Aftermath monitor reset to Default and closed, 2026-12-18). **Trial: `fRtSettleSeconds=1.5` in the owner's Dev ini only** (default stays 3). Timing after a screen closes: ~1.5 s until the build queue is drained and "scene ready", then the settle wait; the builds do not overlap the wait, so spreading them would not save time, and why waiting helps is not known. If it holds up over normal play, make 1.5 the default; if it hangs, back to 3 (splits "our builds read freed game buffers" from everything else). No PDB is built; an address was named by relinking with /MAP and matching bytes. Monitor left on (Global; Reset to Default when done). Lead, weak: soakThumb was the last pass in 3 of 6 (`bSoakMonitor=0` would test it).
- Not yet checked in game: 0.48.3 menu text and preview pictures; distant people with the slower updates; the look of reflections.
- Airlock leaking red lamp light: parked by the owner.
- Nexus comments: a DLSS Unlocked user (Starlight only looks for Streamline files beside the loaded `sl.interposer.dll`; `bDLSSRayReconstruction=0` hides the notice; their log was requested); an install-experience comment (P39). Nexus listed OSF Settings as "Required"; it is optional, a new note was suggested.
- Tester logs and benchmarks: read each whole log, list findings, fix in the next version, add the tester to the Nexus shout-outs.

## Earlier (0.37.17)

- 0.37.17 (built, not yet seen): owner wants RT reflections, so 0.37.16's "satin floors keep the game's reflection" is
  undone. Instead every our-shaded off-screen hit on a non-metal surface is floored at half the probe brightness
  (TraceGlossy). Screen-sourced hits are untouched. If still bad: the glass-flagged interior pieces (0x02 invisible to
  reflections until scored 0x03; material 2739 / 1270) are the next suspect.

## Earlier (0.37.16)

- 0.37.16 (built, not yet seen): MAST still bad on 0.37.15; satin non-metals (roughness >= 0.3) now keep the game's
  reflection. The underlying fault is not fixed: off-screen reflection content there is far darker than the game's, and
  interior pieces with glass flags (material 2739, 1270) switch glass -> drawn-solid as they are seen. Also: in interiors
  the Numpad . probe logs no PROBE object lines (the sun pass does not run there).

## Earlier (0.37.15)

- 0.37.15 (built, not yet seen in game): MAST floor reflections (owner: bad on Maximum and Medium, fine with Numpad 0).
  Gloss boost now fades 0.2-0.35 roughness; off-screen hits floored at half the probe's brightness. Ceiling-light probes
  (22:55-22:56): the owner has not said what is wrong with them.

## Earlier (0.37.14)

- Owner on 0.37.14: popping stopped, dark V gone. Open now: MAST floor reflections (probes 22:53:59-22:54:00): Reflection
  Amount Maximum turns a roughness-0.32 floor into a near mirror (weight 0.88). Asked the owner to compare with Default.
- 0.37.14 (built, not yet seen in game): popping: the sun watch (run 22:41) logged 27 blinks; half-rewritten records at
  10-40x size. BuildInstances "size settle" (LodPrev +32*2^19, buffer now 24 MB). Also ContactShadow ignores opaque back
  faces (dark V, probe 22:43:22). If popping remains, read SUNWATCH again: blinks with no size jump have another cause.

- 0.37.13 (built, not yet run): owner says shadows still pop on 0.37.12 (recording 223454: a big shadow for 0.25 s at
  7.1 s, about 22:33:25.6, matches soak picture 00125). The log could not name it. New diagnostic "sun watch"
  (RtShadows.cpp RecordSunWatch, RtProbe.hlsl SunWatch, soak monitor only): read the `SUNWATCH` lines after the next run.
  If a pop is seen with no SUNWATCH line, it is not the sun trace's geometry (look at the sun pass history / denoiser).
- Water: owner says better (0.37.11).

- 0.37.12 (built, not yet seen in game): hexagon shadow on the plaza (recording 222841, visible about 22:28:15-18).
  Soak 22.22.50: at 22:28:14.2-14.9 family 3 material 10 (mesh 6352) and material 314 (mesh 7166) records joined at
  300-763 m across. Such tree parts over 200 m are now left out (BuildInstances). If it remains, probe while the screen
  centre is inside the hexagon.

- 0.37.11 (built, not yet seen in game): pools not reflecting (owner, probes 22:25:28 / 22:25:33): family 6 material 3
  planes (k < 30 now water). 0.37.10 itself: the big arch popping is gone; owner then reported shadows still pop (no sun-map switch in that run).

- 0.37.10 (built, not yet seen in game): shadow popping, cause confirmed from the owner's recording (212708, saved at
  21:27:09, 69 s) against [sunmaps] log lines: the roof check toggled the game's sun maps under the walkway arches.
  Roof check now only with bIndoorGameSunMaps=2; default 1 = interior cells. Known cost: yellow glass in "exterior" rooms
  (0.24.13) can return; a better fix needs see-through surfaces to get RT sun shadows.

- 0.37.9: CoverCheck back to 0.37.7's code after two GPU hangs on 0.37.8 (21:19 during load; 21:22 2.3 min into play,
  about 10 s after the player came back from alt-tab). Both DRED: last pass "SFRT Blas tlas #6" (BuildInstances pass 1,
  source unchanged today). If it hangs again on 0.37.9, the roof change is cleared: look at BuildInstances pass 1.

- The first 0.37.8 launch hung the GPU while loading (21:19, "SFRT Blas tlas #6", a pass 0.37.8 did not touch); the
  second launch loaded.
- 0.37.8 (installed; owner: shadows still pop, and run 21.19.47 has no sun-map switch, so not the roof check): owner: many shadows popping in and out (run 21.13.27). Soak RT shadow events are
  at the usual outdoor rate (about 30 a minute, small); the log shows [sunmaps] "under cover" 21:14:53-21:15:04 and
  21:15:28-43 outdoors. CoverCheck now ignores vegetation and stand-in undersides. If popping goes on, Alt+Numpad 3 to
  "always dropped" tells whether the game's sun maps are the cause.

- 0.37.7 (installed; owner: dome gone, water fine): glass dome over a New Atlantis path (owner, probe 21:10:20, player at -549.7
  2144.8 3.4): instance 29694 (family 12, material 4968, mesh 8161; 29706 too) is water only by the 0.34.5 size rule.
  The water pass now ignores an instance the camera ray crosses twice. If a dome remains, the rule in BuildInstances
  needs the mesh list instead of size alone.

- 0.37.6 (installed; owner: the map looks fine; log: RT came back on closing the map): grey shapes flickering on the galaxy map (owner's recording, seen on 0.37.5;
  source pass not identified). RT now pauses while the star map is open (rt::SetStarMapOpen -> SceneSettling). If the
  shapes remain with RT paused, press F8 on the map: if they go, it is one of the glass tweaks.

- 0.37.5 (installed; owner: the map sun looks fine): 0.37.4 did NOT fix the map sun. The thick-glass layer skip (H_ExecuteIndirect)
  matched the sun; it is now off on the star map too. Sparkles: owner says gone for now (0.37.3+). If a sun seen in flight
  is black, the same rule needs a better way to tell doors from the sun.

- 0.37.4 (built, not yet seen in game): star map sun black with RT on (owner). Cause (from the log, timing): HideGlassProbe
  took the sun's cube texture for a glass material cube. Now gated off while GalaxyStarMapMenu is open (g_starMapOpen,
  PollLoadReset), and cube registration waits a second. If the sun is still black, F8 on the map and note which key helps.

- 0.37.3 (built and installed, not yet seen in game): per-pixel cap on the screen / sign light sample (DlShade,
  kEmClampOfHave 0.5, kEmClampFloor 0.15). Why: owner's toggle test 20.51.07, white dots over the Lodge were screen lights
  (gone with them off, worse at x4). If dots remain: lower the two constants, or remember per pixel that the picked
  emitter was blocked (the proper fix). If sign spill got too weak: raise them.

- Run 20.40.27 (0.37.2): puddles looked fine to the owner, but the run was probably too short to say. New: sparkles all over
  the Lodge (OPEN ISSUES, top), waiting for the owner's toggle test to find the pass. The suspect list reads 0 with 2909 big
  objects near: confirmed broken, cause not found by reading.
- 0.37.2 (built and installed, not yet seen in game): reflection, water and glass-reflection rays pass the underside (back
  face) of hit group 3 stand-ins at any distance. Why: run 20.06.05 (0.37.1, 19 min, no crash, no slowdown), the probe's
  reflection ray at a flashing Akila puddle hit the back face of record 17749 (64 m ground tile, family 7 material 269,
  mask 0x08 so the phantom detector never sees it) 2.3-3.8 m above the street. The near ground itself is not in the RT
  scene there ("no RT solid within 200 m straight below"). Waiting: owner looks at the puddle. STATE lines now print
  "(suspect list N)": check it is not 0 while "big objects near you" is over 0.

- 0.37.1: the slowdown test's suspect list printed "0 object(s)" in every run since 0.33.0 (e.g. 12.17.49: big-object counter 1909,
  list 0), so the big objects behind the 12:23 lag (records 13299-13456, glass pass 24-31 ms) could not be named. I could not find
  the cause by reading (offsets, sizes and consume path all check out), so the list is now always on like the counter next to it:
  BuildInstances resets and fills it every frame (big objects near the camera; bit 16 still swaps in the test's range), and the
  CPU copies it back every frame. An empty list now also prints its raw words. Next lag: read the SUSPECT lines; if still 0,
  the raw words say whether the buffer or the reading is at fault.

- 0.37.0: the probe (Numpad . and Alt+Numpad . marks) now also traces, for the centre pixel, (a) the reflection ray a flat puddle would
  trace (view ray mirrored about +z, mask 0x09 as the reflection pass) and (b) a ray straight down from 3 m above the surface (mask
  0x01) = where the RT ground is relative to the drawn ground. The soak PROBE line (user and mark probes) gets both. Why: Akila run
  12.17.49: puddle reflections flash and 40-75 of ~140 camera rays miss the RT scene there. Owner: stand at a flashing puddle, press
  Numpad . a few times, read the PROBE lines ("reflection ray ... hits record ..." and "RT ground straight below ...").
- 0.36.0: new test key Ctrl+Alt+Numpad 6 (GI without material emission); did nothing for the bright ship interior (see OPEN ISSUES).

- 0.36.0: new test key **Ctrl+Alt+Numpad 6** = GI ignores material emission (off/on, announced). Why: run 01.08.30, ship interior in the
  game's emergency lighting: RT on lit the whole ship, only GI (Numpad 1) mattered; sky light, screen lights and RT lamps off did not
  change it. Suspect: emissive strips/panels bouncing through GI. Owner to compare with the key; if it is not emission, try
  `bGILightCache=0`. Result decides the fix (scale emission by the game's own power state, or drop it in GI).
- 0.35.3 (earlier):
- 0.35.3: soak CHANGE/POP lines for family 12 records add "N tris M vertices" (Blas MeshShape). Next run: read the
  shape of meshes 7006/2562/3892/4439-type records (the small flipping water patches, top pop source in 22.46.08) and
  write a mesh-signature water rule in BuildInstances (Meshes.Load(mb+32) index count, mb+44 vertex count, as the beam
  and terrain tests do at ~line 492). Big-object phantom (0.35.1) confirmed by the owner: 0 slow stretches in 16 min.

- 0.35.2: F6 is polled by a 10 ms thread (slowdown::Tick used to read it once per frame and missed taps in a lag). Nothing
  else changed since 0.35.1, whose phantom change for big objects still waits for the owner's run.

- 0.35.1 (BuildInstances.hlsl, shader only, not seen in game): phantom mode 2 now includes big rigid objects (k >= 8).
  Evidence: run 22.30.56 test 1 bisected the lag to records 29661-29785 = record 29767 (mesh 4893, mat 845, 16,956 tris,
  ~32 m, 9 m from the camera at (-634, -509, 52)): out = 535 -> 14 ms. Sweep: in front of the visible surface on 65-68/144
  rays. F8 off/on test by the owner: RT off removes the lag, F8 on brings it back at once = scene-triggered, not state.
  Check next run: the lag at that place settles in seconds; no real building vanishing from shadows. If the lag still
  comes: the object stays drawn by the game (not phantom) and the cost is in its BLAS/traversal, next idea = a per-object
  cost test (bisect down to one record, then dump its mesh) or auto-leave-out of the culprit range after a test.
  The suspect list still prints 0 objects (the SUSPECT lines); find records from the CHANGE/PROBE lines instead.
- 0.35.0: soak STATE line at every load start/end (video memory, RAM, handles, Blas::StateSummary). Owner's question:
  why RT gets worse after many loads. 21.35.05 showed flat pop counts per 5 min and one lag cliff at ~25 min, so the
  next long run's "State at every load" report section should show what grows. Owner test when bad: F8 off/on, then
  quicksave + reload; which one clears it says whether it is Starlight's state, scene data, or memory.
- 0.34.6 (Blas.cpp, not seen in game): shadow copy guard boxes keyed by (instance, GuardKey(vcount, icount)) instead of
  mesh number, which slides by 9 every few frames (soak 21.35.05: 85% of 860 logged copy problems had "no learned box
  yet"; instances 16590/16595/96567 at 0.4 m, probably the player's own body or a companion). Next soak: count CHAR lines
  and "no learned box yet". If the geometry really differs per mesh number, nothing changes (same as before).
- 0.34.5 (shader only, not seen in game): water = family 12 and (material 38 or k 11.5-16.5). Cause: one 55 m tile
  shows up under many material numbers 1-3 frames apart (same record, same place), only 38 was water, the rest solid.
  Check next soak: no "family 12 ... 0x01 -> 0x40" lines for 55 m records; fewer pops; water still reflects. If a
  non-water family 12 sheet of that size turns into a mirror, narrow the rule (material 86 volumes are 62 m to 14 km).
- 0.34.4: F6 starts the slowdown test, Shift+F6 stops it (plain F6 during a test cancelled tests 2 and 4 of 21.35.05).
  Other leads from that run, see OPEN ISSUES: water tiles (family 12, ~55 m) flipping material 38 <-> 14 every few
  frames so the shader makes them solid (mask 0x01) and water (0x40) alternately; DataMenu stalls (3.7 s, earlier 18.5 s)
  and 0.5 s stalls at menu opens (DLSS viewport freed, RT buffers rebuilt at 2560x1440); Starlight's same-size buffer
  counts rising (3.1 MB x42 -> x64, 2292x960 format-28 textures x6 -> x22); normal speed 34 fps (RT 17 ms, game ~12 ms).
- 2026-12-11 21.35.05 run (0.34.2, 29 min, soak ON, no crash): FIVE slow stretches (72 s to 1.5 s/frame, 87 s, 15 s,
  34 s), the slowdown test ran. KEY RESULT (tests 3 and 5, test 5 is conclusive because later steps were slow again):
  empty scene 7 ms; characters, alpha-tested, "kinds main rays skip" out = no change; BIG OBJECTS NEAR YOU OUT
  (k >= 8, 27 m or more across, within 60 m) = 15 ms vs 890-940 ms. Candidates seen then: material 1383, ~55.4 m
  across, 4 m from the camera (four meshes), plus ~27.7 m ones. The 0.33.0 suspect list printed 0 objects in all tests
  (cause not found by reading the code); 0.34.3 adds an independent counter (kBigOff) and searches inside the group.
  Next run: read the SLOWTEST "big objects ... carry the cost" line and the records it narrows to, then look at what
  those records are (mesh, triangles).
- 2026-12-11 20.58.48 run (0.34.1, 28 min, soak ON): no big slow stretches (2 of 1-2 s), so no SLOWTEST ran. Ended with
  GPU DEVICE REMOVED 0x887a0006 (hung) at 21:26:56, DRED: last pass 'SFRT reflection trace #1'; the last 40 s were
  normal (31-38 fps, gpu_rt 14-18 ms) with scene churn (1300-2500 changes per 5 s, "joined / left (bad record)");
  no huge meshes, no "material 2006". Cause unknown. Also an 18.5 s game stall when the Data menu opened at 21:01:49
  (2 cores busy, no disk, no plugin log lines; DLSS viewport freed and buffers rebuilt just before). VRAM settled at
  10.4-11.2 GB of 14.4 after the first 12 min. 0.34.2 fixes VMEM owner names and adds busiest-thread samples to FREEZE.
- 0.34.1: an interrupted test writes `test N kept:` SLOWTEST lines; compare the kept range with the SUSPECT record numbers.
- 0.34.0: F6 starts / stops the slowdown test (soak monitor on). SLOWTEST start lines say "F6" or "automatic".
- 0.33.0 (diagnostic, built, NOT yet seen in game): automatic slowdown test (`slowtest` in main.cpp; BuildInstances
  Leave* constants), video memory by owner (MemTrack.cpp), freeze watchdog and photo mode lines (Soak.cpp). After the
  owner's next run: `py -3 tools\soak_report.py`, read the top sections, then the whole log. First check that SLOWTEST
  steps and SUSPECT / VMEM lines look sane, and that the run had no device removal.

- 2026-12-10 night: 40 min new-game soak on 0.32.5 (22.58.26) went badly. Owner: borderline unplayable, not close to
  release, not gameplay ready; photo mode not tested (was bad before). The 2026-12-11 launch target is dropped (owner):
  no date. No errors or device removal. Top problem: long 2-10 fps stretches (top of OPEN ISSUES).
  Next: find what the "material 2006" 55 m meshes are and whether leaving them out ends the slowdowns.
- 0.32.5: water behind a pane records a refraction shift (RefrShift, shared with glass); GlassComposite bends the water
  image and its reflection. Needs OIT coverage + a validated pane (GlassScore). Waiting: owner.

- 0.32.4: owner wants signs and water WARPED when seen through glass, but no sign bending its own face. kRefrStill now
  only for: opaque - tg < 0.3 m, or screen / emissive card up to tg + 0.3 m. Limit: with RT water on, the water branch
  returns before the glass code, so water behind a window never warps. Waiting: owner (probe a sign that still bends).

- 0.32.3: no refraction on signs (mask 0x08, emissive 0x10 cards) or water (0x40), tested along the whole camera line in
  Glass(); marked kRefrStill so GlassComposite tapers neighbours toward them. Solid emissive signs not excluded (lamp
  fixtures look the same); probe one if reported. Waiting: owner.

- 0.32.2: thin pane slab 3 -> 10 cm in Glass() (owner: stronger warp). Waiting: strong enough? edges, shimmer.

- 0.32.1: owner wants the THIN pane (iGlassRefraction=1, installed ini too) with the 0.6.139 edge-taper warp (restored in
  GlassComposite). If too faint: the 3 cm in Glass() is the number to raise, not mode 2.

- 0.32.0: glass refraction on by default again (owner), iGlassRefraction=2 in code, dist ini and the owner's installed ini
  (that one line). No menu switch. Waiting: how it looks. Notes in docs/future/GLASS_REFRACTION.md.

- 0.31.0: Water Reflections On/Off (MenuEffect kMeWater; OSF key waterReflections; esm GPOF/GLOB ids 0x01000822/23, pex
  recompiled). Off = ReflectionSettings.waterReflections false and g_waterRtPass false (water keeps the probes). Waiting:
  owner flips it at water and reads the frame rate (its cost has never been measured).

- 0.30.1 CONFIRMED (owner; log 22.11.14: closed -> RT back 4.8 s). Asked next: what water reflections cost (not measured;
  they run inside the glass pass, g_glass) and a setting for them.
- 0.30.1: load wipe moved to loading-screen OPEN (full); at close only learned data (RequestSceneReset keepMeshes).
  Before: median 5.4 s screen closed -> RT back (35 loads) + 1.5 s fade. Check next log: "[reset] RT scene wiped (loading
  screen opened)" comes early in the load (the poll runs on SFSE tasks), then "forgotten, meshes kept", and the time to
  "RT effects back". fRtSettleSeconds / fRtFadeSeconds not touched.

- 0.30.0: RT-only water, default on (g_waterRtOnlyNow; Ctrl+Numpad 8, bRTWaterOnly). Water passes no longer keep or get
  back the game's reflection-probe ARRAY. Their single 256 px cube (taken to be the sky, not verified) and 4 px cube are
  left. Blanking only starts once a glass draw has registered the probe array. Owner will check water when seen.

- 0.29.2 hung the GPU (LiveKernelEvent 141, DRED: last pass dlCull): CPU tile buffer 2056 B per tile, shader 2060.
  Fixed; kDlMaxPerTile now 512 (= all candidates), stride 4108, static_assert on the CPU side. CONFIRMED (owner):
  no crash, squares gone. Lamps +~0.8 ms at the trees (soak, not a benchmark). The 0.29.1 memory release is CONFIRMED
  (soak 21.58.17). Asked next: RT-only water reflections (OPEN ISSUES item 23).

- 0.29.2: the tree squares were full lamp tiles (owner saw them red in the 0.29.0 test view). kDlMaxPerTile 64 -> 256,
  stride 2056 (shader and Reflections.cpp tilesNeed). Waiting: squares gone, cost (benchmark "RT lamps" at the trees).
  Open question: why only after a while: the lamp count may grow over a session, like the lobby's leftover objects.

- 0.29.1: video memory leak per DLSS viewport (soak 21.27.43: 7.3 -> 14.9 GB, fps 24 -> 11). Now FreeRr on dropped
  viewports and mirrored from the game's slFreeResources (StreamlineHooks). NOT confirmed: next soak's vram_mb must
  stay flat across menus; "[SL] slFreeResources" lines show what the game frees itself.
- The tree squares were gone after the restart: like the lobby shadows, they appear only after a while.

- Chasing dark squares around New Atlantis trees while moving (see OPEN ISSUES): RT lamp pass. Not screen lights, not
  sampled shadows, not steam / fog. 0.29.0 adds Ctrl+Numpad 6 lamp test views (DlShade/DlCull Flags bits 16-17); waiting
  for the owner's result.

- OPEN, wanted before beta: wrong shadows after tram rides / loads, gone after a restart (INFINITY lobby, top of OPEN
  ISSUES "BEING WORKED ON NOW"). Waiting for the owner's Ctrl+F8 test and before / after probes.

- 0.28.1: DlShade reads the screen light list from group memory (~0.3 ms, Bench 21.08.16); the test flags are gone.
  "Fewer picks" dropped (noise for little gain).
- Insane measured there: 6.8 fps, bounce light 117 ms. No device removal, but a lone slow frame on top of that is
  still a driver-timeout risk.

- 0.27.0: Insane (level 5) selectable in OSF Settings and Gameplay Options; screen light shadows full on it. No preview
  picture for it yet. 0.27.1: Insane also has 3 real bounces (owner's choice, told of the low frame rate and the
  risk of a driver timeout with a lone slow frame on top). Not measured or played yet; a benchmark includes it.
- 0.26.4's Ultra 2 bounce rays KEPT (owner couldn't notice).
- Slow-frame hunt PARKED (owner, after 0.26.2). Facts: one frame of 100-290 ms about once or twice a minute at the
  sign-lit crowded street; GPU time inside ray passes (GI rays to ~200 ms, reflections ~100, sometimes lamps); filters
  normal; screens and the light cache not needed; small lamp spikes nearly vanish with people out of the TLAS; copy
  shapes normal; limiting record scale to 10 changed nothing (so removed). Tools left: `GPUSLOW`, Alt+Numpad 8.
- Unexplained: they were longer in the last two runs (to 265-290 ms) than earlier ones (105-190 ms).
- BuildInstances AlphaTest bit 9 = leave out mask 0x08 (used by the test).
- Back to speed work.

- P25 (16x8 groups for GiTrace) measured slower and removed (Bench 19.54.15). Don't retry it for the bounce pass.
- 0.25.4's screen light saving: 0.3-0.4 ms over two runs.
- 0.25.4 measured (Bench 2026-12-10 19.42.15, sign-lit street, Ultra, 3440x1440): lamp pass 6.43 -> ~6.05 ms with the
  cheaper screen light shadows; screen lights off 4.43. Bounce 8.8, reflections 5.2, glass 1.8, scene 1.7, RT 24 of a
  37 ms frame. Owner has not yet said how it looks in motion. Sun pass idle there (under cover).
- 0.25.5: soak-recorder only (long gaps held 120 frames for DLSS to switch off before counting as a hitch).
- Bounce light is the biggest pass (8.8 ms at the 19.42 benchmark spot).
- BLAS compaction: if a GPU hang names `SFRT Blas compact copy` or an AS build, set `bCompactBlas=0`. Other large
  buffers: glossy reflections 117 MB, GI 88 MB, TLAS 117 MB, geometry staging 3 x 32 MB.
- Laser band on water: family 12, 312 indices / 66 vertices = beam mesh, now masked as an effect in BuildInstances.
  CONFIRMED gone. Rock flicker (0.24.14) confirmed better. 0.24.15 run: no errors. Suggested next: benchmark runs.
- Rock flicker: glass-tagged rock (mask 0x02, voted decal: gap 8-12 cm) not found as the pixel's object. SunTrace now has a
  wider second search. The scorer itself is unchanged: such rocks still pass lamp / GI / reflection rays.
- Owner does NOT want the game's sun shadows on all the time, so panes seen from outside stay yellow for now.
- Owner: roof check works from inside, no crash (log: `[sunmaps]` switching 9/9 and 0-1/9). Open: panes seen from outside
  are still yellow (maps dropped in the open); a couple of seconds of yellow after loading (fade-in plus 3 polls).
  Next: owner compares "always kept" (Alt+Numpad 3) outside for look and fps; if cheap, keep the maps always.
- Yellow window room is an **exterior** cell, so cover is detected by rays again: `CoverCheck`, its own PSO, dispatched
  in the lamp pass every 16th frame once `RtFadeIn() >= 1`. Untested: watch for a device removal soon after load
  (`SFRT Reflections coverCheck` / `dlShadePso` in DRED). Escape without a build: `bIndoorGameSunMaps=0`.
- Versions recounted (owner): 0.6.154 is now 0.24.12, same code. Older notes keep their 0.6.x numbers; the mapping is in
  the CHANGELOG's 0.24.12 entry. A new feature now bumps the middle number (AGENTS.md).
- 0.6.153 hung the GPU (DRED: `dlShadePso`, first RT lamp frame, 18:25:51; `Starlight 2026-12-10 18.25.51.log`). Its nine
  roof rays from pixel (0,0) are removed. Suspected, not proven: tracing before the TLAS was ready. **Don't add rays
  that run unconditionally on the first frames.**
- Yellow panes fix = game sun cascades kept in interior cells only. If the seaweed farm is an exterior cell, it needs
  another way to detect cover.
- 0.6.152 run (18.18 soak): clean; 719 glass<->solid CHANGE lines in 3.5 min (a different route; per minute that is not
  lower than the baseline, so 0.6.152's effect is unproven).
- Glass/solid memory is now also per shape (upper half of the material bit arrays). Baseline from the 17.48, 17.55 and
  18.10 soaks: 1128 / 1172 / 951 `ray mask 0x02<->0x03` CHANGE lines in ~6 min; expected about a third fewer (a guess
  from the logs). Compare the next soak at a similar place.
- Owner **can** see sign lights and wants more: on again, `fScreenLightStrength=2`, list 256 / 128. Waiting for their
  verdict on the strength (key: off, x1, x2, x4). Screen-light smoothing is removed.
- Glass refraction: on again since 0.32.0, ini only (`iGlassRefraction`); notes in `docs/future/GLASS_REFRACTION.md`.
- 0.6.146's screen light smoothing left specks (held fireflies), so it is **off by default** (`bScreenLightSmooth=0`).
  The rework (neighbour sharing + sample limit) is untested in game: Ctrl+Alt+Numpad 7 once turns it on. If it still
  isn't clean, the next step is a real separate denoise pass for this light, or dropping the idea.
- Screen and sign light is averaged per pixel over frames (history planes after the lamp reservoirs in the lamp pass's
  RT1 buffer; lamp-pass Flags bit 20) and traced in a checkerboard once it has 4 samples. Not yet seen in game: needs the
  owner's look (trailing, smearing) and a benchmark ("screen and sign lights not smoothed" step).
- AMD readiness: every per-pixel `ResourceDescriptorHeap[...]` index now uses `NonUniformResourceIndex` (**keep doing
  that for new lookups**; NVIDIA hides the mistake). Reviewed and fine by reading: DXR 1.1 check, wave ops, group-shared
  use, marker fallback, skinning lookups (per dispatch), glass indices (root constants). Not checkable here: barriers and
  uninitialised memory (AMD is stricter), driver behaviour, speed. Never run on AMD.
- Tester zip verified by the owner's run (17.22): idle camera held off, Bench folder complete and clean. Ready to hand out.
- Logs carry no Windows user name: run every logged folder through `rt::report::NoUser`.
- Bench folders are self-contained (results.csv, info.txt, Starlight.log copy, pictures); testers send the folder, no
  .bat. The idle camera is now held off by a one-count mouse nudge per step: **not yet confirmed in game.**
- Benchmark 2026-12-10 16.52 (0.6.142, by the windows; RTX 5080, 3440x1440 DLSS Quality, FG off): refraction costs
  nothing measurable (kept, per the owner's rule); real bounces are expensive (+4 / +8 ms). results.csv carries no PC,
  resolution, DLSS or version info: take those from the log in the same collector zip.
- Path tracing (P30): step a, real extra bounces for off-screen bounce-light hits, built and off by default
  (`iGIBounces`, Alt+Numpad 5, benchmark steps). Not yet seen in game.
- Owner is giving the tester zip to a few people: F8 and F11 (benchmark) are its only keys. Their `Collect Starlight
  Logs` zip holds logs and `Bench ... results.csv` files.
- 0.6.136: pictures BC7 1280x720, ~42 MB (owner confirmed BC7 shows in the menu and looks much better). Owner: sharp enough, keep. If ever too soft
  enlarged, 1600x900 is the middle step (`ow, oh` in `tools/make_previews.py`).
- 0.6.135: pictures are BC7 (`tools/bc7.py`, DX10 header, BC7_UNORM), ~80 MB in all; check they show and switch without
  a pause. `dist/textures/` is untracked: decide with the owner whether 80 MB belongs in the public repo before a commit.
  Owner (2026-12-10): one download, pictures included (no separate optional file on Nexus).
- 0.6.134: pictures up to 1920x1080 (DXT1, ~40 MB in all); check they load without a pause in the menu.
- **Multi-place preview pictures (0.6.133), waiting for the owner's look.** OSF Settings 1.3.0 re-released 2026-12-10
  (installed in MO2) takes `{path,label}` lists per value, same places in the same order. The picks are the PLAN table in
  `tools/make_previews.py` (run it with no arguments); this replaces the older make_previews usage noted below. The older
  1.3.0 build rejects the page. Format: docs/SETTINGS.md in ozooma10/osf-settings v1.3.0.
- **All fill lamps lit (0.6.130): the Lodge is right** (owner: looks fine, including the light patch by the bookcase).
  RT Lamps pictures from Preview 11.07.07, lamps@0.37,0.57,0.75 (0.6.132). Still to check: rooms with flat fill light,
  and re-run the benchmark (fps hints were measured with the old default).
- **Preview pictures rebuilt (0.6.128); Sun Shadows added in 0.6.129 (10.42.53, sun@0.75,0.7,0.4).** Alt+Numpad 7 writes `Starlight Logs\Preview <time>\`.
  To redo: pick a run per setting and `py -3 tools/make_previews.py <folder> [setting=folder] [setting@x,y,w]`, install the
  textures and schema, bump the version. Used: red room 10.26.17
  (raytracing, reflections, amount, lamps), Viewport 10.20.39 (glass@0.2,0.4,0.6 rr@0.55,0.75,0.35
  bounce@0.55,0.35,0.6), Astral Lounge 10.30.45 (quality).
- **OSF Settings page (0.6.125; pictures seen in game, stamps removed 0.6.126).** Mouse does not work in OSF
  Settings' enlarged preview (its bug); Quality (Low, Medium) and Reflection Amount changes apply
  in game (log, 2026-12-10). `src/SettingsPage.cpp` subscribes to mod id `starlight`
  (SDK header in `external/osfsettings/`); `dist/SFSE/Plugins/OSF/Settings/schemas/starlight.json` is the page;
  `tools/make_previews.py` builds `dist/textures/starlight/` from a benchmark run. OSF Settings wins over Gameplay
  Options when present. OSF Settings 1.3.0 (pre-release from its author) is installed in the MO2 mod `OSFSettings`;
  the author asked the owner to test its preview pictures. Check `OSF Settings.log` and `Starlight.log` after the run.
- **Benchmarks done (2026-12-10), five places** (New Atlantis, Neon, open world at night, interior, sunny outdoors), RT
  Clean profile, 2560x1409, DLSS Quality, FG off. Data, overview sheets and `All places.csv` in `analysis/benchmarks/`
  (not in git). Average fps: effects off ~93, Low 58, Medium 54, High 47, Ultra 40, Insane 28. Owner agreed (0.6.124):
  Low no longer ray-traces glass (ApplyMenuEffectOffs); not yet seen in game, and Low's new fps is an estimate.
- 0.6.123 (owner): **Ray Tracing Quality (Low .. Ultra) is back in Gameplay Options** (new esm + pex, installed). The
  benchmark has 49 steps (Ultra added). Unseen in game.

- **Next session (owner, 2026-12-10): benchmark in three places: New Atlantis (-775, 1644, -160), Neon, a planet in
  daylight.** The benchmark is ready (0.6.122): 48 steps, results.csv and a picture per step in
  `Starlight Logs\Bench <date time>\`, flickers/s, worst frame, VRAM, idle camera held off. Unrun: check first that the
  pictures are not black or washed out and that no row says CAMERA MOVED. Then compare the three CSVs and revisit the
  levels (look at the pictures before cutting anything).

- **Benchmark result** (2026-12-10, New Atlantis (-775, 1644, -160), Ultra, 3440x1440): 24.1 fps, 25.9 ms of RT in a
  41.5 ms frame; the three baseline rows agree within 0.7 fps. Levels: Low 33.8, Medium 31.0, High 26.3, Insane 16.0.
  ms saved or added: GI rays ~1.3 each; GI 4x4 -3.7, every pixel +14.6; reflections 2x2 -4.1; sun half res -1.5;
  characters 64 -0.6; screens and signs as lights ~4.3 (all levels pay it); under 0.5: ray lengths, sun and lamp ray
  counts, scene range, small-object cut. **Applied in 0.6.121** (owner agreed): screen lights off on Low and Medium,
  reflections at 2x2 on High, Ultra and Insane unchanged. Not yet seen in game; a benchmark rerun confirms the numbers.

- **Retuning the quality levels (owner asked 2026-12-09).** First measure: the owner runs the benchmark (Alt+Numpad 4,
  `bench` namespace in main.cpp) standing still, then the `[bench]` table decides what each level changes. The three
  "as set" rows should agree; if they don't, the scene changed and the run should be repeated.

- **Leaf and fence mips (P22): tried and removed** (0.6.117-0.6.119): ~5% slower, no visible gain. Don't retry it with
  per-candidate position reads.

- A clean-up version before the next push: shipped ini back to Ultra with the profiler and soak monitor off, test keys
  only with `Starlight.dev`, licence and source link in the tester zip, diagnostics removed, docs trimmed.
- **GitHub is at 0.6.63** (2026-12-06). Everything since is local until the owner says to push.
- **Last played:** 0.25.2 (2026-12-10, no errors; New Atlantis, 21-26 fps rendered).
- The owner's installed ini is their own (set to Ultra on 2026-12-09 at their request, soak monitor on). Don't copy `dist/Starlight.ini` over it without asking.

## Open leads

The full list is [OPEN ISSUES.txt](OPEN%20ISSUES.txt). The ones with history worth knowing:

- **Load-time GPU hangs (0.6.102-0.6.105):** gone since screen learning moved into its own passes (0.6.106); cause not
  proven. If they return: `iGameFillLamps=0`, Ctrl+Numpad + off, and read "last plugin pass the GPU reached" in the log.
- **Steam and fog shadows (0.6.114):** `FogShadow` after `VolumetricLightingProcessLights`; `SteamShadow8/16` replay the
  indirect dispatch of `ParticleComputeLightingLevel0-3`. Sun in fog is still unshadowed.
- **Yellow indoor panes:** the game's see-through passes read the sun shadow maps that RT sun shadows empty.
- **Fights with exploding character shadows:** on hold; see OPEN ISSUES.

## What this is

Starlight is an SFSE plugin that ray-traces sun shadows, reflections, thin glass, lamps and GI in Starfield 1.16.244, with DLSS Ray Reconstruction. It builds its own BLAS/TLAS from the game's GPU geometry and writes its results into the game's render targets.

- How it works: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
- The game's internals: [docs/RT_FINDINGS.md](docs/RT_FINDINGS.md).
- The roadmap: [docs/PLAN.md](docs/PLAN.md).

## How work is done

- **The owner tests in game** and reports with screenshots, probes (Numpad . writes to the log) and screen recordings in `%USERPROFILE%\Videos\Screen Recordings\`.
- **The developer** (usually an AI assistant) reads the log, diagnoses, changes code, bumps the version, builds and installs the DLL. Then the owner tests again.
- **One change, one version:** every behaviour change gets a new `0.B.C`, with a CHANGELOG entry that says what to check in game.

### Hard rules

- **Never commit or push to GitHub unless the owner says so in plain words.** Don't offer to either. The repo is public: https://github.com/JerKnuts/Starlight (branch `main`, commits go straight to main).
- Follow [AGENTS.md](AGENTS.md):
  - on every bump, change `VERSION`, `set_version` in `xmake.lua`, the README heading and `CHANGELOG.md` together;
  - always rebuild, then install.
- **Install only while Starfield is closed.** The DLL is locked while the game runs. Build anyway, then install when the owner says the game is closed.
- Build from **PowerShell**, not Git Bash.
- Use `py -3` for Python. `python` and `python3` are Microsoft Store stubs that hang.

## Paths and commands

| What | Where |
|---|---|
| Project | `%USERPROFILE%\Desktop\Starfield Modding\Ray Tracing` |
| Install target (MO2 mod) | `C:\GTS\mods\[NoDelete] Starlight Dev\SFSE\Plugins\` (DLL + ini); the esm sits at the mod root. `C:\GTS\mods\Starlight Ray Tracing` holds the released 0.46.8 |
| Streamline 2.14.16 mod | `C:\GTS\mods\Streamline 2.14.16 (RT)`. The clean SDK copy to restore it from is in `dlls\Streamline-sdk-v2.14.16\bin\x64` (git-ignored) |
| Game folder the game runs from | `C:\GTS\Stock Game\` (MO2 Stock Game copy, not the Steam folder). Streamline loads from here |
| Game INIs (MO2 profile) | `C:\GTS\profiles\okok\` (not `Documents\My Games`) |
| Clean test profile | `C:\GTS\profiles\RT Clean` (only SFSE, Address Library, Streamline, RT and the DLCs). Routine in [docs/TESTING.md](docs/TESTING.md) |
| Plugin log | `%USERPROFILE%\Documents\My Games\Starfield\SFSE\Logs\Starlight.log` |
| Crash logs | `%USERPROFILE%\Documents\My Games\Starfield\SFSE\Crashlogs\` |
| Extracted game data, PIX exports | `analysis\` (5 GB, git-ignored, local only) |

Build and install:

```powershell
powershell -ExecutionPolicy Bypass -File tools\build_shaders.ps1   # only if shaders/ changed
xmake f -p windows -a x64 -m release -y
xmake -y
Copy-Item build\windows\x64\release\Starlight.dll "C:\GTS\mods\[NoDelete] Starlight Dev\SFSE\Plugins\"
Copy-Item dist\Starlight.ini "C:\GTS\mods\[NoDelete] Starlight Dev\SFSE\Plugins\"   # only if the ini changed
```

- After installing, check that the DLL's file version matches `VERSION`.
- After the next game start, grep the log for `pipeline unavailable`. It means a root signature doesn't match a shader, and that effect silently does nothing.

### Analysing a screen recording

- Serve the recordings folder locally: the Claude desktop app has a `recordings` launch config (`.claude/launch.json`, git-ignored). It is `py -3 -m http.server 8765 --bind 127.0.0.1 --directory "%USERPROFILE%/Videos/Screen Recordings"`.
- Load the video in a page, draw frames to a canvas at chosen times, and diff consecutive frames to find pops and flicker. This only works while the browser pane is visible: a hidden pane returns the first frame every time.
- Simpler: decode locally with OpenCV (`py -3`, `import cv2`). Read every frame, log mean brightness and the diff to the previous frame, and save one still per second.
- Big frame-diff spikes are often camera cuts or menus, not bugs.

## Debugging playbook

1. **Compare first.** Every effect has a toggle (key map at the top of `dist/Starlight.ini`), and F8 switches everything off. Ask for screenshots or clips with each toggle, so you know which pass causes the problem before you theorise.
2. **Read the probe.** Numpad . logs:
   - the centre ray's hit (instance, mesh, family, material, flags);
   - whether it matches the depth buffer;
   - what blocks the sun ray;
   - reflection details (roughness before and after the gloss boost, weight, hit instance).

   A centre ray that hits the player's own body (t < 0.1 m, many grid mismatches) means that probe is about the body, not the surface.
3. **Rings or circles around the camera mean LOD self-hits.** Probe the ray hit before trying other theories. The RT scene always uses LOD0, while the game may draw a lower LOD.
4. **Shadows from nothing:** look for objects the game doesn't draw (phantom detector, `bPhantomDetect`), glowing cards (mask 0x10), or distant city-block LODs.
5. **GPU hangs:** the log's DRED section lists the plugin's labelled dispatches. If none of ours were running, it's the game or Streamline (Frame Generation's pacer is a known signature).

### Facts you'll need often

- **Instance masks:**
  - 0x01 solid, 0x02 glass, 0x03 glass the game also draws solid, 0x04 effects;
  - 0x08 family 7 screens, 0x10 glow cards and phantoms, 0x20 family 13 windows.
- **Ray masks:** sun shadows 0x03; reflections and GI 0x09.
- **LOD dword:** family is bits 0-4, material is bits 13-27.
- **G-buffer material type:** 2 covers both glass and plant leaves; 1 and 8 are skin and hair.
- **Reflection art controls (replace-all mode):**
  - `fReflectionGloss` (0.55) scales the roughness of non-metals;
  - `fReflectionStrength` (1.3) scales the weight;
  - vegetation is exempt from both and weighted 0.33.
- **Sun shadows** have no temporal history: they are traced at reduced resolution with a spatial denoise.
- **The TLAS** isn't frustum-culled, because reflections need what's behind the camera. The cull distance is 1500 units.

## Known weak spots in the code

- `src/main.cpp` (about 4,100 lines) mixes settings, hotkeys, capture support, descriptor tracking and pass hooks;
  `HookedExecute` alone is about 1,000 lines.
- `shaders/RtReflectDebug.hlsl` (about 6,000 lines) holds reflections, GI, lamps, glass, RR guides, steam and fog.
- Engine addresses are hard-coded for 1.16.244 (`g_passes`); the version check refuses any other build.
- Descriptor-table offsets and root parameter numbers are bare numbers; a wrong one makes an effect silently do nothing.
- No automated tests: probes, debug views, PERF lines and the soak monitor are the test tools.
