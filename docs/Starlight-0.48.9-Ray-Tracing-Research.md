# Starlight ray tracing research

**18 December 2026 · 0.48.9 working tree · Starfield 1.16.244 · Direct3D 12 · DXR 1.1**

## Decisions for the next build

**Correct the Ray Reconstruction guide first.** The installed Dev DLL contains a ray query that combines mutually exclusive DirectX flags. I verified this in the shader source, generated DXIL and installed DLL. A replacement that keeps only opaque surfaces passed pipeline creation. The connection to the load hangs remains unknown.

**Check the direction of a bounce-light weight.** A 2023 ReSTIR course explains why the apparent size of a surface must be adjusted when borrowing a lighting sample from another pixel. Starlight appears to apply the reciprocal. A geometric test independently confirmed the discrepancy. This can change brightness and noise near objects.

**Start optimization with two changes that keep the existing light budget.** The lamp culling shader retains a ranking path that cannot run under its current limits. The shading pass allocates room for twice as many exact lamps as sampled Ultra uses. Both alternatives compiled and passed pipeline creation outside Starfield.

| Order | Work | Evidence so far | Main risk to test |
|---|---|---|---|
| 1 | Correct RR flags, then isolate the GI weighting change | Specification, bytecode, math and compile tests | Foliage in reflections, brightness near walls |
| 2 | Remove obsolete ranking, then try a smaller Ultra lamp shader | Smaller compiled data structures | Bottleneck may be elsewhere |
| 3 | Improve sign sampling and light identity | Controlled panel test and source review | Bias, disappearing small lights, light trails |
| 4 | Guide lighting work with visibility and scene geometry | Production talk, SDK guides and papers | Extra passes, history lag and unstable edges |
| 5 | Investigate path guiding, cross-LOD reuse and new DXR features | Research directions | Integration effort and runtime support |

**Scope.** This is a research supplement to the [combined audit](AUDIT_2026-12-18_COMBINED.md). The 0.48.9 timestamp fix is already in test. The new findings are separate. No plugin, generated header, INI, install or release was changed. Scratch tests created 11 compute pipelines successfully. None of these tests dispatched a scene. All timings quoted for gameplay are historical.

**Why lamps first.** In [five matched views](Starlight-0.48.8-Engineering-Audit.md), 0.48.1–0.48.2 Ultra at 1704 × 960 internal resolution averaged 25.38 ms on the RTX 5080. Lamps took 5.22 ms on average and 7.70 ms at Astral Lounge. Bounce took 3.23 ms and reflections 3.22 ms. In the different 2292 × 960 monitoring sample, bounce was slightly more expensive than lamps. Optimize for both. Even a real 20% reduction in the first workload’s lamp pass would be about **1.04 ms** of GPU pass time. That is a planning example, not a measured gain or a guarantee for the whole frame.

## 1. Two correctness findings from the literature

### R1 · The RR guide sends contradictory instructions to DXR

`shaders/RtReflectDebug.hlsl:6840–6850` casts a mirror ray to estimate the hit distance used by DLSS Ray Reconstruction. The static flags contain all three values below. The dynamic flags are zero.

| Flag | Value | Meaning |
|---|---:|---|
| `FORCE_OPAQUE` | 0x001 | Treat every encountered surface as opaque |
| `CULL_NON_OPAQUE` | 0x080 | Discard surfaces classified as non-opaque |
| `SKIP_PROCEDURAL_PRIMITIVES` | 0x200 | Ignore procedural primitives |

