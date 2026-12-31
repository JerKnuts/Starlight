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
| `GatherIndirect` (Indirect#0) | Reflections over its specular target, GI over its diffuse target, RT lamps, RT ambient occlusion over RT0 (0.57.0), and the DLSS-RR guide images | `Reflections.cpp` `RecordReflectionDebug`, `RecordGi`, `RecordDirectLights`, `RecordAo`, `RecordRrGuides` |
| `CompositeMomentBasedOIT` | Thin-glass reflections on top of the composited transparency, plus the GI screen capture for next frame | `Reflections.cpp` `RecordGlassReflections`, `RecordGiCapture` |
| `DeferredComposite` | Frame tick: hotkeys, profiler, Gameplay Options polling | `main.cpp` |

Other hooks:

- **The game's sun shadow cascade pass** has its draws dropped while RT shadows are on (`bReplaceGameSunShadows=2`). Side effect (0.6.95): the forward / transparent passes (glass, water) also read those cascades, so see-through surfaces indoors were lit by full sun. 0.6.96's fix (mode 4) leaked video memory and was removed in 0.6.98.
- **The game's lamp pass** gets a swapped lamp list, so its lamps go dark while RT lamps are on.
- **The game's reflection-probe cube array** is replaced by a black cube in every descriptor heap (`SetCubemapBlanking`), so only RT reflections remain. Two hooked passes keep the real probes (`PassScope` in `main.cpp`): GatherIndirect, whose ambient light uses them (0.5.131), and Water, whose surface reflections come from them (0.5.228). Since 0.5.233 every descriptor table a `Water*` pass binds is protected (`ProtectWaterTable`): its slots are never blanked, the glass cubemap swap (`HideGlassProbe`, which writes in place at table +7) skips it, and a cube we already blackened there is restored. Since 0.5.235 the glass swap also pauses while the Water pass has bound tables in the last 120 frames (water on screen).
- **Star map** (0.37.4, 0.37.6): while GalaxyStarMapMenu is open ray tracing counts as settling (`SetStarMapOpen`), so the RT passes pause as in a loading screen, and no glass cube is swapped, registered or blanked and no thick-glass draw is skipped (the map draws the sun with a cube texture through the transparency pass).

The plugin records into the game's own command lists and restores the compute state afterwards (`RestoreComputeState`). While a load is in progress, and for a short settle time after it, no RT pass runs (`SceneSettling`, `RtFadeIn`). Every save-load GPU hang so far happened in that window. Since 0.62.14, without fast return, the wait ends when the scene is ready and `ReturnStageOpen` then starts the effects 6 frames apart, lamps and the fade last. Since 0.64.0 (`bRtNearFirst`) passes 3 and 4 of BuildInstances.hlsl measure each mesh's distance after a load, `NearStep` sorts the build queue, and only meshes within 40 m hold ray tracing back.

## The RT scene (`Blas.cpp`, `shaders/BuildInstances.hlsl`)

- **BLAS:**
  - one per rigid mesh, built from the engine's int16 positions and uint16 indices, after the mesh has been stable for a few frames;
  - from LOD entry 0, except vegetation (material family 3), which uses LOD entry 1 since 0.5.182 (`RecordMesh()` in `AlphaTest.hlsli`; every hit-mesh lookup goes through it). Entry 0 isn't always full detail: while the full-detail mesh is streamed out or not selected, the game points entry 0 at a lower level (one of entries 1-3), and our copy follows. (0.5.180 tried keeping the last full-detail mesh; it was reverted in 0.5.181. The reflection root signature is at the 64-DWORD limit, so any new root parameter there first needs the root constants moved into a CBV or packed further; 0.6.6 packed 27 into 25 to make room for root 20);
  - skinned characters near the camera are re-skinned every frame (`SkinVertices.hlsl`) into their own BLASes. Up to 256 slots since 0.6.86 (was 128): the `SlotState` buffer's per-slot banks are 256 x 32 B (`kSkinBank` in Blas.cpp, `kBank` in the shader), the last-move frame follows state A at 8192, probe records at 8448, state B at 53504, bounds at 61696; the `SkinSlots` table has 256 ids then 256 BLAS addresses at +1024.
    0.81.0 (`iRefitCharacters`, 8 by default since 0.83.3): copies are refitted in place with a full build every N updates; the skin pass keeps the indices on refit frames and `CullStretched` moves vertices instead of rewriting them (0.81.1).
    0.5.270: a second dispatch (`CullStretched`) then drops triangles stretched past 2x their bind-pose edge + 0.5 m (exploded robot parts), before the BLAS build. 0.5.272: it also leaves a whole copy out for the frame when its posed size exceeds 1.5x its bind-pose size + 0.75 m (bind bounds written by the skinning pass at `kBindOff`). 0.5.280: and when its posed box reaches more than 1 m outside where its parts normally sit (a box learned on the CPU, `GuardBox.pmn/pmx`, passed in constants 12-15), or, before that box is learned, outside a 3 m x 5 m column on its feet (parts thrown off the body by a wrong bone). 0.5.281: and a triangle with a corner more than 2.5 m from its bind-pose position is dropped (no learning needed). 0.5.282: and the whole copy is left out when a part's box centre moves more than 0.6 m from one frame to the next (last centres kept per slot at `kJumpOff`). 0.104.3: the player's own body (hit group 1, casts no shadow) is an upright part within 0.5 m of the camera sideways, or one that was within 0.35 m before and is still within 1.3 m (LodPrev +20 bit 15); in first person never a part the game draws (0.105.0). 0.6.56: big props with 2-8 bones and a mesh scale over 4 m (flagpole banners) skip these tests; since 0.6.76 only while not yet learned or with a learned normal size (GuardMinX) over 4 m, and not in a frame posed past 2x it + 0.75 m. 0.6.76: the scene reset after a load (`ApplySceneReset`) also clears `g_guardBoxes` (keyed by instance and mesh, both reused by the game), releases every skin slot, retires the sun pass's phantom buffer and history (`ResetSunMemory`, fresh zeroed buffers next sun pass) and sets Streamline `reset` on the next 4 `slSetConstants` calls (`RequestDlssHistoryReset`). 0.6.77: a copy whose posed box reaches more than 2.5 m below its origin (`below`) is left out regardless of its rest pose or learned size. 0.6.78: a caught copy is held out 300 frames (was 30), and after 4 catches (`GuardBox.catches`) until the next scene reset. 0.6.79: before the big-prop exemption, a posed box over 4 m, min extent >= half the max, centre within 0.3 x extent of the origin on every axis (`cloud`) is left out and marked caught; the exemption also requires GuardMinY <= 0.5 (not held). `PollLoadReset` (main.cpp) also triggers on a player jump of over 300 m between polls (short loads without a loading screen).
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
| 0x80 | giant blocks (hit group 3, not ground tiles) the phantom detector found not drawn (0.6.29; a giant's detector count moves once per frame), and the terrain mesh (0.65.0, InstanceID 0xFFFFFF) | sun (0x83) and the phantom test (0x91); GI, reflections and lamps skip them |

- **Undersides of stand-ins** (0.37.2): sun, lamp, GI and reflection rays (water and glass reflections too) pass the back face of a hit group 3 object (coarse ground tiles, giant blocks).
- **Terrain** (0.65.0): `H_DrawInstanced` notes the game's terrain bindings (2-control-point patch draws); `Terrain.cpp` runs `TerrainMesh.hlsl` (height clipmap to five vertex grids around the camera), builds one BLAS every 8 frames and copies its instance descriptor into the TLAS slot after the compacted range.
- **Leave-outs** (`SetSceneLeaveOut`, AlphaTest bits 7-9, diagnostics only): bit 7 skinned copies (Alt+Numpad 6), bit 8 objects attached to characters (no key since 0.107.2), bit 9 mask 0x08 screens and holograms (0.26.0). The slowdown test (`namespace slowtest`, F6) switches bits 7 and 9.
- **Scene hold** (`bHoldSceneChanges`, AlphaTest bit 6, `LodPrev` +16): while a rigid record's chosen mesh has no BLAS yet, it keeps tracing its last mesh (same spot, up to 2 s; 0.5.216) or else its other detail level, LOD entry 0 or 1, if that one is built (0.5.226). A switch between two built meshes waits until the game has asked for the new one 30 frames in a row (`kSwapDwell`, 0.5.244), so detail flips back and forth don't reach the shadows. Meshes still without a BLAS within 60 m are reported back (Counter 3456, read back at +7168), and `CheckWanted` in `Blas.cpp` builds them first after 3 frames of settling (0.5.227).
- **Drawn-solid glass memory** (glass score pass, `g_solidBits`): a bit per record (drawn solid), a bit per material (family << 15 | material), and since 0.5.227 a "known see-through" bit per record. The material bit only applies to copies that haven't been judged yet. Phantom detection (`bPhantomDetect=2`) covers family 12 objects and, since 0.5.227, coarse ground tiles. Since 0.6.4 the glass pass also scores "decal" (the copy sits 3 cm+ in front of the drawn surface, within the lying-on-a-surface margin): a decal never gets the drawn-solid bits and gets the see-through bit, so painted wall decals with pane flags cast no shadows. Since 0.6.16 a fourth array holds a sticky "mixed" bit per material (set when a see-through or decal copy clears a material bit another copy set); the TLAS build ignores the material bit of a mixed material. Since 0.6.17 a fifth array marks records that went solid -> see-through once; the second time they stay solid. Since 0.6.18 that also holds for the decal route, and a solid record turns decal only by its averaged decal score, not one frame's samples.
- **Sun ray start** (`ShadowRayOrigin`): the depth point x `DepthScale` (`fRTDepthScale`, 0.99 since 0.6.19: the depth buffer reads ~1% beyond the real surface), plus the bias toward the sun; contact-shadow rays start there too. The RtReflectDebug passes (reflections, GI, GI capture, lamps and their tile bounds, RR guides) rebuild positions with `WorldDepth(d)` (depth < 0.99 -> d / 0.99; 0.6.21) for the same reason; the glass and water passes still use raw depth. `LoadSurface` also widens the roughness by the spread of the neighbouring G-buffer normals (specular anti-aliasing, 0.6.23), so sub-pixel normal-map bumps don't make sharp reflections sparkle.
- **Contact shadows** (`SunTrace.hlsli` since 0.6.70, shared by `RtSunShadow.hlsl` and the probe in `RtProbe.hlsl`): for pixels that aren't a character, `CharContactShadow` (0.5.242, 1 m, characters only) and `ContactShadow` (0.5.243, over the sun ray's start offset, any other object, front faces; since 0.6.24 not parts with the shaded object's placement) so shadows meet what casts them. Lamp shadow rays (`LampShadowHit`) skip only 3 cm at the start (0.5.243) and treat a parallel hit as the surface's duplicate only within a few cm of its plane. Since 0.37.14 `ContactShadow` ignores opaque back faces in the shader (the cull ray flag is disabled by the instance flags).
- **Alpha test** (`shaders/AlphaTest.hlsli`): leaves, grass and fences use the game's own material tables and opacity textures inside the RayQuery loop.

Size filters (BuildInstances): an object over 8 m that suddenly reads 1.5x its last accepted size waits 12 frames
(0.37.14). One that held a size for about 10 s and then reads 4x or more, with the same mesh in the same place, stays
out while it reads big (0.87.3, reason 7 "size jumped" in the soak log).

## Shaders

All shaders are compute shaders, compiled by `tools/build_shaders.ps1` into `src/generated/*.h`. Several entry points share one file:

| File | Entry points |
|---|---|
| `BuildInstances.hlsl` | TLAS instance descriptors, masks, culling; since 0.6.26 a rigid record whose scale reads 0 keeps its last scale for up to 8 frames (30 since 0.6.30) at the same place (LodPrev +20); since 0.6.27 a glass copy takes its material's drawn-solid verdict once on entering the scene (LodPrev +20 bits 13-14), and phantom mode 2 covers giant blocks (since 0.6.29 with mask 0x80: sun rays, mask 0x83, keep them; GI, reflections and lamps skip them); since 0.6.37 phantom mode 2 also covers glass-tagged records (never-drawn objects that scored drawn solid, mask 0x10 while marked); since 0.6.38 a record that moves but keeps its mesh keeps its LodPrev +20 state; since 0.6.39 phantom mode 2 covers family 6, the phantom detector counts every object once per frame, and LodPrev +20 bit 15 holds the player-part tag out to 3.6 m |
| `CopyGeometry.hlsl` | sanitized copies of mesh geometry before BLAS builds |
| `SkinVertices.hlsl` | skinning for characters in the RT scene (slots: `Blas.cpp` `UpdateSkinned`; since 0.6.30 a slot stays with its character while it is a candidate, and a newcomer takes only the slot of a holder over 1.25 x + 1 m farther (0.99.4; was 1.5 x + 5 m)) |
| `RtReflectDebug.hlsl` `TraceGlossy` | reflection rays: GGX visible-normal sample; since 0.6.32 its random numbers are a per-pixel hash plus an R2 step per frame (was interleaved gradient noise, which left a dot grid under DLSS-RR) |
| Leftovers indoors | 0.37.20 `BuildInstances`: records unchanged since they were seen outdoors (u6 transform hashes) are left out in interiors (`bDropLeftoversIndoors`) |
| Game's never-drawn flags | 0.37.24 `BuildInstances` t7 = scene table +3 (instance bounds): indoors, record bit 24 or bounds flag bit 1 (without bit 0) leaves a rigid record out, as the game's GPUCulling does |
| Leftover runs | 0.37.25 `PhantomScan` votes per run of 256 / 1024 record numbers (drawn / not drawn); `BuildInstances` leaves a voted-out run's rigid records out |
| Indoor leftover scan | 0.37.22 `PhantomScan`, before the reflection trace (u2 rebound): camera rays mark records met in front of the drawn depth; `BuildInstances` then uses PhantomBits mode 1 from its own buffer |
| `RtReflectDebug.hlsl` `SmoothProbe` | since 0.6.34 `TraceGlossy` uses the game's reflection averaged over 3x3 taps 8 px apart (same depth) as `sf.probe` (misses, off-screen floor and cap, hit ambient): the game's SSR is blocky. Since 0.6.35 the off-screen metal floor is skipped for instances whose shade-cache correction (`.w` = 1 + frame learned) is under 1800 frames old. Since 0.6.36 such hits are also held to 0.5x-3x of the object's average on-screen colour (`LearnLevel`, stored in the glow slot of objects that cannot glow) |
| BLAS compaction | 0.25.0: builds ask for the compacted size; `CompactReady` copies into a smaller pool range 5+ frames later, before that frame's builds and TLAS (`bCompactBlas`); 0.25.1: full-size builds in temp pages, pages empty 300 frames are released |
| `BuildInstances.hlsl` kinds | since 0.6.41 family 6 is an effect (mask 0x04); family 12 records within 1.5 m of the camera and over 30 m across are left out; since 0.24.15 laser beams (family 12, rigid, 312 indices, 66 vertices) are effects |
| `RtSunShadow.hlsl` soft rays | since 0.6.40 two rim rays first; the full set only where they disagree (penumbras) |
| `RtReflectDebug.hlsl` `ShadeHit` | lights off-screen reflection hits and GI hits; since 0.6.33 the light cache is read bilinearly over 4 cells across the surface (`GiCacheLookupSmooth`); since 0.6.38 it returns a coverage (age-faded weights, 6x outliers dropped) and ShadeHit blends the ambient towards the cached light by it |
| `RtSunShadow.hlsl` | `main` sun shadow rays, `Denoise` penumbra filter and (0.6.25) temporal filter: history in `g_sunHist` (root 13, u3 space1), reprojected, same-distance 3x3, clamped to the frame's neighbourhood (since 0.6.31 widened to last frame's raw value, stored in the high 16 bits of the history word, so one-frame blinks are damped). GiTemporal/ReflTemporal also search the 3x3 around the reprojected history cell (0.6.25) |
| `Glass` refraction | on by default (`iGlassRefraction=1`): `Glass` stores a scene copy and a per-pixel shift after its ring, `GlassComposite` applies it, fading it out toward a pane's edge and the screen's edge. Glass nearer than 0.35 m is skipped (the player's helmet). Kept while piloting (`bRTCockpitRefraction`, 0.115.5) |
| Sun cascades under cover | 0.24.13: `ShadowMapInstance` draws normally in interior cells (since 0.37.10 under a roof only with `bIndoorGameSunMaps=2`: `CoverCheck`, a one-thread pass in the lamp pass after fade-in; `PollLoadReset` decides), so see-through passes are shadowed |
| Glass/solid memory | `GlassScoreUpdate` records per object, per material and (0.6.152) per shape = material + mesh; `BuildInstances` picks the new copy's ray mask from it (shape first) |
| `RtReflectDebug.hlsl` | reflections (`main`, `Resolve`, `ReflTemporal`), GI (`GiTrace` (0.6.142: Flags bits 22..23 = extra real bounces for off-screen hits, `GiBouncePath`) (0.6.1: + a sky map learned from the sky on screen, for escaping rays), `GiTemporal`, `GiResolve`, `GiCapture`), ambient occlusion (`AoTrace`, `AoTemporal`, `AoApply`; its own buffers, GI's constants), RT lamps (`DlCull`, `DlShade`, `LightCopy`, and since 0.76.0 `LampGrid`: run right after the lamp copy, it writes a bit per lamp for each 4 m cube around the camera into the same buffer; `LocalLights` at ray hits reads it), thin glass and, since 0.5.236, water reflections (`Glass`, `GlassScoreUpdate`, `GlassComposite`), RR guides (`RrGuides`) |
| Size settle | since 0.37.14 a rigid object over 8 m half-size and 1.5x its slot's last accepted size is left out until the size holds 12 frames (half-rewritten records) |
| Oversized tree parts | since 0.37.12 family 3 and leaf materials 313 / 314 with a bound over 200 m across are left out (garbage sizes) |
| Water: floating objects | since 0.6.83 a water hit is dropped when a solid ray (mask 0x01, alpha-aware) hits anything in the last 0.5 m before it |
| Water: volumes | since 0.37.7 a water-mask instance the camera ray crosses twice is not water (the size rule for family 12 tiles also catches tile-sized volumes) |
| `GlassComposite` | since 0.6.82 water pixels are stored at minus the distance in the glass reflection layer and blurred with their own radius (BlurPx = two halves: glass, water) |
| `BuildInstances.hlsl` water | since 0.6.81 family 6 material 5 planes (pools, fountains) get mask 0x40 as well as family 12 material 38 tiles; since 0.6.93 family 6 material 7 (ponds) too, since 0.37.11 material 3 planes under 52 m across. GI (`RtReflectDebug.hlsl`) since 0.6.93: the sky map learns only where a camera ray (mask 0x63) meets nothing, and an escaping GI ray that crosses mask 0x40 gets no sky light |
| `RtProbe.hlsl` | the Numpad . probe: what the centre ray and its sun ray hit; since 0.6.80 also the water ray (mask 0x40) and every object on the camera ray (1664 B per sample) |
| `MaskTestPattern.hlsl` | debug checker pattern in the shadow mask (`iMaskTest`) |

Hair lighting (0.96.0): when the game binds its lamp shader's table, the plugin notes the heap entries of the strand
direction picture (the one after the material type) and of the hair settings buffer (stride 44, 8 entries after it);
the RT lamp pass reads them directly from the heap, only if bound this frame or the last one.

`RtReflectDebug.hlsl` holds the shared hit shading (`LoadSurface`, material and texture lookups, lamp evaluation). Since 0.6.28, vegetation hits use a leaf colour and AO learned per vegetation material from the G-buffer (`VegAlbLearn` in GiTrace, `VegAlbLookup` in ShadeHit; table after the light cache's emitter list). Its name dates from the first reflection debug view, so it isn't a debug-only shader. Since 0.5.223, lamps at ray hits (`LocalLights`, used by `ShadeHit` for reflection, glass and GI hits) use the on-screen lamp pass's own `DlLoad`/`DlAtten` and Lambert 1/pi. Their shadow rays go to the strongest game-shadowed lamps. On screen (`DlShade`), since 0.6.74 every lamp may take a top-list slot and the sampled ray, the game's unshadowed fill lamps too (`Flags` bit 15, `bRTAllLampShadows`, Ctrl+Numpad 2); with it off only game-shadowed lamps and the flashlight do. Since 0.6.75 the bit only adds lamps placed in the level (`DlLight.placed`: row 0.x bits 29-30 both set); shot, impact and robot lights (0x0c03....) stay unshadowed. On screen (`DlShade`), a lamp shadow ray skips the last 30% of the way to the lamp (0.5.42), and since 0.5.229 `LampTailBlocked` traces that stretch for alpha-tested surfaces only, so grates and fences right under a lamp still cast its shadow. Since 0.5.232 the on-screen lamp shadow ray skips alpha-tested surfaces and characters (`RAY_FLAG_CULL_NON_OPAQUE`, soft), and `LampTailBlocked` covers them along the whole way, aimed at the lamp's centre (hard, first hit ends the search). Since 0.5.277/0.5.278 a character there doesn't block a lamp when it's within 1.5 m of the lamp itself (`g_tailLampDist`) or the lamp is within 2 m of the camera (`g_tailLampCamDist`, muzzle flash); the flashlight is exempt. Since 0.5.285 both flashlight shadow rays (opaque and alpha) stop 1.2 m before the flashlight, so the player's raised gun and arms can't shadow it. Since 0.5.284 no character within 1.2 m of the flashlight or the camera blocks the flashlight (0.5.283 applied the camera part to every lamp, which took the player's lamp shadows away in third person). Since 0.5.286 every game-shadowed lamp left out of a pixel's top list (too weak, or pushed out; not the flashlight) is a candidate for one extra sampled shadow ray: a weighted reservoir picks one by its contribution, it is traced in slot 8, and its blocked share times `wsum / w` is subtracted from the unshadowed sum (`LampPick`, `LocalShadowMax` bit 13 = `bRTLampSampling`). Since 0.5.287 the pick is kept per pixel in two reservoir planes after the image in `g_dlSpec` (8 B per pixel plus 128 B of camera rows, swapped every frame) and reused next frame after reprojection (bit 14 = history valid, `bRTLampReuse`). Since 0.5.289 two of last frame's neighbouring reservoirs on the same surface are merged too (bit 15, `bRTLampSpatialReuse`; the planes' header is 256 B). See HANDOFF for the layout. DlShade counts character blocks and let-throughs over the whole screen in the lamp pass's debug tail (+512, 1 KB tail), logged as `[charshadow]` by `LogCharacterShadows()`. Since 0.6.73 (P18) the strongest lamp the game leaves unshadowed at a pixel (a fill lamp, not a box lamp or the flashlight; only while bit 15 is off since 0.6.74) gets one plants-only ray: alpha-tested vegetation (LOD family 3, hit group 0) can block it, nothing else, and a block removes that lamp's light from the unshadowed sum. The probe prints it as `unshadowed-lamp plant ray` (debug tail +508).

Since 0.37.41 the glossy reflection trace has its own entry point, `TraceMain` (PSO `reflection trace`); `main` holds the
debug views.

Since 0.39.0 the glass buffer ends in the water's screen memory (2^20 cells of tag + colour).

Since 0.83.0 `GiTrace` has a second store, the bounce cache (`bBounceCache`, on by default since 0.83.1; Flags bit 10): what an off-screen bounce hit sends back, per light-cache cell, 2^18 entries of 16 B after the ReSTIR reservoirs at the end of the GI buffer (`BounceBase()`), used for 32 frames; one 8 x 8 tile in 8 relights and rewrites each frame.

Since 0.6.5 the GI light cache (0.6.3, a hash grid at the end of the GI buffer) has its own root parameter: root 20, UAV `u2` (`GiCache`), bound at the cache's start. The GI passes always bind it; the main reflection pass binds it (Flags bit 18) so off-screen reflection hits read the cache in `ShadeHit`; every other pass on the shared root signature binds a placeholder. Use counters follow the entries (`[gicache]` log). Since 0.6.8 `GiTrace` also writes it off screen: on 1 cell in 4 per frame, ray 0's off-screen hit sends one cosine ray (`GiCacheLearnOffscreen`) and stores what arrives at the hit (LocalShadowMax bit 15). Since 0.6.11 the RT lamp pass binds root 20 too (Flags bit 18) when screens-as-lights is on: after the counters come an emitter table (+256, 1024 x 32 B) that `GiTrace` fills with glowing instances it hits (LocalShadowMax bit 6) and a list of the best 64 near the camera (`EmitterUpdate`, one group after `GiTemporal`, sorted since 0.6.12; since 0.6.85 within `screenLightRange` of the camera, 200 m on Ultra and Insane and 60 m otherwise, pushed in the `BlurPx` slot for that one dispatch; since 0.6.86 the list keeps 128 when that range is over 100 m, and `EmPick` then looks at 32 candidates; since 0.6.88 `EmPick` always takes the list's first 8 (`kEmHead`, the strongest near the camera) plus 12 or 24 random others, each random one weighted by its share) that `DlShade` samples (`EmPick`, one shadow ray). GI subtracts listed emitters' light at its hits (bit 5) so it isn't counted twice. Since 0.6.13 the GI pass runs ReSTIR GI between `GiTrace` and `GiTemporal`: `GiTrace` also stores a reservoir per cell (its rays picked by brightness), `GiRestirTemporal` merges last frame's reprojected reservoir, and `GiRestirSpatial` merges 4 neighbours' (Jacobian, one visibility ray) and overwrites the cell's light. Reservoirs (2 x 32 B per cell) follow the emitter list in the GI buffer; GI LocalShadowMax bit 0 = on, bit 1 = skip last frame's. The RT pipelines on this root signature are built on a background thread from the main menu (0.6.53/0.6.55); since 0.6.88 each one compiles on its own thread; since 0.6.89 `g_ready` no longer waits for the lamp shader (`DlShade`, ~56 s cold), which sets `g_lampsReady` when done, and main.cpp shows a HUD note while the player is in a cell before it is. Scene loading (the RT pause, Blas.cpp) since 0.6.92 needs a load signal from main.cpp's load poll (`NoteLoadPoll`: loading screen, teleport, interior change in the last 3 s) unless over 5000 meshes are settling or queued. To fit it within 64 DWORDs (0.6.6), `PushConstants` sends 25 root constants: DWORD 16 packs VegMaterialCount, AlphaParamsCount and TraceScale (the shader unpacks them with `#define`s on `PackedCounts`).

Since 0.6.5 the lamp shadow test (`LampShadowHit`) has a shadow terminator fix: near the edge of a lamp's light (N.L < 0.3), where the drawn normal bends away from the flat triangle under the pixel (`PixelFacet`), hits on the pixel's own object within up to 0.75 m are passed. DlShade Flags bit 19 turns it off.

Since 0.5.267, the flashlight's alpha-tested shadow ray skips hits on the receiving world instance within 10 cm of the ray start. The traversal still uses the 16-candidate limit.

## DLSS Ray Reconstruction (`StreamlineHooks.cpp`)

- The plugin hooks Starfield's Streamline imports. When DLSS is on and the inputs are ready, it runs DLSS-RR in place of DLSS-SR, using our guide images (albedo, normal and roughness, specular hit distance).
- The DLSS options are kept per viewport. That fixed the Frame Generation menu hang in 0.5.86.
- RR needs the Streamline 2.14.16 files with `sl.dlss_d.dll` and `nvngx_dlssd.dll` (310.9.16).

## Settings and the in-game menu

- `Starlight.ini` holds every setting, documented inline. `ApplyQuality` maps the Low to Ultra levels onto the individual settings.
- 0.6.125: with OSF Settings installed, `SettingsPage.cpp` subscribes to mod id `starlight` at SFSE `kPostLoad` and keeps a copy of the values; `PollGameOptions` uses them instead of the globals below.
- `Starlight.esm` (built by `tools/make_options_esm.py`) adds Gameplay Options entries backed by globals. The `SFRT_OptionsQuest` script (`papyrus/`) keeps them in sync, and the plugin polls the globals every 30 frames. 0.6.42: besides Ray Tracing On/Off and Quality there is one On/Off global per effect (0.62.0: ambient occlusion too); `SetMenuEffect` applies a change, `ApplyMenuEffectOffs` re-applies the Off ones after a quality change or the F8 restore.

## Diagnostics

- **Log:** `Documents\My Games\Starfield\SFSE\Logs\Starlight.log`, with `PERF` lines for GPU ms per stage.
- **Probe (Numpad .):** logs the centre ray's hit, its records and materials, the sun ray, and the reflection details.
- **DRED:** on a GPU crash, the faulting address plus labelled breadcrumbs for each plugin dispatch.
- **Hotkeys:** toggle each effect against the game's own (key map at the top of the ini). F8 switches everything off and on; off also holds the scene build (0.83.2, the loading screen hold).

## Soak monitor (0.5.205)

Off unless `[Soak] bSoakMonitor=1`. `src/Soak.cpp` writes `Soak <start time>.log` (format `wall | seconds | frame | TAG | text`) and gets its data from the passes:

- **Scene journal** (`BuildInstances.hlsl`, AlphaTest bit 5): `JournalNote` keeps each rigid record's last state in `LodPrev` +8 (mesh in the scene + 1, or 0; info = mask | hit group << 8 | reason left out << 16 | seen bit). `LodPrev` is 16 B per record since 0.5.205 (the census uses +0). Changes within 60 m are counted and the first 128 listed at Counter `kJournalOff` (4096 + 4 MB, after the hash tables), copied to the counter read-back at +512 and parsed in `BuildTlas` (`soak::NoteChanges`, for frame - kRing).
- **Shadow tiles** (`RtShadows.cpp` `SoakMask`): after the sun pass, the engine mask (blur table +2) is copied into an 8-slot read-back ring; `CollectSoakMasks` reduces finished frames (`FrameDone`) to 48 x 27 tiles, in frame order, for `soak::NoteShadowTiles`, which classifies pops, flickers and shimmer.
- **Probe requests:** the probe takes the user's Numpad . first, then `soak::TakeProbeRequest` (pops, sweeps, marks). The request's screen point becomes the probe's `Pixel`; results go to `soak::OnProbeResult` (and, for the user's key, the usual PROBE lines in the main log).
- **Sun watch (0.37.13, soak monitor only):** every frame `RecordSunWatch` (RtShadows.cpp) runs `RtProbe.hlsl` in watch mode (ProbeFlags bit 1) on a 48x27 grid and logs `SUNWATCH` lines for a sun blocker or a patch of shade that appears from nothing and leaves within 30 frames.
- **Heartbeat** (`soak::FrameTick`, at DeferredComposite): frame times, GPU pass times (`soak::GpuMs` from GpuTimer, Reflections `CollectTime` and the PassTimers), scene/BLAS stats (`NoteScene`), character slots (`CharsNow`, `Count`), VRAM (`rt::VramInfo`), camera (`NoteCamera` from the main view's PerScene rows 0 and 16).

## Overlay (0.5.206)

`src/Overlay.cpp`: a separate top-most, layered, non-activating Win32 window on its own thread (GDI only), opened at the first frame. It reads its two pages from callbacks in main.cpp (`OverlayLive`, `OverlayKeys`) four times a second and keeps a list of notifications fed by `Announce` and the soak monitor's log writer. It doesn't hook the swap chain or draw into the game's frame.

### Soak monitor additions (0.5.208)

- **Thumbnails** (`shaders/SoakThumb.hlsl`, `RecordSoakThumb` in Reflections.cpp): right after the GI capture, one 384-pixel-wide picture per frame of the lit image (R11G11B10) plus reflection, GI and lamp luminance, read back through a 32-slot ring into `soak::NoteThumb`. They feed the light watcher and the event pictures.
- **One detector for four images** (`Feed`/`Evaluate` in Soak.cpp): the sun mask (192 x 108) and the three light channels, each lined up with the previous frame for camera turns using PerScene rows 13, 14 and 16 (screen x, y and centre directions).
- **Character copy sizes:** `SkinVertices.hlsl` writes each slot's object-space bounds (two banks by frame parity at `kBoundsOff`), read back in `UpdateSkinned` for `soak::NoteCharacterBounds`.
- **Game state:** `PollGameState` (main.cpp) reads the player's cell and location and the open menus on the game's main thread (SFSE task) every 60 frames.

## Feature switches (0.6.97)

Root constant DWORD 16 = vegetation count (11 bits) | switches (bits 11-15) | alpha-params count << 16 | trace scale
<< 29. Switches (set = changed from default): 11 window glow off, 12 short rough rays off, 13 sample reuse off, 14
lamps at ray hits off (timing). Since 0.6.99 DWORD 6 = material count (14 bits) | bit 14 no game ambient in GI |
bit 15 fill lamps off (with DWORD 16 bit 15: spot and fire lamps stay; the default in 0.6.101-0.6.129, since 0.6.130 neither bit is set) | fire flicker bytes. `WinGlow` (P14): GiTrace learns window panes' on-screen brightness and adds it to GI
rays that cross mask 0x20.

Video screens (0.6.102): GiTrace and TraceGlossy send a camera ray from 1 cell in 64 per frame; a family 7 hit that
matches last frame's distance blends the pixel colour into that screen's glow (`ScreenGlowBlend`), and GI adds it to the
emitter list.
It is on by default (`bScreenLearning`, 0.107.2) and waits 10 s after a load (root DWORD 16 bit 31; the trace scale moved to
bits 29-30).

0.6.105: screen learning is on by default again. The TLAS address is published only when the ray scene has at least 32
instances, so no RT pass runs on an empty scene. Every `DredMark` also writes the plugin's own breadcrumb
(`PassCrumb`, DeviceHooks.cpp), logged after a device removal.

0.6.106 replaces the notes above on screen learning: it runs as `ScreenLearnRefl` (after the reflection resolve) and
`ScreenLearnGi` (before the emitter update), one thread per 8x8 pixels, CPU-gated by `ScreenLearnNow`. The TLAS address
is published after every build again (the 0.6.105 32-instance hold is gone).

## Fog and steam lamp shadows (0.6.114)

The game's own lamp light in its fog and particles is dimmed by what rays find in the way. Each pass has its own small root
signature, restores the game's compute state, and runs only while the RT lamp pass runs, from 10 s after a pause.

- **Fog:** after `VolumetricLightingProcessLights` writes its 256x192x96 volume, `FogShadow` traces two rays per cell (to
  lamps picked by weight, within 60 m) and scales the cell. The game's temporal filter runs afterwards.
- **Particles:** `ParticleComputeLightingLevel0-3` light one square tile per puff into a texture. `SteamShadow8/16` replay
  each pass's indirect dispatch, trace from the puff's centre to its four strongest lamps and scale the tile.
- Blocked light keeps 15%, because the same values hold ambient (and, in fog, sun) light.
- **Sun shafts (0.110.0, `SunShafts.cpp`, on by default since 0.115.0):** on the same pass, before the lamp shadows. Only while the game's sun shadow
  maps were left empty this frame or the last (indoors with the game's maps in use, or in a comparison, it waits). Our root signature binds the
  game's compute tables 1, 3 and 4 as they are, with the TLAS, a count buffer and constants in space7. One ray per cell or per 2x2 cells
  toward the fog's own sun, with the sun shadows' rules (mask 0x83, own body and hand-held things pass, coarse ground tiles pass); leaves and
  grates block at random half of the time. Blocked cells lose exactly the sun term the game added (RT_FINDINGS "Sun in the game's fog"), so
  lamp and ambient light stay. Cells the game left empty (behind walls) cost nothing. Its temporal and spatial filters run afterwards.

## Soak diagnostics (0.33.0)

- BuildInstances takes `LeaveFrom`, `LeaveTo`, `LeaveKinds`: the slowdown test leaves a record range or a kind out of the
  TLAS, or lists objects into the counter buffer at `kListOff` (read back with the counts).
- `MemTrack.cpp` counts committed resources and heaps in video memory from the device hooks (`CreateHeap`, slots 28 and 54,
  are hooked for it) and removes them through `ID3DDestructionNotifier`.

## Lamp light on skin through the game's blur (0.89.0; on by default 0.91.0 to 0.110.7)

0.110.8: **off.** Lamp light on people goes into RT0 again (`surfTest` bit 18), with no skin blur, because faces in helmets were dark with the
RT1 route (cause not found). The test key for the old route was removed in 0.110.14.

The two `SeparableSSS` passes are hooked only to know when their draws happen. At the first draw after the lamp pass,
`MergeSkinLight` copies the blur's two input textures to a buffer, adds the skin light the lamp pass set aside, and copies
them back (`shaders/SkinMerge.hlsl`). The lamp pass sets light aside only while that draw has been seen in the last 200 ms.

Hair shadows on skin (P90, `bRTHairShadows`, on by default since 0.103.0; since 0.105.0 also solid parts such as collars, `bRTClothingShadows`,
which also take away up to 70% of the bounce light where they stop the lamps): `DlShade` is also compiled with `HAIR_SHADOWS` (RtDlShadeHairCS
with 4 shadow slots, RtDlShadeHair8CS with 8). These are made in the background at startup (0.104.2), or `iRTHairShadowDelay` seconds after RT
lamps first run (the larger shader of 0.102.0 and 0.103.0 hung the GPU in 3 of 3 starts when made before the first load); until then, and with the setting off, the lamp shaders without it are used. On skin pixels, hair within 20 cm is traced with four short rays per lamp, spread over a cone.

## Soft character shadows (0.90.3; on by default since 0.91.0)

Characters are non-opaque, so lamp shadows from them come from the cutout ray, not the soft opaque ray. For lamps with at
least 15% of a pixel's light that ray is traced twice: grates and leaves with the small disc, then characters alone with
a disc of `fRTCharacterShadowSoftness` metres (`g_tailOnly`).

## Darker shadows on people (0.100.0)

In `DlShade`, on pixels with a character copy (or skin, eyes and hair by surface type): the four strongest lamps are kept
whichever way the pixel faces. Of those that reach the person (their own shadow result, or one ray only walls stop), the share
the spot is turned away from or shaded from takes up to 80% of the bounce light in RT0 (`bRTCharacterShadowSide`).
Since 0.106.2 skin (type 3) keeps share / (1 - (1 - share) x albedo) of it, so more red stays, and RT1 there (reflections, shine) goes down by the
plain share. Lamp shine on skin is scaled by `fRTSkinSoftness` like the diffuse half (`DlSkinShare`, in `GlassMinCoverage`), and skin's albedo is
raised to 1 + k x (1 - AO), k (`DlSkinDeepen`, in `GlassRoughScale`) from the root constants of the game's lamp shader (`NoteLampConstants`).
Since 0.107.0 `fRTSkinColor` makes skin's colour richer at equal brightness, on the lamps' diffuse and RT0 (`DlSkinColour`, in `GlassMomentIndex`).
`bRTCharacterCloseShadows` shortens the distance within which a body does not shade itself from 20 cm to about 5 (`g_charSelfGap`).

## Neon bloom (0.113.0)

`src/Bloom.cpp`, `shaders/NeonBloom.hlsl`, `fRTNeonBloom` = strength (0.4 by default since 0.113.1, 0 = off). After `slEvaluateFeature` (DLSS or RR) on the upscaled output:
shrink to a chain (alpha = log brightness, the smallest level gives the picture's average), keep bright coloured points from the quarter
size, shrink those to six sizes, sum back up and add to the output. Own descriptor heap; the game rebinds its state after its upscaler.

## Live comparison (0.108.0; Showcase mod only since 0.109.0: `Starlight.showcase` next to the ini)

`src/Compare.cpp`: ray tracing off and on in one picture, for recording. Every RT pass runs for the whole screen as always; `Keep` copies the game's
picture before the pass and `PutBack` (CompareKeep.hlsl) gives it back on the "off" side. `shaders/CompareSide.hlsli` decides the side for all:
one upright line, still in the middle or sweeping across (0.109.2; the other shapes are gone).
- Sun: around `RecordSunShadows`, on the contact mask. The game's sun cascades are drawn again (`replaceSun` off).
- Bounce light and reflections: around reflections, GI, lamps and AO in GatherIndirect, on both targets.
- Lamps and sun maps: `CompareLighting` (main.cpp) runs each of the lamp shader's ExecuteIndirects twice: with the game's lamp ranges back in our
  copy (`FillLampList`), then without them and with a space3 table whose SceneShadowData has no cascades (`SunlessTable`). Its 16 descriptors
  live in 128 spare ones added at the end of the game's heap (`SetSpareDescriptors`), 8 frames round. Then `PutBack` on the two light textures.
- Lamp light on skin: SkinMerge.hlsl skips the off side. Thin glass and water reflections: around `RecordGlassReflections`.
- Fog (0.112.0, `SplitFog`): the volume lighting's dispatch runs twice, the second time with `SunlessTable` (shadow data at +3); the pass
  hook then adds fog shadows and sun shafts and puts the first result back on the off side (a 3D picture, slices as extra rows).
- Glass and water (0.112.0, `SplitDraw`): each draw in the transparency and water passes is made twice, scissored to a side each. The
  ray-traced side binds a copy of root table 4 (`rt::CloneTable`, 64 entries in spare descriptors) with the probe array (and the glass's
  cube at +7) black and the see-through picture sharpened. Entries are copied from their source descriptors, else left empty.
- Cube blanking, glass probe hiding, sharp glass, water without probes in the game's own tables, and steam shadows: off while it is on.
- One picture for both sides: DLSS Ray Reconstruction.
- The line (0.112.1, `Line`): white columns copied into DLSS's output after `slEvaluateFeature`.
- It pauses with RT (F8, menus, loads, star map) and ends when a benchmark starts.

## Memory for people's copies (0.101.3)

Every person in the RT scene has three buffers: vertices, indices and the ray tracing structure. `MakeCharBuffer` places them in
64 MB heaps (`g_charBlocks`) instead of one committed resource each, which cost about 0.17 ms of processor time a piece. They are
still separate resources with their own states. A slot keeps its buffers and only swaps one for a bigger one; the old one's range
is given out again after `kGraveyardFrames` and once the GPU is done with it.

From 0.106.0 to 0.110.13 a developer key (Ctrl+Alt+Insert) lit people as in 0.53.4: `BlurPx` bit 131072 in `DlShade` (no close
character shadows, lamp light on skin back in RT0) and `Flags` bit 14 in `AoSkip` (no AO on clothes and hair); the rest goes through settings.
