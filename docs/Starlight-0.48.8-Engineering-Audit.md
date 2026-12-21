# Starlight 0.48.8 engineering audit

**18 December 2026  /  Starfield 1.16.244  /  Direct3D 12 and DXR 1.1**

## What I would do next

**Fix the GPU timestamp profiler before tuning the load delay.** I reproduced an invalid Direct3D call sequence in the actual profiler functions with a recording mock. Microsoft explicitly lists page faults and device hangs among its possible consequences [1]. The dumps do not identify the responsible call. The defect is established. Its role in these crashes is still open.

**Keep the reflection optimization.** Across five matching views, average rendered frame time fell from **30.69 to 25.38 ms**. The reflection pass alone fell from 8.19 to 3.22 ms. Lamps are now the largest average individual pass at **5.22 ms**, with a peak of 7.70 ms in the Astral Lounge. Start performance work there and in character processing.

**Correct the timers before spending time on glass.** The CPU totals count thumbnail analysis twice. At 22:38:22 the log attributed 1.72 ms to glass, but 1.62 ms of that was also timed as monitoring. The GPU glass pass still has a real cost.

| Priority | Decision | Evidence |
|---|---|---|
| First | Resolve only written timestamps, restore the game's state on every path, and reject incomplete scene bindings | Reproduced profiler defect and specific unsafe code paths |
| Before wider distribution | Keep automatic scene-removal tests out of player builds. Fix the lamp settings combination and guard DXR hit reads | Source and packaged settings |
| Next | Stop queue duplicates at insertion. Tie buffer reuse to completion and publish complete resource sets together | Reproduced duplicate growth, observed GPU lag and failure-path review |
| Then | Correct accounting, measure diagnostics overhead, and work on lamps and character processing | Five paired scenes and five recent soak files |
| Later | Shorten the return after loading only after a controlled comparison. Treat Insane as a reference setting | No available gameplay log tests the installed 0.48.8 trial |

This review concerns the **working tree** above Git revision `d110de14`, including local 0.48.4–0.48.8 changes. The previous public package is 0.48.3. No gameplay code, compiled headers, versions, game settings, installed files or distribution packages were changed by this audit. A separate [same-day review](AUDIT_2026-12-18.md) appeared while this work was underway. I preserved it and checked overlapping findings against source.

## 1. Stability findings

### A1 · Critical — the profiler can resolve unwritten GPU queries

`src/GpuTimer.h:12–20`, `src/GpuTimer.cpp:100–115,147–183`, `src/main.cpp:4891–4984`, `src/Blas.cpp:2741–2749,2811–2840,2935–2940`, `src/RtShadows.cpp:979–997,1140–1152`.

Each slot holds five timestamps. BeginFrame writes the first. An early scene return can skip the next two. Loading, interiors, disabled shadows or missing inputs can skip both sun marks. EndFrame requests **all five**. The CPU's written-bit check happens after the GPU resolve. On a slot's first use the missing queries can be uninitialized. On later uses the same positions can contain older data. A zero displayed time cannot establish that no profiler commands ran.

I compiled the original BeginFrame, Stamp and EndFrame bodies against a mock command list. It records exactly what was requested without submitting an invalid GPU command. The comparison changed only the resolution logic in a scratch copy for this test.

| Fresh slot scenario | Written mask | Current requested / unwritten | Candidate requested / unwritten |
|---|---|---:|---:|
| Early return, only start | `0x01` | 5 / 4 | 1 / 0 |
| Scene stamps, sun skipped | `0x07` | 5 / 2 | 3 / 0 |
| Scene skipped, old TLAS usable for sun | `0x19` | 5 / 2 | 3 / 0 |
| Full frame | `0x1F` | 5 / 0 | 5 / 0 |

I also ran the candidate against **all 16 masks containing the start stamp in each of four ring slots**. All 64 cases resolved exactly the written entries once, with the correct readback byte offsets. The test models command recording only. It cannot detect GPU execution or lifetime bugs.

**Fix.** Iterate contiguous runs of set bits. Resolve each run at its original query index and 8-byte destination offset. A count of set bits alone fails for `0x19`. Skip a slot entirely if it has no usable pair. Keep the written mask and generation for CPU collection. Attach completion to the resolve itself. Hold the timer outside the loading-screen path if the intention is zero GPU work there.

**Exposure.** `dist/Starlight.ini:505` says `bProfiler=0`, but `tools/make_release.py:32`, `make_tester.py:40` and `make_dev.py:27` turn it on. I verified the packaged INIs and installed Dev INI. The six available main logs all say the profiler initialized. The simplest isolation is one Dev configuration with only `[Debug] bProfiler=0` changed. That disables the scene/sun profiler. Separate timers in `Reflections.cpp` remain. Treat RT subtotals during that comparison as incomplete. F8 leaves scene work alive.

