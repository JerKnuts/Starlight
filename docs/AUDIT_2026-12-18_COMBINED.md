# Starlight 0.48.8: combined audit, 2026-12-18

Merges two same-day reviews: Claude's ([AUDIT_2026-12-18.md](AUDIT_2026-12-18.md)) and ChatGPT's ([Starlight-0.48.8-Engineering-Audit.md](Starlight-0.48.8-Engineering-Audit.md)). No code was changed by either review. S1 has since been fixed in 0.48.9; S2, S3, S8 and S9 in 0.48.10, S4 in 0.48.11, S5 (lamp pass), S7 and S12 in 0.48.12 (not yet checked in game).

**Source tags:** **[Both]**, **[Claude]**, **[ChatGPT]**. ✔ means the claim was checked against the source while merging. Unmarked ChatGPT findings were not re-checked.

## Verdict

1. **The GPU profiler makes an invalid Direct3D call, and it is switched on in the release zip.** This is the most important finding (ChatGPT's). Whether it causes the load hang is not known.
2. The automatic slowdown test can start on a player's PC.
3. The load hang is still unexplained. There are now several concrete suspects instead of none.
4. The reflection optimisation worked well. Keep it. Lamps and characters are next.
5. Fix the timers before tuning CPU or glass: some time is counted twice.

The release zip in `build/release` (built 12-17 22:55) has `bProfiler=1`, `bSoakMonitor=1`, `bDred=1`, `bRtFastReturn=1` and `fRtSettleSeconds=1`. ✔ It has none of the 0.48.7 load-hang workaround.

## 1. Stability

### Critical

**S1. The profiler resolves timestamps that were never written.** [ChatGPT ✔] `rt::timer::EndFrame` in [GpuTimer.cpp](../src/GpuTimer.cpp#L178) always resolves all five queries. Loading, interiors, shadows off or an early return leave some unwritten. Microsoft lists device hangs and page faults among the possible results.
- Fix: resolve only the runs of written slots, each at its own offset, and nothing if there is no usable pair. ChatGPT tested this logic against a mock command list: 64 of 64 cases correct.
- Cheap test first: `[Debug] bProfiler=0` in the Dev ini, nothing else changed.

### High

| # | Problem | Source | Fix |
|---|---|---|---|
| S2 | `bRTLamps=1` with `bReflectionLocalLights=0` leaves both render targets in COPY_SOURCE: [Reflections.cpp](../src/Reflections.cpp#L2637) returns after the transitions. Not the default. | ChatGPT ✔ | Check before the first barrier. Restore on every exit. |
| S3 | Sun shadows can dispatch with the old TLAS when the scene build recorded nothing, but game state is restored only if the build recorded ([main.cpp](../src/main.cpp#L4972)). | ChatGPT ✔ | Restore whenever anything changed bindings. |
| S4 | `LampShadowHit` reads triangle data before checking that the ray hit anything ([RtReflectDebug.hlsl](../shaders/RtReflectDebug.hlsl#L407)). | ChatGPT ✔ | Return on a miss first. |
| S5 | Partial scene bindings: the cached scene table is returned without being re-checked, and missing inputs bind the TLAS address to all seven scene slots. | ChatGPT ✔ | Validate each pass's inputs as one set. Skip the pass otherwise. |
| S6 | Buffers count as finished when there are no markers, or after 300 frames without progress. | ChatGPT ✔ | Fence at queue submission. Never free on a timeout alone. |
| S7 | If growing the address ring fails, the pointer is cleared but the old capacity stays. The TLAS replacement retires the old buffers before the new ones exist. No such failure seen. | ChatGPT ✔ | Build the new set, then swap. |
| S8 | The automatic slowdown test only checks that the soak monitor is on. Above 55 ms from the start it repeats every 45 s, up to 40 times, removing objects and flashing the picture ([main.cpp](../src/main.cpp#L3624)). | Both ✔ | Require the development copy. |

### Medium

- **S9. The same waiting mesh is queued again on every scan.** [ChatGPT ✔] `ScanMeshes` compares with the built key, which is empty until the build. This fits the 200,000+ duplicates removed per load; how much of that it explains is unknown. Fix it where entries are added. The current cleanup only hides it.
- **S10. Invalid ray values are never checked.** [Claude] The DXR spec calls NaN origins or directions undefined behaviour. Count them in a diagnostic build first.
- **S11. Hit shading and skinning read game buffers that may have been freed.** [Claude] Unproven. Test with hit shading reading no game buffers.
- **S12. The glass pass may bind a buffer still in COPY_DEST as a shader resource.** [Claude] Check with the D3D12 debug layer.

### The load hang

Nothing below is proven. Change one thing at a time:

1. `bProfiler=0` (S1), about 15 loads.
2. Fix S1, S3, S4 and S5 one version at a time.
3. A run with GPU-based validation (S10, S12).
4. Keep breadcrumbs, the exact DLL and the ini with every diagnostic run.

**Settle time is counted in frames.** [ChatGPT ✔] The wait is FPS × seconds, limited to 45–180 frames. At 120 FPS, 1.5 s and 3 s both give 180 frames. Log the real frame count and time before comparing trials. Claude's first report advised changing your ini from 1.5 to 3; that only matters below 120 FPS.

The dumps at 21:44 and 21:48 show a page fault and the 22:10 one a timeout, so there may be more than one cause.

## 2. Other bugs

| Problem | Source |
|---|---|
| Water and glass refraction stop when Reflections or Glass Reflections is off (Low too), while the menu says On | Claude ✔ |
| Water ripple speed follows the frame rate | Both |
| `OSF Settings`: only the first key read is checked; later failures silently use defaults | ChatGPT ✔ |
| The log collector says it ships in the tester zip; it does not | ChatGPT ✔ |
| A mesh over 32 MB would block the build queue | Both |
| Past 64 viewports, Ray Reconstruction resources are not freed | Claude |
| Hotkeys work while the game is not in front (Numpad 9 can reach Insane) | Claude |
| Emitter counts in the log stop at 64/128; the shader allows 128/256 | ChatGPT |
| Silent clamps on vegetation, alpha and material counts; noisy `[flicker]` and `FREEZE` log lines | Claude |

## 3. Speed

### Measured (ChatGPT): five matching views, RTX 5080, 2560x1440 DLSS Quality, Ultra

| Scene | 0.46.2 frame | 0.48 frame | Lamps | Bounce | Reflections | Glass | Scene |
|---|---:|---:|---:|---:|---:|---:|---:|
| Ryujin | 24.81 | 21.10 | 3.85 | 2.19 | 2.19 | 1.42 | 2.73 |
| Neon | 35.39 | 27.86 | 4.63 | 4.66 | 4.28 | 1.41 | 2.89 |
| Astral Lounge | 33.22 | 28.54 | 7.70 | 2.77 | 2.90 | 1.68 | 2.70 |
| Lodge | 33.22 | 27.17 | 7.23 | 4.36 | 4.24 | 1.62 | 1.29 |
| Seaweed | 26.81 | 22.22 | 2.71 | 2.15 | 2.49 | 1.70 | 1.63 |
| **Mean** | **30.69** | **25.38** | **5.22** | **3.23** | **3.22** | **1.57** | **2.25** |

All in ms. Sun is nonzero only at Seaweed (0.95).

- Frame time fell 17%; reflections alone fell about 5 ms. Several changes landed together, so no single one gets the credit.
- To reach 45 fps, remove 3.2 ms. For 50, 5.4 ms. For 60, 8.7 ms.
- Low averages 59.8 fps, Medium 49.9, High 43.7, Ultra 40.0, Insane 15.0.
- Insane spends 49 ms on bounce light. Treat it as a reference-picture setting.
- Effect-off savings (lamps 5.6, reflections 5.1, bounce 4.7 ms) overlap. Do not add them.

Claude's figures from a 3440x1440 log (0.48.6): ray tracing about 21 ms of 31–34, lamps 6.5.

### Fix the measurements first

- **CPU time is double-counted.** [ChatGPT ✔] Thumbnail analysis is timed inside the glass timer and again as monitoring. The median total falls from 8.42 to 6.91 ms once corrected, and glass CPU is about 0.09 ms, not 1.7. This corrects Claude's report, which called the glass CPU time unexplained. The fix saves no frame time.
- The benchmark's GPU total includes capture and guides but its columns do not (about 0.4 ms). [ChatGPT]
- Release diagnostics (soak, profiler, DRED) cost something; measure each on and off. [Both]

### Then optimise, in this order

1. Fix the queue growth (S9) and watch the hitch after loading. All five recent runs had one of about 78 ms. [ChatGPT]
2. **Lamps:** upload only the live sign lights (all 256 records are staged by every 8x8 group, about 200 MiB of logical reads a frame at 1704x960) [ChatGPT]; remove diagnostic counters from the shipped shader [Both]; then measure list walking and shadow rays separately before changing sampling.
3. **Characters:** index the 256 slots by identity and format log text only when needed [ChatGPT]; reduce the per-vertex atomics in skinning [Claude].
4. **Shared first hit:** sun, reflections, bounce and lamps each cast their own camera rays (P40). [Claude; ChatGPT agrees, with storage budgeted]
5. **Sun:** identify the pixel only after a hit (P41); needs an outdoor scene with plants and grates to measure. [Both]
6. **Scene build:** try `PREFER_FAST_BUILD` and compare build plus trace. Refit for characters only where topology is stable; stretched triangles make blanket refits risky. [Both]
7. **CPU:** the `CopyDescriptors` hook does two linear searches per descriptor under a lock; the mesh table is read from upload memory. [Claude]
8. **Memory and copies:** lamp tile buffer about 35 MB (16-bit indices or a lower cap) [Claude]; time the render-target round trip, about 25 MiB each way [ChatGPT].

Already measured, not worth repeating: fast scene build (no gain), lamps without grate rays (0.5 ms, visible loss), distance mips for leaves (slower).

## 4. What is working well

- Using the game's on-screen pixels first, and tracing only what is left.
- Build policy matched to geometry: compacted static meshes, fast builds for animation, range-limited characters.
- Start-up checks (game version, DXR), effect toggles, benchmark, per-pass timings, markers and versioned notes.
- Sampling: visible-normal GGX, ReSTIR GI with capped history, reservoir reuse for lamps, the world-space light cache.
- Ray Reconstruction guides are tagged and cleared explicitly.
- Logs scrub the user name; the collector sends nothing anywhere.

## 5. Additions

| P | Idea | Source |
|---|---|---|
| P40 | One per-pixel object buffer shared by all passes | Claude |
| P41 | Sun pass identifies the pixel only after a hit | Claude |
| P42 | Fixed lamp ray budget with reservoirs (ReSTIR DI) | Claude |
| P43 | Repeatable picture test against the last version | Claude |
| P44 | Benchmark that explains stutter: p50/p95/p99, pass activity, a plugin-off baseline | ChatGPT |
| P45 | Resume ray tracing after a load when the scene is observably ready, not after a fixed wait | ChatGPT |
| P46 | Upload only the live sign lights, then per-tile candidates if still needed | ChatGPT |

Also from ChatGPT: check shader model 6.6 and resource binding tier at start-up; pin and print the shader compiler version (checked-in blobs use DXC 1.8, the local one is 1.9); test on a second GPU vendor.

## 6. Suggested order of work

1. **S1**, alone, with the load settings unchanged.
2. **S8** and a rebuilt release zip with the current load settings.
3. **S2 to S5**, then **S6, S7, S9**.
4. Correct the CPU timers; measure diagnostics on and off.
5. Lamp work at Astral Lounge and Lodge; characters at Ryujin.

## 7. How far to trust this

- **Claude** read the C++ and shaders line by line, and only skimmed the long history documents and reverse-engineering scripts. It missed S1 to S7 and S9.
- **ChatGPT** hashed and scanned every file but says it did not read every line by hand. It compiled all 34 shader entry points, created 22 of 22 test pipelines and ran CPU mock tests (output in `analysis/Starlight-0.48.8-Audit-Evidence.zip`, which holds local file names; keep it out of releases).
- Neither ran the game. Neither reproduced the load hang.

## References

- [ResolveQueryData](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12graphicscommandlist-resolvequerydata)
- [DXR specification](https://microsoft.github.io/DirectX-Specs/d3d/Raytracing.html)
- [Fence-based resource management](https://learn.microsoft.com/en-us/windows/win32/direct3d12/fence-based-resource-management)
- [DRED](https://learn.microsoft.com/en-us/windows/win32/direct3d12/use-dred)
- [Streamline Ray Reconstruction guide](https://github.com/NVIDIA-RTX/Streamline/blob/main/docs/ProgrammingGuideDLSS_RR.md)
- [NVIDIA RTX best practices](https://developer.nvidia.com/blog/best-practices-for-using-nvidia-rtx-ray-tracing-updated/)
- [ReSTIR DI paper](https://research.nvidia.com/publication/2020-07_spatiotemporal-reservoir-resampling-real-time-ray-tracing-dynamic-direct)
