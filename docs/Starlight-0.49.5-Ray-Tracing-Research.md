# Starlight ray tracing research and performance review

**19 December 2026 · Starlight 0.49.5 · Starfield 1.16.244 · RTX 5080**

The biggest opportunity is in three passes. **Lamps, global illumination (GI) and reflections together consumed a median 85.7% of the GPU time recorded by Starlight** across 85 active gameplay windows. The first performance experiment I would run is to remove unused work in lamp culling. The first correctness fix is a contradictory pair of ray flags in the installed Ray Reconstruction guide. If the hang recurs, save an unchanged reproduction build before testing these changes.

This report updates the [full paper and implementation review](Starlight-0.48.9-Ray-Tracing-Research.md). That companion has 37 distinct external links, including the recent ReSTIR papers, worked examples, guides, production talks and the original shader experiments. Its code locations and old frame times are for 0.48.9 or earlier. The evidence here uses 0.49.5. See also the [engineering audit](Starlight-0.48.8-Engineering-Audit.md) and [combined issue list](AUDIT_2026-12-18_COMBINED.md).

**Update for 0.49.7.** The project advanced while I prepared this report. RT now starts immediately after a load and fades in over one second. The owner has deferred the menu-hang investigation. The test sequence below is for a recurrence. I checked the new installed DLL and found the same guide bytecode. The reflection shader source hash also matches. All play measurements remain labeled 0.49.5.

## What I would do next

| Order | Decision | What would justify shipping it |
|---|---|---|
| If the hang recurs | Reproduce the focus and viewport transition with the original build. Isolate the lamp copy and Ray Reconstruction (RR) release independently. | A trace shows the specific ordering problem, or a repeatable failure disappears in a controlled comparison and returns when reverted. |
| 1 | Resolve the incompatible guide ray flags (R1). Test the GI weight separately (R2). | Valid compiled masks, visuals through cutouts, and agreement with reference lighting on both sides of a depth change. |
| 2 | Remove redundant lamp scoring (P47). Then try four exact lamps plus the existing sampled lamp on Ultra (P48). | Pass and total GPU time improve beyond run-to-run variation, with no loss of lights, changed shadow budget or worse tail frame times. |
| 3 | Improve light identity and GI neighbor choice (P49, P52). Test area-weighted sign sampling (P51). | Fewer trails or brightness jumps in repeated camera paths at comparable GPU time. |
| 4 | Explore adaptive rough reflections (P54), then guided light selection (P50). | Same quality in motion with lower measured frame time. Keep fresh samples for newly visible lights. |

## 1. What the current build spends

I reviewed seven complete 0.49.5 plugin logs ending between 20:09:29 and 20:21:50 local time on 19 December, 6,445 lines in total, plus the six matching soak and watcher logs still available. The first soak had rotated out. One short run supplied no qualifying windows. The other five supplied 20, 40, 14, 7 and 4 windows. Each reported Ultra, one reflection ray per pixel, two GI rays per 2 × 2 cell, four exact lamp shadows and a 3440 × 1440 scaling input on viewport 0. This describes the logged input, without assuming that every effect runs at that resolution.

| Quantity | Median, ms | What it means |
|---|---:|---|
| Whole frame | 58.40 | Mean frame time within each selected window, then median across windows |
| Recorded RT GPU passes | 41.35 | Sum of the plugin’s channel means within each window |
| GI | 12.70 | Most expensive GPU channel in 30 windows |
| Lamps | 12.66 | Most expensive in 53 windows |
| Reflections | 11.39 | Most expensive in 2 windows |
| Glass | 3.48 | Worth profiling after the top three |
| Top-level acceleration structure (TLAS) | 1.21 | Active rendering only. This sample excludes loads. |
| RR guides | 1.00 | Time to make guides, excluding the cost of NVIDIA’s reconstruction itself |
| Capture | 0.19 | Aggregate channel. It does not isolate the lamp copy. |
| RT CPU work | 4.56 | Includes 2.84 ms for scene work and 1.51 ms in the soak section. CPU and GPU overlap. |

**How to interpret this.** The filter was RR active, game focused, no loading, no menu and more than 5 fps. All selected windows reported a fully restored fade. Each row has equal weight. For each window I divided the three leading passes by that window’s RT GPU sum, then took the median. Dropping the 40-window session changes 85.67% to 85.60%. The result is useful for prioritizing this workload. The ranking between lamps and GI is close enough to change with the scene.