### A2 · High — a supported settings combination can strand both render targets

`src/main.cpp:1197,1241,4342–4362`, `src/Reflections.cpp:766–773,1116–1121,2516–2528,2581–2597,2612–2637,2682–2708`.

With `bRTLamps=1` and `bReflectionLocalLights=0`, a captured lamp list passes the initial availability test. The lamp pass transitions RT0 and RT1 from render targets to copy sources and replaces the compute root signature. BindLocalLights omits bit 4 because reflection-local lighting is off. The return at 2637 bypasses both reverse transitions. The caller also restores compute state only on success. RR running later cannot repair the missing render-target transitions.

**Fix.** Separate the direct-light decision from reflected-light shading. Snapshot and validate both lamp addresses before touching either target. If unsupported, leave game lamps intact. After recording begins, guarantee restoration on every exit. Exercise all four INI combinations with RR on and off and force a missing list. Check the next draw's resource states and visual brightness. The default enables both switches, so this alone does not explain the default load failures.

### A3 · High — partial scene bindings can become real reads from the TLAS

`src/main.cpp:2807–2840,4277–4297`, `src/Reflections.cpp:2599,2642–2655`, `shaders/RtReflectDebug.hlsl:4515–4526,6057–6068,6613–6632,6676–6680`, `shaders/AlphaTest.hlsli:30–34`.

The scene table check tests one 96-byte stride. Its last cached fallback is returned without the same check. If even one required field such as tints or texture sets is absent, the lamp path binds all seven scene SRVs to the acceleration-structure address. Zero material count protects some paths. The plant-ray candidate still has a direct LOD read, and the recent-emitter path can still call RecordMesh and read triangle data. The latter uses a 250 ms age check independent of the record-set check. A root SRV has no automatic size guard [2]. This is a conditional hazard. No captured fault address has been mapped to it.

**Fix.** Validate each pass's actual inputs as one snapshot with heap identity, scene generation, record counts and buffer extents. Suppress dependent work before replacing game lighting. Reject index and vertex ranges before a bindless fetch. Expire the table ring, glass inputs, emitter list and lamp history when the scene changes. A valid address for an unused binding is safe only if that branch cannot execute. Test a missing tint SRV, a shrinking LOD table and a load immediately after a bright sign.

### A4 · High — restoring game compute state depends on the wrong result

`src/main.cpp:3791–3807,4911–4928,4972–4980`, `src/RtShadows.cpp:980–995,1084–1152`.

A scene update may return false while an existing TLAS remains usable. Sun shadows can then dispatch and change the pipeline. Restoration runs only when the **scene update** recorded work. A probe can also issue commands on an off or skipped path. The retained logs contain skips on the first resumed scene frame, which makes this worth testing. They do not prove a sun dispatch on those exact frames.

**Fix.** Track state mutation independently of the displayed effect outcome. Restore once on scope exit if any scene, sun or probe code changed bindings. Mark lifetime for probe-only work too. Force a skipped build outdoors, then repeat with shadows off and the probe armed.

### A5 · High — check a ray hit before reading its triangle

In `shaders/RtReflectDebug.hlsl:407–432`, both branches of LampShadowHit calculate the hit boolean, then read triangle-only fields before returning on a miss. The shipped `src/generated/RtDlShadeCS.h` contains those reads directly after the status calls around lines 4775 and 5562. I saw the same ordering with the local compiler. DXR defines the front-face query for a committed triangle [3].

**Fix.** Put a miss return in each branch before fetching distance, instance, primitive, transform or face. Defer expensive transform reads until needed. Verify miss-heavy sky, grates, plant edges, close lamps and character shadows. The current miss result is discarded later, so the practical impact needs testing. Also count invalid ray origins, directions and ranges in a diagnostic build before adding permanent checks to every ray.

### A6 · Confirmed — unchanged meshes repeatedly join the build queue

`src/Blas.cpp:59–74,335–383,507–534,641,2815–2837,2890–2907`.

A waiting mesh's proposed key is `buildKey`. Its installed `key` remains empty until a build. ScanMeshes compares the next scan to the installed key even when the entry is only queued. It declares a slot reuse, clears the queued flag and enqueues it again. A genuine object swap is unnecessary. The close-screen deduplication catches the result after the cost has already been paid.