Microsoft lists the first two as mutually exclusive in both the [ray flag reference](https://learn.microsoft.com/en-us/windows/win32/direct3d12/ray_flag) and the [DXR specification](https://microsoft.github.io/DirectX-Specs/d3d/Raytracing.html). This matters here because `BuildInstances.hlsl` marks selected instances non-opaque even though their base geometry is opaque.

**Evidence.** I scanned all 34 generated headers. Of 217 constant ray-query allocation sites, one failed the checked flag combinations. `src/generated/RtRrGuidesCS.h:433` contains decimal **641 (0x281)**. The entire 5,844-byte guide blob occurs once in the installed 0.48.9 Dev DLL. This check covers constant masks. Dynamically supplied flags need separate validation.

**Recommended change.** For the intended solid-only guide, keep `SKIP_PROCEDURAL_PRIMITIVES | CULL_NON_OPAQUE`. My scratch compile produced **640 (0x280)**. If the visual goal is to include every triangle as solid, keep force-opaque instead and remove the cull flag. These choices give different results on cutouts. Compare between a chain-link fence and a mirror, in foliage, with a moving character and during a resolution change. A guide must find the closest relevant hit, so accepting the first traversal hit is inappropriate here.

**Why it matters.** The old shader also created a pipeline successfully. Add the static mask check to the existing offline test. Keep a validation capture separate from ordinary play. This is an API defect. The available GPU dumps cannot attribute a hang to it.

### R2 · Check the direction of the ReSTIR GI spatial weight

A *reservoir* stores one selected lighting sample and the weight representing many candidates. Starlight uses it to reuse bounce lighting from nearby pixels. Imagine a small luminous patch just above a counter. As the receiver moves sideways the patch looks smaller. A correct change of sampling measure must account for that change in apparent size.

The [SIGGRAPH ReSTIR course](https://intro-to-restir.cwyman.org/presentations/2023ReSTIR_Course_Notes.pdf), Algorithm 4 and equation 6.15, gives the transformation for the **contribution weight**. A sampling probability density transforms in the opposite direction. That distinction is the reason to check the code rather than the name of the variable. See also [GRIS](https://research.nvidia.com/publication/2022-07_generalized-resampled-importance-sampling-foundations-restir) and [Ouyang et al. on ReSTIR GI](https://research.nvidia.com/publication/2021-06_restir-gi-path-resampling-real-time-path-tracing).

At `RtReflectDebug.hlsl:5187–5208`, the stored weight is built from the reciprocal sampling density. At 4753, the target is luminance times the receiving cosine. At 5410, `l1` is the squared distance from the borrowed sample to the source neighbor and `l2` to the new receiver. The cosines `c1` and `c2` are at the borrowed surface. Line 5415 **multiplies** by the computed factor.

| Quantity | Expression before guards and caps |
|---|---|
| Apparent size at source, per unit area | `c1 / l1` |
| Apparent size at destination, per unit area | `c2 / l2` |
| Forward solid-angle multiplier for this weight | `(c2 × l1) / (c1 × l2)` |
| Current shader multiplier | `(c1 × l2) / (c2 × l1)` |

I independently integrated the solid angle of a tiny square by its four corners. The surface is 0.4 m above two coplanar receivers. One is directly below the patch. Offsets are horizontal. The numbers below apply to one weight **before** reservoir selection, visibility, denoising and caps.

| Source → receiver offset | Current factor | Direct geometric result | Current / geometric |
|---|---:|---:|---:|
| 0 → 0 cm | 1.000 | 1.000 | 1.00 |
| 0 → 4 cm | 1.015 | 0.985 | 1.03 |
| 0 → 10 cm | 1.095 | 0.913 | 1.20 |
| 0 → 30 cm | 1.953 | 0.512 | 3.81 |
| 30 → 0 cm | 0.512 | 1.953 | 0.26 |

**Interpretation.** The shader’s expression is reciprocal under the stated convention. The last two cases deliberately exaggerate separation. They do not imply a 3.81× error in a rendered pixel. Real acceptance depends on the ten-cell search radius, view, normals and depth. The existing biased weighting, offset ray origins, visibility fallback, temporal reuse and clipping also affect the image.

**Test one variable.** My scratch version reversed the ratio, retaining the positive-cosine checks, denominator protection and 10× cap. It compiled. Keep sky directions at one. Start with a static diffuse scene and fixed random seeds. Compare fresh rays, a reservoir with all reuse disabled, spatial only, then temporal plus spatial. Use many independent fresh frames as a reference with the camera and exposure locked. Inspect average linear brightness, standard deviation, edge leaks and moving bright spots. The [RTXDI GI guide](https://github.com/NVIDIA-RTX/RTXDI/blob/main/Doc/RestirGI.md) recommends validating the initial reservoir in isolation. Recheck the temporal approximation separately. Do not change several forms of bias in the same test.


## 2. Faster lamps without lowering the preset

### P47 · Remove the unused ranking path first

In `DlCull`, a 16 × 16 tile is split into near and far depth buckets. Each can hold 512 candidates. `kDlMaxCand` and `kDlMaxPerTile` both equal 512. The code clamps `nAll` to the first limit, then asks if it exceeds the second. It never can. **The expensive ranking loop cannot run.** The score calculation and shared storage leading up to it are the opportunity.

The generated `RtDlCullCS.h` still contains the score array and accesses. The shader once kept fewer candidates, but that caused dark squares along silhouettes. Keep both 512-slot lists and the existing 4,108-byte tile layout. The size below is shared scratch used by a group during computation, independent of the tile output buffer.

| Compile test | Declared shared bytes per group | DXIL bytes | What changed |
|---|---:|---:|---|
| Current | 8,224 | 9,124 | Existing cull pass |
| Remove scores | 4,128 | 8,536 | Keep candidate staging and output order logic |
| Direct writes | 32 | 8,380 | Each accepted index writes to its reserved output slot |
| Direct plus wave reductions | 32 | 8,648 | Reduce depths within each wave before shared atomics |

**Test in that order.** The first option is the smallest change. The second can trade shared memory for less coherent output writes. The third can save contention while adding instructions. Preserve the group barriers, the inter-pass UAV-to-SRV transition and the over-cap diagnostic. Compare sorted membership as well as images because parallel insertion order can differ. Assert both capacities stay equal. The offline checks covered output offsets for both buckets, zero through 513 candidates, and 1,000 synthetic depth tiles with three reduction widths. A driver may optimize more than DXIL shows.

**A further experiment for crowded interiors.** Use 32 depth occupancy bits for a tile or bucket. A light whose entire depth interval falls into an empty gap can be discarded before pixel shading. Use conservative view-space bounds, handle reversed depth and partial tiles, widen endpoints at bin boundaries and exempt unbounded or box-directional lights initially. First log the proposed rejects while still rendering them. Reject the change if any appreciable contribution is lost. This is useful only if after the current two-box test many surviving lights still fall into empty gaps.

Read [Unity’s tiled lighting presentation on 2.5D culling](https://developer.arm.com/cfs-file/__key/communityserver-blogs-components-weblogfiles/00-00-00-20-66/3_2D00_mmg2020_2D00_deferred_2D00_unity_2D00_chang.pdf), [AMD’s wave programming guide](https://gpuopen.com/download/GDC2017-Wave-Programming-D3D12-Vulkan.pdf), [Microsoft’s wave operations reference](https://learn.microsoft.com/windows/win32/direct3dhlsl/hlsl-shader-model-6-0-features-for-direct3d-12) and [NVIDIA’s shader recommendations](https://developer.nvidia.com/blog/advanced-api-performance-shaders/). The depth-mask idea needs a separate test. It was not part of the four compiled variants.

### P48 · Give common quality levels a smaller lamp shader

`src/main.cpp:740–758` and `src/Reflections.cpp:2620–2626` limit exact lamp slots when sampling is active. Low uses one, Medium two, High three, Ultra four and Insane eight. `DlShade` still has eight exact slots and one sampled slot. Each slot stores 16 scalar values across the top-light arrays. The driver decides where they ultimately live.

| Scratch shader | Maximum exact + sampled | Logical bytes in those arrays per thread | DXIL bytes |
|---|---:|---:|---:|
| Current | 8 + 1 | 576 | 121,520 |
| High / sampled Ultra capacity | 4 + 1 | 320 | 120,184 |
| Low / sampled Medium capacity | 2 + 1 | 192 | 119,480 |
| Current plus P46 active sign staging | 8 + 1 | 576 | 121,544 |
| Four plus P46 | 4 + 1 | 320 | 120,204 |

All five retained 22 static inline trace call sites. These are places in compiled code, not rays cast per pixel. The four-slot variant reduces the logical array size by **44%**. A register or frame-time reduction is still unmeasured. Use [Nsight Graphics Shader Profiler](https://docs.nvidia.com/nsight-graphics/UserGuide/shader-profiler.html) to check registers, local-memory traffic, occupancy, active lanes, instruction stalls and pass time. If those are already healthy, skip the permutations.

Keep the dynamic loop around shadow tracing. An older unrolled version took 56 seconds to compile cold according to the shader notes. Preserve the sampled slot’s original random stream even if its physical index changes. Select the pipeline from the **effective** ray limit after all overrides. The generic eight-slot fallback is necessary for Insane, custom settings and testing with lamp sampling off. Never silently clamp the user’s requested count.

**P46 is separate.** The active-prefix version stages `min(activeCount, 256)` emitters while keeping the group barrier. At 1704 × 960, staging 64 instead of 256 records brings logical read requests from 199.69 to 49.92 MiB per frame. The shared allocation remains 8 KiB. The cache can serve many of these requests. Log the actual count from the GPU list first. The existing CPU diagnostic caps the displayed count below the current shader limits.

### P49 and P50 · Reuse the right light, then avoid the full list walk

**The important distinction.** Starlight already selects a few exact lights and samples a correction for lights blocked by walls. In `DlShade:6279` the shader still walks the tile list and evaluates lighting to decide who wins. A cap on shadow rays leaves this cost intact.

**P49 · Track light identity across frames.** The 16-bit position hash uses half-meter cells. A ceiling cluster can contain differently colored lights in the same cell. The first match can claim the old history before attenuation and facing are checked. A moving light can also cross a cell boundary. The [RTXDI integration guide](https://github.com/NVIDIA-RTX/RTXDI/blob/main/Doc/Integration.md) maintains a mapping between consecutive light lists.

Start with a diagnostic that counts multiple plausible matches and records when the first match is rejected later. Use a trusted persistent game ID if available. Otherwise map by position, light type, radius, direction and compatible channel mask, rejecting ambiguity. Check color or power changes separately to invalidate lighting history. Keep identity stable through flickering. Exclude muzzle flashes and the player flashlight from generic history matching. Try two adjacent red and blue sources with their order swapped, a moving flashlight and a door opening.

**P50 · Use a short list to guide discovery.** In [Epic’s MegaLights SIGGRAPH 2025 talk](https://advances.realtimerendering.com/s2025/content/MegaLights_Stochastic_Direct_Lighting_2025.pdf), tile visibility history guides future choices while the renderer still explores lights outside that history. [ReGIR](https://research.nvidia.com/labs/rtr/publication/boksansky2021rendering/) amortizes candidate generation over world-space regions. [The original ReSTIR DI paper](https://research.nvidia.com/publication/2020-07_spatiotemporal-reservoir-resampling-real-time-ray-tracing-dynamic-direct) explains how selected candidates can be reused. The useful starting point for Starlight is a small screen-tile experiment prior to a world grid.

1. Preserve the flashlight and dominant nearby lamps. Keep Starfield’s intentionally unshadowed fill lights and character channel rules.
2. Build a small proposal list from previous tile visibility and the current light list. Keep a nonzero chance to discover every eligible light. Force fresh sampling after a teleport or large depth change.
3. **Keep the estimator straight.** Starlight currently adds unshadowed light and estimates what to subtract. Its useful history identifies *blocked* lights. Epic prioritizes *visible* contributions. Blindly importing a visible list into the subtraction path could increase red light leaks. Guide blocked corrections with blocker history, or separately test a direct visible-light estimator with its own probabilities.
4. Measure list entries visited, candidates evaluated, rays issued, blocked fraction, final linear RGB and temporal variation. Test the red-airlock case, dark rooms, dialogue faces and the Astral Lounge. Stop if shortcuts change the average energy or introduce tile seams.

This extends P42. A useful first comparison is exact top lights plus a sampled tail at the same ray budget. Only try a bigger architecture if the baseline capture shows that candidate evaluation dominates.

## 3. Why some signs can be weak or noisy

### P51 · Make illumination less dependent on the artist’s triangles

After selecting a sign, `EmPick` picks one of its triangles with equal probability, then picks a point uniformly within that triangle. It multiplies by triangle area and triangle count to compensate. That compensation is correct in the idealized unclipped estimator. The important detail is **where the cap is applied**. Line 6097 caps this weighted geometry factor at π. A large rare triangle can hit the cap frequently. Many tiny triangles then contribute very little.

I tested one 2 × 2 m, unit-radiance square facing the receiving surface. In both meshes ten strips are split into 20 triangles. The regular version has ten equal strips. In the uneven stress case the first strip occupies 80% of the square and the other nine divide the remaining 20%. Geometry and radiance are otherwise identical. The calculation integrates the shader’s geometric term over each strip and cross-checks the unclipped result against the analytic square integral.

| Receiver distance | Reference | Equal triangles, current cap | Uneven triangles, current cap | Uneven triangles, area sampling and same cap |
|---|---:|---:|---:|---:|
| 2.00 m | 0.7523 | 0.7523 | **0.4447** | 0.7523 |
| 1.25 m | 1.3953 | 1.3953 | **0.5174** | 1.3953 |
| 0.75 m | 2.1592 | 1.8059 | **0.5325** | 1.8059 |

At 2 m the uneven test case loses **40.9%** of this one term. This is a synthetic stress case. It says nothing about the frequency of such meshes in Starfield. It excludes other emitters, actual emission textures, occlusion, denoising, exposure and the final brightness clamp. The closest case also shows why area sampling alone cannot remove every near-field error.

**Practical fix to test.** Record triangle-area spread and clamp frequency for the dominant signs. For a static emitter of uniform brightness, choose triangle `i` with probability `Ai / totalArea`. Replace `Ai × triangleCount` with `Ai / probability(i)`. Preserve the separate probability of selecting the sign. If emissive texture data are reliable, try area times emitted luminance with a fallback for every potentially luminous triangle. Rebuild the distribution on mesh or material changes. For a verified rectangular screen, solid-angle sampling is attractive up close. Avoid approximating irregular cutout lettering as a luminous rectangle.

Use the Jemison Mercantile cyan kiosk and Neon wall spill. Compare the light reaching a matte wall as the camera approaches. Keep the original clamp during the first experiment. [PBRT’s triangle sampling chapter](https://pbr-book.org/4ed/Shapes/Triangle_Meshes) shows why near-field variance is high. [Ureña, Fajardo and King](https://www.ugr.es/~curena/publ/2013-egsr/ufk-2013-spherical-rectangles.pdf) derive a method for rectangular emitters.


## 4. Cleaner light during motion

### P52 · Choose better neighbors for GI

The July 2026 paper [Compatibility-Guided Neighbor Selection for ReSTIR](https://research.nvidia.com/labs/rtr/publication/junkins2026compatibility/) by Junkins et al. is the closest match to the current bounce shader. [Equations 14–15](https://research.nvidia.com/labs/rtr/publication/junkins2026compatibility/junkins2026compatibility.pdf) use position and normal agreement to favor compatible pixels. The authors measured error and temporal correlation improvements with some additional cost. Their results do not predict Starlight frame time.

At `RtReflectDebug.hlsl:5386–5405`, four samples within a ten-cell radius pass or fail fixed normal and plane tests. On a thin railing or a chair leg most may fail. Test a larger pool of cheap geometry checks, for example eight candidates, selecting up to four before fetching their full reservoirs. Keep hard exclusions across clear discontinuities. Scale position tolerances with projected footprint. Base selection on geometry alone so bright samples cannot choose themselves. Compare useful neighbor count, noise, trailing and total spatial-pass time. Keep this separate from R2.

### P53 · Let changed lighting forget old history sooner

Current depth and normal agreement show whether the same wall is still there. They cannot tell whether someone just switched on a flashlight. [Schied et al. on temporal gradients](https://www.momentsingraphics.de/HPG2018.html) and [RTXDI’s confidence guide](https://github.com/NVIDIA-RTX/RTXDI/blob/main/Doc/Confidence.md) compare the *same light sample on the same surface* at two times. Comparing unrelated random draws would mistake sampling noise for change.

Start with a sparse diagnostic. Re-evaluate one validated light sample in selected cells, normalize for exposure and flag a large relative change. Inspect the map during a flashlight sweep, a sliding door, muzzle flashes and an elevator transition. Where the test predicts real change, reduce local history length in Starlight’s own temporal filter or cache. Preserve stable areas. Do not assume DLSS RR accepts the confidence textures used by NRD.

The [SHaRC guide](https://github.com/NVIDIA-RTX/SHARC/blob/main/docs/Integration.md) recommends separating fast-changing lighting from long-lived cache history and avoiding cache use for segments smaller than a cache voxel. Starlight already uses distance-scaled cells and smooth lookup. For P28, compare the ray segment and glossy footprint against the actual cell size from `GiCacheKey:1305`. Use the existing fallback when the footprint is too small. A coarse cell crossing a thin wall is a likely place to test leakage. Do not hide an invalid history by raising the brightness clamp.

### P54 · Spend reflection rays where history is unreliable

The [AMD FidelityFX Classifier](https://gpuopen.com/manuals/fidelityfx_sdk/techniques/classifier/) uses roughness, variance history and hit feedback to choose work. Adapt its classification idea to P11. In `TraceGlossy:2337` rough surfaces can alternate checkerboard updates. At 2377 the shader traces into the scene **before** attempting to borrow screen color for the hit. A successful color lookup here has already paid traversal cost. A full screen-space intersection pass would be new work.

First keep mirrors, water, thin bright strips and newly revealed edges at full rate. Let a stable rough tile reuse history only while reprojection, neighborhood variance and hit stability agree. Force occasional refreshes and reset on camera cuts. Increase the rate promptly when an object crosses the reflection. Compare floor crawl and moving edges in Ryujin. A large amount of screen-sourced color alone does not justify building a new screen-space tracer.

**P26 and P40 need different data.** The [Streamline RR guide](https://github.com/NVIDIA-RTX/Streamline/blob/main/docs/ProgrammingGuideDLSS_RR.md) supports specular motion vectors or hit distance with the required camera transforms. Starlight supplies packed normals and roughness, albedos and hit distance. Check jitter, transforms, motion-vector units and extent on actual frames before replacing that path. A camera-only vector will miss moving reflected characters. The guide uses a deterministic mirror direction and its own mask. Glossy rays can use randomized GGX directions, alternate updates and different geometry. A shared *primary* object buffer cannot generally replace this *secondary* distance. Any shared result must agree on origin, direction, visibility mask, alpha policy and time.

## 5. Newer papers and bigger bets

| Research | How it could help Starlight | What to prove first |
|---|---|---|
| [ReSTIR PG](https://research.nvidia.com/labs/rtr/publication/zeng2025restirpg/), Zeng et al., 2025 | **P55.** Guide some first-bounce directions toward light previously found near windows, signs and doorways. | Mix with fresh cosine sampling to keep coverage. The cancellation at `5187` assumes a cosine distribution. Use the actual mixture probability if directions change. |
| [ReSTIR PT Enhanced](https://research.nvidia.com/labs/rtr/publication/lin2026restirptenhanced/), Lin et al., 2026 | For P30, study reciprocal neighbor selection, footprint tests and repeated-sample detection. | Establish a reliable high-sample reference. The paper’s path-tracing speedups do not transfer directly to single-bounce GI. |
| [Real-Time Level-of-Detail Rendering with ReSTIR](https://research.nvidia.com/labs/rtr/publication/wang2026levelofdetail/), Wang et al., 2026 | **P56.** Remap a surface point when a mesh changes detail, so a stable wall does not lose all history. | Start by tracking invalidation on swaps. Require correspondence across topology changes. Never carry old triangle numbers into a new mesh blindly. |
| [Multi-Layer Reservoir Splatting](https://research.nvidia.com/labs/rtr/publication/hong2026multilayer/), Hong et al., 2026 | A later P56 experiment could retain a second depth layer behind railings and moving people. | One additional 32-byte reservoir per 2 × 2 cell at 1704 × 960 costs about 12.48 MiB before auxiliary data. Test sparse coverage first. |
| [Decorrelating ReSTIR Samplers via MCMC Mutations](https://research.nvidia.com/publication/2024-07_decorrelating-restir-samplers-mcmc-mutations), 2024 | Another P30 option if persistent patterns remain in reference mode. | First distinguish a repetitive sampler from bad weights, invalid reprojection or material animation. Keep out of the default frame until measured. |

For path tracing, start with the existing P30c static-camera reference idea. Accumulate many fresh samples with locked exposure, time and camera. Flag animated or changing surfaces and reset on motion. This would give P43 a useful lighting reference for relative comparisons. An accumulated image from an already biased renderer can still be biased. Keep the analytic tests as independent controls.

## 6. Hardware and engine constraints

**Characters and acceleration structures.** `Blas.cpp` uses compacted fast-trace rigid geometry, fast builds for animated copies and staggered updates beyond 20 m. These choices fit [NVIDIA’s RTX recommendations](https://developer.nvidia.com/blog/?p=50632). [AMD’s RRA examples](https://gpuopen.com/learn/improving-rt-perf-with-rra/) show why large overlapping bounds can be expensive even at moderate triangle counts. On a compatible AMD tester system, inspect overlap, empty volume and traversal hot spots. On the 5080 use Nsight’s GPU timeline and shader profiler. Avoid assuming that fewer triangles alone mean faster traversal.

**One restriction changes P27.** Microsoft permits degenerate triangles to change shape during an eligible update. It also explicitly requires unchanged index-buffer contents under [DXR acceleration-structure update rules](https://microsoft.github.io/DirectX-Specs/d3d/Raytracing.html). `SkinVertices.hlsl:409,479,497` rewrites indices to suppress corrupted or stretched triangles. A blanket conversion from build to refit would violate that rule on changing copies. Restrict tests to proven identical topology and indices, with update support on the original build. Rebuild on discontinuity. Compare skinning, build **and subsequent traversal** together. Keep the guards that prevent giant robot shadows.

**Opacity micromaps and shader execution reordering.** [Shader Model 6.9 reached retail](https://devblogs.microsoft.com/directx/shader-model-6-9-retail-and-more/) and [Microsoft documents the inline RayQuery micromap path](https://devblogs.microsoft.com/directx/d3d12-opacity-micromaps/) with Agility SDK 1.619. [Shader execution reordering](https://devblogs.microsoft.com/directx/shader-execution-reordering/) has its own shader and device requirements. A new compiler alone does not upgrade the device Starfield has already created. Check the loaded runtime, requested shader model and actual feature support before revisiting P8/P23. The existing compute queries will not become a reordered ray generation pipeline just by changing a compiler switch. [The Indiana Jones case study](https://developer.nvidia.com/blog/path-tracing-optimizations-in-indiana-jones-opacity-micromaps-and-compaction-of-dynamic-blass/) is useful for asset preparation and workload selection. Its results are for another engine and API. Keep the DXR 1.1 path.

**P57 · Pipeline reuse is a startup experiment.** `Reflections.cpp:937–1001` builds the lamp shader separately and 21 others in parallel. The six retained 0.48.6 logs show lamp readiness in 186–205 ms and the slowest parallel shader in 606–668 ms. These are startup figures. The earlier minute-long compile was a different shader. Only invest if repeated launches on unchanged builds remain slow. Query [pipeline library support](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12device1-createpipelinelibrary), try [loading an exact compute pipeline](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12pipelinelibrary-loadcomputepipeline), keep library backing storage alive, invalidate by driver, adapter, root signature and shader version, and fall back to ordinary creation on any mismatch. Record cold and warm launches separately. A changed shader still needs initial compilation.

**Keep previous negative results visible.** P22 distance-aware alpha mips and P25 larger ray groups were tested and removed after regressions. P13 structured noise was previously rejected. P5 numerical origin offsets cannot close a physical gap between Starfield’s visible surface and the RT copy. These are poor first candidates for retesting.

## 7. Practical validation plan

1. Keep 0.48.9’s ongoing load investigation interpretable. Record version and active INI. Test the guide correction on its own before changing GI or lighting. Preserve normal play for the load observation. A successful load is not attribution.
2. Use matched saves at equal resolution, camera, exposure, RR, frame generation, driver and clock settings. Keep capture tooling consistent within each comparison. Collect warm A/B and B/A sequences and repeat the baseline to quantify drift.
3. Split GPU timestamps around target copies, lamp culling, shading, emitter selection, GI trace, temporal merge, spatial merge and RR guides. Separate active samples from skipped passes. Report p50, p95, p99, skipped frames and visual results under P44. Keep timing reads asynchronous and resolve only written timestamps.
4. Keep a performance change only when whole-frame benefit exceeds normal variation, slow frames are no worse and the target image remains stable. Keep correctness changes on their own merits. Publish measured costs if correctness adds work.

| Scene | Watch | Useful measurements |
|---|---|---|
| Astral Lounge and Lodge | Crowded lamp lists and glossy desks | Candidates per bucket, exact rays, sampled corrections, cull time, shade time, frame p95 |
| Neon and Jemison Mercantile | Small cyan or red signs, spill onto matte walls | Active sign count, clamp rate, wall RGB, temporal variance |
| Ryujin | Strip lights on polished floors, normal detail, moving characters | Hit consistency, history rejection, trailing after a pan |
| Seaweed Farm or another sunlit exterior | Thin plants, grates, alpha edges, LOD swaps | Guide hit distance, visible pops, scene builds and traversal |
| Interior doorway and flashlight | Sudden change on an otherwise stationary wall | Frames to recover brightness, leaks, invalid light matches |

### What the offline tests establish

The [earlier engineering audit](Starlight-0.48.8-Engineering-Audit.md) contains the performance history. The local companion archive `analysis/Starlight-0.48.9-Research-Tests.zip` contains the source for the numerical checks, compile experiments, flag inventory, counts and pipeline creation output. The tests used the installed DXC 1.9.2602.17, Shader Model 6.6 and the repository’s shared-root smoke test in scratch. The archive excludes game binaries, raw logs, regenerated full shaders and installed settings.

| Offline check | Result | Still unverified |
|---|---|---|
| Static ray-query flags | One conflicting constant mask in 217 sites | Dynamic combinations and connection to crashes |
| GI and panel checks | Independent geometry or integral comparisons reproduced the reported differences | Frequency and visual impact on game assets |
| Five shading, four culling, one RR and one GI pipeline | 11/11 compiled and created | GPU execution, correctness on actual frames and frame-time gain |

The linked papers and guides are the basis for the techniques. All Starlight timings, examples, prioritization and scratch experiments are specific to this review.