The timer in `src/Soak.cpp` at `Heartbeat` uses separate counts for each GPU channel. Medians need not add up. The sum cannot establish the incremental cost of enabling the mod. The sun and soft-shadow channels were zero in all 85 selected windows. Retain an outdoor sun test before reprioritizing that work. This filter excludes stalls and cannot produce a valid frame-time p99. The older 1704 × 960 benchmark used different scenes and settings. Comparing its 25.38 ms directly with 58.40 ms would be misleading.

**Scale of the opportunity.** A 10% reduction across those three passes at their typical costs would be roughly 3.7 ms of pass time. That is arithmetic for budgeting. No speedup was measured. Culling occupies only part of the lamp channel. Time `DlCull` and `DlShade` individually before deciding how much work either deserves. Run the same route once with diagnostic collection minimized and once at the current setting to price the 1.51 ms CPU section.

**Other signals.** All seven runs reported a frame-20 skip when the TLAS belonged to a different command list. That guard is worth keeping. No log showed a pipeline-unavailable message. The selected windows recorded 352 GI, 276 lamp and 234 reflection flicker detections, plus 1,119, 1,586 and 3,382 respective pop detections. These are detector events, potentially many per frame. Compare synchronized pictures before calling them visible defects. Across all six soak logs there were 617 hitch and 47 freeze records including loads and lost focus. Keep those records for diagnosis, outside the steady gameplay comparison. The median skinning counters were 568 candidates and 504 over budget. Check which characters actually lose updates before raising a cap.

## 2. The two hangs have a more precise trigger to test

Both logs show a change of rendering size **before the full-screen menu was reported open**. A guard that starts at menu-open alone would miss the first 96 ms in one trace and 27 ms in the other. A focus change or invalidated viewport gives an earlier point to investigate. The CPU timestamps below come from multiple threads and do not establish GPU completion order.

| Event on 19 December | First hang | Second hang |
|---|---:|---:|
| Viewport 0 DLSS disabled or invalidated | 20:09:28.587 | 20:16:08.567 |
| RR guides rebuilt at 2560 × 1440 | 20:09:28.611 | 20:16:08.596 |
| RR, lamps and GI report missing inputs after the rebuild | 20:09:28.678 | 20:16:08.599 |
| Full-screen menu recorded open | 20:09:28.707 | 20:16:08.623 |
| Viewport 0 RR resources released and guide tags cleared | 20:09:28.730 | 20:16:08.650 |
| Device removal reported, 0x887A0006 | 20:09:29.810 | 20:16:09.192 |
| Release to removal report | 1,080 ms | 542 ms |
| Last recorded plugin marker reached | lightCopyPso #9 | lightCopyPso #9 |
| Video memory in use vs budget | 7,276 / 15,211 MB | 7,279 / 15,211 MB |

The first followed a long Alt-Tab according to the test notes. The second soak records focus lost at 20:15:42.715 and restored at 20:16:08.500, just 67 ms before viewport 0 went invalid. The first log also shows viewport 1 briefly enabled at 2560 × 1440. The second has no matching viewport 1 release. The first used the older load delay, the second used instant return. Neither failure required the same post-load delay.

Five other logs showed no removal. None logged this same guide resize, full-screen menu and RR release sequence. They help distinguish the sequence from routine startup, but they provide **zero successful repeats of that entire transition**. Consequently these logs cannot estimate its failure probability or establish whether the earlier loading-screen hangs have the same cause. DRED reports GPU virtual address zero with no named allocation in both failures. The memory figures give little support to ordinary budget exhaustion. They do not rule out stale handles.

### Why the lamp marker matters