| One unchanged, three-vertex mesh, queue held | Scan 30 | Scan 31 | Scan 32 | Scan 100 |
|---|---:|---:|---:|---:|
| Original ScanMeshes queue length | 0 | 1 | 2 | 70 |
| Scratch comparison using the queued key | 0 | 1 | 1 | 1 |

The harness supplied a stable 52-byte record, valid mock buffer lookup, 30-frame settle, one full scan per frame and no draining. The original counted **69 false reuses**. The scratch comparison counted zero. Real logs removed **203,160–225,065 duplicates** per load, leaving 6,514–6,519 entries. How much of the real backlog came from this mechanism remains unknown.

**Fix.** Compare against the queued key for pending work. Keep one physical queue entry per mesh index, update or invalidate the desired generation separately, and retain the live-record recheck. Test A → B → A, invalid → valid, priority promotion and a backlog across two loads. Preserve the old dedupe as an assertion during rollout. A job larger than the whole 32 MiB staging buffer would also requeue at the front forever at lines 565–575. Reject or split such a job and continue draining. No oversized job was observed.


### A7 · High — automatic diagnostic work can change a player's scene

`src/main.cpp:3503–3512,3531–3535,3624–3667,4721`, `src/Soak.cpp:1427–1440`.

F6 checks the Dev flag. The automatic entry point checks the soak monitor, which is enabled in the packaged INIs. When recent GPU cost exceeds the larger of 55 ms or 2.5 times typical for two seconds, the test can exclude geometry from rays, even the entire scene. It can repeat after a 45-second cooldown, up to 40 runs. The smoothing formula keeps 95% of the prior value and only updates when a sample arrives. A pass that stops reporting can leave its old cost in the total. A slow Insane run followed by a preset change is a useful test case.

**Fix.** Gate the entire diagnostic before starting the polling thread, require an explicit Dev opt-in for automatic runs, and reset samples on scene or preset changes. In a release simulation, feed 80 ms for 60 seconds, switch to Low and toggle F8. The test must stay idle with all scene masks unchanged.

### A8 · High — distinguish GPU completion from recording order

`src/Blas.cpp:2457–2515`, `src/Reflections.cpp:379–405,431,507,856,1090–1105,2694–2697,2767–2780`.

The per-pass GPU markers are a useful improvement. Two exceptions remain. Without markers, FrameDone returns true. After 300 newer recorded frames without progress it assumes the list was dropped. Neither condition proves a resource is safe to recycle. Some readbacks use a fixed delay or a single shared buffer. The 1 KiB lamp readback even feeds the roof decision. Mapping a readback does not wait for GPU completion [4].

**Fix.** At a verified queue submission point, associate the last consumer of each slot and retired resource with a monotonically increasing fence value. Poll completed values and use the last complete result or skip this sample when busy. Never stall the render thread for telemetry. Account for alternate queues and unsubmitted command lists. Until submission is observable, treat ambiguous slots conservatively, limit outstanding storage and disable the affected pass on exhaustion. Do not free memory on a timeout alone. Guard unsigned age subtraction against a newer concurrent start value. Stress with a slow GPU, dropped lists, rapid loads and resolution changes.

### A9 · High on allocation failure — publish a whole replacement at once

`src/Blas.cpp:1832–1856,1888–1904,2115,2128–2130,2394`.

During ring growth, the previous slot moves to retirement and its mapped pointer is cleared before allocation and Map succeed. If either fails, the old nonzero capacity remains. A later smaller request can pass the capacity check and write to a null slot. Similarly, a TLAS replacement can retire the old storage before its replacement is ready while readers retain a published address. These are source-level failure paths. I found no evidence of an actual allocation failure in the six recent logs.

**Fix.** Build a temporary set of buffers, mappings, capacities and addresses. Publish them together only after successful initialization. On failure retain a valid old generation if it fits or skip the pass and invalidate dependent addresses. Inject failure at each allocation and Map, then shrink and regrow the request.

## 2. What the recent play sessions show

I reviewed six complete native logs and five December 18 soak files with watcher output. The native logs all identify **0.48.6**. Each reached the 40-message cap for startup RT skips. None contained an error-level entry or “pipeline unavailable.” Those facts cannot rule out an asynchronous device fault.

| Soak start, local | Scene ready frame | Next frame hitch |
|---|---:|---:|
| 22:30:55 | 1,670 | 78.5 ms |
| 22:32:33 | 1,670 | 79.2 ms |
| 22:33:50 | 1,610 | 77.6 ms |
| 22:35:37 | 1,630 | 81.4 ms |
| 22:37:27 | 1,650 | 75.3 ms |

