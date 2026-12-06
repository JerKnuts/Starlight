# Architecture

How Starlight plugs into the game's renderer. Facts about the game's data (record layouts, pass bindings, material tables) are in [RT_FINDINGS.md](RT_FINDINGS.md); this page covers how the plugin uses them.

## The idea

Starfield ships leftover ray-tracing code, but the parts that build acceleration structures and run RT passes were stripped. The plugin builds its own **BLAS/TLAS of the live scene** from the engine's GPU geometry every frame. Then it runs its own compute passes, which trace against that scene with inline `RayQuery` (DXR 1.1). The results are written into the game's own render targets at the right moment, so the game's exposure, AO, fog and tone mapping still apply.

## Start-up

1. **SFSE load** (`src/main.cpp`):
   - checks the runtime is 1.16.244;
   - reads `Starlight.ini`;
   - patches Starfield's import of `sl.interposer!D3D12CreateDevice` (`DeviceHooks.cpp`);
   - installs the Streamline hooks (`StreamlineHooks.cpp`).
2. **Device creation:**
   - wraps the descriptor-write calls, so any descriptor the game binds can be turned back into a resource and a GPU address (`rt::LookupGpuTable`);
   - turns on DRED when `bDred=1`.
3. **Render-pass hooks.** `InstallPassHooks` replaces the `Execute` slot of about 30 render-pass vtables (`g_passes` in `main.cpp`, RVAs for 1.16.244). `HookedExecute` runs before and after each one, records which root tables the pass bound, and triggers the plugin's work at fixed points.

## One frame