In `src/Reflections.cpp` at `CaptureLocalLights` the marker is recorded immediately **before** `Dispatch(16, 1, 1)`. The marker uses [MARKER_OUT](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/ne-d3d12-d3d12_writebufferimmediate_mode) in `src/DeviceHooks.cpp`. It orders the marker after preceding work on that stream. There is no paired completion marker after the copy. The GPU reached marker 56,188 of 56,385 recorded in the first run and 203,382 of 203,776 in the second. These numbers count markers. They cannot be converted into frames behind. [Microsoft’s DRED guide](https://learn.microsoft.com/en-us/windows/win32/direct3d12/use-dred) also explains why a breadcrumb need not identify the exact failing operation.

**All effects off can still record this dispatch.** In `src/main.cpp`, `H_SetComputeRootDescriptorTable` calls `NoteLightTable` on non-injected index-4 binds. A matching table reaches `CaptureLocalLights`. The copy checks readiness, addresses and `SceneLoading()`. The lamp-mode check comes after the dispatch and controls substitution of the game’s light ranges. The visible toggle therefore cannot isolate the copy.

**The simple destination overrun theory looks weak.** The 4,096 lanes write 65,536 bytes of rows, 48 bytes at offset 65,536 and 48 bytes at 65,760. The final byte is 65,807 inside a 66,048-byte allocation. The second range zeros its first six counts. Remaining risks include the source view, state, ownership and ordering. The six slots advance per capture. A CPU lock serializes recording without proving that prior GPU reads have finished.

**A specific scenario worth tracing.** The table matcher accepts a 48-byte stride at entry 0. When replacing the game’s ranges, the plugin writes its own one-element, 48-byte-stride view into that entry. The descriptor tracker records buffer views. If the game binds the table again without repopulating it, the matcher could read back the plugin’s own edited ranges. If source and destination then share a slot, the same resource could be read and written in conflicting states. I have no trace proving that this occurred. Count matches against all six owned resources, enforce a readable source of at least 48 bytes, reject a UAV in the counts position, and record heap generation, original view and slot. Check the game’s actual root signature against [Microsoft’s static and volatile descriptor rules](https://learn.microsoft.com/en-us/windows/win32/direct3d12/root-signature-version-1-1) before relying on in-place edits.

### A second, independent risk in the viewport release

[NVIDIA’s Streamline guide](https://github.com/NVIDIA-RTX/Streamline/blob/main/docs/ProgrammingGuide.md) and the vendored `external/streamline/include/sl_core_api.h` require flushing any list with a pending feature evaluation before freeing that feature’s resources. In `src/StreamlineHooks.cpp`, the RR evaluation records successful use for a viewport. Both the game’s free hook and the stale-viewport cleanup can reach `FreeRr`. The local flag records use. It cannot show whether the specific command list was submitted. The game may already satisfy the requirement. A successful API return alone cannot settle this question.

Correlate the last evaluation, command list, queue, viewport generation, tags, requested free and retirement. Track the [submission and completion evidence](https://learn.microsoft.com/en-us/windows/win32/direct3d12/executing-and-synchronizing-command-lists) separately. Preserve the lifetime promised for guides through presentation. Verify that retiring the old four textures in `RecordRrGuides` cannot invalidate an earlier tag. Avoid submitting the game’s unfinished list or blocking the render thread in a hook.

### The smallest useful test sequence

1. Reproduce a menu opening while still focused, Alt-Tab without a menu, then Alt-Tab followed by the same menu and size change. Track completed transitions, actual dimensions, RR and Frame Generation state, and time since last input. Keep load timing and the reproduction save fixed. Stop each arm on a device removal and retain its logs.
2. **P58** Compare effects off with capture still enabled against the same state with the capture hook bypassed before recording any GPU commands. Leave the original descriptors intact, invalidate cached lamp data safely and keep gameplay lamps available. Pair markers around the dispatch and post-copy barrier. Confirm the bypass arm has zero captures. If just turning effects off prevents reproduction, repeat the isolation with the minimum reproducing set and a controlled fallback for consumers.
3. **P59** Independently trace viewport generations and pending RR evaluations with the original lamp path. If a free precedes a required flush, test deferring that release until the integration can prove it is safe. Check for memory growth across repeated transitions. Only test a broader pause if the narrow tests leave the cause open.
4. Use the existing 15–20 clean-trial target as a screening threshold per comparable condition. Count successful reproductions of the actual transition, separately from successful loads. Report the denominator and retain the original build as a control. A clean streak alone cannot prove a fix.

## 3. What still needs fixing

### R1. One invalid DXR flag combination is present in the installed DLL

The mirror guide at `shaders/RtReflectDebug.hlsl`, function `RrGuides`, line 6912 in the reviewed copy, requests both `FORCE_OPAQUE` and `CULL_NON_OPAQUE`. [Microsoft explicitly excludes this combination](https://learn.microsoft.com/en-us/windows/win32/direct3d12/ray_flag). The dynamic mask is zero. This is a confirmed API contract problem. Its visual impact and any connection to hangs remain unknown.

I scanned 34 generated headers and found one conflict across 217 constant query allocations. The generated RR header contains mask 0x281. Its 5,844-byte blob occurs exactly once in the installed Dev DLL. For a solid-only guide, drop force-opaque and keep the non-opaque cull plus procedural skip. The scratch version compiled to 0x280. Check foliage, chain-link fencing and a moving character reflected in metal. If the artistic intent is to treat cutouts as solid instead, remove the cull flag and document that choice.

### R2. The GI spatial reuse weight appears reversed

A neighbor’s sample covers a different solid angle when seen from this pixel. In `GiRestirSpatial` at line 5451, the multiplier is proportional to `c1 × l2 / (c2 × l1)`, with 1 denoting the source, 2 the destination and each l a squared distance. The shader multiplies the contribution weight by that value. For the source-to-destination shift, [the ReSTIR course, Algorithm 4 and equation 6.15](https://intro-to-restir.cwyman.org/presentations/2023ReSTIR_Course_Notes.pdf), gives the reciprocal for the weight. A probability density would transform in the other direction.

| Tiny patch 0.4 world units above the receivers | Current multiplier | Candidate | Independent solid-angle ratio |
|---|---:|---:|---:|
| Same receiver | 1.000000 | 1.000000 | 1.000000 |
| Move 0.3 sideways from under the patch | 1.953125 | 0.512000 | 0.512000 |
| Reverse that move | 0.512000 | 1.953125 | 1.953125 |

This isolates one factor, without predicting a 3.8× change in the final image. First compare direct sampling and spatial reuse on a diffuse wall beside a bright doorway with locked exposure. Keep caps, visibility and neighbor selection unchanged. Then check both travel directions against a many-sample reference. Inspect any compensating normalization before adopting the new formula throughout.

### R3. Sign brightness depends on how the artist divided the mesh

In `EmPick`, the uniform triangle choice at line 6129 is paired with an area correction and a cap. The correction can be mathematically valid before clipping. Large, rarely selected triangles lose more of their contribution after clipping. In the controlled 2 × 2 panel test at distance 2, a deliberately uneven 20-triangle panel lost **40.9% of this term**. Area-weighted selection with the corresponding probability correction recovered the reference at that distance. At distance 0.75 it still lost 16.4%. This is a synthetic stress case.

For P51, build the distribution once per stable mesh where possible. Keep a safe path for degenerate and changing geometry. Check average linear brightness and noise on two tessellations of the same sign as well as real signs in Neon. Do not raise the cap globally to compensate for a sampling problem. [PBRT’s triangle sampling discussion](https://pbr-book.org/4ed/Shapes/Triangle_Meshes) gives the underlying area and solid-angle alternatives.

## 4. Where the next milliseconds might come from

The following are fresh **compile-only** results using the project’s pinned DXC 1.8.2502.8, Shader Model 6.6. Nine scratch cases compiled, including R1 and R2. The previous 0.48.9 pipeline creation results are separate. No 0.49.5 scratch shader was dispatched in the game.

| Lamp culling variant | Group-shared storage | Compiled DXIL | Why test it |
|---|---:|---:|---|
| Current | 8,224 B | 9,128 B | Baseline |
| Remove unused ranking | 4,128 B | 8,540 B | Same list capacity and sharing pattern |
| Write list entries directly | 32 B | 8,388 B | Test global write cost and order |
| Direct writes plus wave depth reduction | 32 B | 8,652 B | Test atomic contention and thin surfaces |

**P47.** In `DlCull`, the candidate limit and per-tile limit are both 512. The ranking branch requires the candidate count to exceed 512. The compiled baseline still retains its score storage. Remove that work first, with a compile-time safeguard if the limits ever diverge. Keep the original 512 capacity. Smaller caps previously produced visible dark squares. Layout and positive-depth reduction checks passed in the CPU model. Keep direct writes and wave changes as separate tests because lane ordering and memory traffic can change. Compare tile membership, edges and final light energy.

| Lamp shading variant | Exact + sampled capacity | Logical local array bytes per thread | Compiled DXIL |
|---|---:|---:|---:|
| General path | 8 + 1 | 576 | 121,576 B |
| Sampled Ultra | 4 + 1 | 320 | 120,232 B |
| Smaller budgets | 2 + 1 | 192 | 119,536 B |

**P48.** The seven logs all show four lamp shadow rays. `DlShade` still uses arrays sized for eight exact lamps and one sampled lamp. The smaller Ultra version cuts the logical arrays by 44%. It retains the sample’s original noise sequence and all 22 static inline trace call sites. Neither statistic measures physical registers or actual rays. Choose the pipeline after debug and quality overrides. Fall back to eight slots whenever required. Use [Nsight Shader Profiler](https://docs.nvidia.com/nsight-graphics/UserGuide/shader-profiler.html) to verify local-memory traffic, registers, active lanes and occupancy alongside time. Drop the permutation if the compiler already hides the cost.

### Which papers fit this renderer best

| Source | Practical use in Starlight | Failure to watch for |
|---|---|---|
| [Junkins et al., Compatibility-Guided Neighbor Selection, 2026](https://research.nvidia.com/labs/rtr/publication/junkins2026compatibility/) | **P52.** Screen eight nearby positions using depth and normals, then fetch at most four full GI reservoirs. Test after R2. | Added bandwidth, stale samples and light crossing railings |
| [Epic, MegaLights, SIGGRAPH 2025](https://advances.realtimerendering.com/s2025/content/MegaLights_Stochastic_Direct_Lighting_2025.pdf) and [ReGIR](https://research.nvidia.com/labs/rtr/publication/boksansky2021rendering/) | **P49–P50.** Preserve lamp identity, then retain a short tile list and fresh proposals. Starlight estimates some shadows by subtracting blocked light. Keep blocker history distinct from visible-light history. | A direct copy of visible-light selection can miss the very occluders that prevent light leaks. |
| [AMD FidelityFX Classifier](https://gpuopen.com/manuals/fidelityfx_sdk/techniques/classifier/) | **P54.** Skip stable rough reflection cells when motion, hit distance and variance agree. Refresh newly revealed cells immediately. Preserve smooth mirrors. | Motion trails, flicker or checkerboard patterns on thin objects |
| [NVIDIA NRD integration notes](https://github.com/NVIDIA-RTX/NRD) and [Streamline DLSS-RR guide](https://github.com/NVIDIA-RTX/Streamline/blob/main/docs/ProgrammingGuideDLSS_RR.md) | Verify first-hit distances, primary surface origin, matrix conventions and motion. Use NRD as a technical reference for denoising. The current RR path has its own integration requirements. | Treating a reused sample’s distance as representative of every path, stale tags, or mixing the game guide with internal history |
| [Wang et al., Level-of-Detail Rendering with ReSTIR, 2026](https://research.nvidia.com/labs/rtr/publication/wang2026levelofdetail/) | **P56.** Log lost history on mesh detail changes. Reuse only if the same surface can be matched. | Carrying a stale triangle ID across a topology change |
| [Zeng et al., ReSTIR PG, 2025](https://research.nvidia.com/labs/rtr/publication/zeng2025restirpg/) | **P55.** Later, mix learned bounce directions with fresh cosine samples near doors and windows. | Changing the distribution without updating its probability will bias the image. |

## 5. What to keep

**The recent reflection fixes are worth preserving.** The owner confirmed the improvements to ghosting, motion grain and black dashes. The existing reflection cell now stores roughness and logarithmic hit distance in 16 bits. `ReflTemporal` can project a virtual point behind smooth surfaces. The RR guide separately stores a full floating-point distance and receives camera transforms. Keep those representations distinct.

**A new precision check.** I tested the exact packing equations in `ReflPackRoughHit` and `ReflHit`. All 256 codes round-trip. The largest in-range relative distance error in the ideal arithmetic model is 1.83% or less over 0.1–1,000 world units. At 3,440 pixels wide, 90° horizontal field of view and a 0.05-unit sideways camera step, the peak projection difference from quantization alone was 0.39 pixels for a centered smooth mirror one unit away and 0.08 pixels at five units. A 0.2-unit step at one unit reached 1.55 pixels. This simplified test excludes object motion, curvature, jitter and out-of-range clamping. It gives a specific close-up pan to test before increasing memory per reflection cell.

**Keep the asset-specific acceleration structure policy.** Static and frequently changing geometry have different build and traversal costs. The skinning shader can rewrite indices to drop bad triangles. [DXR update rules](https://microsoft.github.io/DirectX-Specs/d3d/Raytracing.html) make index stability a prerequisite for eligible updates. Preserve rebuilds where indices change. Test refits only on verified stable copies and time both the build and the rays that follow.

**Use the test infrastructure already in place.** Active sign staging, benchmark percentiles, resume logging and the picture comparison tool are now present. Use them as the baseline. Do not count them as new wins. Test an outdoor route in Akila, a dense lamp scene at Astral Lounge, emissive geometry in Neon and a slow pan beside smooth glass. Lock exposure, time, camera, resolution and driver settings. Alternate current and candidate builds after warmup. Collect raw frame times, p50/p95/p99, per-pass GPU timings and paired images. Separate the diagnostic runs from the performance runs. Keep a plugin-disabled control for total overhead.

## Evidence and scope

The local companion archive `analysis/Starlight-0.49.5-Research-Tests.zip` includes the reproducible numerical checks, compiler experiments, source hashes, timing windows and summary tables. It excludes raw play logs, game assets, shader binaries and installed settings. The older [research review](Starlight-0.48.9-Ray-Tracing-Research.md) records the earlier smoke tests and additional papers. The [roadmap](PLAN.md) and the open-issues list carry the matching research items.

This review changed documentation and research artifacts only. No gameplay, installation, settings, shader header or version changes were made for it. The hang remains unresolved. Formal frame-time gains, visual effects and the stability of candidate changes require controlled game runs.