**All five** recorded a scene-build skip waiting for the five-frame-old GPU marker at readiness. A hitch followed one frame later, median **78.5 ms**. Instrument the last load frame, queue cleanup, first successful TLAS, first lighting pass and first RR frame separately. Repeating the sequence makes it a useful performance test. It does not identify the cause of a driver hang.

Across 50 active heartbeat windows with RR running and loading false at 2292 × 960, the median frame was **35.78 ms**, with 22.19 ms reported RT, 6.14 ms bounce, 5.67 ms lamps, 5.09 ms reflections, 2.84 ms TLAS and 1.75 ms glass. These are independently calculated medians at another resolution and in another scene.

| Watcher | Pop flags | Flicker flags |
|---|---:|---:|
| Reflections | 1,642 | 512 |
| Bounce | 908 | 698 |
| Lamps | 1,246 | 399 |
| Sun shadows | 0 | 0 |

These are detector counts, including repeated tiles. Camera motion, exposure and a lighting fade can all change them. Shadow shimmer also counted zero. Use a still view and a slow pan, retaining before and after crops around large events. The big-object count was 4,019 while the suspect list stayed empty. Verify the copy with a producer frame ID, category and count before ruling out those objects (`BuildInstances.hlsl:929–950`, `Blas.cpp:1936–1950,2278–2280`).

### Why I would hold the load-delay setting steady

The decoded Aftermath files for 21:44:10 and 21:48:23 indicate a DMA page fault. The 22:10:51 decode indicates a hang. The retained evidence does not connect either outcome to a particular shader or prove that they share a cause. Keep device breadcrumbs and address-to-allocation histories with the exact DLL and INI on a diagnostic run [5]. Separate instrumented runs from ordinary play because capture can change timing.

| Artifact at review | Version | Fast return | Settle setting | Fade |
|---|---|---|---:|---:|
| Existing release and Dev ZIPs | 0.48.3 | On | 1 s | 0.5 s |
| Recent gameplay logs | 0.48.6 | Delayed trial | 3 s | 0.5 s |
| Tester ZIP | 0.48.8 | Off | 3 s | 3 s |
| Installed Dev copy | 0.48.8 | Off | 1.5 s | 3 s |

The installed DLL matched the tester DLL. Its INI is a separate trial. The handoff records successful delayed loads with Aftermath, but the available logs do not establish stability for **0.48.8**.

**The settle setting is frame-limited.** The ordinary path uses `clamp(floor(smoothed FPS × seconds), 45, 180)` frames (`Blas.cpp:840–844,2926`). At a steady 120 FPS, both 1.5 and 3 seconds give 180 frames, or **1.5 seconds**. At 30 FPS they give 45 and 90 frames. A changing load-screen frame rate adds uncertainty. Log actual elapsed time and frame count before comparing the trials. Keep the separate fast-return branch and RR hold visible in the trace.

## 3. Frame time on the RTX 5080

I matched five December 16 runs of 0.46.2 to five completed December 17 runs by camera position. Ryujin used 0.48.1. Neon, Astral Lounge, Lodge and Seaweed used 0.48.2. The recorded setup was DLSS Quality, 1704 × 960 internal, 2560 × 1440 output and RR active on the baseline. Frame generation was listed as “not set by game.” The incomplete 22:40:50 run was excluded. The table uses step 1, Ultra with default reflection amount. All times are milliseconds.

| Scene | Old frame | New frame | Lamps | Bounce | Reflections | Glass | Scene | Sun |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Ryujin | 24.81 | 21.10 | 3.85 | 2.19 | 2.19 | 1.42 | 2.73 | 0.00 |
| Neon | 35.39 | 27.86 | 4.63 | 4.66 | 4.28 | 1.41 | 2.89 | 0.00 |
| Astral Lounge | 33.22 | 28.54 | **7.70** | 2.77 | 2.90 | 1.68 | 2.70 | 0.00 |
| Lodge | 33.22 | 27.17 | **7.23** | 4.36 | 4.24 | 1.62 | 1.29 | 0.00 |
| Seaweed | 26.81 | 22.22 | 2.71 | 2.15 | 2.49 | 1.70 | 1.63 | 0.95 |
| **Equal-scene mean** | **30.69** | **25.38** | **5.22** | **3.23** | **3.22** | **1.57** | **2.25** | **0.19** |

Mean frame time dropped **17.3%**. Mean reported FPS rose **33.21 → 40.03**, or **20.5%**. FPS and milliseconds were averaged separately. Mean GPU RT fell 21.19 → 16.09 ms. Reflections fell **4.97 ms** while lamps and bounce were nearly flat. Several changes landed between versions, so the comparison cannot isolate a single commit. The newer final repeat averaged 25.47 ms, only 0.09 ms above the opening step.