| After the game's pass | Plugin work | Code |
|---|---|---|
| `TiledDeferredContactShadowsBlurY` | Copy and skin geometry, build BLASes (budgeted per frame) and the TLAS, then trace sun shadows into the contact-shadow mask | `Blas.cpp` `BlasFrameUpdate`, `RtShadows.cpp` `RecordSunShadows` |
| `GatherIndirect` (Indirect#0) | Reflections over its specular target, GI over its diffuse target, RT lamps, and the DLSS-RR guide images | `Reflections.cpp` `RecordReflectionDebug`, `RecordGi`, `RecordDirectLights`, `RecordRrGuides` |
| `CompositeMomentBasedOIT` | Thin-glass reflections on top of the composited transparency, plus the GI screen capture for next frame | `Reflections.cpp` `RecordGlassReflections`, `RecordGiCapture` |
| `DeferredComposite` | Frame tick: hotkeys, profiler, Gameplay Options polling | `main.cpp` |

Other hooks:

- **The game's sun shadow cascade pass** has its draws dropped while RT shadows are on (`bReplaceGameSunShadows=2`).
- **The game's lamp pass** gets a swapped lamp list, so its lamps go dark while RT lamps are on.
- **The game's reflection-probe cube array** is replaced by a black cube in every descriptor heap (`SetCubemapBlanking`), so only RT reflections remain. Two hooked passes keep the real probes (`PassScope` in `main.cpp`): GatherIndirect, whose ambient light uses them (0.5.131), and Water, whose surface reflections come from them (0.5.228). Since 0.5.233 every descriptor table a `Water*` pass binds is protected (`ProtectWaterTable`): its slots are never blanked, the glass cubemap swap (`HideGlassProbe`, which writes in place at table +7) skips it, and a cube we already blackened there is restored. Since 0.5.235 the glass swap also pauses while the Water pass has bound tables in the last 120 frames (water on screen).

The plugin records into the game's own command lists and restores the compute state afterwards (`RestoreComputeState`). While a load is in progress, and for a short settle time after it, no RT pass runs (`SceneSettling`, `RtFadeIn`). Every save-load GPU hang so far happened in that window.

## The RT scene (`Blas.cpp`, `shaders/BuildInstances.hlsl`)

- **BLAS:**
  - one per rigid mesh, built from the engine's int16 positions and uint16 indices, after the mesh has been stable for a few frames;
  - from LOD entry 0, except vegetation (material family 3), which uses LOD entry 1 since 0.5.182 (`RecordMesh()` in `AlphaTest.hlsli`; every hit-mesh lookup goes through it). Entry 0 isn't always full detail: while the full-detail mesh is streamed out or not selected, the game points entry 0 at a lower level (one of entries 1-3), and our copy follows. (0.5.180 tried keeping the last full-detail mesh; it was reverted in 0.5.181. The reflection root signature is at the 64-DWORD limit, so any new root parameter there first needs the root constants moved into a CBV or packed further; 0.6.6 packed 27 into 25 to make room for root 20);
  - skinned characters near the camera are re-skinned every frame (`SkinVertices.hlsl`) into their own BLASes.
    0.5.270: a second dispatch (`CullStretched`) then drops triangles stretched past 2x their bind-pose edge + 0.5 m (exploded robot parts), before the BLAS build. 0.5.272: it also leaves a whole copy out for the frame when its posed size exceeds 1.5x its bind-pose size + 0.75 m (bind bounds written by the skinning pass at `kBindOff`). 0.5.280: and when its posed box reaches more than 1 m outside where its parts normally sit (a box learned on the CPU, `GuardBox.pmn/pmx`, passed in constants 12-15), or, before that box is learned, outside a 3 m x 5 m column on its feet (parts thrown off the body by a wrong bone). 0.5.281: and a triangle with a corner more than 2.5 m from its bind-pose position is dropped (no learning needed). 0.5.282: and the whole copy is left out when a part's box centre moves more than 0.6 m from one frame to the next (last centres kept per slot at `kJumpOff`).
- **TLAS:** rebuilt each frame on the GPU. `BuildInstances.hlsl` turns the game's instance records into DXR instance descriptors. It leaves out giant shells, objects too small on screen and objects too far away, and gives each instance a mask:

| Instance mask | Meaning | Traced by |
|---|---|---|
| 0x01 | solid | everything |
| 0x02 | glass (see-through) | sun (0x03) |
| 0x03 | glass the game also draws solid (learned by the glass score pass per record and, since 0.5.225, per material, so new copies start solid; since 0.6.16 not for "mixed" materials that also have see-through copies) | sun, reflections |
| 0x04 | effects (smoke, haze) | thin-glass smoke pass |
| 0x08 | family 7 screens / holograms | reflections and GI (0x09) |
| 0x10 | glow cards, phantom objects (not drawn by the game) | phantom test only (0x91) |
| 0x40 | water tiles (family 12 material 38; 0x10 in 0.5.228, own mask since 0.5.236) | the RT water reflection's camera ray only |
| 0x20 | family 13 windows | glass passes |
| 0x80 | giant blocks (hit group 3, not ground tiles) the phantom detector found not drawn (0.6.29; a giant's detector count moves once per frame) | sun (0x83) and the phantom test (0x91); GI, reflections and lamps skip them |

- **Scene hold** (`bHoldSceneChanges`, AlphaTest bit 6, `LodPrev` +16): while a rigid record's chosen mesh has no BLAS yet, it keeps tracing its last mesh (same spot, up to 2 s; 0.5.216) or else its other detail level, LOD entry 0 or 1, if that one is built (0.5.226). A switch between two built meshes waits until the game has asked for the new one 30 frames in a row (`kSwapDwell`, 0.5.244), so detail flips back and forth don't reach the shadows. Meshes still without a BLAS within 60 m are reported back (Counter 3456, read back at +7168), and `CheckWanted` in `Blas.cpp` builds them first after 3 frames of settling (0.5.227).
- **Drawn-solid glass memory** (glass score pass, `g_solidBits`): a bit per record (drawn solid), a bit per material (family << 15 | material), and since 0.5.227 a "known see-through" bit per record. The material bit only applies to copies that haven't been judged yet. Phantom detection (`bPhantomDetect=2`) covers family 12 objects and, since 0.5.227, coarse ground tiles. Since 0.6.4 the glass pass also scores "decal" (the copy sits 3 cm+ in front of the drawn surface, within the lying-on-a-surface margin): a decal never gets the drawn-solid bits and gets the see-through bit, so painted wall decals with pane flags cast no shadows. Since 0.6.16 a fourth array holds a sticky "mixed" bit per material (set when a see-through or decal copy clears a material bit another copy set); the TLAS build ignores the material bit of a mixed material. Since 0.6.17 a fifth array marks records that went solid -> see-through once; the second time they stay solid. Since 0.6.18 that also holds for the decal route, and a solid record turns decal only by its averaged decal score, not one frame's samples.
- **Sun ray start** (`ShadowRayOrigin`): the depth point x `DepthScale` (`fRTDepthScale`, 0.99 since 0.6.19: the depth buffer reads ~1% beyond the real surface), plus the bias toward the sun; contact-shadow rays start there too. The RtReflectDebug passes (reflections, GI, GI capture, lamps and their tile bounds, RR guides) rebuild positions with `WorldDepth(d)` (depth < 0.99 -> d / 0.99; 0.6.21) for the same reason; the glass and water passes still use raw depth. `LoadSurface` also widens the roughness by the spread of the neighbouring G-buffer normals (specular anti-aliasing, 0.6.23), so sub-pixel normal-map bumps don't make sharp reflections sparkle.
- **Contact shadows** (`RtSunShadow.hlsl`): for pixels that aren't a character, `CharContactShadow` (0.5.242, 1 m, characters only) and `ContactShadow` (0.5.243, over the sun ray's start offset, any other object, front faces; since 0.6.24 not parts with the shaded object's placement) so shadows meet what casts them. Lamp shadow rays (`LampShadowHit`) skip only 3 cm at the start (0.5.243) and treat a parallel hit as the surface's duplicate only within a few cm of its plane.
- **Alpha test** (`shaders/AlphaTest.hlsli`): leaves, grass and fences use the game's own material tables and opacity textures inside the RayQuery loop.

## Shaders

All shaders are compute shaders, compiled by `tools/build_shaders.ps1` into `src/generated/*.h`. Several entry points share one file:

| File | Entry points |
|---|---|
| `BuildInstances.hlsl` | TLAS instance descriptors, masks, culling; since 0.6.26 a rigid record whose scale reads 0 keeps its last scale for up to 8 frames (30 since 0.6.30) at the same place (LodPrev +20); since 0.6.27 a glass copy takes its material's drawn-solid verdict once on entering the scene (LodPrev +20 bits 13-14), and phantom mode 2 covers giant blocks (since 0.6.29 with mask 0x80: sun rays, mask 0x83, keep them; GI, reflections and lamps skip them); since 0.6.37 phantom mode 2 also covers glass-tagged records (never-drawn objects that scored drawn solid, mask 0x10 while marked); since 0.6.38 a record that moves but keeps its mesh keeps its LodPrev +20 state; since 0.6.39 phantom mode 2 covers family 6, the phantom detector counts every object once per frame, and LodPrev +20 bit 15 holds the player-part tag out to 3.6 m |
| `CopyGeometry.hlsl` | sanitized copies of mesh geometry before BLAS builds |
| `SkinVertices.hlsl` | skinning for characters in the RT scene (slots: `Blas.cpp` `UpdateSkinned`; since 0.6.30 a slot stays with its character while it is a candidate, and a newcomer takes only the slot of a holder over 1.5 x + 5 m farther) |
| `RtReflectDebug.hlsl` `TraceGlossy` | reflection rays: GGX visible-normal sample; since 0.6.32 its random numbers are a per-pixel hash plus an R2 step per frame (was interleaved gradient noise, which left a dot grid under DLSS-RR) |
| `RtReflectDebug.hlsl` `SmoothProbe` | since 0.6.34 `TraceGlossy` uses the game's reflection averaged over 3x3 taps 8 px apart (same depth) as `sf.probe` (misses, off-screen floor and cap, hit ambient): the game's SSR is blocky. Since 0.6.35 the off-screen metal floor is skipped for instances whose shade-cache correction (`.w` = 1 + frame learned) is under 1800 frames old. Since 0.6.36 such hits are also held to 0.5x-3x of the object's average on-screen colour (`LearnLevel`, stored in the glow slot of objects that cannot glow) |
| `BuildInstances.hlsl` kinds | since 0.6.41 family 6 is an effect (mask 0x04); family 12 records within 1.5 m of the camera and over 30 m across are left out |
| `RtSunShadow.hlsl` soft rays | since 0.6.40 two rim rays first; the full set only where they disagree (penumbras) |
| `RtReflectDebug.hlsl` `ShadeHit` | lights off-screen reflection hits and GI hits; since 0.6.33 the light cache is read bilinearly over 4 cells across the surface (`GiCacheLookupSmooth`); since 0.6.38 it returns a coverage (age-faded weights, 6x outliers dropped) and ShadeHit blends the ambient towards the cached light by it |
| `RtSunShadow.hlsl` | `main` sun shadow rays, `Denoise` penumbra filter and (0.6.25) temporal filter: history in `g_sunHist` (root 13, u3 space1), reprojected, same-distance 3x3, clamped to the frame's neighbourhood (since 0.6.31 widened to last frame's raw value, stored in the high 16 bits of the history word, so one-frame blinks are damped). GiTemporal/ReflTemporal also search the 3x3 around the reprojected history cell (0.6.25) |
| `RtReflectDebug.hlsl` | reflections (`main`, `Resolve`, `ReflTemporal`), GI (`GiTrace` (0.6.1: + a sky map learned from the sky on screen, for escaping rays), `GiTemporal`, `GiResolve`, `GiCapture`), RT lamps (`DlCull`, `DlShade`, `LightCopy`), thin glass and, since 0.5.236, water reflections (`Glass`, `GlassScoreUpdate`, `GlassComposite`), RR guides (`RrGuides`) |
| `RtProbe.hlsl` | the Numpad . probe: what the centre ray and its sun ray hit |
| `MaskTestPattern.hlsl` | debug checker pattern in the shadow mask (`iMaskTest`) |

`RtReflectDebug.hlsl` holds the shared hit shading (`LoadSurface`, material and texture lookups, lamp evaluation). Since 0.6.28, vegetation hits use a leaf colour and AO learned per vegetation material from the G-buffer (`VegAlbLearn` in GiTrace, `VegAlbLookup` in ShadeHit; table after the light cache's emitter list). Its name dates from the first reflection debug view, so it isn't a debug-only shader. Since 0.5.223, lamps at ray hits (`LocalLights`, used by `ShadeHit` for reflection, glass and GI hits) use the on-screen lamp pass's own `DlLoad`/`DlAtten` and Lambert 1/pi. Their shadow rays go to the strongest game-shadowed lamps. On screen (`DlShade`), a lamp shadow ray skips the last 30% of the way to the lamp (0.5.42), and since 0.5.229 `LampTailBlocked` traces that stretch for alpha-tested surfaces only, so grates and fences right under a lamp still cast its shadow. Since 0.5.232 the on-screen lamp shadow ray skips alpha-tested surfaces and characters (`RAY_FLAG_CULL_NON_OPAQUE`, soft), and `LampTailBlocked` covers them along the whole way, aimed at the lamp's centre (hard, first hit ends the search). Since 0.5.277/0.5.278 a character there doesn't block a lamp when it's within 1.5 m of the lamp itself (`g_tailLampDist`) or the lamp is within 2 m of the camera (`g_tailLampCamDist`, muzzle flash); the flashlight is exempt. Since 0.5.285 both flashlight shadow rays (opaque and alpha) stop 1.2 m before the flashlight, so the player's raised gun and arms can't shadow it. Since 0.5.284 no character within 1.2 m of the flashlight or the camera blocks the flashlight (0.5.283 applied the camera part to every lamp, which took the player's lamp shadows away in third person). Since 0.5.286 every game-shadowed lamp left out of a pixel's top list (too weak, or pushed out; not the flashlight) is a candidate for one extra sampled shadow ray: a weighted reservoir picks one by its contribution, it is traced in slot 8, and its blocked share times `wsum / w` is subtracted from the unshadowed sum (`LampPick`, `LocalShadowMax` bit 13 = `bRTLampSampling`). Since 0.5.287 the pick is kept per pixel in two reservoir planes after the image in `g_dlSpec` (8 B per pixel plus 128 B of camera rows, swapped every frame) and reused next frame after reprojection (bit 14 = history valid, `bRTLampReuse`). Since 0.5.289 two of last frame's neighbouring reservoirs on the same surface are merged too (bit 15, `bRTLampSpatialReuse`; the planes' header is 256 B). See HANDOFF for the layout. DlShade counts character blocks and let-throughs over the whole screen in the lamp pass's debug tail (+512, 1 KB tail), logged as `[charshadow]` by `LogCharacterShadows()`.

Since 0.6.5 the GI light cache (0.6.3, a hash grid at the end of the GI buffer) has its own root parameter: root 20, UAV `u2` (`GiCache`), bound at the cache's start. The GI passes always bind it; the main reflection pass binds it (Flags bit 18) so off-screen reflection hits read the cache in `ShadeHit`; every other pass on the shared root signature binds a placeholder. Use counters follow the entries (`[gicache]` log). Since 0.6.8 `GiTrace` also writes it off screen: on 1 cell in 4 per frame, ray 0's off-screen hit sends one cosine ray (`GiCacheLearnOffscreen`) and stores what arrives at the hit (LocalShadowMax bit 15). Since 0.6.11 the RT lamp pass binds root 20 too (Flags bit 18) when screens-as-lights is on: after the counters come an emitter table (+256, 1024 x 32 B) that `GiTrace` fills with glowing instances it hits (LocalShadowMax bit 6) and a list of the best 64 near the camera (`EmitterUpdate`, one group after `GiTemporal`, sorted since 0.6.12) that `DlShade` samples (`EmPick`, one shadow ray). GI subtracts listed emitters' light at its hits (bit 5) so it isn't counted twice. Since 0.6.13 the GI pass runs ReSTIR GI between `GiTrace` and `GiTemporal`: `GiTrace` also stores a reservoir per cell (its rays picked by brightness), `GiRestirTemporal` merges last frame's reprojected reservoir, and `GiRestirSpatial` merges 4 neighbours' (Jacobian, one visibility ray) and overwrites the cell's light. Reservoirs (2 x 32 B per cell) follow the emitter list in the GI buffer; GI LocalShadowMax bit 0 = on, bit 1 = skip last frame's. To fit it within 64 DWORDs (0.6.6), `PushConstants` sends 25 root constants: DWORD 16 packs VegMaterialCount, AlphaParamsCount and TraceScale (the shader unpacks them with `#define`s on `PackedCounts`).

Since 0.6.5 the lamp shadow test (`LampShadowHit`) has a shadow terminator fix: near the edge of a lamp's light (N.L < 0.3), where the drawn normal bends away from the flat triangle under the pixel (`PixelFacet`), hits on the pixel's own object within up to 0.75 m are passed. DlShade Flags bit 19 turns it off.

Since 0.5.267, the flashlight's alpha-tested shadow ray skips hits on the receiving world instance within 10 cm of the ray start. The traversal still uses the 16-candidate limit.

## DLSS Ray Reconstruction (`StreamlineHooks.cpp`)

- The plugin hooks Starfield's Streamline imports. When DLSS is on and the inputs are ready, it runs DLSS-RR in place of DLSS-SR, using our guide images (albedo, normal and roughness, specular hit distance).
- The DLSS options are kept per viewport. That fixed the Frame Generation menu hang in 0.5.86.
- RR needs the Streamline 2.14.16 files with `sl.dlss_d.dll` and `nvngx_dlssd.dll` (310.9.16).

## Settings and the in-game menu

- `Starlight.ini` holds every setting, documented inline. `ApplyQuality` maps the Low to Ultra levels onto the individual settings.
- `Starlight.esm` (built by `tools/make_options_esm.py`) adds Gameplay Options entries backed by globals. The `SFRT_OptionsQuest` script (`papyrus/`) keeps them in sync, and the plugin polls the globals every 30 frames. 0.6.42: besides Ray Tracing On/Off and Quality there is one On/Off global per effect; `SetMenuEffect` applies a change, `ApplyMenuEffectOffs` re-applies the Off ones after a quality change or the F8 restore.

## Diagnostics

- **Log:** `Documents\My Games\Starfield\SFSE\Logs\Starlight.log`, with `PERF` lines for GPU ms per stage.
- **Probe (Numpad .):** logs the centre ray's hit, its records and materials, the sun ray, and the reflection details.
- **DRED:** on a GPU crash, the faulting address plus labelled breadcrumbs for each plugin dispatch.
- **Hotkeys:** toggle each effect against the game's own (key map at the top of the ini). F8 switches everything off and on.

## Soak monitor (0.5.205)

Off unless `[Soak] bSoakMonitor=1`. `src/Soak.cpp` writes `Soak <start time>.log` (format `wall | seconds | frame | TAG | text`) and gets its data from the passes:

- **Scene journal** (`BuildInstances.hlsl`, AlphaTest bit 5): `JournalNote` keeps each rigid record's last state in `LodPrev` +8 (mesh in the scene + 1, or 0; info = mask | hit group << 8 | reason left out << 16 | seen bit). `LodPrev` is 16 B per record since 0.5.205 (the census uses +0). Changes within 60 m are counted and the first 128 listed at Counter `kJournalOff` (4096 + 4 MB, after the hash tables), copied to the counter read-back at +512 and parsed in `BuildTlas` (`soak::NoteChanges`, for frame - kRing).
- **Shadow tiles** (`RtShadows.cpp` `SoakMask`): after the sun pass, the engine mask (blur table +2) is copied into an 8-slot read-back ring; `CollectSoakMasks` reduces finished frames (`FrameDone`) to 48 x 27 tiles, in frame order, for `soak::NoteShadowTiles`, which classifies pops, flickers and shimmer.
- **Probe requests:** the probe takes the user's Numpad . first, then `soak::TakeProbeRequest` (pops, sweeps, marks). The request's screen point becomes the probe's `Pixel`; results go to `soak::OnProbeResult` (and, for the user's key, the usual PROBE lines in the main log).
- **Heartbeat** (`soak::FrameTick`, at DeferredComposite): frame times, GPU pass times (`soak::GpuMs` from GpuTimer, Reflections `CollectTime` and the PassTimers), scene/BLAS stats (`NoteScene`), character slots (`CharsNow`, `Count`), VRAM (`rt::VramInfo`), camera (`NoteCamera` from the main view's PerScene rows 0 and 16).

## Overlay (0.5.206)

`src/Overlay.cpp`: a separate top-most, layered, non-activating Win32 window on its own thread (GDI only), opened at the first frame. It reads its two pages from callbacks in main.cpp (`OverlayLive`, `OverlayKeys`) four times a second and keeps a list of notifications fed by `Announce` and the soak monitor's log writer. It doesn't hook the swap chain or draw into the game's frame.

### Soak monitor additions (0.5.208)

- **Thumbnails** (`shaders/SoakThumb.hlsl`, `RecordSoakThumb` in Reflections.cpp): right after the GI capture, one 384-pixel-wide picture per frame of the lit image (R11G11B10) plus reflection, GI and lamp luminance, read back through a 32-slot ring into `soak::NoteThumb`. They feed the light watcher and the event pictures.
- **One detector for four images** (`Feed`/`Evaluate` in Soak.cpp): the sun mask (192 x 108) and the three light channels, each lined up with the previous frame for camera turns using PerScene rows 13, 14 and 16 (screen x, y and centre directions).
- **Character copy sizes:** `SkinVertices.hlsl` writes each slot's object-space bounds (two banks by frame parity at `kBoundsOff`), read back in `UpdateSkinned` for `soak::NoteCharacterBounds`.
- **Game state:** `PollGameState` (main.cpp) reads the player's cell and location and the open menus on the game's main thread (SFSE task) every 60 frames.