| Newer benchmark setting | Mean frame | Difference from Ultra | Interpretation |
|---|---:|---:|---|
| Effects off | 9.64 | −15.74 | Still reports 2.22 ms scene work. A clean plugin-disabled control is missing. |
| Lamps off | 19.74 | −5.64 | Largest single feature switch. Range 3.21–7.72 ms. |
| Reflections off | 20.31 | −5.07 | Glass also goes to zero. |
| Bounce off | 20.68 | −4.70 | Lamp cost also falls to 4.05 ms. Screens share inputs. |
| RR off | 23.65 | −1.73 | Reconstruction and frame integration both change. |
| Glass reflections off | 23.89 | −1.49 | Compare against visible losses on windows. |
| Sun off | 25.19 | −0.19 | Only one baseline has measurable sun work. |
| Glass refraction off / water off | 25.22 / 25.30 | −0.16 / −0.07 | Too small to prioritize from these runs. |

Switching an effect off changes the workload of other passes. **Do not add these differences together** or promise them as optimization gains.

| Preset | Mean frame | Mean FPS | Bounce | Lamps | Glass |
|---|---:|---:|---:|---:|---:|
| Low | 17.03 | 59.84 | 0.75 | 3.33 | 0.00 |
| Medium | 20.46 | 49.85 | 2.10 | 3.70 | 1.53 |
| High | 23.45 | 43.67 | 3.17 | 5.07 | 1.53 |
| Ultra | 25.38 | 40.03 | 3.23 | 5.22 | 1.57 |
| Insane | 72.28 | 15.03 | **49.42** | 5.61 | 1.56 |

At the measured Ultra average, **45 FPS needs 3.16 ms**, **50 needs 5.38 ms**, and **60 needs 8.71 ms** removed. Even removing lamps entirely misses 60. Low cleared 16.67 ms in only two scenes. Medium is a sensible candidate for a balanced preset. Keep Insane clearly labeled for reference images. Moving from two rays per 2 × 2 block to four per pixel multiplies primary bounce-ray density by eight. The measured bounce cost rose about fifteenfold. Investigate divergent secondary work and occupancy separately. Single worst frames reached 528 ms on High at Astral and 573.4 ms on Insane at Ryujin. The stored means and maxima cannot reconstruct percentiles.


## 4. Fix the measurements, then optimize

### CPU and GPU totals need different corrections

`src/main.cpp:4136,4146–4148,4973–4975`, `src/Reflections.cpp:1860,2019`, `src/RtShadows.cpp:895,919,1151`, `src/Soak.cpp:828,1159,1211`.

GI capture runs inside the glass CPU timer. Its thumbnail analysis runs inside a second timer called soak. The sun path also nests soak. Summation already excludes the skin and TLAS children of scene, but adds soak again. In the 50 windows with no sun work, the median reported CPU RT was **8.42 ms**. Subtracting the nested time within each row first gives **6.91 ms**. The median glass bucket after removing nested monitoring is **0.09 ms**, still including capture. At 22:38:22 the logged 7.54 ms becomes 5.92 ms. **This correction itself saves zero frame time.** Timed CPU work can overlap GPU work.

Give capture its own section. Report exclusive children or a separate parent timer and derive the sum once for heartbeat, peak and hitch output. Compare the same run with monitoring on and off to learn whether moving thumbnail analysis to a bounded worker queue actually improves the critical path. Retain GPU slot ownership until a completed sample has been copied for the worker.

`src/main.cpp:3285–3309`, `src/Soak.h:83–85`, `src/Soak.cpp:1421–1436`, `src/Reflections.cpp:2775`.

The benchmark includes capture and RR guides in the GPU total but omits them from the visible components. The newer Ultra difference averages **0.42 ms**. Fog and steam are logged separately. The sum of per-pass averages can also overstate per-frame cost when passes run intermittently. Attribute delayed results to their originating step. Record a skipped pass as inactive, a pending sample as pending, and a lost sample as missing. Divide the total completed work by observed frames as well as reporting the cost per invocation.

### Where to spend the next optimization cycle

| Order | Experiment | What would count as success |
|---|---|---|
| 1 | Fix queue growth and measure monitoring separately | One entry per pending mesh. Lower or equal first-ready hitch and quiet CPU time. |
| 2 | Stage only live sign emitters and remove diagnostic atomics in a test shader | Faster lamp shading at Astral and Lodge. No loss of small bright signs or energy. |
| 3 | Index skin slots by identity, defer log formatting | Less time choosing candidates. Same near-character coverage, fewer needless swaps. |
| 4 | Measure lamp copies, culling, list traversal and shadow tracing separately | Choose the next change from the slowest measured subpass, keeping direct-light brightness stable. |
| 5 | Reuse first-hit data and refine sampling behind test flags | Lower whole-frame cost over several scenes, stable moving edges and valid histories. |

**Lamps and screens.** `RtReflectDebug.hlsl:4442–4446,6017–6038,6108–6118,6213,6269–6279,6676–6700`. When screen lighting is enabled, each 8 × 8 group loads all 256 emitter records, even for an empty list. That is 25,560 groups × 8,192 bytes, or **199.69 MiB of logical loads** per 1704 × 960 frame before caches. Physical bandwidth depends on the cache hit rate. Read a uniform clamped count and load just that prefix, preserving the group barrier before early exits. A list of 64 would cut those staging requests by 75%. The static shared-memory reservation remains. Measure occupancy and cache hits before shrinking it. Separate diagnostic atomics sampled on one in 16 pixels from counters actually used by rendering. The CPU log still caps counts at 64/128 where the shader allows 128/256 (`Reflections.cpp:374`).

**Copies.** `Reflections.cpp:2533–2537,2574–2596,2683–2705`. Two R11G11B10 targets copied out and back carry **24.96 MiB** of pixel payload at that resolution, before counting both sides of each transfer. Time copies and transitions independently. Investigate direct writes only if the game's creation flags, format support, descriptor ownership and synchronization permit them. Keep the copy path as a fallback.

**Characters.** `Blas.cpp:1131–1137,1335–1456`. The recent median window had 651 candidate parts, 256 slots, 396.5 over-cap entries and 990 reported mesh changes. A single character can contribute many parts and events. CPU skin time was 3.53 ms inside scene. Index the active slots once, reuse free-slot storage, verify full keys after lookup and format detailed text only when consumed. Compare the exact selected identities with the existing implementation before changing quality. Updating distant characters every third frame saved 0.57, 0.38, 0.03, 0.03 and 0.40 ms of scene GPU time in table order, comparing steps 20 and 21 with the direction reversed at Ryujin. Astral's whole frame went from 28.25 to 28.33 ms. Keep the distance policy conservative for fast animation.

**Direct lighting and GI.** The current Ultra path already budgets four exact lamp shadows plus sampled work, and High and Ultra enable screen lighting (`main.cpp:740–758`). Each pixel can still traverse the tile list. Use a histogram of list lengths, candidates passing channel checks, and actual shadow rays to distinguish selection from tracing. For P42, preserve a reliable nearby-light contribution while testing reservoir reuse for the rest [8]. Validate changing light IDs, disocclusion, exposure changes, motion and accumulated brightness against many samples. More reuse can reduce noise while introducing persistent bias. For bounce lighting, test a single change to sample density independently of bounce depth. Insane also selects three real bounces.

## 5. What is working well

- **Using the game's visible surfaces first.** The large decline in reflection cost justifies protecting the screen-space work and tracing the remaining rays. Verify off-screen continuity with a camera pan. A still image can hide history errors.
- **Different construction policies for different geometry.** Rigid mesh compaction and fast traversal, frequent fast builds for animated geometry and range-limited character slots fit the workload (`Blas.cpp:589–591,735,1505,1692`). NVIDIA and AMD both emphasize balancing construction, memory and traversal [6,7]. Benchmark updates only for stable topology. Stretched-triangle handling and changing mesh records make blanket refits risky.
- **The scene and lighting data are useful beyond reflections.** The cache, screen emitters, alpha-aware visibility and temporal/spatial reservoirs address real limitations of a single visible-frame solution. Keep the distinction between diffuse bounce, specular reflection and direct visibility. Their confidence and history rejection rules differ.
- **Runtime checks and reversibility.** The target game version, DXR gate, controlled effect toggles, repeat step, per-pass timings, scene markers and versioned notes enabled this investigation. Preserve the emergency off switch. Add explicit shader model 6.6 and resource binding tier checks for the directly indexed heaps alongside the DXR check [10].
- **RR integration.** Keep the explicit guide tags and clearing path (`StreamlineHooks.cpp:371–432`). On resize, loading, teleport and RR toggles, compare depth, motion-vector convention, jitter, normal/roughness, specular hit distance, exposure and lifetime through Present with the SDK contract [9]. Use the actual render extent, including ultrawide.

## 6. Smaller fixes and release checks

| Area | Finding and action |
|---|---|
| Settings | `SettingsPage.cpp:26–48` checks the first key but can silently use defaults for later failures. Keep the prior complete snapshot or report missing keys. Distinguish saved preferences from effects suppressed by Low, Reflections or Glass. Verify water and refraction on each path. |
| Frame consistency | `main.cpp:779–781`, `Reflections.cpp:1116`, `RtShadows.cpp:685` publish related settings separately. Confirm thread ownership. If callbacks overlap recording, take one immutable configuration per frame. No race was reproduced. |
| Water | `RtReflectDebug.hlsl:3335` uses frame count divided by 60. Supply simulation or elapsed time with pause handling. Compare equal-duration clips at 30, 60 and 120 FPS. |
| Build reproducibility | Pin and print the DXC path, version, flags and entry list. Regenerate headers into scratch in validation and compare. Expand the 17-case pipeline smoke test to cover all 22 shared-root variants tested here. |
| Packaging | Release and Dev ZIPs on disk are older than the tester. Make the packaging summary print the embedded DLL version, package type, profiler, monitor and load settings before distribution. Keep the 1.5 s personal trial separate. |
| Log collector | `tools/collect_logs.ps1:1` says it ships in the tester ZIP. It was absent. Align documentation with the intended support workflow. Close the reader in a finally block, filter crash files to text and apply the same path redaction to benchmark metadata. |
| Maintainability | Split the large shader into shared includes by pass, retaining entry points. First pin the compiler and establish bytecode and image comparisons. Keep host and shader bit assignments, count limits and record strides checked together. |

### Additions worth pursuing

**P44 — a benchmark that explains stutter.** Save frame samples, p50/p95/p99, worst frame, pass activity, valid sample counts, capture and guides, actual toggle dependencies and effective render settings. Include a matched plugin-disabled capture from an external frame recorder. Separate a cold first load from warm play. This makes the existing picture-comparison plan P43 much more useful.

**P45 — resume based on observed readiness.** Initially log when a new rule would resume without changing rendering. Require a new scene generation, matching resource tables, a successful completed scene build and a short stable interval measured in real time. Allow scene preparation while visible effects remain held. Keep the existing conservative delay as fallback when evidence is missing. Bring RR back separately and record the reason for each hold.

**P46 — stage only active sign lights.** Start with the identical live prefix above. If selection still dominates, try per-tile candidates with a conservative overflow path. Preserve selection probabilities and an unbiased contribution from small or distant emitters. Test an otherwise dark room lit by one moving sign and a busy Neon street.

**Order of larger experiments.** P40 can amortize repeated camera rays by sharing object identity where sample positions and masks match. Budget storage first. An 8-byte record costs 12.48 MiB at 1704 × 960 before history. P41 only pays where sun shadows matter. Get a sunlit exterior with plants and thin grates into the suite. Defer a full path-tracing mode until the existing direct and indirect passes have a reliable frame budget.

## 7. Verification and limits

The initial census covered **1,928 files**, **877 tracked**, **1,782,056,157 bytes**, excluding Git internals. I read and hashed each file and programmatically scanned **2,004,577 detected UTF-8 text lines**. A separate review document appeared afterward and was checked separately. I did detailed manual tracing on the rendering, synchronization, configuration, measurement and packaging paths. This was **not a manual line-by-line review of every file**. A hash, parser, compiler or analyzer pass cannot establish semantic correctness. No new game session was launched and no new in-game frame times were collected.

| Scope | Verification performed |
|---|---|
| 25 native source and header files, 18,421 lines | MSVC x64 static analysis on all 13 plugin translation units plus the pipeline test. No analysis failures. Ten warnings are detailed below. |
| 10 shader files, 10,495 lines and 34 generated headers, 353,885 lines | All 34 entry points compiled in scratch. All 34 checked-in blobs were found in the reviewed DLL. All 34 resource-binding listings matched the local compile. |
| D3D12 smoke tests | Extended the shared-root test in scratch with screen reflections, cover check, screen GI, reflection trace and phantom scan. **22/22** existing and **22/22** fresh pipelines created. No dispatch or visual equivalence test. |
| 23 tool files, 2,729 lines, root build definition and 62 Papyrus lines | 19 Python files compiled, two PowerShell files parsed, native helper analyzed, build inputs checked. Regenerated the 5,534-byte ESM in scratch and matched it exactly. All 20 property names were found in ESM and PEX. Papyrus was not recompiled. |
| 65 distribution files | Parsed settings JSON. All 61 preview references matched 61 DDS files with valid headers. All 162 INI key names were found in source. Individual wiring paths and images still need runtime checks. |
| Package tests | Rehearsed Dev, release and tester packaging in scratch. Member counts were 74 for Dev and 73 each for release and tester. CRC checks passed. All 73 tester member payloads matched the existing tester. |
| Remaining files | 703 external dependency files, 502 local SDK files, 437 build/cache entries, 52 analysis files, 42 images, 15 root files, six original documents and 13 metadata entries. File-level inventory and text scans, with selected deeper checks on dumps, history, configuration, packages and documentation. No third-party source certification or visual inspection of every image. |

**Compiler differences.** The checked-in headers identify DXC 1.8.2502.11. The local compiler identified 1.9.2602.17. None of the 34 newly compiled binaries was byte-identical. Matching bindings and successful creation reduce the risk of a layout error. They cannot show that the generated instructions produce identical images.

**MSVC warnings.** Six broad exception filters in `main.cpp` at 391, 407, 463, 506, 2890 and 2900 merit narrower handling or explicit diagnostics. Check the ignored result at `Report.cpp:127`. Three bounds warnings at `main.cpp:788` and `Reflections.cpp:493,561` need explicit range checks or documented invariants, especially around uninitialized quality sentinels. I did not establish an out-of-bounds access from those warnings.

**Evidence.** The local companion archive `analysis/Starlight-0.48.8-Audit-Evidence.zip` contains the file ledger, 205 benchmark rows, 50 monitoring windows, original and candidate CPU harnesses, their output, and both pipeline test results. It is intentionally in the ignored analysis folder. It contains local filenames and should stay out of player packages.

### Suggested decision sequence

1. Fix A1 in isolation and run the mock masks. Keep the installed trial settings constant for ordinary play and record actual hold duration. A clean run increases confidence but cannot establish a crash fix.
2. Correct A2–A5 and A7–A9 before wider testing. Exercise missing input, skipped build, allocation failure and release-configuration cases. Record each outcome separately.
3. Compare the queue change with the same save and load path. Check pending count, unique count, first ready hitch and the first fully lit frame. Preserve the existing live-key guard.
4. Correct CPU attribution and collect repeated, warmed A/B and B/A captures with identical camera, weather, resolution, RR, frame generation, driver and clock profile. Record baseline variability first. Require a repeatable whole-frame improvement larger than the run-to-run spread without a p95 regression or new visible artifacts.
5. Start lamp work at Astral and Lodge. Retest bounce and reflection history at Neon, animation at Ryujin, and sun outdoors. Include a second GPU vendor before generalizing from the 5080.

## Technical references

1. [Microsoft · ResolveQueryData](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12graphicscommandlist-resolvequerydata) — rules for complete queries and consequences of undefined resolves.
2. [Microsoft · Resource binding](https://microsoft.github.io/DirectX-Specs/d3d/ResourceBinding.html) — root descriptors and bounds.
3. [Microsoft · DXR specification](https://microsoft.github.io/DirectX-Specs/d3d/Raytracing.html) — inline ray queries, committed status, triangle attributes and acceleration structures.
4. [Microsoft · Fence-based resource management](https://learn.microsoft.com/en-us/windows/win32/direct3d12/fence-based-resource-management) and [readback heaps](https://learn.microsoft.com/en-us/windows/win32/direct3d12/readback-data-using-heaps) — mapping and reuse.
5. [Microsoft · DRED](https://learn.microsoft.com/en-us/windows/win32/direct3d12/use-dred) — interpreting breadcrumbs and page-fault data.
6. [NVIDIA · RTX best practices](https://developer.nvidia.com/blog/rtx-best-practices/) and [updated recommendations](https://developer.nvidia.com/blog/best-practices-for-using-nvidia-rtx-ray-tracing-updated/) — build policy, divergence, ray flags and shader cost.
7. [AMD · RDNA performance guide](https://gpuopen.com/learn/rdna-performance-guide/) — occupancy, bandwidth, workgroups and ray tracing.
8. [Bitterli et al. · Spatiotemporal Reservoir Resampling for Real-Time Ray Tracing with Dynamic Direct Lighting](https://research.nvidia.com/publication/2020-07_spatiotemporal-reservoir-resampling-real-time-ray-tracing-dynamic-direct) — sample reuse, bias and quality tradeoffs.
9. [NVIDIA · Streamline DLSS Ray Reconstruction integration guide](https://github.com/NVIDIA-RTX/Streamline/blob/main/docs/ProgrammingGuideDLSS_RR.md) — resource tags, lifecycle and guide conventions. Compare with the vendored SDK version before changing integration.
10. [Microsoft · HLSL Shader Model 6.6 dynamic resources](https://microsoft.github.io/DirectX-Specs/d3d/HLSL_SM_6_6_DynamicResources.html) — directly indexed descriptor heaps and requirements.
