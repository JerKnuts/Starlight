# History

Old handoff notes, moved out of HANDOFF.md at 0.6.116 (2026-12-09). Everything here is a record of what was true at the
time, not current instructions. The per-version record is [CHANGELOG.md](../CHANGELOG.md).

## Notes moved from HANDOFF.md on 2026-12-26 (0.87.4)

### State (0.87.3)

**Now:** 0.87.3 (not run): size-jump filter in BuildInstances.hlsl (why 7) against the slowdown the trap caught. Watch
the soak log for "size jumped" and for "(a ray pass turned slow)" sweeps. The 3080's case (material 2023) may be another
kind (an object first seen big). Before that: the five chart runs are done (2026-12-26, 2560x1440 DLSS Quality; chart "Nexus Images/Performance/11 Average fps 0.87.png" (this version only, owner:
tools/make_compare_chart.py). Display settings are back to 3440x1440 with frame generation. Next fix: the
slowdown the trap caught (OPEN ISSUES "TRAP FIRED"). The dev benchmark still runs the chart list (kChartRun).
Before that: the RR mask idea (P78) is dropped and its code removed (0.87.1). Still open: the slowdown trap (below).

Before that:

**Now:** the sudden ray pass slowdowns (owner). Lead: during them, meshes of family 0 material 2023 cover the screen in
the RT scene (OPEN ISSUES; analysis/stall_3080). 0.85.0 (not run) adds the trap: `SWEEP` lines in the Soak log carry
triangles crossed per ray, longest hit triangle and "built shape differs from the mesh data" (RtProbe.hlsl 2248..2271);
an extra sweep runs when a pass turns slow. Compare a slow sweep with a normal one. The Cyberpunk list is closed.
Crash 2026-12-26 19:15 on 0.85.0: the load hang again (second time), before the trap code ran; the retry was clean and the trap works (normal: 2 triangles per ray, at most 19, 0 mismatches).
0.85.1: kRound empty (full benchmark) while the owner tries to catch the slowdown.
Full run 19:21: finished, no slowdown, in docs/BENCHMARKS.md (cache saves 0.8 ms of bounce light in New Atlantis).

0.84.1 (not run): High and Ultra trace 2 exact lamp shadow rays (P42 done; owner saw no difference). Cyberpunk list
left: P8 (micromaps), P77 (lamp picks for hits).

#### 0.84.0

0.84.0 (not run): Ctrl+Alt+Numpad * = at most 2 exact lamp shadow rays (P42; High/Ultra/Insane). Waiting for the owner's
judgement of grain in motion; if fine, set kLampShadowsSampled High and Ultra to 2. Cyberpunk list left after it: P8, P77.

#### 0.83.3

0.83.3 (not run): refit is on by default (every 8; owner: robot fight fine apart from a little shadow exploding). One
load hang today, cause unknown (OPEN ISSUES). Neither the cache nor refit has run on AMD or the 3080. kRound = {26}.

#### 0.83.2

0.83.2 (owner: works, kept): F8 / RT Off also holds the scene build (`rt::SetRtOff`, same hold and resume as a loading
screen, plus a settle wait). 18:21 run: 5 rounds, back in 0.0-0.5 s (longest off 26 s), no hang. Not tried: a door or
fast travel while off.
Log: `[off]`, then `[load] loading screen closed` (same resume path) and `RT effects back after`.

0.83.1 (not run): the bounce cache is on by default (owner: looked right in play). Benchmark row 26 is now "without the
cache"; kRound = {26}. Not tried on AMD or the 3080. The 0.83.0 notes below still say off by default.

0.83.0 (not run): bounce light cache (P76), off by default (`bBounceCache`, Ctrl+Alt+Numpad / in a development copy;
`BounceCacheRead/Write` in RtReflectDebug.hlsl, GI Flags bit 10, store after the ReSTIR reservoirs in the GI buffer).
First lounge round (5080): 31.7 -> 34.0 fps, bounce 4.87 -> 3.05 ms, 87% answered, pictures match. New Atlantis: 35.8 -> 36.7
fps, bounce 3.70 -> 2.94 ms. Waiting on the owner: looked right in play? default on? F8 release confirmed (18:14). The 0.82.1 key fix held (five keys ignored, no effects off). Log: `[bouncecache]`.
Trade-off to watch: with it on, off-screen hits teach the older GI light cache about 8x less often.

0.82.1 (not run): keys that read as held at the first check are ignored until released (`KeyState`), against the effects
switching off at game start. Look for `[keys] key ... already read as held`.

0.82.0 (run 2026-12-26: at most 2.0 ms indoors / 1.0 outdoors to gain; waiting on the owner whether to build P76). Benchmark rows for P76 (`kRound` = 22-25): bounce hits unlit (`giHitsUnlit`, GI `Flags` bit 9), no
lamp shadow rays at bounce hits, 2 and 3 bounces. See OPEN ISSUES P76 and the new stall item. F8 frees 413 MB (seen 17:09); effects returning after it not yet tested. Open: effects switch off at game start (OPEN ISSUES).

0.81.4 (not run): F8 / RT off frees the per-resolution RT buffers (`ReleaseRtBuffers`), retired buffers are swept every 30
frames whatever is on, and a scene reset drops `g_leftBits`. From GitHub pull request 1 (based on 0.64.2). **The
PR must not be merged with the button**: local work is far ahead of GitHub. Left out on purpose: Photo Mode / focus-loss
pause, the 82% VRAM eviction and smaller budgets, AMD safe-start preset changes and GI in the AMD benchmark (RX 7700 XT
hang), the softer Ray Reconstruction file checks, the release workflow.

0.81.3 (not run): soak `HB` lines end with card clocks, power, throttle reasons, card memory used, shared and demoted video
memory, to explain the RTX 3080 ray-pass stalls.

**Owner's installed Starlight.ini has `iRefitCharacters=8`** (2026-12-26) for a robot-fight test; set it back to 0 if it misbehaves. Read the [refit] lines and the guard lines.

**0.81.1 (run 00:33: refits 87% / 97%, character BLAS 2.14 -> 0.91 / 0.65 ms, about +1.3 to +1.6 fps; robot fight next):** refit matches on vertex and index counts (not mesh number), logs "full because: ..." in [bench], and the guard stays on, moving vertices (Dump 128). Then: a robot fight with `iRefitCharacters=8`.

**0.81.0 (run 00:27, Astral Lounge: character BLAS -0.9 to -1.0 ms, 29.7 -> 31.4 fps, no crash; only 55-61% of builds refitted, find why, then make the guard work with refit):** P72 refit test. `iRefitCharacters=N` (0 = off), dev-only benchmark rows at 8 and 32, `kRound` = those. Read "character BLAS ms" and "RT ms" in results.csv and the [bench] "refits / full builds" counts (proof it ran). The exploded-triangle guard is off while refitting.

**0.80.2 (run once, 00:16: the guard caught nothing, so the fix is untested; try loading the save twice):** the copy guard counts episodes, not frames, before removing a copy until the next load; [guard] log lines name the test. Check the Astral Lounge for a minute, then a robot fight.

**Run of 2026-12-26 00:08** (Abbas Seaweed Farm): alpha test off -0.8 ms RT (P8 ceiling); 2 exact lamp rays -0.3 ms (P42), no difference in the stills. 0 character copy problems (0.79.1). The copy guard still left out 139 exploded copy-frames. Indoors (Astral Lounge, 00:11): alpha test off saves nothing; 2 exact rays -0.6 ms lamps, +0.5 fps (recommended: keep 4). Open from it: the copy guard put 22 character copies out until the next load in a peaceful crowd (see OPEN ISSUES).

**0.80.1:** the owner's Alt+F11 runs only the rows under test (`kRound` in `src/main.cpp`), not the whole list.

**0.80.0:** benchmark row "lamp shadows: 2 exact rays" (P42), not run. The "alpha test off" row (0.79.0) is not run either; one Alt+F11 near plants and several lamps covers both.

**0.79.1:** the 104 "character copy problems" of the 23:35 run were a monitor false alarm (fixed, not run). Not looked into: 526 copy-frames left out as exploded by the guard in the first minute of that run.

**0.79.0, not run:** benchmark row "alpha test off" (every card) to size what opacity micromaps could save (P8). NVAPI micromaps work with our inline rays on the RTX 5080, tested outside the game (`analysis/omm_test`). Want a run among plants or fences; compare pass times with "everything on".

**Also new:** two Cyberpunk frames captured and read with Nsight (`analysis/cyberpunk/NOTES.md`, git-ignored): P76, P8. Notes and lessons only, nothing copied.

**Installed:** 0.87.3 in `C:\GTS\mods\[NoDelete] Starlight Dev\SFSE\Plugins\`. Tester zip: `build/tester/Starlight 0.87.3 Tester.zip`. **Nothing is committed or pushed since 0.64.2** (commit only when the owner says so). The installed `Starlight.ini` was never replaced; new keys (`bHalfRateReflections`, `bFastSceneBuild`, `bLampGrid`, `bLampShapeCull`) are in `dist/Starlight.ini` and default correctly in code.

**Owner's direction:** make ray tracing cheaper, AMD very important; "we can't just keep turning things off"; "we need everything to reflect".

**Just measured: what the Ultra lamp pass is made of** (RTX 5080, Astral Lounge, Bench 2026-12-25 23.35.09, lamps ms):

| Row | lamps ms |
|---|---|
| everything on | 5.81 (again at the end 5.90) |
| no shadow rays | 2.62 |
| no screen and sign light | 4.17 |
| lamps only (neither) | 1.85 |
| lamp beam test off | 6.43 |

So, roughly: lamp shadow rays ~2.3 ms, screen/sign light ~1.7 ms (about 0.9 of it its own shadow ray), lamp maths ~1.85 ms (the parts add up to 5.82). **Shadow rays are the biggest part: the next saving to look at.** Ideas not yet measured or built: second soft-edge ray (`lampCut` 1) and grate/fence ray (`lampCut` 2) as Ultra rows; the screen-light shadow ray at reduced rate or reused between frames. At Low on the 5080 shadows were only about a quarter of the lamp cost (P74), so AMD needs its own run. The owner has not been given these numbers yet.

**Results this session (RTX 5080):**
- Lamp beam culling (0.77.0, `LampShapeMisses` in DlCull): **works**, about 0.55 ms off the lamp pass, stays on.
- Lamp grid for ray hits (0.76.0, `LampGrid`): no gain, **off** (`bLampGrid=0`); benchmark still measures it on non-NVIDIA.
- Half-rate reflections: -60% reflection time but visibly unsteady; three tries (0.74.1, 0.74.2), owner "still too active to include". **Off.** Ctrl+Alt+Numpad 0 cycles off / steady / old pattern.
- Fast scene build (P71): 0.06 ms on NVIDIA; waiting for AMD.

**Open, not verified:**
- 0.76.2 keeps a character's last pose when its source mesh reads empty (`EmptySource` in SkinVertices): the case has not happened since, so untested (log: "[charshadow] empty source mesh").
- **The 23.35 run's session summary says 104 character copy problems** (earlier runs 0-8). The soak log shows one line: instance 13050, mesh 2279, 9 m away, COLLAPSED to 0.28 m (usual 1.0, bind pose 0.3), just took over a slot. Probably one character for a few seconds; not the empty-source case; not looked into. Do this early.
- Long frames in the same session (up to 250 ms) in the soak log: plugin CPU time was a few ms in them, not looked into further.
- The benchmark's VIP-elevator strip differed in colour between two pictures (likely animated).

**Waiting on others:** AMD testers to run the benchmark (Alt+F11; the non-NVIDIA list; lamp split rows at Low). The owner asked about a Creation Kit test room: advised saves at real spots first. Cyberpunk: the owner wants it observed and learned from, captures included (2026-12-25); copy none of its code or assets into Starlight.

**Benchmark now:** a test list per card vendor (Shift+Alt+F11 rehearses the other list on the dev copy); pictures only for rows that are compared (`bench::Pictured`); every new run goes into `docs/BENCHMARKS.md` with `py -3 tools/bench_table.py`.

Older notes: [docs/HISTORY.md](docs/HISTORY.md).


## Notes moved from HANDOFF.md on 2026-12-25

### Previous state (0.77.1)

Benchmark pictures only for rows that are compared (`bench::Pictured`); amount rows removed. Below: 0.77.0, still to be run.

### Previous state (0.77.0)

**Lamp beam culling WORKS** (23:02 run: about 0.55 ms off the lamp pass, stays on). Lamp beam culling in DlCull (`LampShapeMisses`, Mode 1; totals after the tile buffer), not run. Check: benchmark at the Astral Lounge (lamps ms on vs "lamp beam test off"), log "[lamps] tile lists: shape test", no dark squares near spots. Benchmark list trimmed. 0.76.2 character fix still unproven.

### Previous state (0.76.2)

Collapsed character copies: empty source positions now keep the last pose (SkinVertices `EmptySource`, Dump 32, bind dword 7 = 4/8). Not run. Check after an Astral Lounge benchmark: the "[charshadow] empty source mesh" line, and "character copy problems" in the session summary (was 8).

### Previous state (0.76.1)

Lamp grid off by default (no gain on the RTX 5080); the benchmark still measures it switched on, for AMD testers. Next candidate: the RT lamp pass itself (6.2 ms in the Astral Lounge).

### Previous state (0.76.0)

**Lamp grid ran and did not help** (22:30 run: bounce ~0.3 ms and reflections ~0.15 ms slower with it, 73 lamps). Recommended: bLampGrid off by default. Waiting for the owner.

**Lamp grid built** (P75; `LampGrid` pass, `LampCellAt`/`LampNext`, data at byte 131072 of the lamp slot). Not run. Owner: benchmark (Alt+F11) and compare "everything on" with "lamp grid off" (reflections ms, bounce ms, fps); check the log for "[lamps] lamp grid:" and that lamp light in reflections looks unchanged.

### Previous state (0.75.0)

**P75 measured** (2026-12-25 22:13, RTX 5080): reflected lamp light costs ~0.6 ms, none of it shadow rays; bounce lighting ~0.7 ms. Next if the owner agrees: build the lamp grid.

**P75 measurement** (owner: "we need everything to reflect", so lamp light stays; make it cheaper). Owner runs the benchmark (Alt+F11): reflections ms of "everything on" minus "lamp light without its shadows" = shadow rays; that row minus "without lamp light" = list walk. A large walk share means build the lamp grid. Also still waiting: verdict on 0.74.2 half rate.

### Previous state (0.74.2)

Half rate on 0.74.1: "a little better but still too active to include". 0.74.2 adds twice the history, a wider history clamp and no raw passthrough in steady half rate. Waiting for the verdict. If still too active, leave it off and look at cost elsewhere (lamp light inside reflections).

### Previous state (0.74.1)

**Half-rate reflections moved visibly** (owner, 0.74.0). 0.74.1 traces a fixed pixel per 2x2 block (SmoothTypes bit 31) with distance-weighted fill-in; waiting for the owner's verdict (Ctrl+Alt+Numpad 0: off / steady / old). Testers can still use the 0.74.x zip; benchmark timings are unaffected.

### Previous state (0.74.0)

**AMD lamp tests** (`Step::test` 7-11, `ReflectionSettings::lampCut`). Owner rehearsed the AMD list on the RTX 5080 (Bench 2026-12-25 21.40.30): all 26 steps finished and the lamp rows differ. **Next: send the 0.74.0 tester zip to the AMD testers.**

### Previous state (0.73.0)

**Benchmark has a list per card** (NVIDIA / other, `Step::card`, `BenchTest`), results screen smaller; owner confirmed the 0.72.0 results screen works. Next: owner rehearses the AMD list (Shift+Alt+F11), then testers run it. Bounce Lighting and RT Lamps stay out of the AMD run (0.62.11: hung a tester's PC).

### Previous state (0.72.0)

**Benchmark readout and results panel**, not run. **0.71.0 benchmark on the owner's RTX 5080** (Bench 2026-12-25 20.51.41): all four scene timers work (skinning 0.24, character BLAS 0.85, list 0.36, TLAS 0.37 ms at Ultra); half-rate reflections -62% reflection time (+3 fps Ultra, +4 Low), noise not judged; fast scene build no gain on NVIDIA. Waiting: AMD run, owner's verdict on half-rate noise.

### Previous state (0.71.0)

**Fast scene build switch** (P71), not run. Waiting on one AMD benchmark that covers the scene-part timers (0.69.0), half-rate reflections (0.70.0) and this. Run it on the owner's card first to see the new steps work.

### Previous state (0.70.0)

**Owner, 2026-12-25: "We cant just keep turning things off."** Make RT cheaper rather than switching effects off by default. First try: half-rate reflections (option, off; benchmark steps), not run. Earlier owner reports of noisy Low/Medium reflections at half rate (0.44.4) are the risk.

### Previous state (0.69.0)

**Scene-part timers**, not run in game: waiting for an AMD benchmark (RX 6700 XT) to say which part of the 18 ms is slow (numbers so far in OPEN ISSUES). Change nothing in scene preparation until then.

### Previous state (0.68.0)

**Benchmark banner** (`rt::bench::Notice`, BenchShot.cpp): not run in game. **AMD run (RX 6700 XT, 0.64.2)** read on 2026-12-25; findings in OPEN ISSUES. 0.67.0's source view still awaits its first run.

### Previous state (0.67.0)

**P66 step 1: reflection source view** (Alt+Numpad 0, dev copy; colours in the CHANGELOG). Not run in game. Found on the way: off-screen hits already take ambient from the GI light cache where it has coverage (0.6.5), so step c is partly done; misses still use the probe only.

### Previous state (0.66.1)

**0.66.0 hung the GPU** (Cydonia, 21:49:28, device removed 0x887a0006, last marker `SFRT RtShadows sunWatch`): the watch read `Lods` at terrain hits (instance 0xFFFFFF). Guarded in 0.66.1 (likely cause, not proven). **Rule: every shader read indexed by a hit's instance ID must skip IDs >= 0x80000.** First run 21:53-21:58 did not hang (one run of about the length that hung before, so not proof); if it hangs again, try `bTerrain=0`. First minute: 1467 shadow pops / 253 flickers (0.66.0 run: 522 / 54; 0.64.x runs: 5-197 / 1-110), cause not separated: compare with `bTerrain=0` at the same spot.

### Previous state (0.66.0)

**First run of the terrain (2026-12-24 21:43, Cydonia outdoors): owner "looks fine".** Probe: the camera ray hit the terrain mesh (instance 16777215) at 13.25 m, "matches the depth buffer", so heights and mapping are right. About 63 fps with it on and off; sun pass roughly +0.15 ms, TLAS step about the same. No new errors. Not seen: mines / dug-in places. Watch: soak shadow pops were high (522 pops, 54 flickers in the first minute; many key presses in the run), cause not separated.

**Ctrl+Numpad 9 = terrain in RT on / off** (dev copy), for A/B. Otherwise as 0.65.0.

### Previous state (0.65.0)

**P65 step 1: the planet ground is in the RT scene for sun rays** (`Terrain.cpp`, `TerrainMesh.hlsl`; `[RT] bTerrain=1`). Built, not run. First run: log lines `[terrain] ... found`, `ready`, `mesh built`; no "pipeline unavailable"; no "height view changed" growing. Then a probe on open ground: the sun-pass camera ray should hit instance 16777215 at about the depth distance (proves heights and mapping). If shadows from hills are missing, check triangle winding and the game's frame order. Holes the game cuts in the ground (mines) are not handled. Reflections / bounce / lamps don't see it (they need hit shading for a surface with no instance record).

### Previous state (0.64.9)

**Sun shadows Low to High: every pixel, 2 rays** (0.64.8's 4 rays per 2x2 was still choppy). Built, not run; benchmark not run.

### Previous state (0.64.8)

**P65 terrain: feasible.** Capture and shaders read (RT_FINDINGS "Terrain geometry").

**Sun shadow rays Low 1 -> 4, Medium 2 -> 4** (owner: Low shadows look bad, dot pattern). Built, not run. If still dotted: the cause is the fixed per-pixel noise at half resolution (RtSunShadow.hlsl, 0.2.9); compare with High. Cost to be benchmarked. The gap plan (P65-P70, docs/PLAN.md) is written, no code.

### Previous state (0.64.7)

**Ship ramp on Low: works (owner, 2026-12-24); crowd frame rate not checked.** Skinned copy slots Low 16 -> 32, Medium 32 -> 48. 0.64.6 in game: Medium shadowed, Low not. Low log: slots full, ramp mesh (2 bones, 842 tris) in slot 15, but the probed surface was not in the TLAS; assumed another slotless piece. If Low still shows light there, compare the probe's hit on the same pixel on High.

### Previous state (0.64.6)

**Light through a ship ramp (Low / Medium), fix built, not run.** The ramp is skinned (2 bones) and had no copy slot: the player's own body and hidden rig filled them. BuildInstances now ranks those last (rank 1e6). Owner to check the New Atlantis spot on Low and Medium, first and third person (OPEN ISSUES).

### Previous state (0.64.5)

**Near-first off and 128 builds after a load are now the defaults** (owner, 2026-12-24), plus the soak log's MENU tag fix. Built and installed, not run. On the same two values (set by ini on 0.64.4): 10 loading screens, no hang, effects back 0.7-2.4 s. The crash save was overwritten, so the hang spot is not confirmed tested. Public 0.64.2 still ships near-first on. The owner's installed ini already had both values and was not copied over.

### Earlier on 0.64.4

**Testing: two GPU hangs after loading one save (owner, 2026-12-24).** 0.64.4 holds far mesh builds for 10 s after RT returns (near-first stays on, owner's choice). Built and installed, not run. See OPEN ISSUES.

### Previous state (0.64.3)

**Menu values and freeze log fixed, not run in game.** 0.64.3 is built and installed; the repo and Nexus are at 0.64.2.

### Previous state (0.64.2)

Release testing (2026-12-23, owner): new game OK, AO keybind (including the settings menu key) OK, loads OK, DLSS off and on OK. The release zip works in a clean MO2 profile. Not tested: AMD (needs a tester). Post: NEXUS UPDATE 0.64.2 (BBCode).txt.

Owner's run on 0.64.2 (2026-12-23, log of 21:57): RT back 0.5-2.5 s after the loading screen closed on 11 loads (was 7-8 s), with thousands of far builds still queued on 10, no load hang. AO pictures look good to the owner. The 50 s without frames at the end of the session was quitting: the owner says it closed fine.

AO preview pictures added (`Nexus Images/Ambient Occlusion`, `@ao` in tools/make_previews.py); not viewed in game.

### Previous state (0.64.1)

**Near-first queue order fixed, not run in game.** 0.64.0: 13 loads, no hang, but RT ran while meshes were still building on only 2 (the other 11 waited for the whole queue: 3.3 to 7.3 s from screen close). So the risky path is barely load-tested: 0.64.1 needs the 15 loads again.

### Previous state (0.64.0)

**Near-first mesh building after loads, not run in game** (`bRtNearFirst`, default 1; `NearStep` in Blas.cpp, passes 3/4 in BuildInstances.hlsl; 40 m). Ships to players by default, so it must pass the load test before release; if loads hang, set `bRtNearFirst=0` first to tell it apart from 0.62.14.

### Previous state (0.63.1)

**Safer load settings are now the public default** (`bRtFastReturn=0`, settle 3, 32 builds after load; ini files and code). Not run in game. Release is waiting on the owner's test list: about 15 loads, new game, menus and DLSS off/on, benchmark, then the release zip in a clean MO2 profile.

### Previous state (0.63.0)

**RT AO on Numpad / in every copy** (`iAOKey`, OSF `aoKey`), not run in game. Release blockers still open: run the test list for 0.62.14, and decide the public load default (still instant return, which hung for the owner).

### Previous state (0.62.14)

**Faster, staged return after a load, not run in game.** `bRtStagedReturn` (default 1, ignored with fast return): the wait ends when the scene is ready (`[resume]` lines in the log), then `ReturnStageOpen` starts the effects 6 frames apart, lamps last. Needs about 15 clean loads.
The owner's ini is `bRtFastReturn=0`, `fRtSettleSeconds=3`, `iBlasBuildsAfterLoad=32`. **These are deliberate (three load hangs on 2026-12-22 with instant return); do not change them.** They were wrongly switched to instant return for a short time on 2026-12-23 and restored.
Next if it holds: build nearby meshes first and return RT when they are done (Neon Core dump: 12,005 meshes built, 6,430 used in the scene, 3,879 within 40 m, 2,079 within 20 m), then make this the public default. Risk: the RT scene would run while meshes still build, as in the 0.49.1 hang.

### Previous state (0.62.13)

**Fire flicker off by default** (`fFireFlicker=0`; code kept). To revisit: tell real fires from amber lamps.

### Previous state (0.62.12)

**Soak picture capture off by default** (suspect in load hangs; dev ini keeps it on). The RTX 5090 player's amber airlock flicker is probably our fire flicker rule; awaiting their test with fFireFlicker=0.

### Previous state (0.62.11)

**AMD safety** (the RX 7700 XT freeze): benchmark skips GI and lamps on non-NVIDIA, slow-frame guard at 10 fps, safe start on by default. Not run in game. Still open: why lamps are slow on RDNA3, and whether the hang in dlShadePso is a timeout or a bad access (there was also a page fault).

### Previous state (0.62.10)

**P64 held pose, not run in game.** Mode 3 of Ctrl+Alt+Numpad 4: SkinVertices (Dump 16) does not overwrite the vertices of an unskinned upright body at the camera, so the copy keeps its third-person pose. Unknown: whether the head returns, whether the same slot survives the view switch.

### Previous state (0.62.9)

**P64 test key, not run in game.** Ctrl+Alt+Numpad 4 in first person: reflections may hit the player's body (Flags bit 15 of the reflection pass); BuildInstances keeps only the rig (mode 1) or the upright third-person body (mode 2, AlphaTest bits 29-30); SkinVertices never collapses the unmoving body in mode 2 (Dump 8). Owner to report: does 2 T-pose, how bad is 1 without a head. Result: 1 = arms and hands only, 2 = T-pose, head missing or warped. Proposed next: in first person don't overwrite the third-person copy's vertices (hold the last third-person pose).

### Previous state (0.62.8)

**Test build.** Owner: the body shadow flicker happens while moving; RT Lamps off and "no lamp shadows" stop it; character-casters modes 1/2 don't. Lead (unproven): the copy trails the drawn body while moving, PixelOnCharacter fails there, and its own copy shadows it. Mode 3 (Ctrl+Alt+Numpad 8) drops character blockers on every pixel. If it stops the flicker, fix the recognition / find the lag; if not, the blocker is not a character. PAUSED: the owner could not reproduce it after installing 0.62.8, so mode 3 is untried; continue when they see it again.

### Previous state (0.62.7)

**Not run in game.** 0.62.6's CPU read of the Lods table failed (Map: "0 read" in the log), so it changed nothing. 0.62.7: skin candidates are 32 B (+ icount, first, vcount from BuildInstances' frame) and SkinVertices resolves the current mesh from Lods (+24 or +4, shape must match). The 23:07 mark showed instance 62883 swinging 680 / 2312 / 15370 verts: expect no "[mark] ... mesh a -> b" lines now; if they still appear, records themselves are being reassigned. Still flickering on 0.62.6; arm shadows on the ground gone on 0.62.6 (owner), reason unknown. 0.62.7 run (23:11): 0 mesh changes, no bad copies, so the swap fix works, but the body still flickers. Waiting for the owner's Ctrl+Alt+Numpad 8 result.

### Previous state (0.62.6, the CPU read never ran)

**Root cause candidate for the character shadow flicker, fixed, not run in game.** The owner's mark (22:58) showed 9 player parts switching mesh number every frame (M <-> M+256), numbers moving between parts (same number, other vertex count). Skin candidates are kRing = 5 frames old; UpdateSkinned now reads Lods (+24 stable detail, else +4) for the current number. It assumes the Lods table is CPU-mappable and current: check the log's "[chars] current mesh numbers" line. If absent, Map failed. Full character shadows are the default again. 0.62.5's first-person rig drop also untested. Owner: first-person arm shadows still flicker on 0.62.5, so that drop was not the fix; the old mesh numbers may explain it too.

### Previous state (0.62.5)

**0.62.5:** third person drops drawn tilted rigs 1.5-6 m from the camera (BuildInstances, AlphaTest bit 31), for first-person arm shadows on the ground (owner: all view angles, gone with F8). That the game marks the rig skinned on some frames is an unproven assumption. Not run in game. 0.62.4 and 0.62.5 both need the owner's test.

### Previous state (0.62.4)

**Flicker fix to test.** Owner on 0.62.3: flicker stops only with "no character shadows on characters", so character blockers past 20 cm cause it. 0.62.4: on character pixels only other parts 4-20 cm away cast (`kCharPartReach`). Why far parts are unstable is not known: the log shows about 8 character-copy mesh changes per frame (`[chars] ... mesh changes`), worth investigating (the CPU reads candidates a few frames late). Not run in game.

### Previous state (0.62.3)

**Chasing the third-person shadow flicker.** Owner: RT Lamps off stops it, lamp test view "no lamp shadows" stops it, sampled lamp shadows off does not. Probes showed character parts (hit group 2) blocking at 0.21-0.45 m, differing between probes. 0.62.3 adds Ctrl+Alt+Numpad 8 (dev): normal / character gap 20 cm / no character shadows on characters. Waiting for the owner's result. Not run in game.

### Previous state (0.62.2)

**0.62.2:** lamp shadows between a character's own parts from 4 cm (`kCharPartGap`, `g_partSelf` in RtReflectDebug.hlsl; was 20 cm for everything, so helmets threw almost none). DlShade only. Pipelines pass pso_test. Not run in game. If NPC faces get blotches, raise `kCharPartGap`. The helmet flicker of recording 222320 stopped by itself (owner).

### Previous state (0.62.1)

**0.62.1:** RT AO is soak GPU channel `kGpuAo`, so it counts in benchmark "RT ms" (CSV column "AO ms"). Not run. Astral Lounge benchmark on 0.62.0 is about level with 0.48.2 (Ultra 34.4 fps, High 40.8). Neon Core on 0.62.1: Medium 42.6 vs 45.6 (bounce 3.0 -> 4.5 ms). **Owner decided (2026-12-22): keep 2 bounce rays on Medium.**

### Previous state (0.62.0)

**0.62.0:** RT Ambient Occlusion On / Off in OSF Settings and Gameplay Options (`kMeAo`; new esm ids 0x01000824/25, pex recompiled). Non-NVIDIA cards now start with GI and RT Lamps **on** (owner; `bNonNvidiaSafeStart` default 0; slow-frame guard still active). Not run in game; AMD speed not measured since 0.53.7.

### Previous state (0.61.4)

**0.61.4:** `NameGuarded` in main.cpp (no `GetFullName` on an object without a vtable) and no place lookup on loading screens. For the RX 6900 XT player's new-game endless load (Dump Diver: AV at Starlight.dll+0x16a192 reading 0x60); inferred, no 0.49.7 symbols, and probably not the cause of the hang. Not run in game.

### Previous state (0.61.3)

**0.61.3:** playback no longer freezes the world (`tfc`, not `tfc 1`), owner's choice.

Owner ran playback on 0.61.0 (console setup, bob): "all looked good"; 24 s track, 0.000 m off; RT-on take 19 fps on Ultra. 0.61.2 installed, not run.

**0.61.2:** playback presses E on the achievements message box (`MessageBoxMenu`, name not confirmed in game).

**0.61.1:** Alt+Page Down during a recording ends it (it was silently ignored).

**0.61.0:** walking bob on track playback (`AddBob`, `kBobUp` 3.5 cm, `kBobSide` 2.2 cm). 0.59.0 playback was run by the owner: finished, 0.000 m off the track. 0.60.0 (console automation) and the bob are not run yet.

### Previous state (0.60.0)

**0.60.0:** track playback types `tfc 1` + `tm` into the console itself and undoes both at the end (SendInput; checks the Console menu is open). Not run in game yet.

### Previous state (0.59.0)

**0.59.0:** camera tracks (`src/CamPath.cpp`): Alt+Page Up records the camera while walking, Alt+Page Down (in `tfc`) replays it with RT off then on. Offsets from the 0.58.0 flight: state +0x70 pos, +0x7C pitch, +0x80 yaw; node +0x80 rotation, +0xB0 position. Probe removed. Not run in game yet: check the log's "off the track" distance and whether FreeWalk (state 13, what `tfc` gives) fights the written height.

### Previous state (0.58.0)

**0.58.0:** camera tracks for the YouTube video (owner asked). Step 1: `PollCameraProbe` in main.cpp logs the camera state index, 0x180 bytes of the state and 0x140 of the camera node while flying (`[campath]`). Next: read the offsets from the owner's run, then record / replay (RT off, then on, timed by the clock, `tfc 1` to freeze the world) and remove the probe. Shot list: `VIDEO SHOT LIST.txt`.

### Previous state (0.57.8)

**0.57.8:** Insane bounce rays 4 -> 2 per pixel (owner). Not run in game. If still too heavy: one cell per 2x2 on Insane, or the other Insane settings.

### Previous state (0.57.7)

**0.57.7:** safety net for the menu hang (RTX 5090, 0.53.4): `DlssJustSwitchedOff` is part of `MenuPaused` / `SceneSettling`, so no RT GPU work from the moment the game switches DLSS off until it is back on (3 s at most). Owner run: 18 DLSS switch-offs, no hang.

### Previous state (0.57.6)

**0.57.6:** Medium bounce light 1 -> 2 rays (`kGiRays`), after 0.57.5's smoothing was not enough. Owner: "better. good for now". Cost not measured: benchmark it before release. If still splotchy, the other Medium/High differences are hit shadows and lamp shadow count (2 vs 4).

### Previous state (0.57.5)

**0.57.5:** owner: 0.57.4 removed the dots behind people; Low and Medium still splotchy, High+ fine. 1-ray levels now get history 32 and a 1.5x wider, 28-tap filter. Not seen in game. If still splotchy: 2 rays on Medium (measure cost).

### Previous state (0.57.4)

**0.57.4:** firefly cap in `GiTemporal` and character cells also by G-buffer type, for the dots on and behind walking people (only Bounce Lighting off removed them; 0.53.4 had them too). Not seen in game. If dots remain: ReSTIR (`fGIRestirMaxBright` 16, helped a little when off) and the reuse radius are next.

### Previous state (0.57.3)

**0.57.3:** AO default strength 1.6 (owner). **Open:** bounce light splotchy / ghosting / sparkling (owner, 0.57.2); AO off does not remove it.

### Previous state (0.57.2)

**0.57.2:** AO also on clothes (type 4) and hair (type 8); skin (1, 3) and eyes stay out (`AoSkip`: type 4 with baked AO < 0.1 or skin within 3 cm on screen). The eye test is not checked in game. Type 1 may be hair (RT_FINDINGS "Skin and eyes"); it is left out to be safe.

### Previous state (0.57.1)

**0.57.1:** AO default strength 1.3 (owner tested 0.57.0: "looks good", a little stronger). 0.57.0 run log: AO 0.77-0.84 ms GPU at 3440x1440, 10-16% of rays hit, no [W]/[E] lines. Not yet seen at 1.3.

### Previous state (0.57.0)

**0.57.0: ray-traced ambient occlusion (P60), on by default.** `RecordAo` (Reflections.cpp) runs after GI and RT lamps and multiplies RT0: `AoTrace` / `AoTemporal` / `AoApply` in RtReflectDebug.hlsl, same root signature and constants as GI, timer channel 12, `[AO]` log line every 10 s. Alt+Numpad / * - +. All pipelines pass `tools/pso_test` (build it with `xmake -P .`, plain `xmake` there builds the parent project). Built and installed, **not run in game**. Next: owner looks at it; tune radius / strength; benchmark cost. Watch for LOD rings (same self-hit skips as GiTrace).

Also from the 0.56.0 run log: the light cache answered only 1-2% of lookups by 22:09:10 in a busy spot.

### Previous state (0.56.0, removed)

**0.56.0: four bounce light test switches for missing dark spots, all off** (Alt+Numpad / * - +, `bGITightReuse`, `bGITightBlur`, `bGILessFill`, `bGIHitShadows`; GI pass Flags bits 10, 11, 12, 18; benchmark steps "TEST: ..."). Built and installed, not run in game. The owner's installed ini was left alone (missing keys = off). Next: owner A/Bs them; keep what helps, then consider short-range contact AO (P60). Research: the game's Composite applies min(baked AO, sampled AO x k + 0.1) to indirect diffuse, ours included.

### Previous state (0.55.2)

**0.55.2 (test): no plugin GPU work in full-screen menus, pause menu included** (`PollMenuPause` each frame; `rt::MenuPaused` gates the BLAS/TLAS build and the lamp copy). For the Nexus menu crash (RTX 5070 Ti player). Owner tested: working, 25 menu openings, no crash.

### Previous state (0.55.1)

**0.55.1: little reflection history on characters** (`ReflCharacterCell` in ReflTemporal; mark = top bit of the history normal, read by TraceGlossy). Not run in game. TraceGlossy was edited: watch for GPU hangs (see 0.37.32).

### Previous state (0.55.0)

**0.55.0: bounce light on characters (P61)** (GiTrace: 8 fixed rays on hit group 2 cells; GiResolve keeps the game's value on type 4 only; Flags bit 14, `bGICharacters`). Not run in game. Risks: facets or patches from only 8 directions, self-shadow from the morph-less copy, GPU cost close up.

### Previous state (0.54.0)

**0.54.0: skin shading in RT Lamps** (type 3: F0 0.028, two highlights from albedo alpha; DlShade, Flags bit 10 = off, `bRTLampSkin`). Not run in game. Check with a probe on a cheek: `skin shading there: used`, and an alpha that is not 0 or 255.

### Previous state (0.53.11)

**0.53.11: slow-frame guard holds at start-up, main menu, loading and full-screen menus** (`g_guardHold`, set in `PollLoadReset`). Not run in game. Check: no `[slow frames]` line on a normal start.

### Previous state (0.53.10)

**0.53.10: character lamp diffuse goes to RT1** (DlShade, types 1/3/4/8), so Composite's AO term no longer darkens it. Installed, not run in game. Compare faces and eyes with RT Lamps on/off. If skin still looks wrong, the next step is to read the game's skin path in TiledDeferredLight (PSO 11809): RT lamps use plain Lambert + GGX with no subsurface.

### Previous state (0.53.9)

**0.53.9: black eyes fixed in `GiResolve`** (RtReflectDebug.hlsl): G-buffer types 1/3/4/8 keep the game's indirect value. Eye pixels have baked AO near zero, and resolve multiplied by it. Not run in game. Check: eyes and faces match Bounce Lighting off; nothing else lost bounce light (leaves are type 2, not excluded). RT Lamps still dims eye whites and reddens skin a little (open issue).

### Previous state (0.53.8)

**0.53.8: third-person lamp shadows on characters** (Nexus player). `kCharOwnLightGap` / `kCharCamLampDist` are off when the camera is third person or photo mode (DL pass `Flags` bit 9, set from `PlayerCamera` in `PollLoadReset`). Owner confirmed the shadow shows (2026-12-21); robot shooting not reported. Check: `[camera]` log lines follow the view; close lamps shadow the character; no huge flickering shadow when shooting a robot in third person. Characters still get no RT bounce light (P61).

### Previous state (0.53.7)

**0.53.7: GI trace calls `ShadeHit` once** (RtReflectDebug.hlsl `GiTrace`: job loop; `GiBounceTrace`, `GiCacheLearnTrace` only trace now). RDNA3 scratch 15648 -> 4240 bytes a thread, 804 -> 150 KB (Radeon GPU Analyzer, gfx1101). Built and installed, not run in game. Check: bounce light unchanged on NVIDIA (including Insane, screens, signs), bounce ms, `[gicache]` figures; then a tester run on AMD. Lamps (~4.5x slow on AMD, little scratch) are still unexplained. **Keep GiTrace at one ShadeHit call.**

### Previous state (0.53.6)

**0.53.6: slow-frame guard** (main.cpp, thread next to the GPU crash watchdog, `bSlowFrameGuard`): under 4 fps for 8 s switches GI off, then RT Lamps; skipped while loading, game not in front, benchmark running (`g_quietMessages`), master off. Not tested in game. AMD: GI is ~12x a 5080 per pixel (not 100x); measured with Radeon GPU Analyzer: the GI trace shader needs 15.6 KB scratch per thread from ShadeHit inlined x6 (1.9 KB with one call). Next: rework GiTrace to one ShadeHit call; see "AMD SLOW PATH" in OPEN ISSUES.

### Previous state (0.53.5)

**0.53.5: AMD safe start** (main.cpp, frame 30 hook, `bNonNvidiaSafeStart`): non-NVIDIA cards start with GI and RT Lamps off. Reason and numbers: OPEN ISSUES "FIRST AMD LOGS" (RX 7700 XT). Still to do: find the slow GI/lamp path on RDNA3, a slow-frame watchdog. The menu still shows GI/Lamps On (its first read does nothing), the key or Off then On turns them on.

### Previous state (0.53.4)

**0.53.4: default quality Medium (2)** in: OSF schema (`quality` default "medium"), `tools/make_options_esm.py` (QUALITY_DEFAULT, ESM regenerated), main.cpp (`g_iniReflQuality`/`g_iniShadowQuality` and the ini read defaults), SettingsPage.h, `dist/Starlight.ini`, `dist/Starlight.release.ini`, README and the Nexus description files. The Tester zip now also starts at Medium (`setv` in make_tester.py). 0.53.3 (cache cell life) is still waiting for a run.

### Previous state (0.53.3)

**0.53.3 (not yet run): light cache cells live 1800 frames (fade 300) instead of 600 / 200** (`kCacheLife`, `kCacheFade` in RtReflectDebug.hlsl). Cause of the owner's black squares in the reflection of a desk back: off-screen cells expired; looking at the surface relearned them. If it is not enough: the table is only 2^18 slots (4 MB; layout also in Reflections.cpp 1621/1796 and RtReflectDebug.hlsl GiPrevOffset ~4777), "cache answered" fell to 4-33% in a crowded spot, so capacity may be the next suspect (resize all three together), and a brighter fallback than `ambient` when coverage is low.

### Previous state (0.53.2)

**0.53.2:** `make_release.py` also drops the whole "Debug keys" group from the Nexus schema. Release OSF page = Keys (RT on/off, benchmark), Effect keys (Numpad 0-9, probe).

### Previous state (0.53.1)

**0.53.1:** `tools/make_release.py` strips `overlayKey` from the schema it puts in the Nexus zip (owner: no info panel key in the release). Everything else as 0.53.0 below.

### Previous state (0.53.0)

**0.53.0:** (1) All 17 keys are OSF key settings (`rt::osf::kKeyNames` in SettingsPage.h = schema keys, order matches the `kMap` table in `PollGameOptions`; menu value wins unless left at the menu default, then the ini value stays). Release labels: Numpad 0 Reflections, 1 GI, 2 Lamps, 3 Sun, 4 Glass Reflections, 5 RR, 6 Water, 7 Refraction, 8 Reflection Amount, 9 Quality, '.' probe. (2) `tools/make_release.py` now builds the Nexus ini from `dist/Starlight.release.ini` (hand-written, ~100 lines); when you add a player-facing setting, add it there too. Defaults of omitted settings equal the full ini except iSunShadows=2, bDLSSRayReconstruction=1, bProfiler=1 (written in the short ini). Tester zip and dev copy keep the full ini.

### Previous state (0.52.0)

**0.52.0: keys in the OSF Settings menu.** Schema `dist/SFSE/Plugins/OSF/Settings/schemas/starlight.json` has a "Keys" group (type `key`, allowUnbound): masterToggleKey F8, overlayKey F7, benchmarkKey F11. `SettingsPage.cpp` reads them with `GetKey` (0xFF = unbound = 0) into `Values`; `PollGameOptions` applies them (menu value wins unless left at its default, then the ini value stays). Overlay got `SetKey`. Untested in game: check the OSF menu shows the three key rows and the `[keys] from OSF Settings` log line.

### Previous state (0.51.0)

**0.51.0: key names in the ini.** `ReadKey` in main.cpp (before `LoadSettingsAndTools`) parses names ("F9", "Numpad3", "Insert", "None") or numbers for every `i...Key` setting (17 reads). Asked for by a Nexus player (F8 clashes with quickload). Not done: in-game rebinding menu. Overland now loads together with Starlight (0.50.2 chains onto its D3D12CreateDevice hook; 0.50.3 `[audit]` log lines show it patches device slots 8 and 14); owner reported the earlier invisible-deformation problem did not come back, cause unknown.

### Previous state (0.50.3)

**0.50.3: `[audit]` diagnostic only.** Overland now coexists (0.50.2 chains onto its D3D12CreateDevice hook, RT works) but its deformation texture is invisible with Starlight loaded, even with F8 off (vehicle physics fine). Its DLL strings include "TEXTURE02 DX12 initialization unavailable, deformation only". The new `rt::AuditVtable` logs per-module ownership of device and command-list vtable slots at install, +20 s, +90 s. Next: read those lines, find what Overland patches and what our hooks overwrite or break.

### Previous state (0.50.2)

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

**0.48.11 (in test): S4** (miss check in `LampShadowHit`). **Shader compiler pinned:** DXC 1.8.2502.8 in `..\dxc-1.8.2502` (outside git; official GitHub v1.8.2502 zip). The shipped headers were built with 1.8.2502.11; .8 gives the same instructions for all 34. After a shader change, restore headers whose instructions did not change. The water ripple speed fix is no longer blocked.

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

### Earlier (0.37.17)

- 0.37.17 (built, not yet seen): owner wants RT reflections, so 0.37.16's "satin floors keep the game's reflection" is
  undone. Instead every our-shaded off-screen hit on a non-metal surface is floored at half the probe brightness
  (TraceGlossy). Screen-sourced hits are untouched. If still bad: the glass-flagged interior pieces (0x02 invisible to
  reflections until scored 0x03; material 2739 / 1270) are the next suspect.

### Earlier (0.37.16)

- 0.37.16 (built, not yet seen): MAST still bad on 0.37.15; satin non-metals (roughness >= 0.3) now keep the game's
  reflection. The underlying fault is not fixed: off-screen reflection content there is far darker than the game's, and
  interior pieces with glass flags (material 2739, 1270) switch glass -> drawn-solid as they are seen. Also: in interiors
  the Numpad . probe logs no PROBE object lines (the sun pass does not run there).

### Earlier (0.37.15)

- 0.37.15 (built, not yet seen in game): MAST floor reflections (owner: bad on Maximum and Medium, fine with Numpad 0).
  Gloss boost now fades 0.2-0.35 roughness; off-screen hits floored at half the probe's brightness. Ceiling-light probes
  (22:55-22:56): the owner has not said what is wrong with them.

### Earlier (0.37.14)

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

## Notes moved from HANDOFF.md on 2026-12-18

- **0.48.3:** menu/ini/README/preview-picture performance figures redone from five places on 0.48.x (Ultra 33 -> 40 fps average). No rendering change. Load hang still open.
- **0.48.2:** far-character updates ON again (owner). Waiting: a look at distant people, load hangs.
- **0.48.1:** far-character updates OFF (on only in the benchmark test step) after GPU hangs at 21:57 and 21:58 on 0.48.0. Hangs also on 0.46.10 (21:27) and 0.47.0 (21:43), with different last passes. 0.48.1 loaded and benchmarked (22:01): the test step gave +2.5 fps (scene 2.73 -> 2.19 ms). Owner to decide on turning it on; load test with Starlight disabled still waiting.
- **0.48.0 (in test):** character copies over 20 m are skinned and their BLAS rebuilt every third frame (`kFarCharDist`, `kFarEvery` in Blas.cpp; keep it odd, SkinVertices history alternates by frame parity). A skipped copy gets its bounds bank reset before its next update so CullStretched still runs. The 0.47.0 test steps are removed. Waiting for a Ryujin Lobby benchmark and a look at distant people.
- **0.47.0 (in test):** two benchmark steps in the development copy only: TLAS PREFER_FAST_BUILD (compare scene ms and the ray passes with step 1) and RT lamps without the alpha-tested ray (measurement only, picture changes). Ran 2026-12-17: fast build saves nothing, the lamp ray 0.48 ms (both dropped). Next candidate: update far character copies less often (scene ms 0.99 at High with 64 copies, 2.71 at Ultra with 256). Measured at 2560x1440 for 0.46.10: Ultra 47.6 fps against 40.3 for 0.46.2.
- **0.46.10, performance (owner: "more FPS without sacrificing visuals"):** the 0.45.8 multi-pass reflection trace had traced one identical ray `samples` times since it was built (PushConstants overwrote the pass number). Now one pass with the same total blend weight; mirrors (rough < 0.03) trace again. Installed and measured at Ryujin Lobby: reflections ~3.0 ms at 3440x1440 (was 5.3 at 2560x1440). Owner to judge the look. The released 0.46.8 has this waste. Next speed candidates: TLAS with PREFER_FAST_BUILD (the scene costs about 3 ms; measure both), RT lamps (4-8 ms), the soak monitor's cost in the release (benchmark with bSoakMonitor=0).
- **The beta is out (released 2026-12-16, 0.46.8-BETA):** https://www.nexusmods.com/starfield/mods/19006, also a GitHub pre-release v0.46.8. After the release: fixes from tester logs.
- **0.46.9** (built, installed only in the `Starlight Dev` mod, not committed): the benchmark takes its "ray tracing off" picture 1.5 s after the switch. Check in game: the log line "before/after pair ... N s after" shows about 1.5 s.
- **Waiting on:** tester logs and benchmarks (read each whole log, list findings, fix in the next version, add the tester to the Nexus shout-outs); the owner's load-hang test (same save about 5 times with Starlight disabled).
- r/starfieldmods bans AI-written posts: write no posts or replies for it. The `Nexus Images` folder stays out of git.

- **Release keys (0.46.7, owner, confirmed working in game 2026-12-16):** the public build has only **F8** (all RT off/on), **Alt+F11** (benchmark; F11 alone does nothing; `iBenchmarkKey=122` plus Alt in `main.cpp`), **Numpad 0-9 = the menu's settings** and **Numpad .** (probe). 0 Reflections, 1 Bounce Lighting, 2 RT Lamps, 3 Sun Shadows, 4 Glass Reflections, 5 Ray Reconstruction, 6 Water Reflections, 7 Glass Refraction (each on/off), 8 Reflection Amount (steps level 1 to 5, wraps), 9 Ray Tracing Quality (Low to Insane, wraps). Code: `HotEffect`, `HotRefraction`, `HotAmount`, `HotQuality` after `Announce` in `main.cpp`; globals `g_amountNow`, `g_refractionNow`. Every Ctrl / Alt combination and F6 go through `DevMod()` and work only with `Starlight.dev`. The old debug cycles on Numpad 0, 8, 9 and the thick-glass key on 6 are gone (their Ctrl/Alt dev combos remain). The key map header of the release ini is written by `tools/make_release.py`. Known quirk: the menu poll only acts when the menu's own value changes, so after a key press, setting the menu to the value it already had does nothing. Old notes in this file that say Numpad 0 cycles debug views, Numpad 1-5 etc. describe the pre-0.46.7 keys (development copies: Ctrl/Alt combos only).

- **Release zip (2026-12-16):** `py -3 tools/make_release.py` writes `build/release/Starlight Ray Tracing.zip` (same name for every release; MO2 suggests it as the mod name; `tools/make_dev.py` writes `build/dev/Starlight Dev.zip` with Starlight.dev) (the Nexus file: DLL, dist ini with the normal hotkeys, esm, script, OSF page + 61 pictures, licences, README.txt; no Streamline files, no Starlight.dev). Run it after a build, like the tester zip.

- 0.45.9 (built): kSamples {1,2,3,3,3,4} (Ultra 3 passes).

- 0.45.8 (built): reflection trace runs `samples` passes a frame (kSamples {1,2,3,3,4,4} in main.cpp ApplyQuality; Reflections.cpp dispatch loop; shader flag bits 28-30). The benchmark numbers and the quality hint fps are stale again (more expensive reflections).

- 0.45.7 (built): temporal blend (40% new) in TraceGlossy's final store for roughness 0.05-0.4 (shader path, no log counter). The Frame Generation theory for the load-screen hangs is still open (OPEN ISSUES).

- 0.45.6 (built): Resolve mildBoost 2.7x (out by roughness 0.45), 28 taps from roughness 0.06. Next if still noisy: 2 rays/pixel for rough 0.04-0.3 in TraceGlossy.

- 0.45.5 (built): Resolve rawMix window 0.04..0.09 (was 0.08..0.15) so boosted floors (rough ~0.10) get the spatial filter; mildBoost 2.0x.

- 0.45.4 (built): Resolve filter (RtReflectDebug.hlsl, "mildBoost"): radius x1.7 fading to x1 over roughness 0.1-0.35, 20 taps above 0.08, against grain at level 5.

- 0.45.3 (built): reflection levels re-centred: level 5 (default, OSF "l5", benchmark baseline kBenchReflLevel=4) = old 0.45.0 level 3 (strength 2.94, gloss 0.312); 1-5 Low -> mid, 5-10 mid -> Maximum (ReflLevelLook, main.cpp).

- 0.45.2 (built): RecordSoakThumb and CaptureLocalLights (Reflections.cpp) skip while SceneLoading()/SceneSettling(); `LoadSkips()` counted in the soak's "scene ready" line. For the load-screen GPU hangs (OPEN ISSUES).

- 0.45.1 (built): wideBoost in LoadSurface ramps evenly over strength 1.5..8 (was 3.5..6.5) so the 10 reflection levels step evenly.

- 0.45.0 (built): Reflection Amount = 10 equal levels (OSF enum "l1".."l10", default l10); level 1 = old Low, 10 = old Maximum, interpolated in ReflLevelLook (main.cpp). Owner picks the default after trying them; the benchmark baseline is level 4 (kBenchReflLevel) until then. fReflectionNormal* ini keys unused.

- 0.44.17 (built): Astral floors (family 7 materials 117 + 125) weight x20, roughness x0.3 (half way to Maximum). 0.44.16 loaded fine after one GPU hang at load (not repeated).

- 0.44.16 (built): second Astral floor texture (family 7 material 125) x16 weight, roughness x0.55.

- 0.44.15 (built): Reflection Amount "Normal" renamed "Default" (labels only; ini keys unchanged).

- 0.44.14 (built): Astral floor roughness x0.7 (sharper), floor only.

- 0.44.13 (built): Normal strength back to 3.0; Astral floor x9, cap 1.0 (floor only).

- 0.44.12 (built): Normal reflection strength 3.0 -> 4.5; the floor x9/cap 1.5 of 0.44.11 undone (x6, cap 1.0).

- 0.44.11 (built): Astral floor x9, cap 1.5 (50% more than x6).

- 0.44.10 (built): Astral floor x6; Ultra character slots 128 -> 256 (crowds lost people to the 128-slot cap: 333 candidates, 128 in the scene).

- 0.44.9 (built): Astral Lounge floor (family 7, material 117) reflections x4 for the owner to judge (LoadSurface, "0.44.9"); maybe made the default for all dark floors. The 0.44.8 benchmark re-run at the Astral Lounge passed (no repeat of the crash). Note: that run's info.txt said Frame Generation ON, though the profile ini says uiFrameGenerationTech=0: switch it off in the game's menu for comparable runs.

- 0.44.8 (built): the benchmark takes no pictures unless the development copy (Starlight.dev) or `[RT] iBenchmarkPictures=1`. Rebuilding the settings pictures (tools/make_previews.py) needs a run with pictures on.

- 0.44.7 (built): benchmark on F11 by default for everyone (iBenchmarkKey=122 in dist ini and code default), calm wait capped at 30 s, ~4 min 25 s total (17 steps). Documented in README and both Nexus texts. Bench folders are not pruned.

- 0.44.6 (built): soak monitor on by default without pictures, 5 runs kept (Soak logs, Starlight logs, Objects bins). Streamline not bundled: stated on the page/README. 0.44.5 was pushed to GitHub (5c9d85b; "Nexus Images/" left out of git). Not pushed since: the owner says when.

- **Pre-release plan (done: the beta went out early, on 2026-12-16).** It was: after the freeze, fixes only, Nexus text, release zip (no dev keys except F8, no soak monitor, quiet log), benchmark numbers (the 0.44.4 trace-scale change made Low-High slower: the quality hint's fps is stale), owner's one-hour soak on Thursday. Plan: docs/PLAN.md "Beta release checklist".

- 0.44.5 (installed): TLAS first allocation 393216 (Blas.cpp kFirstTlasCapacity) for the Ebbside load crash (grew 262144 -> 393216 mid-load, then device hung). Owner confirmed: Ebbside loads (closed in OPEN ISSUES). Reflections steady on all levels confirmed by the owner (0.44.4).

- 0.44.4 (built): reflection trace scale 1 (a ray per pixel) on Low / Medium / High as on Ultra (kScale in ApplyQuality). Costs a few ms there; re-run the benchmark for the new fps and update the quality hint in starlight.json.

- 0.44.3 (built): quality changes no longer reset Reflection Amount Maximum (AdjustReflectionGloss/Strength clamps widened to the menu's 0.03..1 / 0.5..10).

- 0.44.2 (built): benchmark has a "Glass refraction off" step and baselines on Normal reflections (steps: Low, Maximum; Medium = the first picture); water step needs a view with water. rt::GlassRefractionMode() added. Unverified in game.

- 0.44.1 (built): settings page hints carry "Performance impact: High / Medium / Low" per option (numbers from the benchmark runs 2-10 in this file; recompute them from new benchmark runs if the cost changes).

- 0.44.0 (built): OSF Settings "Glass Refraction" On/Off (key glassRefraction, live via rt::SetGlassRefraction; main.cpp "0.44.0"). Owner test pending; no preview pictures; Gameplay Options fallback has none.

- 0.43.21 (built): same behaviour as 0.43.20 (glint cap back on). The water shadows that slide with the crosshair are PARKED by the owner: see OPEN ISSUES "WATER SHADOWS SLIDE WITH THE CROSSHAIR" for what was tried.

- 0.43.20 (built): the water glint cap now only brings pixels above 0.1 down to 0.1, in the glint zone (no more 8% darkening of every shadowed pixel). 0.43.19 (cap on all water) made it worse and is undone. Unknown still: why Numpad 0 / 4 remove ALL water shadows; open question for the next probe/clip.

- 0.43.19 (built): water shadows no longer limited to the glint zone: the water pass's sun ray runs on all water, shadowed = x0.3 (glint zone fades to the old cap). Includes 0.43.18. Owner test pending. Water shadows come ONLY from this block (the sun pass leaves water pixels lit).

- 0.43.18 (built): water reflection ray steps past hits within 1 m of the camera (the gun's reflection, which followed the crosshair). Same rule is NOT yet in the main reflection / glass / GI rays.

- 0.43.17 (built): the main sun pass ignores hits within 1 m of the camera (the gun's shadow on the seabed under water). If walls beside the camera lose shadows, lower the 1.0.

- 0.43.16 (built): Reflection Amount = Low (0.5 / 1.5) / Normal (0.2 / 3.0, default, the old Maximum) / Maximum (0.06 / 8.0 and the roughness
  fade widened in LoadSurface "0.43.16"). New ini keys fReflectionNormal*; clamps widened in SetReflectionLook. Settings pictures not rebuilt.

- 0.43.15 (built): water glint cap ignores blockers within 1 m of the camera (the black shape that followed the crosshair). 0.43.14 result: owner
  says the weapon and the boxes are gone; the player-part count was 87-88 then (it read 0 earlier on the same day).

- 0.43.14 (built): water glint cap no longer reads neighbouring pixels (race = flickering boxes). Open: gun shapes in the water.

- 0.43.13 (built): water glint cap faded and made robust (RtReflectDebug.hlsl near "0.37.28"); the Seaweed Farm circle came from here, not from
  the sun pass (Numpad 0/4 removed it, Numpad 3 did not). 0.43.12 and 0.43.11 sun-pass rules stay but were not the cause. Unverified.

- 0.43.12 (built): sun pass writes "lit" for pixels whose surface is missing from the ray scene with a water tile in front (RtSunShadow.hlsl).
  0.43.11's close-front-face pass did not stop the Seaweed Farm squares (probes 20:41: blockers differ per frame).

- 0.43.11 (built): sun rays whose start has no surface in the ray scene pass front faces under 0.25 m (SunTrace.hlsli `g_startMissing`,
  TraceSun pass rule). For the Seaweed Farm underwater slab (OPEN ISSUES "UNDERWATER SUN SHADOW"). Unverified in game.

- 0.43.10 (built): family 7 / material 181 floor x2.0, family 0 / material 99 stays x1.5 (LoadSurface, "0.43.10").

- 0.43.9 (built): floor boost x1.5 for family 0 / material 99 and family 7 / material 181 (LoadSurface, "0.43.9"). Next floors: add to
  the same test. 0.43.8 ran clean on launch (no "pipeline unavailable"), owner: "even better".

- 0.43.8 (built, not installed): material 99 (family 0) dark floors get reflection weight x1.25 in LoadSurface (RtReflectDebug.hlsl,
  "0.43.8"). Owner request from the 19:56 probe. Shader changed: watch the first launch for "pipeline unavailable".

- 0.43.7 (built, installed if Starfield was closed): benchmark nudge direction alternates (main.cpp g_nudgeDir) against the
  view drift seen in run 9. Unverified: do a benchmark and read the logged max turn.

- 0.43.6 (installed): the OSF pictures carry "about N fps (+/-gain)" captions from the ten-place benchmark averages (make_previews.py). Not yet seen in game.
- 0.43.5 (installed): documentation and pictures only. Ten-place averages (RT off 108, Low 66, Medium 54, High 47, Ultra 41,
  Insane 15 fps; effects at Ultra: RT lamps +10 fps when off, reflections +10, bounce +9, glass +4, RR +3, sun +1, water 0) are in
  the settings hints, ini comment and Nexus text. OSF pictures rebuilt from the runs (`tools/make_previews.py`, PLAN table).
  `tools/make_charts.py` writes the ten Nexus charts; "Nexus Images" holds those plus before/after pictures per place.
  Default quality left at Ultra. Not in git (owner decides).
- 0.43.4 (installed): benchmark step 1 waits for 4 s of calm (no frame over 60 ms, no loading), at most 45 s; log lines
  "[bench] the game ran calmly after N s". Unverified in game.
- Benchmark run 10: **Jemison Mercantile** (New Atlantis shop, night; "... 00.54.08 - Run 10 Jemison Mercantile"), 2560x1440, FG off.
  fps: RT off 93; Low 60, Medium 48, High 42.7, Ultra 34.6 first / 36.1 last, Insane 10.75 (bounce 67 ms). Without: reflections 44,
  bounce 43, lamps 41.5, glass 38, sun 37.4, RR 36.3, water none. All 16 shots aligned, view still (0.7 degrees). Soak
  "Soak 2026-12-15 00.52.38": one 19 s slow stretch at the Insane step (85 ms), no device removal; a few EXPLODED copies of
  characters 0.5 m away (known).
- Benchmark run 9: **The Lodge** (indoors library with a glass orb; "... 00.47.13 - Run 9 The Lodge"), 2560x1440, FG off.
  fps: RT off 123; Low 61, Medium 48, High 40.5, Ultra 34.9 first / 35.4 last, Insane 10 (bounce 75 ms). Without: reflections 44,
  bounce 45, lamps 50.4 (RT lamps cost 8 ms here), glass 38, RR 38, sun none (indoors), water none. Soak report
  "Soak 2026-12-15 00.45.15": one slow stretch of 20 s at the Insane step (93 ms), expected. DRIFT: the view slowly turned
  2.4 degrees (limit 3): shots 1-7 sit 35 px off the end shot, 8-9 17 px, the rest 0. The nudge-and-back does not return exactly.
- Benchmark run 8: **New Atlantis UC** (night, landing pad area; "... 00.39.16 - Run 8 New Atlantis UC"), 2560x1440, FG off.
  fps: RT off 98.6; Low 72, Medium 59, High 52, Ultra 45.9 first / 45.0 last, Insane 18 (bounce 33 ms). Without: reflections 58,
  bounce 55, lamps 51, glass 50.4, RR 50.5, sun 47.9, water none. No slow stretch, no crash. Soak report: run
  "Soak 2026-12-15 00.37.05" (make it with py -3 tools/soak_report.py "<log>" when the newest log is a new session).
- Benchmark run 7: **The Eye Tube** (glass tunnel in space, "... 00.32.00 - Run 7 The Eye Tube"), 2560x1440, FG off. fps:
  RT off 123.5; Low 82.6, Medium 66, High 61, Ultra 57.6 first / 57.1 last, Insane 31 (bounce 15 ms). Without: reflections 71,
  bounce 65, lamps 64, glass 65.5, RR 64 (RT ms unchanged: the gain is the DLSS-RR denoiser), sun 61, water none.
  FINDING: with RT lamps on the tunnel floor is dark grey; with RT off or RT lamps off it is bright white (the game's look).
  Lamp shadow rays are probably blocked by the glass tube / rings. Not looked into.
- Benchmark run 6: **Seaweed Farm** (outdoors, dusk, water; "... 00.19.55 - Run 6 Seaweed Farm"), 2560x1440, FG off. fps:
  RT off 96; Low 65, Medium 55, High 49.5, Ultra 43.5 first / 43.3 last, Insane 18 (bounce 32 ms). Without: reflections 53,
  bounce 51, lamps 51, glass 47, RR 46.7, sun 44.6, water none. No slow stretch, 2 CHAR lines.
- Benchmark run 5: **Akila The Rock** (bar, "... 00.08.18 - Run 5 Akila The Rock"), 2560x1440, FG off. fps: RT off 107;
  Low 52, Medium 42, High 36, Ultra 31.0 first / 30.4 last, Insane 9.8 (bounce 71 ms). RT lamps cost 10.6 ms (off: 46 fps),
  reflections off 38, bounce off 38, glass 32, RR 32.5, sun 0 ms (indoors).
- Benchmark run 4: **Akila** (night, outdoors; "... 23.57.52 - Run 4 Akila"), 2560x1440, FG off, step 1 waited 8.0 s
  (calm at once). fps: RT off 83; Low 52, Medium 45, High 39, Ultra 34.05 first / 33.85 last, Insane 10.5 (bounce 69 ms).
  Ultra without reflections 42, bounce 43, lamps 41, glass 35.5, RR 36, sun 34.9 (sun 1.0 ms), water none.
  Ebbside is skipped (load crash, see OPEN ISSUES).
- Benchmark run 3: **Ryujin Lobby** ("... 23.41.01 - Run 3 Ryujin Lobby"), 2560x1440, FG off. fps: RT off 134; Low 86,
  Medium 69, High 58, Ultra 48.7 first / 53.0 last (the first step began ~1 min after the load: GI 50 ms spike and a
  197 ms frame at 23:41:06; noise about +-3 fps), Insane 19 (bounce 33 ms). Idea: make step 1 wait until the scene has
  settled (rt::SceneSettling) before measuring.
- Benchmark run 2: **Neon walkway** ("... 23.33.07 - Run 2 Neon walkway"), 2560x1440, FG off. fps: RT off 119; Low 66,
  Medium 53, High 44.5, Ultra 38.1/38.3, Insane 9.5 (bounce 82.7 ms); Ultra without bounce 50, reflections 48, lamps 48,
  glass 40, RR 41; sun and water no change. During it the soak log has ~40 CHAR EXPLODED lines, mostly one instance
  (12433, slot 29, 0.6 m from the camera): not looked into.
- Benchmark run 1 (owner): **Astral Lounge**, "Bench 2026-12-14 23.23.48 - Run 1 Astral Lounge", 2560x1440, FG off.
  fps: RT off 106; Low 59, Medium 50, High 43, Ultra 37-39, Insane 14; Ultra without reflections 46, bounce 47,
  RT lamps 54, glass 41, RR 41, sun 38, water 38. The game names no place here, so the pictures were renamed by hand.
  The earlier "Lab" run is not one of the numbered runs (the owner moved in it).
- 0.43.3: pictures named "<place> - <setting>.jpg"; moving > 0.3 or turning > 3 degrees cancels (needs the soak monitor;
  unverified in game).
- First 0.43.2 run ("Bench 2026-12-14 23.10.53", a lab, renamed by hand "Lab - ..."): HUD gone, weapon holstered, idle
  camera off, FG off confirmed. RT off 115 fps, Ultra 40, High 47, Medium 54, Low 69, Insane 11 (bounce 71.6 ms against
  4.1 on Ultra; the settings hint says Insane is half of Ultra). Output was 2560x1409, not 1440 (window title bar).
- Benchmark setup (owner, 2026-12-14): 2560x1440 full screen with the Windows display at 2560x1440 (a window gave 2560x1409), Frame
  Generation off. Set in the MO2 profile
  "RT Clean" StarfieldPrefs.ini (backup StarfieldPrefs.ini.ultrawide-backup: restore it when the benchmarks are done).
  uiFrameGenerationTech=0 = off is assumed: check info.txt of the first run.
- 0.43.2 (installed): benchmark re-hides the HUD menus each step and keeps Starlight's own messages quiet.
- 0.43.1 (installed): benchmark steps 5 s settle + 10 s measure (~4 min, 16 steps, last repeats the first).
- 0.43.0 (installed 2026-12-14; 0.42.8 DLL saved as scratchpad Starlight_0428.dll): quick benchmark (main.cpp namespace bench). Alt+Numpad 4 (dev) or iBenchmarkKey.
  UNVERIFIED in game: HUD hide via UIMessageQueue ("HUDMenu", "HUDMessagesMenu"; log "[bench] HUD menu closed / STILL
  OPEN") and holster via Actor::DrawWeaponMagicHands(false), vtable index from CommonLibSF (crash risk at run start;
  fallback the saved 0.42.8). Owner restarts the game between places. Pictures feed tools/make_previews.py: point
  its run names at the new Bench folders (water_on/off now exists too, not in its PLAN yet).
- 0.42.8 (installed 2026-12-14; 0.42.7 DLL saved as scratchpad Starlight_0427.dll): from the run read of soak 21.27.01 (0.42.7, 9.6 min, 8 loads, research station: no
  device removal, no slow stretches, no W/E lines, mirrors confirmed). Skin candidate list 2048 -> 4096; soak no longer
  learns a negative character size. NOT exercised in that run: 0.42.4, 0.42.5, 0.42.6 (no ship, space or desert).
  A 20 s stall at 0:01:29 had an idle processor (like earlier runs' stalls), not chased.
- 0.42.7 (installed 2026-12-14, carries 0.42.4-0.42.6, mirrors CONFIRMED by the owner, the rest untested; installed 0.42.3 DLL saved as scratchpad Starlight_0423.dll): mirror treatment in LoadSurface / TraceGlossy (metal >= 0.95, rough 0.1-0.2: rough x0.3,
  off-screen floor = screen level). Mirrors probed at Research Station U3-09, -9.6 -21.5 -4.0. TraceGlossy edits have
  hung the GPU before: fallback 0.42.6. RR's roughness guide is unchanged, so RR may still soften them.
- 0.42.6 (built, not installed): root cause found for the ship lags (soak 20.49.17, tests 1 and 6) and probably the ship
  floor (probe 21:09): [leftovers] was decided only on stepping indoors (67 m: kept); take-off is a loading screen while
  indoors. main.cpp now drops leftovers after such a load. Risk: a load inside a place that shares the outdoor world
  also drops the outside from RT until you step out. 0.42.4's size rule stays as a backstop.
- 0.42.5 (built, not installed): sun rays pass ground-tile hits (hit group 3, k < 40) lower than 3 m above the ray's
  start (SunTrace.hlsli). Probes 20:57, position 57.4 47.0 2.1: tile 2354 (mesh 1535, group 3) 2 m over the drawn ground;
  the phantom detector flips it 0x10 <-> 0x01 (part of the tile is at the right height).
- 0.42.4 (built, not installed): ship lag (soak 20.49.17, 0.42.3, position -0.8 18.3 -1.4, slow 1.5 s after a load,
  sun 80 + glass 70 ms): glass-tagged records of k > 300 m (mesh 971 / 1006, material 1315, mask 0x02) are left out in
  BuildInstances. Cause inferred (matching passes and record ranges), not yet proven by a run. BuildInstances edit:
  watch the first launch (0.41.2 crashed there); fallback is the 0.42.3 DLL.
- 0.42.3 installed 2026-12-14, CONFIRMED by the owner: the flashlight shadow is gone (0.42.2) and the brighter
  beam is better (0.42.3). No probe taken on it, so the cause (tries used up) is supported only by the fix working.
- Run read (soak 20.33.40, 0.42.1, 14 min, 17 loads): no device removal, no slow stretches, no dark frames; starlight.dll
  video memory 1.4-2.4 GB, mostly 1.7 (leak fix holds). No code change from it beyond the flashlight.
- 0.42.3 (built, not installed): flashlight scale 0.3 -> 0.6 (camera lamp only). Not yet judged. Owner asks whether fog
  dims it: not checked; ask for an F8 on/off pair at the same spot.
- Owner is playing 0.42.1 (soak 20.33.40) and reporting as they go: fix and build, **install nothing until they quit**.
- 0.42.2 (built, not installed): Deep Cave flashlight shadow still there on 0.42.1 (probes 20:39:19 / :21, ray blocked
  at 5.5 / 8.3 m of 20 m). Inferred cause: hits CameraSeesPast rejects used up LampShadowHit's 8 tries. Now they don't
  (40 steps in all). Probe line "went through N hit(s) the screen sees past": N = 0 on a blocked ray means
  CameraSeesPast itself is not firing. Lamp shader changed: watch the first launch.
- Owner stopped for the night 2026-12-14. Last two soaks read: 0 warnings, no slow stretches, no device removal, no
  code change from them (leftovers listed in OPEN ISSUES). The 248 ms sun-pass CPU spike was a probe in the sky.
- 0.42.1: owner "Building's gone" (cave pool). Still watching: mist/haze turning solid, windows.
- 0.42.0 run 00:25-00:41 (26 RT returns, 0 warnings): starlight.dll memory level at 1.6-2.3 GB (was up to 3.9) = leak
  fix holds. 0.42.1 installed after it.
- 0.42.1 (not yet seen): 4-layer materials without emission are no longer glass (+108 & 15 is the layer count). RISK:
  see-through 4-layer sheets (cave mist, material 2979?) would now block rays. Rollback DLL: scratchpad Starlight_0420.dll.
- 0.42.0 fast return: owner 2026-12-14 "its almost instant now. this is good". Keep watching for hangs after loads.
- 0.42.0 (not yet seen): bRtFastReturn=1 ends "loading" when the loading screen lifts (streaming < 5000), no settle or
  fade; RR held 3 s more. Menu fade 0. WATCH for hangs after loads. Teleports without a screen are unchanged.
- Other options not built: fade/settle 0 everywhere (hang risk, small gain); bring RT up under the loading screen only
  (game still streams after it lifts); pre-build BLAS earlier (no hook for it).
- 0.41.11 first run (2026-12-14, ~3 min, game still open when read): owner "Feels faster"; RT back ~1.2 s after "scene
  ready"; 0 warnings; "guide tags cleared -> 0" works. Leak fix NOT yet judged (run too short). One 13 s gap at 00:20:40
  after the game turned FG and DLSS off with no menu logged; recovered.
- 0.41.11 (not yet seen): faster return (settle 1 s, fade 0.5 s, calm 0.5 s; menu-only fade 0.25 s). WATCH for GPU hangs
  just after loads. Installed ini had its two timing keys changed to match.
- 0.41.10 (not yet seen): leaks fixed (g_oldVisBuffers swept every frame; slSetTag nulls per freed viewport, cbtKeep
  released). Next soak: "[mem]" starlight.dll should stay near 1.5-2 GB; check "[RR] viewport N: guide tags cleared -> 0".
  Likely related to the long-play faults, unproven.
- 0.41.9 (not yet seen): flashlight shadow rays skip hits the screen looks past (CameraSeesPast; phantom cave rocks,
  material 1223, records 49680/49969, "hidden" from the raster). Reflections / GI may still hit those rocks.
- LONG-PLAY PATTERN (owner, 2026-12-13): these faults appear only after a long session and a restart clears them.
  Look for state that builds up (screen memory, drawnSolid verdicts, kept/hidden character copies). Owner is reporting
  faults from the running session: fix each, build, install nothing until they quit.
- 0.41.8 (not yet seen): skinned records within 2 cm of cell (0, 0) left out (hidden menu copy of the player, record
  1280, mesh 11801/11824). 0.41.6 and 0.41.7 also not yet seen.
- 0.41.7 (not yet seen): drawnSolid refused for k >= 12 glass-tagged objects of a material with see-through copies
  (cave mist, material 2979, mask 0x02 <-> 0x03). Includes 0.41.6 (never installed on its own).
- 0.41.6 (not yet seen): main-reflection screen memory used only for rough < 0.15, family 7 not recorded (speckled
  floor, rough 0.25-0.33; cause inferred from the probe's "remembered from the screen" + hit colours 0.12-0.96).
- 0.41.5 WORKS (owner: "Smoother"). Was: refraction edge taper made continuous (GlassOffAt) + 4-tap average where edge < 1
  (GlassComposite). 0.41.4 DLL copy is the fallback if it fails to launch.
- 0.41.4 WORKS (owner: "Steady"). Was: litPanel (solid family-0 with emission) lifted 2 cm toward the camera in BuildInstances; emission
  cap HDR 4 in TraceGlossy. BuildInstances edits have crashed on launch before (0.41.2): the 0.41.3 DLL is the fallback.
- 0.41.3 LAUNCHES (owner). So the visor code (0.41.2: the BuildInstances mask line) was what crashed.
- 0.41.2 crashed on every launch (22:27, 22:29: log ends while the RT pipelines compile). 0.41.3 removes all visor code
  (both shaders back to 0.40.2 apart from kTinyLampScale 0.1). Visor attempt kept in the session scratchpad only.
  Visors = planned P37. If 0.41.3 also crashes, the visor code was not the cause.
- 0.41.2 CRASHED once on launch (log 22:27:37 ends ~10 s in, while the RT pipelines were compiling; no DRED, no
  Windows event; 0 of 30 earlier logs end there). Only BuildInstances changed. Owner reports the next launch loaded, but no newer Starlight.log was seen: unconfirmed. Again = go back to 0.41.1.
- 0.41.1 showed nothing: BuildInstances' kind rules (window etc.) run only in the rigid branch; the visor is skinned.
  0.41.2 tests the visor at the mask line (both). Probe 22:2x: visor 0.40 m from the camera (third person).
- 0.41.0 showed nothing (player's visor: material 58, hit group 1). 0.41.1: visor = mesh with 252 indices / 70 vertices,
  family 12; visor query commits player triangles from 0.3 m out. Helmet lamps x0.1.
- 0.41.0 (not yet seen): visors = family 12 material 63 (one helmet probed) -> mask 0x20; Glass pass traces them with its
  own query up to the drawn surface (normal margin 6.7 cm hid them), no standoff / score, shift x0.25. Normals are the
  triangles' (84 tris: reflections may look faceted). Needs glass coverage (OIT). Probe: [G3] ring shows fam 12 on a visor.
- 0.40.2 WORKS (owner: "Looks right"; helmet faces).
- 0.40.1 did nothing to the face (owner: "Still too bright"; probe: face is G-buffer type 3, att unscaled). 0.40.2 dims by
  the lamp instead: spot, not placed, k >= 16, x0.15 (kTinyLampScale in DlAtten).
- 0.40.1 (not yet seen): helmet face lights at 30% on skin/hair (DlAtten, kHelmetLampScale). Probe: spots 0.05-0.14 m from
  the face, one white (flags 0x411001a) and two blue (0xc0100xx). 0.3 is judged from the owner's two shots, not measured.
- 0.40.0 WORKS (owner: "Loads and looks right"; reflections 4.3-4.8 ms in that run, no warnings). Was: screen memory in TraceGlossy too (8 MB at the end of g_rad, TraceMemoryBase). No expiry: a
  remembered colour stays until that spot is on screen again. If it hangs on load, go back to 0.39.0.
- 0.39.0 WORKS (owner: "Yes, it does"; sculpture keeps its real look off screen). Open: the same for other
  reflections (P34/P35 rest). Was: P35 screen memory in the water pass (RtReflectDebug.hlsl, ScreenMemoryCell; 8 MB at the end of
  the glass buffer). `[G3]` reflection hit lines say "remembered from the screen" when used. If it hangs: back to 0.38.6.
- 0.38.6 owner: "still flatish with no lighting from the real sculpture. better than it was". Proposed P35 (screen
  memory: key instance/triangle/bary cell, stored in the glass buffer past the ring, which persists); waiting on owner.
- 0.38.6 (not yet seen): probe 0.38.5: layer 1 mask = texture 20 (white), normal 1699, roughness 1700; layer 0 metal =
  20. Placeholders 20 / 19 are now read as 1 / 0.
- 0.38.4 loads; no pattern. Probe (material 1636, 4 layers): first mask 0.000, roughness 0.3-0.4. 0.38.5 logs the records
  (`[G3] layer row N`, rows in LayerRecordRow).
- 0.38.4 (not yet seen): layer blending on again with placeholders (< 32) skipped and a `[loop]` on the layer loop. If
  it hangs: `g_shBump = false` at the water ShadeHit call (that is 0.38.3, which the owner was to check loads).
- 0.38.2 HUNG the GPU on save load (DRED: stopped in an unnamed execute indirect, VA 0; same kind of line as 0.37.39).
  0.38.3 sets `g_shBump = false` (LayeredSurface compiled out). Untested suspect: LayeredSurface samples texture-set
  entries below 32 (engine placeholders, e.g. 17 and 20), which the older code deliberately skips; guard that on a retry.
- 0.38.2 (not yet seen): P34 for water reflections: `LayeredSurface` in RtReflectDebug.hlsl, layout taken from the game's
  LayeredMaterial pixel shader (docs/RT_FINDINGS.md "Layered materials"). If it works: extend to the glossy trace and GI
  hits (bigger shaders, watch for load hangs).
- 0.38.1 probe: the reflected sculpture's first-layer normal map reads exactly flat (0, 0), roughness ~0.07: the normal
  map theory was WRONG. Its material entry has 4 texture-set indices (dwords 29-32: 579, 1173, 247, 367; 11 other logged
  materials have 1), dword 53 = 4, dwords 56-58 = 50, 94, 188 (maybe blend masks, unverified): a LAYERED material, and
  hits read layer 0 only. Next (waiting for the owner): get the LayeredMaterial pixel shader (game shader archive, or
  dump it at PSO creation) for the exact layout. No LayeredMaterial PS is in analysis/.
- 0.38.0: owner: sculpture still flat. The water pass does draw it (`[G3]` ring: WATER, hit inst 25615). 0.38.1 logs
  BumpNormal's values there (`bump:` lines; x < 0 = early return, see the shader). Read them after the next probe.
- 0.38.0 (not yet seen): P33 first try, water reflections only (`g_shBump` in ShadeHit, `BumpNormal`). Normal map =
  texture set +4, roughness +12; metal is guessed from smooth + bright albedo. If it works, extend to the glossy trace.
- Copper mirrors (New Atlantis shop) SOLVED on 0.37.44 (owner: "Steady"). Causes, found with the probe's `[burst]`
  recording: light cache restarting on outliers; correction, screen level and glow each rewritten by every cell each
  frame; 0.37.29's second bounce returning black. 0.37.45 removes the Alt+Numpad 0 test key.
- 0.37.44 (not yet seen): 0.37.43 did not steady the light: it is family 7 (material 165), excluded from that change.
  Its glow step in the reflection pass is now 0.003 (was 0.1). GI glow and ScreenGlowBlend unchanged.
- 0.37.43 (not yet seen): owner: 0.37.42 loads, "almost perfect", one reflected light flickers. Probe: instance's glow
  swung 0.013 - 1.45 HDR. Reflection pass glow (not family 7) now learned by the winner only, 3%. GI glow unchanged.
- 0.37.42 (not yet seen): owner: 0.37.41 loads every time. The 0.37.39 sparkle fix retried on top. If it hangs, revert
  to 0.37.41 and the split is not enough.
- 0.37.41 (not yet seen): the trace PSO is `TraceMain` (no debug views). Test of the hang theory; if loads are clean,
  retry the last copper sparkle fix (LearnLevel inside the correction winner's block, 0.37.39) as its own version.
- Hang investigation (2026-12-13): the 0.37.32 (x2) and 0.37.35 hangs stopped in `SFRT reflection trace #1` (crumb log);
  0.37.39 passed it and stopped after `lightCopyPso #9`, so it may be a different fault. The 0.37.32/.35 edits add no loop
  and no work: same signature as 0.6.102-105 (cured by moving code out of this shader); driver miscompile is a guess.
  Proposed, not done: a `TraceMain` entry point for the trace PSO without the debug views in `main` (DXIL 287 -> 226 KB).
- 0.37.40 = 0.37.38's code. 0.37.39 (LearnLevel moved inside the correction winner's block) hung the GPU 15 s after a
  load (77 of 108 ops). Third hang today from a small change in `TraceGlossy` (0.37.32, 0.37.35, 0.37.39): cause unknown,
  see also the load-hang note above `ScreenLearnRefl` (0.6.102-0.6.105). Find that before changing this shader again.
  Left on copper: sparkly spots from the screen level (`level`, `[burst]` lines).
- 0.37.39 (not yet seen): recording 20:57 on 0.37.38: `corr` steady; `used` = 0.5 x `level` where `shade` is 0, and
  `level` swung 2-3x (same every-cell write). Now written only by the frame's correction winner, 3%.
- 0.37.38 (not yet seen): on 0.37.37 (owner: "much better", some sparkly spots) `used/shade` still swung 0.3-1.5: all
  cells wrote the correction each frame, so the rate did not matter. Now one write per object per frame (CAS on the
  stamp), 3%. Burst lines now carry `corr` and `level`. Other movers seen: `probe` 2x (SmoothProbe feeds the cap).
- 0.37.37 (not yet seen): recording 20:49 on 0.37.36: cache steady (0.13-0.18), `used/shade` swung 0.3-1.6 = the shading
  correction (10% lerp, many writers). Now 1% in log space; screen level likewise. Still varying after that: `shade` 2x
  (hit texture detail?) and `probe` 2x (SmoothProbe).
- **Do not remove or down-weight the reflection pass's light cache per pixel**: 0.37.32 and 0.37.35 both hung the GPU on
  save load (DEVICE_HUNG, 290 ops into the list), by two different implementations; all other builds loaded. Cause unknown.
- 0.37.36 (not yet seen): steady cache average (no restart on outliers, cap 64) + no second bounce. Measure with the probe
  recording (`[burst]` lines): `cache` and `final` should hold still across 60 frames.
- 0.37.35 (not yet seen): probe recording 20:42 showed the cause: cache value at a fixed hit swung 0.00 - 0.88 per frame
  (pixel 3-4x), and MirrorBounce returned black in 9 of 60 frames. Cache is now weighted by the reflector's roughness in
  `ShadeHit` (`g_shCacheWeight`; same control flow on purpose: 0.37.32's per-lane `g_shUseCache` hung the GPU), and the
  0.37.29 second bounce is removed. If steady: remove the Alt+Numpad 0 test key.
- 0.37.34: probe records 60 frames of the crosshair reflection (`[burst]` lines). Waiting for the owner to probe a
  crawling copper patch; compare `used` / `shade` / `cache` / `final` across frames before changing anything else.
- 0.37.33: 0.37.32's per-pixel cache skip is removed: it hung the GPU on save load twice (DEVICE_HUNG, no page fault,
  stopped in a dispatch). Why a per-lane `g_shUseCache` hangs is not understood; do not retry it that way.
- The copper crawl is still open. Known: stops with Numpad 0 and Numpad 1; not RR, screen colours or the per-object
  correction; 0.37.31's longer cache average did not stop it. NOT yet proven that the reflection's cache read is the cause.
- 0.37.32 (not yet seen): smooth reflections (rough < 0.3) don't read the GI light cache (`g_shUseCache` off in
  `TraceGlossy`). 0.37.31 (longer cache average) did not stop the crawl and is undone. If it STILL crawls with this, the
  cache read by reflections is not it: look at what else GI off changes (GI composite on the rust patches, GI in the
  screen colours reflections pick up).
- 0.37.31 (not yet seen): copper crawl = GI light cache noise (owner: Numpad 1 stops it). `GiCacheWrite` no longer restarts
  the average at 4 samples on a 2x outlier (0.6.38), cap 32 -> 64. Watch for slow GI response after lamps / doors. If the
  copper is steady, remove the Alt+Numpad 0 test key.
- Owner result: neither Alt+Numpad 0 step 1 nor 2 stops the crawl (so not the per-object correction, not screen colours).
  Next suspect: the GI light cache that off-screen reflection hits read (log: it answers 98% of them). Test: Numpad 1.
- 0.37.30: the copper still crawls on 0.37.29 (rust/grey blotches changing each frame, camera still; stops with Numpad 0,
  not with RR off). Waiting for the owner's Alt+Numpad 0 test (1 = no per-object correction, 2 = no screen colours at hits,
  3 = source colours). Suspect: the per-object correction / level cache is learned from single points and changes every
  frame. Remove the test key once solved.
- 0.37.29 (not yet seen): mirror-metal second bounce in `TraceGlossy` (copper room, probes 20:15: material 605 hits "OUR
  SHADING" blue-grey vs copper on screen). Table of 32768 materials after the glow memory, learned from on-screen hits
  (G-buffer metal > 0.8, rough < 0.25). Probe line says "A SECOND BOUNCE (polished metal)": check it appears first. Third
  bounce = tinted probe. GI, glass and water hits are unchanged.
- 0.37.28 SEEN (owner: "Looks right"): water sun glint under cover of geometry. Cause: the water pass reads the emptied game sun
  maps (owner confirmed with Alt+Numpad 3). Fix in `Glass` water block: sun ray from the water point; blocked and within
  the glint cone -> cap the game's colour to the darkest of 4 horizontal neighbours. G3 WATER rows say "sun blocked:
  glint removed". Other forward surfaces (window glass outdoors in shade) may have the same fault and are not handled.
- 0.37.27 SEEN (owner: "Menu looks fine"; log shows pause / back on, no warnings): RT pauses in DataMenu / InventoryMenu / SkillsMenu / BSMissionMenu like the star map (odd shapes
  in the character menu; probe there read depth 0). Note: this also switches RR to SR while a menu is open.
- 0.37.26 SEEN (owner: "Clean"): soak 00.15.34, `camera check` 2,623 left out by run, 14 one by one; 13,685 in the
  scene (direct load ~12,600); no errors. Owner: window blobs and ceiling reflections gone too. Watch: anything real missing indoors. Nothing
  committed (0.37.1-0.37.26 are all uncommitted).
- BUG found: `Blas.cpp` uploaded the BuildInstances root constants before the leftover block set consts[6] 0x1000/0x4000
  and consts[15], 0.37.22-0.37.25. So none of those runs tested the detector as designed. 0.37.26 (not yet seen) uploads
  afterwards and logs `[leftovers] camera check: N one by one, M with their whole run`: read that line first.

- 0.37.24 seen (owner): less bad (13,594 -> 13,107; 2,983 leftovers). Record ids: real interior records in blocks 112-121
  of 1024, leftovers in 13-14, 50-53, 68-76 (three walked lists, similar). 0.37.25 (not yet seen): PhantomScan votes per
  256 / 1024 block, BuildInstances drops voted-out blocks (0x4000, rigid). The `[culling]` hooks never fired (removed);
  the game's bounds flags (table +3) are read fine and still applied.

- 0.37.23 failed in game (owner: most leftovers back, slowly disappearing: the camera scan only removes what it has seen).
- GPUCulling#0/#128 CS (disassembled from the .fxp): input bitmask t0 space4 (one bit per instance), SBounds t1 space2 =
  table +3 (32 B, flags +12: bit0 always visible, bit1 never, bits 3-5 per view type), record +0 bit 24 = never.
  0.37.24 applies bit24 / (flags&3)==2 indoors (not yet seen). Next if needed: Objects bin dword3>>16 = flags; `[culling]`
  log lines give the root bindings for the bitmask. The PhantomScan is still there as a fallback.

- 0.37.22 seen (owner): "took care of a big majority"; walked list 13,594 vs 12,642 direct, probed stragglers already
  0x10 or family 7 screens. 0.37.23 (not yet seen): scan includes mask 0x08 and alpha-tested candidates. Still skipped:
  glass, windows, effects.

- 0.37.22 (built, not yet seen): 0.37.21 didn't help (walked 15,692 vs direct 12,642; only-walked 5,377, probe camera rays
  hit them at 0.5-1 m). New: PhantomScan (RtReflectDebug.hlsl, dispatched in the reflection pass before the trace) with its
  own bit buffer (Blas g_leftBits), PhantomBits mode 1 while drop-leftovers is on; bits cleared on entering. Camera-seen
  objects only; alpha-tested, glass, windows, family 7 screens are not detected.

- 0.37.21 (built, not yet seen): 0.37.20 filtered 99.9k -> 15.8k but not enough; floor probes hit records 68440 / 79340
  (leftover id blocks 8-9, in the room). Snapshot every 30 builds, no SceneSettling gate, match either of two, off while a
  loading screen is up. If still short, the leftovers are records streamed during the load itself.

- 0.37.20 (built, not yet seen): MAST root cause found from Objects 1/2.bin: direct load 10,684 records (ids ~0-10869),
  walked in 98,473, the extra 87k being exterior records (positions km away) left in the game's table. Fix: per-slot
  transform hash snapshot while outdoors (u6, every 120 builds, settled value one tick old); indoors, unchanged records
  are left out if the interior is > 100 m from the last outdoor spot. Not handled: interior -> interior leftovers.

- 0.37.19: 0.37.18's `Objects N.bin` came out with 0 records (atomic counter read back zero though DXIL and copy looked
  right; unexplained). Now indexed by compacted slot, count = counter[0], written whenever the soak monitor is on.

- 0.37.18 (diagnostic): MAST floors and the window "jellyfish blob". Owner: fine after loading straight into the offices,
  bad again after walking in through loads. Soak 23.08.01: inst=10675 direct (near50 10661) vs ~97000 walked in (near50
  15264); 23.02.17 (bad) also ~97000. Hypothesis, unconfirmed: records left over from earlier cells stay in the game's
  table and we trace them. The probe key now writes Objects N.bin (112 B per record: id, mesh, lod dword, mask|group<<8,
  the game's 96 B). Next: diff a good and a bad list and find the field or rule that marks the leftovers.

## Resume here

### Start here (2026-12-09, 0.6.115; written for any assistant: Claude, ChatGPT/Codex or Gemini)

- **Read first:** `AGENTS.md` (rules), then this file top to bottom down to "Current state (0.6.42)". Older "Current state" sections are history.
- **Hard rules:** never commit or push unless the owner says so in plain words (GitHub is current as of 0.6.63, pushed 2026-12-06 on the owner's word; later changes stay local until the owner says to push). Bump the last version number on every behaviour change and keep VERSION / `xmake.lua` / README line 1 / CHANGELOG / this file / `OPEN ISSUES.txt` in step. Use `py -3`, never `python`. Build from PowerShell (commands under "Paths and commands"). Install only while Starfield is closed. After every build, rebuild the tester zip.
- **After every play session:** read the WHOLE `Documents\My Games\Starfield\SFSE\Logs\Starlight.log` plus the newest `Starlight Logs\Soak <time>.log` (pictures in the folder of the same name), list what they show and fix it in the next version. The owner wants fixes, not long OPEN ISSUES lists.
- **In progress after 0.6.57 (2026-12-06 evening, nothing below is built or installed):**
  - **Table tops flicker** (video 220026, probes 22:00:49-54): each of the two table tops gets ~14% brighter
    for 1-3 video frames while floor and wall stay steady. Lamp probes show all 3 lamps reaching the lit table;
    one frame cannot show which pass jumps. Waiting for the owner's toggle test (Numpad 2, 1, 0, 5).
  - **CJ's room dark and 15 fps** (probes 22:02:22-27, cause not found): RT passes rose on entering the
    interior (g_lamps 4->33 ms, g_guides 0.6->2.9 ms, TLAS time unchanged), which suggests extra or overlapping
    geometry. Instance 1480 (material 779) blocks 3 lamps 0.4-0.6 m from the surface. Record 1355 changed mesh
    257->1 between probes (stale BLAS is a hypothesis). Same toggle test requested.
  - **Results 2026-12-06 22:10 run:** no single toggle (Numpad 2/1/0) changed the table flicker, RR off made it
    worse, and it flickers slightly with all RT off. Next: owner disables the mod in MO2 to see if it is vanilla.
    CJ's room was fine on this load: lamps stayed ~4 ms, no warnings or errors in the log. So the bad state is
    intermittent (the bad run entered it right after a cell transition at 22:02:04). If it returns, probe before reloading.
- **Open lead:** visuals degrade over a long session with many loads (see OPEN ISSUES, "Being worked on now").
  0.6.65 wipes learned state and BLASes after loads and (0.6.66) on Ctrl+F8 (`ApplySceneReset` in Blas.cpp,
  `ResetLearnedState` in Reflections.cpp, `PollLoadReset` in main.cpp). Theory not yet confirmed.
- **Installed and waiting for an in-game check (newest first):**
  - 0.6.115: steam/fog shadows on by default (feature bits 0x1D0), gated on RT lamps + 10 s quiet; PERF timers 5-9.
  - 0.6.114: `SteamShadow8/16` + `ShadowSteam` (replays the particle pass's ExecuteIndirect); Ctrl+Numpad - off/on/red.
    Log: "[steam] level N shadows: applied".
  - 0.6.113: steam tests (particle light green / no game lamps) first on Ctrl+Numpad -; `[steam]` binding log.
  - 0.6.112 (BUILT, NOT INSTALLED: the game was running): Ctrl+Numpad - first paints the fog volume green (`FogShadow` Mode 1), then lamps off, shadows, normal.
  - 0.6.111: Ctrl+Numpad - cycles fog: game lamps off (ranges at fog table +2 emptied, `NoteLightTable`), RT shadows, normal.
  - 0.6.110: `FogShadow` / `RecordFogShadow`, Ctrl+Numpad - (feature bit 8, off). Log: "[fog] lamp shadows: applied".
  - 0.6.109: `[fog]` log of VolumetricLightingProcessLights bindings (`LogFogBindings`, main.cpp).
  - 0.6.108: GiCapture keeps black metal (albedo <= 0.03) usable (Neon advert: family 0 material 150, metal 1).
  - 0.6.107: TraceGlossy: a family 7 hit on a covered on-screen pixel takes that pixel (Neon advert, MARKET gate).
  - 0.6.106: screen learning in its own passes (`ScreenLearnRefl`/`ScreenLearnGi`); main shaders as 0.6.103.
  - 0.6.105: TLAS address published only with >= 32 active instances (Blas.cpp); screen learning on by default; own
    GPU breadcrumb (`PassCrumb`) logged on device removal.
  - 0.6.104: screen learning opt-in (Ctrl+Numpad +, `ScreenLearnNow`: 10 s without a load). Trace scale is now 2
    bits (29-30) of DWORD 16, bit 31 = `FeatScreenLearn`.
  - 0.6.103: `kScreenCameraLearn = false` after a GPU hang on save load in 0.6.102 (cause not proven).
  - 0.6.102: `ScreenSeen`/`ScreenGlowBlend` (RtReflectDebug.hlsl): GI and reflection passes learn family 7 screens'
    glow from the camera view (1 cell in 64 per frame), GI also `EmNote`s them. Log: "[gicache] screens and signs
    lighting the scene" should rise near screens.
  - 0.6.101: default `iGameFillLamps=1` (omni/box fill lamps off; spot and fire-coloured stay, test in `DlLoad`).
  - 0.6.100: Ctrl+Numpad / cycles all on / spot fill lamps stay (DWORD 16 bit 15) / all off (`CycleFillLamps`).
  - 0.6.99: test switches Ctrl+Numpad * (no game ambient in GiTrace rays, `rayAmb`) and Ctrl+Numpad / (`DlLoad`
    drops placed, unshadowed lamps). Bits 14-15 of DWORD 6 (material count is now 14 bits).
  - 0.6.98: removed 0.6.96 mode 4 (it leaked a 4096x4096 copy per cascade-texture switch). The `- 0.6.96` note
    below is history, not current code.
  - 0.6.97: P14 window glow (`WinGlowLearnAt`/`WinGlowLookup`, 256 slots at kGiCacheCtr + 61440), P10 (TMax by
    roughness in `TraceGlossy`), P11 (rough >= 0.4 reuses last frame's cell every other frame), P12 timing switch.
    Switch bits: DWORD 16 bits 11-15 (`g_featureBits`, `Feat*` defines); vegetation count is now 11 bits.
    Keys Numpad * / + -.
  - 0.6.96: `bReplaceGameSunShadows=4` (default): ShadowMapInstance draws; `CasSaveAndClear` (main.cpp) copies the
    cascade texture to `g_casBackup` and clears its DSVs (clear value per DSV or per texture); passes from
    `kFirstGlassPass` arm `t_casRestorePending`, and the first OMSetRenderTargets on their list runs `CasRestore`
    (once per list per save, only within 1 frame of a save). The cascade state is followed in `H_ResourceBarrier`
    (`t_casState` per thread/list, `g_casLastState` global). Risks: wrong state guess, a frame without the cascade
    pass (restored maps would then shadow the deferred lighting once). Owner confirmed the cause with 0.6.95.
  - 0.6.95: yellow windows = the forward/transparent passes read the sun cascades, which mode 2 empties (Numpad 3 is
    the sun key; 0.6.93/0.6.94 chased GI). Alt+Numpad 3 toggles `g_replaceGameSunShadows` 2 <-> 0 live (test).
    0.6.94 GI window skip reverted. If confirmed, next: draw the cascades, save them aside and clear them before the
    deferred lighting, copy them back before the Forward/MBOIT/Water passes (needs a DSV handle -> resource map).
  - 0.6.94: GiTrace keeps the game's indirect for pixels with a family 13 window pane (mask 0x20) on the camera
    ray (the game lights the forward-drawn pane with the indirect light behind it: yellow panes). 0.6.93 pond
    reflection confirmed.
  - 0.6.93: `GiSkyLearn` skips pixels whose camera ray hits anything (mask 0x63); `GiSkyUnderWater` (mask 0x40 ray)
    stops sky light for GI rays leaving through water; BuildInstances: family 6 material 7 = water (mask 0x40).
    Owner reports: yellow underwater window (GI, Numpad 3), pond not reflecting (instance 18514).
  - 0.6.92: scene "loading" (RT pause) from settling/queued meshes needs a load signal from the last 3 s
    (`NoteLoadPoll` from main.cpp `PollLoadReset`: loading screen open, teleport, interior change) unless over 5000.
    Fixes RT dropping out for 5-11 s every 10-20 s in big dungeons. Log: "scene streaming: N burst(s)".
  - 0.6.91: fire lamps: blue <= 10% of red (was 2%; braziers are 8.8%), three-layer flicker up to +-85%, per-fire mix
    of two signals (`MaterialCountFire` bits 16..23 = second signal, MaterialCount now 16 bits; per-lamp id = row 0.x
    low 16 bits). Probe tags "FIRE (flickers)". 0.6.90 confirmed: lamp shader 3.0 s, lamps 2-6 ms.
  - 0.6.90: `DlShade`'s per-lamp shadow loop is `[loop]` (was `[unroll]` x9: 138 inline ray queries, 64.6 s cold
    driver compile; now 23, 3.5 s). Check the lamp pass GPU time is unchanged. How it was measured: a throwaway
    D3D12 tool timing CreateComputePipelineState with the same root signature, on a wrapper entry that adds a random
    constant so the driver cache misses. Count `rayQuery_TraceRayInline` in `dxc -Fc` output to spot this again.
  - 0.6.89: the lamp shader (`DlShade`, 56 s cold compile; all others < 0.5 s) is built on its own thread
    (`g_lampsReady`); the other RT passes start without it. HUD note "RT lamps: getting ready" only with the player
    in a cell (SFSE task check). Open: why `DlShade` takes 56 s to compile (DXIL ~2x the others).
  - 0.6.88: RT pipelines compile in parallel (`CreatePipeline` in Reflections.cpp, a thread per PSO; 0.6.87 took 55 s
    one after another) with an on-screen "getting ready" / "ready" note (main.cpp frame tick); signs and screens:
    `EmPick` always considers the 8 strongest around the camera (`kEmHead`), the rest at random (P20 spill).
  - 0.6.87: quality level 5 = **Insane** (owner named it): the 0.6.86 maxed values + full-resolution GI (`kGiScale` 1,
    4 rays). Ultra (4) back to 0.6.85 values. main.cpp ApplyQuality tables are 6 wide; ini clamp -1..5; dev ini runs 5,
    tester zip pins 4. A GI grid size change restarts the light cache (`g_giCacheRestart`). Watch `PERF GI` on Insane
    (0.6.85 plaza: 4.5 ms at 2x2/3 rays) and character shadows with 256 copies.
  - 0.6.86: owner: "Ultra should be ultra" -- every Ultra range/count maxed (main.cpp ApplyQuality): characters
    256 within 100 m (skin slot layout widened 128 -> 256: Blas.cpp kSkinSlotsMax/kSkinBank/kSkinRecords/kSkinStateB,
    SkinVertices.hlsl kBank/kRecords/kStateB, BuildInstances SkinSlots addresses at +1024), reflection/scene/sun
    length 10 km, min angle 0.0005, GI 4 rays, sampled-lamp full rays 8, glow list 128 when the range is over 100 m
    (`kEmUse`, EmPick 32 candidates). 0.6.85 log: 200 m reach works; plaza 27-30 fps; 128 slots full every frame.
    Watch: frame time on Ultra, character shadow explosions with 256 copies.
  - 0.6.85: P19 part 1: screen/sign light reach (EmitterUpdate's kEmRange, now `#define kEmRange BlurPx`, pushed
    just for that dispatch from `screenLightRange`) follows the quality level: Ultra 200 m, else 60 m. No ini setting
    (owner's call). Also not yet seen: 0.6.84's water softness.
  - 0.6.84: 0.6.83 CONFIRMED (lily pads clean, floating-object ray works). Water blur 2.5, roughness 0.05 (owner:
    25% softer again). RT water on pools is in good shape; still to do: the game's own wave normals, glass in front of
    water, a look at outdoor lakes with these settings. Owner done for the night (2026-12-08).
  - 0.6.83: 0.6.82 result: a little too sharp; lily pads still reflected (no probes that run). Blur 2.0, roughness
    0.04. Glass pass water block: after the 0x40 hit, a mask-0x01 alpha-aware ray over [tw - 0.51, tw - 0.01]; a hit
    = `floating`, the pixel is not water. If pads still show it, the reflection may come from the main RT reflection
    pass on the pads themselves (G-buffer vegetation): probe one and check the reflection stage.
  - 0.6.82: 0.6.81 CONFIRMED (pool reflections work). Blur: the water used GlassComposite's glass radius (8 px);
    now `fRTWaterBlurPx` 1.5 (water stored as -distance in the layer, BlurPx = halves glass|water), roughness 0.03,
    waves 0.05. Lily pads (family 3 material 17) 7-9 cm above the plane were covered: the water camera ray's reach
    past the depth went 0.15 m + 0.5% -> 0.03 m + 0.1%. Check far water still found.
  - 0.6.81: New Atlantis pool water. 0.6.80 probes 22:02: the camera ray list showed instance 25792 (family 6, material
    5) at 58% of the way to the pool floor in all three probes = a horizontal plane at z ~ -161.7 (floor -162.9): the
    water surface. BuildInstances: family 6 material 5 -> `water` (mask 0x40), no longer `effect`; materials 3/4 stay
    effect. The 27 m 2-tri material-5 quads in older soak sweeps ("met in front of the ground") were water. Check:
    the pools reflect; no false mirror patches elsewhere.
  - 0.6.80 (built; install when Starfield is closed): RT water. New Atlantis probes 21:56: RT on/off no difference; the
    camera ray hit instance 30988 (mesh 13900, type 0 material 76, 32 m, surface z -162.9) and the glass ring said
    "no glass coverage" every frame: the 0x40 water ray found nothing, because only family 12 material 38 tiles
    (BuildInstances `water`) get mask 0x40. This is "a different water" (owner). RtProbe.hlsl sample 1536 -> 1664 B:
    sample 0 adds a mask-0x40 ray (1536..1551) and a non-committing all-mask candidate list up to depth + 5 m
    (1552..1651); logged as "PROBE water ray" and "PROBE everything on the camera ray". Next: find the water object
    in that list and give it mask 0x40 (or, if there is none, detect water pixels from the screen instead).
  - 0.6.79: the exploding robot shadow pinned by probe 21:40:46 (0.6.78): copy 144151 mesh 15160, posed as a 37 m cube
    centred on the origin (DescribeGuard: parts (-17.13, -15.71, -18.92)..(17.45, 16.13, 18.00), "not learned"), hit by
    4 lamp rays and by the camera ray 0.94 m out. It matched the big-prop (banner) exemption while learning, which
    skipped all tests. `CullStretched`: new `cloud` test before the exemption (box > 4 m, min ext >= 0.5 max, |mid| <=
    0.3 ext per axis) and the exemption needs GuardMinY <= 0.5. 0.6.78 itself: 387 copies banned (4 catches); keep it.
  - 0.6.78: still exploding in 0.6.77 (owner). 0.6.77 log: far-off-body blocks ~0.1 M/s max (was ~18 M), total char
    blocks <= 1.9 M/s mostly in the body column, but ~900 caught copy-frames/s and 0.5 s holds: broken parts blinking
    back. `kDropHold` 30 -> 300 frames; `GuardBox.catches` >= 4 (`kCatchesOut`) = out until `ApplySceneReset`. Logged in
    the guard line and `DescribeGuard`. Also seen, not fixed: instance 144019 mesh 11736 (usually ~0 m, posed 3-5 m,
    rest 3.8 m) kept: never learned (zero-size frames don't count) and never caught. If 0.6.78 still explodes, next
    idea: a recording, or prefer the game's own skinned positions (preSkinned) for robots on screen.
  - 0.6.77: robot shadows still exploded in 0.6.76 after a fresh load (reset ran: 128 sizes forgotten). Log 21:28:10-20:
    ~20 M char-blocked pixel-lamps/s, mostly "over 4 m"; meshes 13265 (learned 22 m, parts box z -7.56..9.76) and 12761
    (26 m, z -5.99..12.74) on robots 144038/144112 were broken from their first frame, with rest > 2.5 m (column test
    skipped). `CullStretched`: `below = pmn.z < -2.5f` leaves out any copy reaching 2.5 m under its feet. Not caught by
    it: a broken part that stays above the feet (e.g. a flat 4 m piece). No probes reached the 0.6.76 log (no KEY events).
  - 0.6.76: exploding character shadows in fights (robots and NPCs, worse with more loads). Alt+Numpad 6 stops it; Alt+9,
    Ctrl+2, Alt+2 don't. Log 21:16:49-51 (0.6.75): 33-49 M char-blocked pixel-lamps/s, mostly "over 4 m" from the body;
    copy 113348 mesh 18005 had learned normal size 19-21 m. Fixes: `ApplySceneReset` clears `g_guardBoxes` (was never
    cleared; keyed by reused instance/mesh ids; pruned only past 8192 entries); `CullStretched`'s 0.6.56 big-prop exemption
    (2-8 bones, meshHalf > 4 m) now needs GuardMinX == 0 or > 4 m and posed <= 2x GuardMinX + 0.75. Not yet covered: a part
    that explodes during its own first 10 learning frames while exempt. Check banners still shadow fully.
    Also (owner: "reset everything on a load", flicker/pop-in builds up with loads): `ApplySceneReset` now releases skin
    slots, `ResetSunMemory()` retires `g_phantom` (per-record phantom bits/counts, records reused!) and `g_sunHist`,
    `RequestDlssHistoryReset()` sets sl reset on 4 slSetConstants calls; `PollLoadReset` adds "teleport (short load)"
    for a >300 m jump between polls (20 frames). Still survives a reset: nothing known; the 10 s cooldown stays.
  - 0.6.75: robot-fight exploding shadows (owner, 0.6.74, NASA Launch Facility probes 21:06:58-21:07:01). Lamp #0 there
    was an unshadowed point light, flags 0x0c030016, colour changing between probes, on the robots (`[charshadow]`
    let-through near their lamp ~0.8 M px/s): a fight effect light that 0.6.74 had started shadowing. Rule now:
    `shadowed = gameShadow || cameraLamp || (Flags bit 15 && l.placed)`, `placed` = row 0.x bits 29-30 both set
    (every level lamp seen so far is 0x61/0x68/0x6a......; effect lights and the flashlight are 0x0c......). Probe lamp
    lines say game-shadowed / fill lamp / effect light. The older robot fixes (0.5.270-0.5.285, CHANGELOG) are separate
    and still in. Result: still explodes; neither Ctrl+Numpad 2 nor Alt+Numpad 2 stops it (see OPEN ISSUES for the
    21:13 log numbers). Waiting on Alt+Numpad 6 / Alt+Numpad 9 during the fight and a probe aimed at the shadow.
  - 0.6.74: every lamp shadowed (owner asked; owner confirmed the 0.6.73 ferns and that the flashlight is fine).
    `DlShade`: `shadowed = l.gameShadow || cameraLamp || Flags bit 15` gates the top list and the sampled pick; the
    0.6.73 plant ray only runs for lamps that are not `shadowed`. `[RT] bRTAllLampShadows=1`, Ctrl+Numpad 2 flips it
    (`ToggleAllLampShadows`, `g_dlAllLampsFlip`). Risk: the 0.5.38 dark rooms/posters from fill lamps inside geometry;
    if seen, probe there and read the `[lamps]` blocker and fixture-test lines. Hit shading (`LocalLights`) unchanged.
  - 0.6.73: P18, plants shadow unshadowed (fill) lamps. In `DlShade` (RtReflectDebug.hlsl) the strongest lamp with
    `!l.gameShadow`, not the flashlight or a box lamp, that went into `sumD/sumS` is kept as `fill*`; after the top-list
    shadow loop one `RAY_FLAG_CULL_OPAQUE` query to it commits nothing but alpha-passing family 3 (Lods entry 0 & 0x1F)
    hit group 0 candidates; over 16 candidates = no answer (lit). A block subtracts that lamp (x fade). Probe:
    `unshadowed-lamp plant ray` (debug tail +508, `LogLampPassCentre`). Watch PERF RT lamps (0.6.72: ~4-4.4 ms plaza).
  - 0.6.72 (installed): planter wall patches. 0.6.71 probes 20:41:49-54: `contact ray blocker: instance 25637 at 0.014 m, back face,
    opaque | the pixel's own instance -1` (also 25717). Wall materials 1481 / 1493 have flags 0x13 (glass-tagged); the
    soak shows copies flipping mask 0x02 <-> 0x03. `ShadowRayOrigin`'s camera ray uses mask 0x01, so a piece at 0x02
    never became `g_pixelInst`. New `PixelFromGlassTagged` (SunTrace.hlsli): mask 0x02 query within 0.05 + 1% of the
    depth distance sets g_pixelInst / g_pixelXf only. The flipping itself (GI/lamp pops, record 25849 ~111 m) is open.
  - Fern at (-829, 1637, -160) (owner 20:42:34-36, "doesn't cast shadows"): all 144 grid samples are sun-blocked by
    material 633 panels (44 tris, 8-16 m, ~7 m overhead at z -153.6, 12-19 m toward the sun; instances 14671, 16385,
    16405, 14819) and material 927 quads (2 tris, 4 m). The fern (instance 11773, vegetation material 8) is in the TLAS
    and its cutout test works. Asked the owner for an F8 comparison: if the game shows sun there, the 633 panels are
    something the game does not draw (phantom check). Owner: the wall lamp to its northeast should cast its shadow.
    Lamp probe 20:42:34: spot lamp #11, 4 m away, shadow ray BLOCKED at 0.23 m by the fern itself (11773), so RT lamps
    do trace it; the lamp is weak there (att 0.02-0.03, adds ~0.07 HDR at 20:42:36). Next: a probe on the ground where
    the shadow should fall (the side away from the lamp) and a Numpad 2 on/off comparison.
    0.6.72 probes 20:47:33-35 and 20:48:42-52: owner confirmed the wall patches are gone. A plant under spot #25
    (flags 0x6a31002d, "game-shadowed") gets its RT lamp shadow; the ferns' spot #19 (0x6a210011, not game-shadowed)
    never gets a shadow ray (`l.gameShadow` gate at the top-list insert in the lamp pass, 0.5.38), though the probe's
    own ray is blocked by fern 11728. Proposal P18: foliage-only alpha ray for the strongest unshadowed lamp.
  - 0.6.71 (installed): vine shadows. 0.6.70 probes 20:34:54 (1.9 m) and 20:34:58 (6.5 m)
    aimed at the same wall point (-790.2 1680.1 -159.7): vine instance 41716 (mesh 10932, 20 tris, cutout, 0.27 m off
    the wall) blocked the sun both times, but `PROBE sun PASS` said shadowed close and lit far. Cause: `TraceSun` passes
    back faces within selfGap = 0.1 + 0.06 x viewDist (depth-point start), which reached 0.27 m at ~3 m. Now cutout
    hits (`g_hitAlpha`) pass only within 0.1 m, or within selfGap when they are the pixel's own object (`g_hitOwn`).
    Risk to watch: distant foliage or grassy ground getting darker.
    Wall patch (probe 20:34:47, pixel instance 26196 mesh 7392, material 1192, 1.9 m): the sun ray reached the sun;
    the CONTACT ray shadowed it (grid: 29 of 53 shadowed samples by contact). 0.6.71 logs its blocker
    (`contact ray blocker`, `PROBE GRID   contact blocker`); probe the patch again and read them.
  - 0.6.70 (diagnostic): `PROBE sun PASS` lines. Open: dark patches on the spaceport planter wall, and vine shadows
    that vanish a few steps back (both New Atlantis, near -788 1680 -161).
  - 0.6.69: probe position line (0.6.68 logged none in 3 probes; PC and DLL lines worked; session was under a minute,
    so no summary yet). The soak PLACE line often reads "(no location) (exterior)", likely the same name read failing.
  - 0.6.68: report lines for beta logs (`src/Report.cpp`, `LogWhere` in main.cpp, `tools/collect_logs.ps1`).
    Check `[report]` lines: PC, loaded DLLs (at frame 600), probe position, summary after 1 minute.
  - 0.6.67 beta setup (owner): Ultra only (quality option removed from esm/pex/plugin), Reflection Amount default
    Maximum, soak monitor on for testers, no overlay for users (`Starlight.dev` marker next to the ini enables it;
    it is in the owner's mod folder), tester zip = beta layout with esm, pex, Numpad . and a log collector.
    Check the menu and that F7 still opens the overlay on the owner's copy.
  - 0.6.66: CJ's room dark/slow. Cause from the 23:57:11 probe: skinned meshes 4754 / 4430 (16-20 tris, 9-12 m,
    flat; also 4580, 4302 nearby) in hit group 2 blocked the ceiling lamps; the camera ray hit one at 1.3 m where the
    screen surface was 7 m away. CullStretched now collapses triangles with edges over 2 m in meshes of up to 256
    triangles. If still dark: probe and read the `[lamps]` blockers again. Reset key is now Ctrl+F8.
  - 0.6.65 (installed): RT scene reset after loads and by key. Check the log for `[reset]` lines (one per load,
    none while just walking), how long effects stay off after a load, no crash, and whether the key cures a bad state.
  - 0.6.64 (installed): The Viewport cafe floor shards (video 234522, probes 23:45:45-47). Instance 120221,
    mesh 10262: 1 bone, 8 m half size, hit group 2, vertices clamped to its widened box. 0.6.56 exempted it from
    `CullStretched`; the exemption now needs 2-8 bones. If shards remain, the object needs to be left out.
  - 0.6.63 (installed): default reflections 20% up (gloss 0.46, strength 1.56); menu is Less (0.73, 0.8) /
    Default / Maximum, values 0 / 1 / 2 (0.6.62 saved 0 / 1 for Default / Maximum, so reselect once).
  - 0.6.62 (installed, owner confirmed "it works"): Gameplay Options "Reflection Amount: Default / Maximum" (new esm and pex, compiled
    with the Creation Kit). Check it appears and changes the floors on an existing save; the log prints a line
    when it changes.
  - 0.6.61 (installed, owner confirmed "looks great"): fire flicker +-60% around 1.6x brightness (owner: 0.6.60 hard to notice).
  - 0.6.60 (installed): fire flicker
    (P15). `DlLoad` scales lamps with no blue by a CPU-clock brightness packed into MaterialCount's top byte.
    The soak's lamp flicker watcher will report fires; that is expected.
  - 0.6.59 (installed, owner confirmed the greenhouse; watch other rooms for leaks): greenhouse too
    dark. Floor probes 22:36: box lamp (type 1, the room's main light) blocked by the 32 m roof object whose bounds
    contain the lamp. `BoxLampShell` in RtReflectDebug.hlsl skips such blockers; box shadow rays now end at the
    lamp's start plane (were 2000 m). GI also lost light there (panels are window glass, P14): ask after this fix.
  - 0.6.58 (owner confirmed the logo looks right): self-lit screens too bright with RT on (Reliant Medical hologram; probes 22:17:04-05, Numpad 1 and 0
    each cleared it). `JunkNormal` in RtReflectDebug.hlsl: G-buffer normal near edge-on while the depth buffer says
    the surface faces the camera -> keep the game's reflection and GI. Ask: is the logo like the RT-off picture, from
    several angles, and did any other surface lose its reflection? The menu-option code below is now built into the DLL.
  - 0.6.57: (a) DlShade Flags bit 22 (set when reflection mode 5): lamp specular x smoothstep(0.1, 0.35, rough), flashlight excluded (double lamps in polished floors; probes 21:52). (b) Glass pass blends 15% new / 85% last frame at the same pixel when the glass point reprojects within 1.5 px (previous camera at GlassCamBase) at the same distance. Videos 21:46 / 21:49; G3 history showed inst 31561 (emissive strip, material 1018) and 31543 (material 394) alternating. If it still flickers while moving, the glass layer needs real reprojected history (second buffer bank). Flag banner: owner confirmed fixed (0.6.56).
  - 0.6.56: banner shadow, second try. 0.6.55 run (21:37): the banners (mesh ids differ per run; 958 verts, 1670 tris) held slots out to 128 m, but `[chars] shadow copy guard` counted ~1600 drops per affected copy-frame: `CullStretched` (SkinVertices.hlsl, kMaxDisplace 2.5 m / stretch tests) collapsed them; it returns early only for preSkinned copies (up close). Now it also returns for boneCount <= 8 with mesh half-size 4-100 m. If the shadow is still thin, check the vertex guard / `SkinVertex` 50 m rule and whether the far bone palette is stale (`frozen-while-others-moved` in the `[skin]` dump). The light pole rectangle: owner confirmed gone.
  - 0.6.55: `rt::PrewarmPipelines` (Reflections.cpp, same `g_once` as the passes) is called in main.cpp's `g_setupOnce` right after `InstallCommandListHooks`, the game's first rendered pass (main menu). The owner asked that players not wait a minute for RT after an update.
  - 0.6.54: single-arm pole, third try. 0.6.53 loaded fine (log 21:21: "RT pipelines ready after 56225 ms"). Probe 21:22:53: lamp #50 spot, near 0.97, 6.06 m; shadow ray BLOCKED at 4.08 of 4.24 m (1.98 m from the lamp) by instance 37539 (family 0, material 669); near-lamp stretch first blocker 37541 at 1.65 m, `LampInFixture` false (tail code 1). Guess: k > `kFixtureMaxHalf` (6) for a tall pole whose origin is its base; raised to 12. The probe record is now 144 B (22 lamps; `DumpLamps` o + 96 shadow blocker `FixtureInfo` = k, lamp object-space xyz; o + 112 the same for the tail blocker; o + 128 shadow hit group), printed under each blocker in `LogLampDump`. `LampInFixture` only runs for hit group 0 in `LampShadowHit`; check the printed group if it still fails.
  - 0.6.54 also: flagpole banner (record 24036, mesh 14571, 1670 tris, skinned 5 bones, at (-726.1, 1678.6, -154.4), material 549) left the RT scene from ~20 m (128 skin slots, 170-420 candidates). BuildInstances skinned candidates now store rank = dist x 2 / half-size for half-size 2-50 m (half-size = s x meshScale x 32767, like rigid k), else dist; candidate if rank < SkinRadius and dist < 150. `SkinCands` dword 2 = rank, dword 3 = true distance; Blas.cpp `Cand.dist` = rank (sort, slot keeping, handover), `Cand.real` for the [mark]/[skin] dumps. The CHAR soak lines show the rank.
  - 0.6.53: "crash on load" fix. 0.6.52's three runs (21:12-21:15 on 12-06) were Windows "AppHang" events (Event Viewer > Application, Application Hang 1002), not crashes; the log stopped at "mask test after BlurY", right where `CreatePipeline` (Reflections.cpp) builds every reflection-family PSO on the render thread. `tools/pso_test` (an offline exe that creates the same root signature and PSOs and times each; build with `xmake f -P . -p windows -a x64 -m release -y; xmake -P . -y` inside `tools/pso_test`) measured a cold driver compile of `g_RtDlShadeCS` at ~40 s (0.6.45's also ~40 s; ~1 s when the driver cache is warm). Now `StartPipelineBuild` runs `CreatePipeline` on a detached thread and sets the atomic `g_ready` last; every pass already skips with "pipeline unavailable" until then. Lesson for any assistant: a freeze at the first RT frame after a shader change is the driver compile, not save data. Don't move PSO creation back to the render thread.
  - **0.6.48-0.6.51 do not exist in this tree:** another assistant (ChatGPT, 2026-12-06) built them; 0.6.48, 0.6.49 and 0.6.51 crashed the game on save load (logs end at the first RT frame or at "Gameplay Options found"). The owner rolled the tree back to 0.6.47 at 20:26; 0.6.52 continues from 0.6.47. Their changes are lost; their purpose was the single-arm pole below.
  - 0.6.52: single-arm light pole rectangles (owner probes 23:16-23:21 on 12-05 and 20:18 on 12-06, pole at (-762.3, 1717.0, -159.6): instances 26951 (alpha, material 569, 18 tris) and 26941 (opaque, material 71), lamp spot near offset 0.97, blocked 1.65-2.0 m from it in both the opaque ray and the tail). `LampInFixture` (RtReflectDebug.hlsl): a hit within `kFixtureReach` 2.5 m of the lamp is skipped when the lamp lies in the blocker's object-space cube (TLAS transform = rotation x k, so -1..1) and k <= `kFixtureMaxHalf` 6 m. Used by `LampShadowHit` (when `g_shadowLampDist` is set: DlShade, not the flashlight, and the probe) and by `LampTailBlocked` (probe result "skipped: the lamp lies within this object"). Risk to watch: light leaking through a small room's wall right next to a lamp.
  - 0.6.47: light pole rectangles, real cause. **Owner confirmed fixed in game.** Still worth a look: grate rooms / fences near lamps keep their grid shadows. 0.6.46 probes (22:52): lamps #42 / #43, spot, near offset 0.97 m, blocked by instance 27645 (the pole) at 1.05 m from the lamp, "NOT the lamp's housing" (the lamp sits ~1 m above the arm, not in it). The tail stretch ended at near offset + 0.1 = 1.07 m. Now `g_dlTailEnd = dist - max(0.3, nearOff * 1.3 + 0.1)` in `DlAtten`. If grate shadows near lamps went missing, this is why.
  - 0.6.46: light pole rectangles, second try. 0.6.45's housing test missed (owner screenshot 22:47: still there; probes: lamps #44 / #17, 6.1-6.5 m, near-lamp stretch still BLOCKED). Now `kLampFixtureGap` 2 m, onward ray 1.5 m, and same placement = same object. The `[lamps]` probe now prints "first blocker: instance N at X m from the lamp; <housing test result>". If still blocked, read that line: "not tested" = blocker farther than 2 m (it's another part of the pole head, not the housing: then skip alpha-tested blockers sharing the lamp-side object's placement at any distance); "NOT the lamp's housing" = the onward ray met something else (look up the instance in the probe's instance lines).
  - 0.6.45: first try of the above. Check grates/fences near lamps still cast shadows.
  - 0.6.44: objects no longer drop out of the RT scene for 1-3 frames during detail swaps ("bad record" in the soak). Check the soak's POP count with a still camera.
  - 0.6.43: Numpad 0-5 = per-effect on/off keys (owner confirmed they work). 0.6.42: per-effect On/Off in Gameplay Options (owner confirmed the menu works).
  - 0.6.41: GI performance (measured: GI 5.3 ms, down from 7-8.5).
- **Ideas for next work:** lamp performance (RT lamps 2-5 ms, the biggest pass left after GI); the housing test could also go into `LocalLights` (reflection and GI hits use their own near-lamp check); the planned features in `OPEN ISSUES.txt` ("PLANNED FEATURES", P numbers) and `docs/PLAN.md`. The beta ships when the owner says so; no version is fixed for it.
- **Menu files:** `tools/make_options_esm.py` writes `dist/Starlight.esm`. `papyrus/SFRT_OptionsQuest.psc` compiles to `dist/Scripts/SFRT_OptionsQuest.pex` with the Creation Kit's Papyrus compiler. Its base sources come from `Starfield\Tools\ContentResources.zip` > `Scripts/Source`. Copy both into the MO2 dev mod folder next to `SFSE`.

- **Doorway colour shift (owner video 01:49, 0.6.18):** yellow -> magenta over ~0.7 s inside a New Atlantis shop, mostly in shadows (dark-pixel B/G 0.32 -> 0.62). Soak thumbnails (g_giPrevColor, pre-post-processing) of that room at 01:48:13 and 01:49:01 show no pink, so it is likely the game's grading; waiting on an F8 check in the room. 0.6.18 glass fix confirmed by the soak (worst record 8 flips in ~4 min).
- **Ready to test:** the MO2 dev mod has `Starlight.dll` 0.6.52.0, the 0.6.42 `Starlight.esm` + `SFRT_OptionsQuest.pex` and the 0.6.43 ini (key map comments only; tester zip matches, it has no esm). 0.6.44 = BuildInstances: a rigid record that traces LOD entry 1 is valid even when entry 0's mesh is out of range (the rigid branch and scene hold check the used mesh); scale hold for `!(s > 0)`. 0.6.45 = lamp-housing test in `LampTailBlocked` (RtReflectDebug.hlsl): a near-lamp alpha-tested blocker within `kLampFixtureGap` 0.75 m of the lamp is skipped when `LampInsideObject` (a 1 m ray onward from the lamp) meets the same instance; then the stretch before it is traced again (`LampTailQuery`). 0.6.43 = Numpad 0-5 one plain on/off key per effect (Numpad 5 = RR, Ctrl+Numpad 5 = GI debug view, Ctrl+Numpad 4 = glass debug colours). 0.6.42 = per-effect On/Off in Gameplay Options (globals `SFRT_Reflections`, `SFRT_BounceLight`, `SFRT_LampShadows`, `SFRT_SunShadows`, `SFRT_GlassReflections`, `SFRT_RayReconstruction`; main.cpp `SetMenuEffect` / `ApplyMenuEffectOffs`); 0.6.41 not played yet. 0.6.41 = performance part 2: GiTrace sets `g_llShadowCap = 1` (strongest lamp only at GI hits), Ultra GI rays 4 -> 3 (`kGiRays`); family 6 is an effect (traced by nothing); family 12 records within 1.5 m of the camera and over 30 m across are left out (why 4). 0.6.40 (owner run 22:07: sun 5.8 -> ~2 ms, plaza frame 43 -> 37-42 ms) = performance pass 1: sun soft shadows trace 2 rim rays first (opposite edges, 0.9 x radius) and stop when they agree; reflection hits from rough >= 0.3 surfaces get no lamp shadow rays (`g_llShadowCap`). Compare PERF in the plaza with 0.6.37 (sun 5.8, reflections 4.9 ms). 0.6.39 = phantom counting once per frame for every object (RtSunShadow `PhantomSample`), player-gear hit group hysteresis (LodPrev +20 bit 15, 3.0 m in / 3.6 m out), phantom mode 2 covers family 6. 0.6.38 (first played with 0.6.39) = P3: `GiCacheLookupSmooth` returns coverage (age fade over the last 200 of 600 frames, 6x outlier rejection) and ShadeHit lerps ambient -> cached by it; `GiCacheWrite` restarts at 4 samples on a >2x change; moved objects with the same mesh keep the LodPrev +20 state. Check reflections/bounce indoors for squares, too dark/bright spots, and quick reaction to lights. 0.6.37 = phantom detector mode 2 also takes out glass-tagged objects (BuildInstances `phantom`: `|| glass`): never-drawn material 314 objects scored drawn-solid and cast a big angular sun shadow. Check those spots near (-800, 1706) and (-818, 1613), and real glass/solid panels. 0.6.36 = screen level: non-glow objects learn their average on-screen colour into their (unused) glow slot (`LearnLevel`/`LevelOf`); off-screen hits on calibrated objects are held to 0.5x-3x of it. Owner on 0.6.35: less blocky but heavy flicker even standing still, black shadow now only on the reflected floor. 0.6.35 = the off-screen metal probe floor in `TraceGlossy` is skipped for objects with a correction learned in the last ~1800 frames (the shade cache `.w` now stores 1 + frame): a copper wall reflected the dark floor at 0.03-0.06 HDR on screen but 1-2 HDR (game probe) off screen, a jagged dark area moving with the camera. Check that wall and dark metal behind the player. 0.6.34 = `TraceGlossy` replaces `sf.probe` with `SmoothProbe` (the game's reflection over 3x3 taps 8 px apart, same depth): the off-screen floor/cap pasted the game's blocky SSR into ours. Owner on 0.6.33: still pixely squares moving. 0.6.33 = ShadeHit reads the GI light cache bilinearly over 4 cells (`GiCacheLookupSmooth`): no more squares in reflections of off-screen walls. Owner on 0.6.32: the dot noise is much less, some swimming while moving that settles. Check the copper panel (material 460) and GI cost (`PERF GI` 5.1 ms before). 0.6.32 = TraceGlossy GGX sample from a per-pixel hash + R2 frame step (was correlated IGN: dot grid on polished surfaces under DLSS-RR). Check polished counters/floors for dots, swimming and new crawl. 0.6.31 = sun temporal clamp also covers last frame's raw value (one-frame blinks damped to ~20%). Check the planter wall under the big tree near (-765, 1721, -150) for blinking leaf shadows, and moving shadows for trails. 0.6.30 = character slots kept while their character stays a candidate (a newcomer steals only from a holder over 1.5 x + 5 m farther), and the scale hold is 30 frames (was 8). Check `[chars]` handovers (0.6.29: 119 per 600 frames with 542 nearby) and still-camera pops in crowds. 0.6.29 = fix for the owner's probed ground-shadow blinking (regression from 0.6.27): giant phantoms get mask 0x80 (sun rays 0x83 keep them; GI, reflections and lamps skip them), and the detector counts a hit group 3 object at most once per frame. Check still-camera sun pops in the lower area near (-710, 1690, -160). 0.6.28 = leaf colours learned from the screen per vegetation material (ShadeHit). 0.6.27 = material solid verdict latched at entry + phantom detector covers giant blocks. 0.6.27 = material solid verdict latched at entry (no batch glass/solid switches) + phantom detector covers giant blocks (hit group 3) in mode 2. 0.6.26 = scale hold. 0.6.26 = scale hold in BuildInstances (records whose scale reads 0 for a frame keep the last scale, up to 8 frames, same place). Check still-camera VANISHED pops and 'bad record' lines in the soak. 0.6.25 = foliage flicker fix: sun shadow temporal filter (`fSunShadowTemporal` 0.2) and a 3x3 history search in GiTemporal/ReflTemporal. Check distant trees in sun, still-camera soak pops, ghosting behind moving shadows, smearing on trees. Owner on 0.6.24: one of the probed flickers was fixed (the seam). 0.6.24 = sun contact shadow skips sibling parts (same object-to-world as the pixel's instance). Owner: 0.6.23 panel is better, leave it. 0.6.23 = specular AA in LoadSurface (normal spread of 4 neighbours widens roughness); owner's oval panel still sparkled on 0.6.22. Check it turns into a smooth glow while sharp mirrors stay sharp. 0.6.22 = firefly clamp + half history for mixed-raw polished reflections (ReflTemporal); check the owner's oval panel and glossy floors for sparkle, smear and lag. 0.6.21 confirmed in game: far probes depth = RT hit within 0.1%. 0.6.21 = the 0..0.99 depth correction (`WorldDepth()` in RtReflectDebug.hlsl: depth < 0.99 -> depth/0.99, first person kept) in reflections, GI, GI capture, lamps + lamp tile bounds, RR guides and RtProbe; NOT in the glass/water passes (margins tuned with the offset). Check: probes far away should now show depth = RT hit; distant lamp/GI speckle; soak CHURN for glass; leaks at contact points. 0.6.20 = sun pass falls back to the scene table's PerScene copy (table slot 34) when the shadow pass binds none (116/600 frames skipped in New Atlantis on 0.6.19). `[depth]` confirmed: world viewport 0..0.99, first person 0.99..1 -> 0.6.19's factor is exact; next is the same correction for GI/lamps/reflections (careful: glass standoff/decal scores compare RT hits to depth). Owner's 'noisy' polished panel (inst 28991, material 548, rough 0.06, reflecting an orange screen) looks like the material's dimpled normal map; waiting on whether it crawls. 0.6.19 = sun ray and contact-shadow start = cam + posRel x `fRTDepthScale` (0.99): every probe shows the depth point ~1% beyond our RT copy (fit 1/z_rt = 1.0105/z_depth, offset ~0), so distant sun rays started inside their own copy; owner probed a shimmer at 83 m with the sun at 2.8 deg. Check the `[depth]` log lines (viewport depth ranges != 0..1) to confirm the 0..0.99 theory, then extend the correction to GI/lamps/reflections (a patched PerScene row 15 would do all passes; needs a GPU copy per pass). 0.6.18 = the decal route can no longer flip a solid glass record for one frame (0.6.17 soak: ~400 one-frame 0x03 <-> 0x02 flips with a still camera, material 117 records 703/733, behind most pops). Compare the soak CHURN and still-camera LPOP/RPOP/GIPOP counts (0.6.17: 91/81/96 pops, 84/71/82 still camera). 0.6.17 = two shadow rays for a dominant lamp (>= 35% of a pixel's lamp light) + glass panels that flip twice stay solid. 0.6.16 in game (01:12-01:16): churn down from 5-8k to 75-238 per 5 s; owner probed two flickers: one lamp (53-58 of ~70) in a soft-shadow edge, single random ray -> 0.48/0.013 per frame. 0.6.16 = flicker fix: mixed glass materials (owner saw lots of flicker on 0.6.13; the soak showed 5-8k glass <-> drawn-solid mask flips per 5 s). After the run, compare the soak CHURN counts. Rule from the owner: after every run, read the whole log and fix what it shows (AGENTS.md). 0.6.15 = GI ray cap 16x exposure white while ReSTIR GI runs (`fGIRestirMaxBright`); 0.6.14 not played yet, so Ctrl+Numpad 1 compares ReSTIR + 16-frame history + 16x cap against the old GI. Check: more bounce from screens, panels and sunlit patches; no flicker spots or drifting blobs. 0.6.14 = GI history 16 frames while ReSTIR GI is on (`iGIRestirHistoryFrames`); compare reaction speed with Ctrl+Numpad 1. 0.6.13 in game: clean, GI 3.9-4.3 ms, but no visible difference (48-frame history + resolve blur hid it). 0.6.13 = ReSTIR GI (P2; `bGIRestir`, Ctrl+Numpad 1): check noise, blotches, leaks, lag, `PERF GI`. Owner confirmed 0.6.12 screens as lights: visible with Ctrl+Alt+Numpad 7 in a few places, looks good. 0.6.12 = screens as lights fix: owner saw no difference with Ctrl+Alt+Numpad 7 on 0.6.11; the list was a random 256 of up to 688 and the E cap came after the RIS weight. 0.6.11 = screens and glowing signs as lights (`bScreenLights`, Ctrl+Alt+Numpad 7; needs RT lamps); check Neon at night, cockpits, monitors, the `[gicache]` "screens and signs lighting the scene" count, and `PERF RT lamps`. 0.6.10 = key cleanup (22 old keys removed, see CHANGELOG; key map at the top of the ini). 0.6.9 = the Ctrl+Alt+Numpad 1/5 toggles empty the cache (epoch) so comparisons are fair; owner saw no difference on 0.6.8 because learned entries outlived the toggle (~600 frames). 0.6.8 in game: cache answered 98% after settling. 0.6.8 = 0.7.0 step 1b, the light cache learns off screen (`bGICacheOffscreen`, Ctrl+Alt+Numpad 5); check interiors for leaks and the `[gicache]` answer rate vs 0.6.6 (27-56%). 0.6.7 = `[gicache]` log fix (32-bit counter wraps showed up as >100%). Owner confirmed on 0.6.6: reflections back, everything looks fine, no visible difference with Ctrl+Alt+Numpad 1 or 3; the log showed the cache answering 30-50% of off-screen GI and reflection hits, and both toggles firing. 0.6.6 = fix: 0.6.5's root 20 took the shared root signature to 66 DWORDs, so it failed to create and every RT pass was skipped (owner: "reflections are gone"); three root constants are now packed into one (back to 64). 0.6.5 = reflections read the GI bounce cache (`bReflectionLightCache`), `[gicache]` log counters, and the lamp shadow terminator fix (`bRTShadowTerminatorFix`, Ctrl+Alt+Numpad 3). Owner said some decals were fixed by 0.6.4 and will probe the rest. 0.6.4 = decal fix: see-through-flagged decals a few cm in front of a wall no longer become drawn-solid (they cast lamp shadows); owner to recheck the striped decal walls. 0.6.3 = 0.7.0 step 2, the GI bounce cache (`bGILightCache`); Ctrl+Alt+Numpad 1 compares old and new GI. 0.6.1 = 0.7.0 step 1, GI sky light (`bGISkyLight`, Ctrl+Alt+Numpad 1); owner to compare outdoors by day and indoors near windows. 0.6.0 = every lamp shadowed (owner moved to 0.6.0 before the Ultra speed check). Still to check: `PERF RT lamps` on Ultra with Ctrl+Alt+Numpad 2, Neon, grate rooms, flashlight. Next phase: 0.7.0, richer bounce light. The exploding shadow is still PARKED (OPEN ISSUES item 0).
- **What Codex found:** on 0.5.266 the dark and lit probes at 00:28:48 and 00:28:49 both hit rock instance 63234 (`0xf702`). The dark sample's live flashlight ray hit that same instance at 0.051 m in the alpha-tested pass, dropping the light weight to zero. The lit sample was clear with weight 1. The old centre-ray probe missed this because it only checks alpha-tested hits near the lamp.
- **What changed:** 0.5.267 skips alpha-tested hits on the receiving world instance within 10 cm of the flashlight ray start. The fix is in `LampTailBlocked` and `DlShade` in `shaders/RtReflectDebug.hlsl`. The 0.5.266 `live flashlight shadow` diagnostic remains available in Numpad . probes.
- **First owner test:** relaunch through MO2, return to the same rock with RT lamps and the flashlight on, and check that the dark patches clear and nearby grates and separate objects still cast shadows. If a patch remains, take a Numpad . probe inside it and read `live flashlight shadow` in `Starlight.log`. The visible-water regression check is still open and is separate from the rock test.

## What this is

Starlight is an SFSE plugin that ray-traces sun shadows, reflections, thin glass, lamps and GI in Starfield 1.16.244, with DLSS Ray Reconstruction. It builds its own BLAS/TLAS from the game's GPU geometry and writes its results into the game's render targets.

- How it works: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
- The game's internals: [docs/RT_FINDINGS.md](docs/RT_FINDINGS.md).
- The roadmap: [docs/PLAN.md](docs/PLAN.md).

## How work is done

- **The owner tests in game** and reports with screenshots, probes (Numpad . writes to the log) and screen recordings in `%USERPROFILE%\Videos\Screen Recordings\`.
- **The developer** (usually an AI assistant) reads the log, diagnoses, changes code, bumps the version, builds and installs the DLL. Then the owner tests again.
- **One change, one version:** every behaviour change gets a new `0.5.C`, with a CHANGELOG entry that says what to check in game.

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
| Install target (MO2 mod) | `C:\GTS\mods\Starfield RT (Dev)\SFSE\Plugins\` (DLL + ini); the esm sits at the mod root |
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
Copy-Item build\windows\x64\release\Starlight.dll "C:\GTS\mods\Starfield RT (Dev)\SFSE\Plugins\"
Copy-Item dist\Starlight.ini "C:\GTS\mods\Starfield RT (Dev)\SFSE\Plugins\"   # only if the ini changed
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

## Current state (0.6.115)

Steam/fog shadows default on. Next: read their PERF lines; sun shafts in fog remain.

## Current state (0.6.114)

**Owner test (23:04): "it all looked fine".** All four steam levels and fog logged "applied", no errors or crash.
Open: cost not measured (no timer on these passes); default is still off (asked the owner).

0.6.113 result: steam and fog both turned green. 0.6.114 traces them; never run yet. World position per puff =
particle(+0) + emitter(+0), then the emitter's quaternion/scale/translation if flag 512; the red view checks it.

## Current state (0.6.113)

Steam = particles, lit by compute passes ParticleComputeLightingLevel0-3 (shader `ParticleLighting` variants 2/4/6/8 in
Shaders.ba2; 8x8 or 16x16 groups; writes a 2D light texture at u0,space4; lamp ranges = the 48 B struct). If green
shows on the steam: trace RT visibility per texel there (needs the texel -> world position math from that shader).
If not: the sheet is a LayeredEffect mesh lit in its pixel shader (OIT transparency table 4).

## Current state (0.6.112)

0.6.111: lamps out of the fog = no visible change in Neon (log: "game lamps taken out of the fog"). Green paint test
decides: green visible = volume is on screen, lamps just add little there; no green = wrong volume or not applied
(look at NearTemporalFiltering/Integrate/Apply inputs).

## Current state (0.6.111)

0.6.110 fog shadows ran but the owner saw no difference (toggled for 1-2 s only). Testing with the game lamps removed
from the fog whether lamp light is visible in it at all. If it is: strengthen the shadows (or empty-and-readd).
If not: lamps are not the fog's visible light there; move on to sun shafts.

## Current state (0.6.110)

Fog lamp shadows written from the 0.6.109 reading; never run yet. Next: owner A/B, cost, then sun shafts (cascades
are emptied by RT sun shadows, so fog gets unshadowed sun; needs its own sun ray per cell or kept cascades).

## Current state (0.6.109)

Owner asked for detail-swap shadows (measured: not worth building, see CHANGELOG) and fog/light shafts (started).
Fog shader: extracted by name from `Starfield - Shaders.ba2` (variant 86) to `analysis/shaders/VolProcessLights86.txt`.
Froxel position: u,v = (xy+0.5)/size, w = (z+jitter)/depth; viewZ = c1.y + (c1.z-c1.y)*w^c1.x; depth =
(c2.x*c1.w/viewZ - c1.w)/(c2.x - c1.w); camera-relative pos from PerScene rows 13-16 (c = the 80-byte CB). Output u0
(256x192x96 RGBA16F), followed by the game's own temporal filter. Next: from the `[fog]` log, write a pass that
scales u0 by the RT-visible share of lamp light. Sun shafts need a separate answer (cascades are emptied).

## Current state (0.6.108)

**Update:** owner: "working!" (advert reflections). 22:31 run clean; load hang not seen since 0.6.106 (3 sessions).
Open from this run: lamp pop/flicker tiles at the Neon advert spot, GI 18.5 ms and lamps 6.9 ms there.

Probes 22:29: the advert is family 0 (not a video screen), black metal under its picture; the floor pink is the game's
spot lamp 0x6a310018 beside the sign. Floor probe rays hit the stand, not the picture. Unverified: that the picture is
already in the captured image. If still black, check which pass draws the picture.

## Current state (0.6.107)

**Update:** owner: reflection still not changing. The 0.6.107 change is a no-op with `bSmokeInReflections=1` (remove it
with the next shader edit). Waiting for two Numpad . probes: on the advert and on its floor reflection.

0.6.106 loaded and survived alt-tab (one session; the load hang is not proven fixed). Owner: a Neon advert's floor
reflection did not change with it; 0.6.107 reads the picture from the view. If still static, probe the advert: it may
not be family 7.

## Current state (0.6.106)

0.6.105 hung on load too (22:16:44); breadcrumb: "SFRT reflection trace #1". Screen code moved out of the reflection and
GI shaders; empty-scene hold undone. If it still hangs in the reflection trace, the screen code was a coincidence:
compare with 0.6.101 changes (fill lamps in `DlLoad`), quality Insane, and the save used. The owner is also trying a
different save.

**Timing (Windows System log, nvlddmkm event 153):** driver resets at 22:05:48, 22:11:08, 22:16:38, 22:18:03, each ~2 s
after the RT passes started or restarted with new buffers (46.7, 06.3, 36.2, 01.9). The plugin only noticed ~6 s later, so
ignore the "7 s freeze" idea. The 22:18 one was on an alt-tab, after the save had loaded and played. All DRED stops in
the two with a breadcrumb: reflection trace. No runs up to 0.6.100 hung. If 0.6.106 hangs: set iGameFillLamps=0 (the
only other default changed since 0.6.100) and press Ctrl+Numpad + (screens off); if it still hangs, neither is it.

## Current state (0.6.105)

Load hang on 0.6.102 (22:05) and 0.6.104 (22:11), none on 0.6.103 (22:07). 0.6.104 hung with screen learning off.
Both: DRED stopped at a plugin dispatch (marker then dispatch), no page fault, first frames of the RT passes, empty
ray scene. DRED printed no marker text, so the pass is unknown. No TdrDelay set on this PC, yet 7 s passed between
frame 61 and 62, so which of the two frames hung is not certain. 0.6.105 holds the passes on an empty scene and adds
its own breadcrumb. If it hangs again: read "last plugin pass the GPU reached".

## Current state (0.6.104)

The save loads without the screen learning. It is back as an opt-in test (Ctrl+Numpad +) with a 10 s delay after loads.

## Current state (0.6.103)

0.6.102 hung the GPU on save load (log 22:05:54, DRED: dispatch unfinished, VRAM 21%, Insane quality). Screen camera
learning is off; waiting to see whether the same save loads. If it hangs again, look at 0.6.101 (fill-lamp default)
and OPEN ISSUES 8.

## Current state (0.6.102)

Owner picked animated screens next. 0.6.102 learns video screens from the camera view; waiting for a check.
Yellow windows are still open.

## Current state (0.6.101)

Owner chose "spot lamps stay" as the default. Waiting to hear of rooms that got too dark.

## Current state (0.6.100)

Fill-lamp switch took out real fixtures; now three settings. Waiting for the owner to compare and pick defaults.

## Current state (0.6.99)

Two "turn the game lights off" test switches added (game ambient, fill lamps). Waiting for the owner to compare
and pick a look.

## Current state (0.6.98)

0.6.98 played 21:43-21:45: leak gone (VRAM 48-50%), no warnings or errors. Owner saw no difference with Numpad * / + -
(held 1-4 s each, too short for PERF numbers) and will retest at a better spot. Asked whether the game's lights can be
turned off yet.

0.6.96's window fix leaked video memory (580 copies, 168% of budget, ~130 ms frames) and is removed. Yellow windows
are open again. A retry must handle several cascade textures (find out how many, and whether the game reuses them
for other things) with a fixed number of copies. 0.6.97 features still await a healthy run.

## Current state (0.6.97)

Owner asked for all planned features. 0.6.97 adds P14, P10, P11 and a P12 timing switch; waiting for a check, along
with 0.6.96's window fix. Not done: P6 and P1 extras (next), P13 and P5 (advised against, see OPEN ISSUES),
P7/P9 (after beta / 1.0), P8 (blocked).

## Current state (0.6.96)

Alt+Numpad 3 confirmed the cause of the yellow windows. 0.6.96 keeps the game sun shadow maps for the
see-through passes only (mode 4). Waiting for a check. Next: planned features (owner asked).

## Current state (0.6.95)

Yellow windows traced to the emptied sun cascades (forward passes read them). Alt+Numpad 3 test key; waiting
for the owner to try it at the seaweed farm window.

## Current state (0.6.94)

Owner: pond reflects (0.6.93 confirmed); windows still yellow. Probes: pane 2 m, sunlit ground 165 m behind, so not
water. 0.6.94: GI keeps the game's value behind window panes. Waiting for a check.

## Current state (0.6.93)

0.6.92 dungeon fix confirmed by the log. Owner: an underwater window into a pond was yellow (GI sky light learned
through the water) and the pond did not reflect (its surface, family 6 material 7, was filed as a stand-in). Both
fixed in 0.6.93, waiting for a check.

## Current state (0.6.92)

Owner: fire looks good (0.6.91 confirmed). 0.6.91 log: dungeon streaming bursts were taken for loads and paused
RT for 5-11 s, 14 times in 4 min; 0.6.92 requires a real load signal. Otherwise clean.

## Current state (0.6.91)

0.6.90 confirmed in game (lamp compile 3.0 s, lamp pass unchanged). Owner: braziers should flicker more; their
lamps failed the fire colour test (8.8% blue). 0.6.91 widens it and strengthens and desyncs the flicker.

## Current state (0.6.90)

Lamp shader compile 64.6 s -> 3.5 s (unrolled loop of shadow traces made a real loop). Waiting for the PERF
lamps number in game.

## Current state (0.6.89)

0.6.88 run: parallel compile changed nothing (lamps 56.4 s, the rest < 0.5 s); the warm-up note fired on the main
menu (hidden). 0.6.89: lamps compile apart, everything else starts at once; note only in a cell. Open: shorten the
lamp shader's compile.

## Current state (0.6.88)

Owner picked "faster first start, then sign spill". Pipelines now compile in parallel with an on-screen
warm-up note; near signs always take part in the per-pixel emitter pick (stronger, steadier coloured spill).
Check: the "slowest:" pipeline line and total time in the log, and spill next to signs (Jemison kiosk).

## Current state (0.6.87)

New quality level Insane (5): every range and count maxed plus full-resolution GI; the dev ini runs it. Ultra is back
to its 0.6.85 values (tester zip). First run (2026-12-09 00:03-00:07): works, no errors, 0 frames without RT lighting;
GI 22 ms, frame 31-42 ms rendered (24-32 fps); 256 character slots full (up to 1246 nearby); the copy guard hid up to
5849 exploded copy-frames (26 copies banned) after the second load; VRAM 80%; pipelines took 55 s to build on that
first start. Owner: Insane "looked better" (CONFIRMED, keep it). Details in OPEN ISSUES "PERFORMANCE".

## Current state (0.6.86)

Ultra maxed out: 256 characters within 100 m, 10 km reflection/scene/sun reach, objects down to ~1 px, GI 4 rays,
8 full lamp shadow rays, 128 glow lights within 200 m. Waiting for a run (frame time and character shadows).

## Current state (0.6.85)

Glow lights (screens, signs) reach 200 m on Ultra (was 60 m everywhere). Water softness from 0.6.84 still waiting for a look.

## Current state (0.6.84)

RT water on pools works (reflections, lily pads clean); softness tuned to the owner's taste. Waiting for a look.

## Current state (0.6.83)

RT water: 25% softer; floating objects (lily pads) excluded by a solid ray above the water. Waiting for a look.

## Current state (0.6.82)

RT water works on pools (0.6.81 confirmed). Sharper (own blur) and lily pads on top: waiting for a look.

## Current state (0.6.81)

RT water: pools and fountains (family 6 material 5) are now water. Waiting for the owner's look at New Atlantis.

## Current state (0.6.80)

RT water: the probe now lists the water layer. Waiting for New Atlantis water probes.

## Current state (0.6.79)

Robot fights: random-data "cloud" copies are left out even when they look like a banner. The exploding-shadow issue
is ON HOLD (owner, 2026-12-08): 0.6.79 is much better by the numbers but the owner still sees some; next step is
Alt+Numpad 6 and Ctrl+Alt+Numpad 2 during a fight plus a recording (see OPEN ISSUES). The owner is testing other areas.

## Current state (0.6.78)

Robot fights: caught broken copies stay out 5 s, or until the next load after 4 catches. Waiting for a fight.

## Current state (0.6.77)

Robot fights: copies reaching 2.5 m below their feet are left out. Waiting for a fight.

## Current state (0.6.76)

Fight shadows: the character copy guard forgets everything on a load and no longer exempts broken parts as "banners".
Waiting for fights after several loads.

## Current state (0.6.75)

Every lamp placed in the level gets RT shadows (0.6.74, kept: owner saw little difference, nothing went dark); fight
effect lights don't (0.6.75). Waiting for a robot fight check.

## Current state (0.6.74)

Every lamp gets RT shadows on screen (Ctrl+Numpad 2 to compare). Waiting for the owner's look at lamp-heavy rooms.

## Current state (0.6.73)

P18: plants cast shadows from lamps the game leaves unshadowed. Waiting for the owner's look at the planter ferns.

## Current state (0.6.72)

Planter wall patch fix (glass-tagged wall pieces now count as the pixel's own object). Fern: waiting for an F8 comparison.

## Current state (0.6.71)

Vine fix (cutout back faces no longer skipped by the distance-scaled self-gap) and the contact-ray blocker in probes.
Next: the owner checks the vines from far back and probes a dark wall patch; the contact blocker names the cause.

## Current state (0.6.70)

The probe now traces what the sun pass traces (`SunTrace.hlsli`). Investigating two shadow bugs on the New Atlantis
spaceport planter wall: patches drawn by the RT sun pass that the old probe could not see, and vine shadows that vanish
with distance (phantom detector is mode 2, so it does not remove vines). Waiting for probes with the new lines.

## Current state (0.6.69)

- See "Start here": probe position fix.

## Current state (0.6.68)

- See "Start here": report lines for beta logs.

## Current state (0.6.67)

- See "Start here": beta setup.

## Current state (0.6.66)

- See "Start here": CJ's room blocker fix, reset on Ctrl+F8.

## Current state (0.6.65)

- See "Start here": RT scene reset after loads and on a key.

## Current state (0.6.64)

- See "Start here": one-bone objects get the stretched-triangle tests again.

## Current state (0.6.63)

- See "Start here": stronger default reflections and a Less choice.

## Current state (0.6.62)

- See "Start here": Reflection Amount menu option.

## Current state (0.6.61)

- See "Start here": stronger, brighter firelight.

## Current state (0.6.60)

- See "Start here": firelight flickers.

## Current state (0.6.59)

- See "Start here": box lamps shine through the roof around them.

## Current state (0.6.58)

- See "Start here": self-lit screens keep the game's reflection and GI.

## Current state (0.6.57)

- See "Start here": mirror-surface lamp highlights faded; still-view glass reflection averaging.

## Current state (0.6.56)

- See "Start here": the stretched-triangle guard skips big few-bone props (flag banners).

## Current state (0.6.55)

- See "Start here": RT pipelines start building at the main menu.

## Current state (0.6.54)

- See "Start here": single-arm pole, fixture size limit 12 m and probe prints the fixture test inputs.

## Current state (0.6.53)

- See "Start here": RT pipelines built off the render thread (fixes the freeze at load).

## Current state (0.6.52)

- See "Start here": single-arm pole fix and the 0.6.48-0.6.51 rollback.

## Current state (0.6.47)

- **Paired pole probes (23:21):** ground patch at 23:21:19 hit pavement 28454. Its dominant spot's centre ray hit 26941 (material 71) and the alpha stretch hit 26951 (material 569) about 1.70 m from the lamp; housing test negative. Aiming at the illuminated fixture at 23:21:23 hit 26951 itself (18 triangles, texture 20). Both blockers have the same placement, so the lamp diagnostic is hitting two parts of the fixture. The owner reports the rectangle stayed during the Numpad 2 comparison; the paired capture itself logged no switch and had RT lamps and RT sun shadows on. Verify the remaining rectangle with all RT off (F8), then isolate sun versus lamps only if F8 clears it. The pavement sample's sun probe also hits instance 13815 at 11.66 m; this is a separate occluder, not yet evidence that RT sun draws the rectangle.
- **23:19–23:21 soak:** 12 sun pops / 3 flickers; reflections 10/8, GI 31/16, lamps 16/10. The journal still reports bad-record churn, plus two scene-build skips and two hitches. Near the probes: roughly 27–29 rendered fps, reflections 5.5–6.5 ms, GI 4.6–5.6 ms and lamps 5.0–5.8 ms. No warnings/errors or unavailable pipeline in the game log.
- Light pole: see "Start here". The 0.6.45/0.6.46 housing test (`LampInsideObject`) stays; it didn't apply to these poles but covers lamps that really sit inside their fixture.
- **Late 0.6.47 run (23:13–23:17, New Atlantis):** owner confirmed the two-sided pole is fixed, but a separate one-sided pole near The Viewport still shows one rectangle. Probe 23:16:04 hit pavement (instance 38500). The dominant spot #17 (flags `0x6a310011`, 6.07 m away, near offset 0.97 m) gave almost all of the predicted light, but the live lamp pass added almost none. The probe's centre ray hit 37308 (material 288) at 4.11 m; its alpha stretch found 37312 about 1.65 m from the lamp and the housing test rejected it. The centre ray does not match the live soft ray's opaque-only traversal, and neither blocker is confirmed as a part of the pole. The displayed stretch end is also wrong: `LogLampDump` uses `g(3)` (falloff k) instead of `g(4)` (near offset). The cap in `DlAtten` gives a probe end of about 4.71 m here, not the logged 5.77 m. First compare Numpad 2 at this exact patch; if it clears, capture live per-lamp visibility and identify both blockers before changing the cap or housing rule.
- **Rest of that run:** no warning/error or unavailable pipeline. Soak logged 210 sun pops / 32 flickers; the light watcher logged 279/89 reflection pops/flickers, 317/62 GI, and 93/38 lamps. Bad-record churn persists, especially materials 421 and 588 during mesh swaps. There were 38 hitch reports and two scene-build skips; around the probe, several 55–58 ms frames included 26.7–27.7 ms of scene CPU work. Late plaza samples were about 24–26 rendered fps, with reflections 6.9 ms, GI 5.9 ms, lamps 6.4–6.5 ms, and peak VRAM 8.3 GB. Keep split rejection reasons as a follow-up so the journal can distinguish the remaining dropouts.

## Current state (0.6.46)

- See "Start here" (light pole, second try, with probe output for the next step). Files: `LampTailBlocked` / `LampTailQuery` / `LampInsideObject` in `shaders/RtReflectDebug.hlsl`, probe print in `src/Reflections.cpp` `LogLampDump`.

## Current state (0.6.45)

- **Light pole solved:** owner screenshot (22:41, night): dark rectangles on the ground at both sides of a T-head light pole; Numpad 3 did nothing, Numpad 2 removed them. `[lamps]` probe: spot lamps #57 / #72 (6.1-6.2 m) "near-lamp stretch BLOCKED by an alpha-tested surface". The pole (material 1240) is alpha-tested and the lamps sit inside its arms, so the tail ray (alpha-tested only, to 0.3 m from the lamp) hit the arm. Fix: housing test (see Ready to test). Only the on-screen lamp pass and the probe use it; `LocalLights` (reflection/GI hits) has its own tail check and doesn't yet.

## Current state (0.6.44)

- **0.6.43 run (22:29-22:33, New Atlantis by a light pole, keys tested, GI and later reflections switched off for the probes):** no warnings or errors. GI 5.3 ms (0.6.41's cuts work), reflections 5.6-6.1, lamps 1.8-5.2, sun rays 1.9-2.7. Soak: 198 POP; 49 were "bad record" leave/rejoin during detail swaps (record 35677/35686, family 0 material 1044/224, mesh 13672 -> 20652 -> 13672, out 3 frames: 13 tiles VANISHED); family 3 material 3 trees ~40 m away rejoining "(was out: bad record)" in batches. **Fix:** `usesEntry1` in BuildInstances validity; scale hold `!(s > 0)`. Not certain which field was bad (the journal doesn't say); if "bad record" pops stay, log s / qq / mesh for the leaving record.
- **Light pole probes:** pole = inst 34474 (family 0, material 1240, mesh 14624, 36 tris, alpha-tested tex 19 threshold 0.333) + part 34467 (652 tris) at (-778.0, 1709.9, -159.6). Sun rays from the pole hit its own triangle at 0.00 m (front face) or the sibling at 0.02 m; ground probes are sun-blocked by a 64 m material 1001 structure ~45 m toward the sun (behind the camera, plausible). `[charshadow]`: the pole lamp (spot, 4.6 m ahead and 4 m up of the camera) blocked by characters at their feet ~1 m from the pixel, ~1-2 M pixel-lamps/s. Player copies 50536/50571 were COLLAPSED (0.29 / 0.06 m, guard had no learned box). Waiting on what "weird" looked like.

## Current state (0.6.43)

- **Keys (owner request):** Numpad 0-5 = reflections, GI, RT lamps, sun, thin glass, Ray Reconstruction, each a plain on/off. Numpad 1 no longer cycles (`SetGiModeRaw` 0/1; debug mode 2 on Ctrl+Numpad 5); Numpad 4 no longer cycles (`SetThinGlassMode` 0/1; mode 2 on Ctrl+Numpad 4); Numpad 5 (`iLocalLightKey`) = `ToggleRrPaused`, Ctrl+Alt still the off-screen cache. Keys don't change the menu globals. Overlay rows updated.

## Current state (0.6.42)

- **Per-effect On/Off (owner request: "just on and off", no per-effect quality).** `tools/make_options_esm.py` adds a GPOF + GLOB per effect (ids 0x01000810-0x0100081B, HEDR next id 0x01000820, 18 records); `SFRT_OptionsQuest.psc` syncs them; the pex was recompiled with the CK compiler (base sources come from `Tools\ContentResources.zip` > `Scripts/Source`, extract them anywhere and pass that folder to `-i` and `-f`).
- **Plugin:** `LookupGameOptionsMainThread` also finds the six globals (logged, "missing" with an older esm). `PollGameOptions` acts on a change only (first read: only Off does something, so the ini wins until the menu says otherwise). With RT on, `SetMenuEffect` sets the effect (reflections 5/0, GI 1/0, lamps 1/0, sun -1 = the quality's mode / 0, thin glass 1/0 plus the three glass tweaks, RR paused). With RT off (menu or F8), the change goes into `g_masterSaved`. `ApplyMenuEffectOffs` runs after `ApplyQuality` and after the F8 restore, so Off effects stay off.
- **To check in game:** each switch, a save/load with some Off, Ray Tracing Off/On and F8 with some Off. Also still to play: 0.6.41 (GI performance).

## Current state (0.6.41)

- **0.6.40 run (22:07-22:13, New Atlantis, no probes, F8 comparisons):** no warnings or errors. Sun shadow rays 1.1-2.7 ms (was 5.8-7.1), plugin GPU average 19.6 ms (was 26.2), rendered fps median 30.4 (was 25). Busy plaza: frame 37-42 ms vs 14-17 ms with F8; GI 7.2-8.5, lamps 5.3-6.3, reflections 3.7-6.2. Soak: 2904 pops / 898 flickers (more watched time in crowds), most with scene changes nearby.
  - **Record 53213** (family 12, material 103, mesh 18457, 0.8 m from the camera): size 176 m-9.8 km changing every frame; joined/left ("too big") every 50-100 ms, 28 changes (and 42541, 23). Same pattern as 62660 (material 185) in the 0.6.37 run. **Fix:** family 12, origin < 1.5 m from the camera, k x sqrt(3) > 30 m: left out (why 4).
  - **Family 6 material 3** (mesh 565, 4 tris, ~100 m): 43 IN FRONT sweep samples despite 0.6.39's phantom route (probably partly lies on the ground, so visible samples clear it). **Fix:** family 6 = effect (mask 0x04).
  - **Records 50580-50585** (material 998, player gear in third person): the 0.6.39 hysteresis works (tag dropped at 3.6-3.7 m); changes now seconds apart.
- **0.6.41 performance part 2:** `g_llShadowCap = 1` at the top of `GiTrace` (covers its hits and `GiCacheLearnOffscreen`); `kGiRays` Ultra 4 -> 3. Lamps (DlShade, 4.3 ms average) and reflections not touched further.

## Current state (0.6.40)

- **0.6.40: performance pass, part 1** (owner asked for a performance pass after the 0.6.37 plaza run: 23 fps RT vs 56 F8 off; plugin GPU ~26 ms).
  - **Sun (`RtSunShadow.hlsl`, soft path):** with `rays >= 4`, two rays to the disc rim (r = 0.9 x SunTanRadius, phi = IGN x 2pi and + pi). Agree: lit = rays or blockers = rays with the mean of the two hit distances (for the PCSS filter). Disagree: the full Vogel set as before (rays + 2 traced in penumbras). Ultra was 8 rays at full resolution on every pixel.
  - **Reflections (`TraceGlossy`):** `g_llShadowCap` = 0 when `sf.rough >= 0.3`, else 4; `LocalLights` takes `min(bits 9-12, cap)`. Sun shadow at hits unchanged. GI and glass callers keep the default 4 (static initialiser).
  - **Not touched:** GI (6.9 ms: 4 rays per 2x2 cell, each hit a sun ray + up to 2 lamp shadow rays x 3 tries, + off-screen learning + ReSTIR visibility) and lamps (5.3 ms). Candidates for part 2: GI lamp shadow rays 2 -> 1 at hits, GI rays on Ultra 4 -> 3 with ReSTIR on, rough-surface reflection rays at a lower rate.
  - **Risk:** thin far blockers that fit between the two rim rays (~0.27 deg apart) now miss entirely instead of giving a faint partial shadow.

## Current state (0.6.39)

- **Run on 0.6.37 (21:51-21:57, New Atlantis plaza, third person part of the time, F8 comparisons, no probes):** no warnings or errors. Soak: 1783 pops / 486 flickers in ~6 min, mostly single tiles with ~100 characters changing nearby.
  - **Record 58188** (family 0, material 555, mesh 13770, ~28 m, 55-60 m away): mask 0x10 <-> 0x03 every 0.1-0.2 s, 15 changes. Cause: 0.6.37 made glass-tagged records phantom-eligible; the non-hit-group-3 counter path (+1/-2 per sample) crosses 16 and 0 within one frame for big objects. **Fix:** the stamped once-per-frame path (0.6.29) now runs for every object (`if (true)`; the old per-sample path below it is dead code).
  - **Records 52813-52822** (material 1645, "~3.5 m", always 3.0-3.1 m from the camera at z -1.6): hit group 0 <-> 1, 104 changes (the 0.5.241 player-part rule at 3.0 m). **Fix:** LodPrev +20 bit 15 = tagged last frame; the reach is 3.6 m while set. Bit 15 survives the other +20 writers (masks 0xFF03, 0xFFFFFF03, 0xFFFFE0FC, OR).
  - **Family 6:** every soak sighting is a never-drawn stand-in (material 5: 2 tris ~27 m, 201 IN FRONT sweep samples, 3 sun pops; material 4: 4 tris ~98 m; Cydonia >150 m). **Fix:** phantom mode 2 covers `fam6`.
  - **Performance:** 23 fps rendered (frame 43 ms) vs 56 fps with F8 (18 ms). Plugin GPU ~26 ms: sun 5.8, GI 6.9, lamps 5.3, reflections 4.9, TLAS 1.6, guides 0.8, glass 0.7. CPU 8.4 ms (scene 4.5, glass 1.5, soak 1.9). 343 characters beyond the 128 slots. Hitches: two 1-2 s frames at 0:04:21 (plugin CPU only 5-8 ms: the game), several ~30 ms scene CPU frames (BLAS/journal).
  - **Not changed:** player copies 52801/52771 COLLAPSED at 0.5 m in first person (hidden anyway); record 62660 (family 12, material 185, 0.8 m from the camera) with absurd bounds (30 m-3.3 km) joining/leaving.

## Current state (0.6.38)

- **Owner decision (2026-12-05):** no fixed beta version (was 0.8.0). The beta ships when the owner feels it is ready; until then, get as much done as possible. AGENTS.md, PLAN.md, README and OPEN ISSUES updated.
- **0.6.38: P3 light-cache quality + moving-object sticky kind.** No in-game run since 0.6.37.
  - **Coverage blend:** `GiCacheLookupSmooth` returns `saturate(wsum)` (0 below 0.02); ShadeHit `light = lerp(light, cached, cov)` (was replaced when wsum >= 0.05). Cell weight x `saturate((600 - age) / 200)`. A cell whose luminance is over 6x off the weighted mean of the others (when they weigh > 0.1) is dropped.
  - **Faster reaction:** `GiCacheWrite` caps the count at 4 when the new sample's luminance is over 2x the stored one (+0.01).
  - **Not done:** jittered lookups (the 0.6.33 bilinear blend already hides the grid; jitter would only add noise). P4 checked: GI rays are 100 m (`iGIRayLength`), no ring.
  - **Sticky kind on moving objects:** BuildInstances' scene-hold store reset LodPrev +20 whenever the place hash changed. Now kept when the mesh is the same. 0.6.36 soak: record 53043 (family 12, ~3.5 m, moving, materials 21/155/22/110/94) 0x01 <-> 0x04 40 times. Watch the soak for objects whose material verdict now sticks wrongly after moving.
  - **Soak 0.6.36 glass/solid changes:** 167, at most 3 per record: first verdicts settling, not oscillation. Record 52829 (material 1545, 3 m from the camera, moving with it) switches hit group 0 <-> 1 (the player-gear rule) in third person; left as is.

## Current state (0.6.37)

- **0.6.37: phantom detector covers glass-tagged objects.**
  - **Owner screenshots (21:45-21:47, New Atlantis):** a dark area on a polished floor, and a big angular shadow on the ground around the player.
  - **Probes:** primary ray hit instance 54271 (mesh 871, 152 tris, ~16 m, material 314) at 2.01 m with the surface at 3.37 m ("IN FRONT of the visible surface"); sun ray blocked by it 0.85-2.5 m up. Instance 52920 (mesh 14917, 370 tris, ~16 m, material 314) blocked the sun and lamp shadow rays and took the floor's reflection rays ("on screen but at another distance"). Both: SUSPECT, visible 0, blocking 30-40 grid samples. Material flags +108 0x13 (glass rule), LOD dword 0x40275180. G3: tagged, no glass coverage, standoff 1.00, rejected.
  - **Cause:** no OIT coverage anywhere gives coverage score 0, so the 0.5.126 rule marked them drawn solid (mask 0x03). The detector counted them, but `UsePhantomBits == 2` only applied the bit to family 12, terrain and hit group 3.
  - **Fix:** mode 2 also applies it to `glass` records (mask 0x10 while the bit is set). Plain glass (0x02) is not in the detector's mask 0x91, so real windows can't be marked; drawn-solid panels are met at the drawn depth (visible, -2).
  - **Alternative if this flickers:** require a low standoff score for the drawn-solid verdict (GlassScoreUpdate `s < 0.15 && ratio < 0.15` branch). Not done since sun rays hit plain glass (0x02) too.
  - **Rest of the log:** no warnings or errors. PERF reflections 1.4-5.1 ms (busy plaza; earlier versions 0.5-5.4 by place), GI 4.4, lamps 3.3. Soak: 36 FLICKER, 76 GIFLICK (many with records joining after "bad record").

## Current state (0.6.36)

- **0.6.36: off-screen hits held near the object's on-screen colour.**
  - **Owner on 0.6.35:** video Screen Recording 2026-12-05 213811: less blocky, but heavy flicker even with a still camera; the black "shadow" now only on the floor. Per-pixel std over 100 frames: one vertical strip on the copper wall (material 404, instance 36258), the reflection of the floor behind the player, with transient square blocks.
  - **Probes (21:37-21:39):** 4 wall probes, all hitting floor instance 35419 (material 29, albedo 0.032, rough 0.3) off screen: our shading exactly 0.000, used 0.000, game probe 0.3-3.1. Floor probes: its own reflection weight is only 0.05.
  - **Cause:** ShadeHit replaces the ambient with the light cache when a cell is found (`light = cached`). Dark cells give exactly 0 (sun blocked, lamps 0); missing/expired cells (600 frames, rewritten by GI) fall back to `probe * ProbeAmbient`, ~0.08, x8 correction = ~0.6. So black vs bright per cell, flipping with a still camera. 0.6.35 removed the probe floor that hid the black.
  - **Fix:** `LearnLevel` (in the on-screen learning block, next to `LearnGlow`) stores lerp(old, screen colour, 0.1) in the glow slot for objects that are not `GlowEligible` (GlowOf ignores those slots). Off-screen calibrated hits: luminance capped at 3x the level + 0.02/e, and floored at 0.5x the level.
  - **Not fixed at the root:** the found/not-found switch in ShadeHit also affects GI and uncalibrated hits. If flicker remains elsewhere, blend cache and ambient by how many cells were found instead of switching.
  - **Rest of the log:** no warnings or errors; soak 8 small blinks (1-3 tiles). PERF: RT lamps 3.04 ms, frame 27 ms.

## Current state (0.6.35)

- **0.6.35: no probe floor for calibrated objects.**
  - **Owner on 0.6.34:** blocky flicker still there, and "a shadow moving with the camera" on a copper wall (screenshot 21:29: a big dark jagged area on the wall).
  - **Probes (21:29):** wall instance 41318, material 407, rough 0.06-0.10, metal 1. Three reflection rays hit 41390 (material 894), 41280 (material 29) and 41353 (material 934) at 1-2.5 m, all "from THE SCREEN": used 0.03-0.06 HDR, our shading 0-0.18, game probe 0.95-2.0.
  - **Cause:** on-screen hits take the real (dark) screen colour; off-screen hits on the same objects were floored to the game's probe (`max(radiance, probe * metalFactor)`, 0.5.32), 30x brighter. The boundary moved with the camera and pixels on it flipped, hence the blocks.
  - **Fix:** `calibrated` = the instance's shade-cache correction was learned within 1800 frames. The cache's `.w` is now `1 + (Frame & 0xFFFF)` (was 1.0; readers still test `w > 0.5`). Calibrated hits skip the floor; the 2x cap still applies.
  - **If metals go black behind the player:** the correction ratio is clamped to 1/64..8, so an object our shading gets >8x too dark stays too dark; a softer floor (e.g. a fraction of the probe) would be next.
  - **Rest of the log:** no warnings or errors. Soak: 22 small "shadow blinked" tiles (1-5 tiles, 2-4 frames, mostly at the screen edges), consistent with the reflection edge.

## Current state (0.6.34)

- **0.6.34: smoothed game probe in `TraceGlossy`.**
  - **Owner on 0.6.33:** still squares (video Screen Recording 2026-12-05 212400: copper panels, instances 30630/30631, material 530, texture set 614, rough 0.055-0.07, metal 1).
  - **5 probes (21:23-21:24):** all hits were "OUR SHADING (off screen last frame)". In 3 of them, used HDR == game probe exactly (the 0.5.32 metal floor `max(radiance, probe * metalFactor)` won).
  - **Cause:** `sf.probe = GameSpec / (w * e)` per pixel. With the probe arrays blanked (`[cubes]`), GameSpec is mostly the game's low-resolution SSR: blocky.
  - **Fix:** `SmoothProbe(p, sf)`: centre x2 plus 8 taps at +-8 px, GDepth within 5% of the centre. It feeds misses, the floor, the 2x cap and ShadeHit's ambient (`sf.probe * ProbeAmbient`). The F8 dump's "game probe" is now this smoothed value.
  - **If squares remain:** check the per-instance correction (`ShadeCacheAddr`, uniform per object, so unlikely) and the light cache (smoothed in 0.6.33).
  - **Perf (0.6.33 run):** reflections 1.70 ms, GI 3.69 ms.

## Current state (0.6.33)

- **0.6.33: smooth light cache lookups.**
  - **Owner video** (Screen Recording 2026-12-05 211851) **and 4 probes (21:19:38-46):** a polished copper panel (instance 32690, mesh 15834, material 460, texture set 614, rough 0.054-0.071) reflecting walls 3.4-10.7 m away. The reflection showed flat squares that moved. Probes: colour "from OUR SHADING (off screen last frame)".
  - **Cause:** `ShadeHit` takes the non-sun light from one light-cache cell (`GiCacheLookup`: a 0.25 m cell, doubling per distance band from the camera, so 0.5 m at 8-16 m).
  - **Fix:** `GiCacheLookupSmooth` does a bilinear blend over the 4 cells nearest across the surface, in the two axes other than the dominant normal axis (cell centres at half-cell offsets). Along the face axis it keeps the hit's own cell. Cells not found are dropped and the weights renormalised; it fails below 0.05 total weight.
  - **Cost:** up to 4x the cache loads per lookup, in both the GI pass and off-screen reflection hits. `PERF GI` was 5.1 ms and reflections 2.56 ms in the 0.6.32 run; compare.

## Current state (0.6.32)

- **0.6.32: reflection ray sampling.**
  - **Owner video** (Screen Recording 2026-12-05 211206) **and 3 probes (21:12:35-38):** a polished metal counter (instance 32616, mesh 15145, family 0 material 482, texture set 539, rough 0.059-0.114, metal 1) 1.4-1.5 m away, reflecting a blue-white light strip. The reflection was a regular halftone of dots, constant in screen size, swimming with camera motion. At these roughnesses rays go raw to RR (rawMix = 1 below 0.08, ramps out by 0.15).
  - **Cause:** `TraceGlossy` took its GGX sample `u` from two IGN values (Ign(p + 5.588 f), Ign(p.yx + 3.1754 f + 17), f = Frame & 63): a structured, correlated screen pattern. With a thin bright strip in the lobe, the pattern decided hit or miss per pixel, and RR preserved the structure.
  - **Fix:** `u = frac(hash(p) + (Frame & 4095) * (0.7548777, 0.5698403))`. The hash is `GiHashU` of the pixel coordinates, split into two 16-bit halves.
  - **Unchanged:** the spatial filter's IGN rotation (rougher surfaces only), water roughness (deliberately fixed per pixel), GI rays (IGN + R2).
  - **If dots remain:** check the material's normal map (specular AA from 0.6.23 already widens roughness by the normal spread).

## Current state (0.6.31)

- **0.6.31: sun history keeps last frame's raw value.**
  - **Owner probes (21:02:21-26, camera still at (-752.7, 1711.9, -157.9)):** the planter wall (record 31531, mesh 15248, ~64 m, material 903) 17-22 m away under the big tree. The probe centre was lit in all 4 probes; no masked-out (0x10) blockers; 17-41 TLAS-in-front grid mismatches (canopy).
  - **Soak:** shadow VANISHED / blinked at the screen centre at frames 1469, 1491, 1495, 1513, 1541, 1585, 1613 (3-5 tiles, 34-66%), with no scene change or with unrelated far ones. Soak pictures show the tree canopy above the planter.
  - **`RtSunShadow.hlsl` temporal block:** SunHist `e.x` now holds the result (low 16 bits) and this frame's pre-history value `cur` (high 16 bits). The read averages both over the matching 3x3. The clamp is [min(vmin, raw) - 0.05, max(vmax, raw) + 0.05].
  - **Open, cause unknown:** why the canopy shadow drops out about once a second. Suspects: the tree's records (vegetation, beyond the 60 m journal?) or the giant back-face tries limit in TraceSun. Next step: a probe at the moment it is dark.
  - **Also in this soak:**
    - giant overhead glass-tagged records (14766, 32414, 33994, 34000: 443-887 m, 100-140 m up) flip 0x02 <-> 0x03 2-3 times each on first scoring. Sun ignores the difference (kSolidMask 0x83 has both), but GI, lamps and reflections don't.
    - Family 12 records 54143 / 54139 (~3.5 m, 56 m away) switch material (10, 13, 157, 162) and mask 0x01 <-> 0x04 (solid <-> effect) every few frames.

## Current state (0.6.30)

- **0.6.30: character slot churn + longer scale hold.**
  - **Soak 04.14.15 (0.6.29, ~30 s in game, lower area near (-750, 1710, -158), 20-22 fps in a crowd):** most still-camera POP/GIPOP lines point at moving characters (soak pictures: NPC heads and bodies). `[chars]`: 119 handovers, 476/600 frames over the 128 slots, up to 542 candidates.
  - **`Blas.cpp` `UpdateSkinned`:** the old loop broke at the first candidate with no slot, so farther slot holders were never refreshed (`lastSeen`), went stale after `kSkinStaleFrames` (30) and were handed over. Now:
    - `slotDist[]` holds each slot's holder distance this frame (-1 if its holder is not a candidate);
    - a free slot means empty, or a holder that is not a candidate and is stale;
    - with no free slot, a newcomer steals the farthest holder's slot only if that holder is over `dist * 1.5 + 5` m away;
    - the loop no longer breaks; `over` counts every candidate left without a slot.
  - **`BuildInstances.hlsl`:** `kScaleHoldFrames` 8 -> 30. CHURN showed 19 material-692 objects (~3.5 m, ~43 m away) leaving as "bad record" (scale 0) during a detail swap and rejoining with a new mesh.
  - **Probes (04:15:37, 04:15:47; 3 quick probes each):** sun reached the sun at the centre each time. Grid sun-blocked counts 58/55/57 and 77/75/73, differing only by jittered sample positions. No phantom blockers.
  - **Perf, same as 0.6.28 in this crowd:** gpu_rt ~24 ms; GI 6.5, reflections 5.4, sun 4.7, lamps 4.6 ms.

## Current state (0.6.29)

- **0.6.29: giant phantom blinking fixed.**
  - **Symptom:** owner probes (0.6.28 run, 04:04, camera still near (-720, 1697, -160)): ground shadow patches (3-13 tiles) blinking. Soak watcher at that spot: 425 sun pops / 611 flickers in 20 s, vs 55 / 190 in 10 s on 0.6.25.
  - **Cause:** 0.6.27 put hit group 3 (giants) under phantom mode 2. The probe grid showed 128 m blocks (records 32485, 32525; visible 0, front-face blocks 3-11 m away) shadowing the ground. A giant gets thousands of `PhantomSample` hits per frame (1 pixel in 16), so the +1/-2 count with set-at-16 / clear-at-0 crossed both thresholds several times per frame. Mask 0x10 toggled, and with it the block's shadow.
  - **Fix 1 (`BuildInstances.hlsl`):** a phantom hit group 3 record that is not a ground tile or family 12 gets mask 0x80, not 0x10. Sun rays (`RtSunShadow` kSolidMask 0x83, `RtProbe` 0x83) keep it as before 0.6.27, with giant back faces passed. GI and reflections (0x01/0x09) and lamps skip it, which keeps 0.6.27's floating-block fix. The phantom detector traces 0x91. The glass "anything in front" mask goes from 0xAB to 0x2B (0x80 used to mean nothing there).
  - **Fix 2 (`PhantomSample`):** for hit group 3 the counter dword holds (frame | 1) << 8 | count. The first sample of a frame updates it by compare-exchange; later samples that frame return. The non-giant paths restart a counter they find at 256 or above (a reused record).
  - **Soak:** `MaskName` knows 0x40 water and 0x80 hidden giant.
  - **0.6.28 log otherwise:** the floating block is gone (TLAS in front 8-14 vs 88). Glass flips are first-time scoring only (57, at most 2 per record, at most 5 per frame). One-frame "thin-glass: pipeline unavailable" on load is harmless.

## Current state (0.6.28)

- **0.6.28: learned leaf colours.**
  - **Table:** `kVegAlb` = light cache counters + 45056 (16 B x 1024 vegetation materials, inside the 64 KB after the cache, past the emitter list that ends at +41232). Each entry: half r | g, half b | ao, sample count.
  - **Learning:** `GiTrace`'s camera ray (1 cell in 16 per frame, rotating). When the hit is a family 3 record within 0.1 m + 2% of the depth, `VegAlbLearn` averages the cell's G-buffer diffuse albedo and AO into the entry (weight 1/(n+1), floor 0.01).
  - **Use:** `ShadeHit` uses the entry once it has 8 or more samples (`VegAlbLookup`; GI pass always, reflection pass when the cache is bound, Flags bit 18). The learned albedo replaces HitAlbedo's fixed (0.25, 0.32, 0.18), with no tint applied on top. The AO multiplies the non-sun light (ambient or cache). Not reset on cell change: vegetation material indices are table slots, so a slot reused by another plant drifts to it at the 0.01 floor.
  - **Data:** screen vs ours on leaf hits: material 20 0.014/0.913, 36 0.010/0.068, 41 0.029/0.066, 40 0.033/0.038, 516 0.067/0.084.

## Current state (0.6.27)

- **0.6.27, `BuildInstances.hlsl`:**
  - **Drawn-solid by material:** the material bit's verdict (solid, not mixed) is taken once per copy, the first frame it is in the scene with glass. LodPrev +20 bit 13 = taken, bit 14 = solid. The sticky-kind run counter now uses bits 8-12, and its store keeps bits 13-15. After that, only the copy's own record bit (its score) or its known-see-through bit changes it. The bits clear with the scene hold's place reset (the object moved).
  - **Why:** the 0.6.25 soak had CHANGE batches of 8-11 copies of one material switching in the same frame (material 162 to solid, 116 to glass), about 110 in 4 minutes.
  - **Phantom detector mode 2 (`bPhantomDetect=2`):** now covers hit group 3 (giant) records as well as family 12 and ground tiles. Target: record 88920 (mesh 19962, material 2428, ~256 m) 1.3-1.5 m above the drawn ground near (-700, 1700, -160).
  - **Periodic GI/lamp drops** at two fixed tiles on the overhead structure (0.07, 0.17) and (0.03, 0.13): one darkens while the other brightens in the same frame, about every 20 frames. Most likely the game's alternating beacon lights; not chased further.

## Current state (0.6.26)

- **0.6.26: scale hold.** `BuildInstances.hlsl`: rigid records keep their last good scale in LodPrev +20 bits 16-31 (half), with a held-frame count in bits 2-7. When the scale reads 0 and the place hash at +24 matches, the last scale is used for up to `kScaleHoldFrames` (8). The sticky-kind store keeps those bits (`st & 0xFFFF00FC`).
- **0.6.25 run (03:20-03:24, 4 min, 8 loads; two spots around (-720, 1925, 5) and (-705, 1690, -160)):**
  - **Probes, first group:** ground at 9.4 m, sun reaches; trees (family 3, material 41, records 22144/22223/22318) 12-68 m. Record 22223 left and joined as "bad record" (scale 0, ~0 m across) 20+ times. 45 of 58 sun pops were VANISHED.
  - **Probes, second group:** record 88920 (mesh 19962, material 2428, 2308 tris, ~256 m, unrotated at (-700, 1700, -239)) sits 1.3-1.5 m above the visible ground across 88 of 129 grid samples. It is hit group 3 (giant), so sun rays pass its back faces (RtProbe still reports it as blocking). GI and reflection rays hit its front: open.
  - **Other:** buildings 64-107 m away (materials 1237, 1518, 317, 1073) flip ray mask 0x03 <-> 0x02, with GI/lamp pops on the same tiles; region blinks of 25-82% over up to 15 tiles under foliage at 19 m with no listed scene change (maybe scale drops beyond the journal's 60 m).
  - **Perf:** 28.5 fps average; plugin GPU 28.7 ms (sun 6.9, reflections 5.5, GI 7.2, lamps 5.6); a 2.2 s frame at a load end, a 225 ms TLAS CPU frame at a load.
  - **Sun history:** can't judge yet (pop rate 42.7k/h here vs 25.9k/h on 0.6.24, different places). Light watcher slightly lower: reflections 1087/614, GI 629/142, lamps 878/582 (0.6.24: 1106/773, 788/157, 954/641).

## Current state (0.6.25)

- **0.6.25: foliage flicker.** Owner probes on 0.6.24 all landed on trees ~45 m away (sub-pixel leaves flipping with the DLSS jitter).
  - **Sun shadow history:** `Denoise` in `RtSunShadow.hlsl` now keeps a history (root 13 = UAV u3 space1, `g_sunHist` in `RtShadows.cpp`; root constants 16, + `TemporalBlend`).
    - Buffer layout: [0,512) two 256 B camera headers (row 0, rows 5..8; Frame parity); then two planes of Extent.x x Extent.y x 8 B (half visibility, float camera distance; <= 0 = none).
    - Thread (0,0) writes this frame's header.
    - Each pixel reprojects into last frame and averages the 3x3 history entries at the same distance (2% + 5 cm; centre x2). It clamps that to this frame's 3x3 low-res Vis range +-0.05, then blends with `TemporalBlend`.
    - SoftFlags bit 29 = history usable: same size, written within the last 3 frames. Only with soft shadows (the Denoise pass).
  - **GiTemporal and ReflTemporal:** when the history cell under the reprojected spot fails the surface test, they now try the 8 around it (centre first, first match wins).
  - Watch for: shadow ghosting behind moving objects (the clamp should stop it) and trees smearing while moving.

## Current state (0.6.24)

- **0.6.24 in game (02:43):** owner: the seam fix fixed one flicker. New probes: all far ones on trees ~45 m away (family 3 material 40, alpha-tested; RtProbe's forced-opaque camera ray stops on leaf cards 4-13 m in front of the depth). ~320 still-camera tile jumps across sun/lamps/GI/reflections, no scene changes, dark dusk scene (radiance 0.02-0.1, so x2 steps come easily). Proposed next: temporal filter for the sun mask (the sun pass has no history) and looser history on foliage pixels. `[lampreuse]` 0% is expected outdoors (no lamps beyond the top list), not a regression. PERF: reflections 4.1-4.5, GI 5.8-6.1, lamps 3.5-4.5, sun 4.9-5.2 ms.

- **0.6.24:** RtSunShadow `ShadowRayOrigin` keeps the pixel instance's `CommittedObjectToWorld3x4` (`g_pixelXf`); `ContactShadow` skips candidates and committed hits with the same placement (`SamePlacement`, sum of |diff| < 1e-3). Why: owner probes 02:36 (0.6.23), crate parts 30877 (material 0x407180 dword, the surface) and 30874 (same instance matrix), RtProbe sun ray "BLOCKED 0.01 m, front face" by 30874 and once "0.14 m, back face" (overlapping parts). Open from the same run: (1) a band of distant sun shadow (x 23-35, y 9-10 of 48x27; 100-165 m; record 35911 221 m mesh flipped mask 0x02 <-> 0x03 once) blinking 2-4 frames with no scene change, still camera; (2) GI and lamp tiles dropping x0.15-0.45 again and again (~25 frames apart, e.g. tile 20,15 frames 2229/2255/2279/2305; tile 4,1 GI and lamps together at 2071/2099/2177); (3) reflection hit on foliage (family 3, material 20) at 18 m: screen colour 0.011 vs our shading 0.779 (spot at 52 m, rough 0.64). PERF there: GI 7.1, lamps 5.4, reflections 4.6, sun 5-6 ms, 26 fps rendered. Untested in game.

## Current state (0.6.23)

- **0.6.23:** `LoadSurface` specular AA (after the replace-all roughness boost; not skin/hair/vegetation): mean of the pixel's G-buffer normal and its 4 neighbours (same depth within 2%, needs >= 3), variance = 1 - |mean|, alpha^2 = rough^4 + min(2 x variance, 0.1), rough = max(rough, alpha^(1/2)). Applies to everything that uses LoadSurface (trace, temporal's stored roughness, resolve, so a widened pixel drops out of mixed raw mode, rough >= 0.15). The RR roughness guide (site at the RR guides pass) still uses the raw G-buffer roughness. Why: owner probes 02:32 on 0.6.22: metal 1.0, rough 0.059-0.078, reflection ray hit a light fixture (material 93) at 5.8 m; GGX alpha = rough^2 = 0.0045 (~0.5 deg), so the scatter halo in the video is sub-pixel normal-map aliasing under the DLSS jitter. 0.6.22 soak: still-camera RFLICK 4 (0.6.21: 20). Sun "no blur bindings" skips (161/600) coincide with DataMenu at 3440x1440: menu only. Untested in game.

## Current state (0.6.22)

- **0.6.22:** `ReflTemporal`: for cells with `rawW` = (Flags bit 17) x (1 - smoothstep(0.08, 0.15, rough)) > 0, the current sample is clamped to its 8 same-distance neighbours (mean x 1.25 + 2 sigma, the cell itself left out, needs >= 3), and the history blend for those cells is `a = lerp(a, 0.5, rawW)` (was 1 = no history). Why: owner video 02:25 (a polished oval panel: smooth streak in the game, sparkles with RT) and the 0.6.21 soak: ~20 RFLICK x2-2.5 for 1-3 frames with a still camera and 0 scene changes. 0.6.21 log: far probes now match (87.29/87.33, 166.38/166.42 m); PERF in a crowd (544 characters nearby, 102k instances): GI 10.6, lamps 7.8, reflections 6.5, sun 7.2 ms, 20 fps rendered; sun skipped 98/600 frames "no blur bindings" around a menu and a 3440x1440 resize (scene-table fallback used 2-43/600); mesh-scan hitches 27-32 ms every 10 frames after the load (known, item 28). Untested in game.

## Current state (0.6.21)

- **0.6.21:** `WorldDepth(d)` (RtReflectDebug.hlsl, after the PerScene cbuffer, `kWorldDepthMax` 0.99) at every depth-to-position site except the glass pass (`opaque`, standoff/decal scores, camera ray TMax) and water (`wOpaque`, ray TMax). Hardcoded because the shared root signature is full (64 DWORDs); the sun pass keeps its own `fRTDepthScale` on the ray start only (ViewDistAt, the phantom detector and the denoise distances still use raw depth; all relative). GiCapture's stored distance is corrected too, so the on-screen-hit distance checks (`|prev - expect| < 3% + 0.1`, expect = RT hit) lose their 1% bias. RtProbe's posRel uses the same correction. Self-gap and bias margins (2% self gap, lamp origin 3 cm + 0.1%) were left as they are: origins now sit on the surface, so they only get safer. Untested in game.

## Current state (0.6.20)

- **0.6.20:** main.cpp sun block: `if (!in.perScene && in.probePerScene && in.contactData) in.perScene = in.probePerScene` (counted in `g_sunSceneCopy`, logged every 600 frames). 0.6.19 log: `[depth]` 0..0.99 (3440x1440) and 0.99..1 (2292x960). Soak: sun POP 117 / FLICKER 67 / SHIMMER 12 (0.6.18: 48/14/3), mostly outdoors in low sun with family 12 giant blocks (443 m) changing mask 0x04 <-> 0x01 and distant-detail meshes switching. RtProbe's sun ray starts on the TLAS hit (0.02 m toward the sun), so its "BLOCKED 0.0x m by itself" lines are grazing self-shadowing on coarse 256 m LOD meshes, not the 1% offset. PERF: reflections 3.7-4.0, GI 6.2-6.6, lamps 4.9-5.5 ms; 23-32 fps rendered.

## Current state (0.6.19)

- **0.6.19:** `RtSunShadow.hlsl` Params + `DepthScale` (15th root constant; sun root sig 14 -> 15 constants). `ShadowRayOrigin`'s depth-point returns and the `CharContactShadow`/`ContactShadow` start use `posRel * DepthScale`. `RtProbe.hlsl` (Numpad . and soak PROBE lines) still traces from the raw depth point, so its "sun BLOCKED ... by itself" lines show the old behaviour. `H_RSSetViewports` logs up to 16 distinct non-0..1 depth ranges (`[depth]`). Data (0.6.18 run): depth vs RT hit 6.79/6.72, 65.42/64.78, 83.26/82.45, 156.39/154.92, 173.71/172.12 m; 0.6.17 probes 2.70/2.67. Probe tolerance is 2%, so this always read as "matches". 0.5.176's note already saw it ("about 1% deeper than our copy"). Doorway colour shift: soak thumbnails show no pink, likely the game's grading (F8 check pending).

## Current state (0.6.18)

- **0.6.18:** `GlassScoreUpdate`: `solidNow` = record bit, `latched` = solidNow && flipped-before bit. Decal = `solidNow ? (ds > 0.5 && !latched) : (ds > 0.5 || dr > 0.5)` (the raw per-frame decal share `dr` no longer clears a solid record), and the decal branch sets flipped-before when it clears a solid record. The see-through branch uses the same `latched`. 0.6.17 log: owner probes at instances 835/859 (materials 178/179, 2.7 m) showed lamp shadow rays blocked by the pixel's own object at 0.16-0.31 m, changing between snapshots with a still camera (a real self-shadow edge under sub-pixel jitter, not an LOD mismatch; those records never changed mask). Soak: 402 CHANGE lines, nearly all one-frame glass mask flips (records 703 x166, 733 x97, 722, 707, 1421, 33, 1115). PERF RT lamps 6.9-7.0 ms (0.6.17 second ray). Sun skipped 599-600/600 (indoors). CHAR: player body slots 1694/1725 "collapse" at mesh switches (0.5 m, kept).

## Current state (0.6.17)

- **0.6.17:** `DlShade`: slot t < 8 (not the flashlight) with topW >= 0.35 x wTotal traces a second opaque soft-shadow ray to the antithetic disc point (-offset), `vis` = average; the alpha tail test still runs if either ray passed and zeroes vis if blocked; `wl = lerp(1 - RtFade(), 1, vis)`. `GlassScoreUpdate`: 5th bit array per record ("flipped before", at GlassStatCap/8 + 131072 + GlassStatCap/8 + 131072); the see-through branch notes a solid -> see-through transition there and is skipped for a record that is solid and already flipped once (it stays solid). Note: record slots get reused, so a later object in that slot inherits the frozen state until restart. 0.6.16 log also: sun shadows skipped 599-600 / 600 ("PerSceneConstants not found"), [charshadow] one NPC (instance 1761) blocked lamps at ~0.8M pixel-lamps/s, all within its 1 m column (looks legitimate).

## Current state (0.6.16)

- **0.6.16:** `GlassScoreUpdate` sets a sticky "mixed" bit per material key (4th array in `g_solidBits`, at GlassStatCap/8 + 131072 + GlassStatCap/8) when a see-through or decal copy clears a material bit that was set (InterlockedAnd's old value). `BuildInstances` applies the material's drawn-solid bit only if the material is not mixed. Buffer + 128 KB (created once). Cause: 0.5.225's material bit was set by solid copies and cleared by see-through ones every frame in thread order; unscored copies followed it (0.6.13 soak: 1,360 of 1,383 flicker-linked scene changes were 0x02 <-> 0x03 mask flips). Also open from that log: RT sun shadows skipped on 200-600 of 600 frames ("PerSceneConstants not found": the game's shadow compute had no PerScene table bound those frames), so sun shadows alternate between RT and the game's.

## Current state (0.6.15)

- **0.6.15:** `GiRayCap()` = 4 << k with k in GI LocalShadowMax bits 2..4 while ReSTIR runs (bit 0), else 4; used for GiTrace's per-ray clamp (so reservoir samples carry the brighter light) and GiRestirSpatial's output clamp. C++: k = round(log2(fGIRestirMaxBright / 4)), 0..7. The off-screen cache learning ray keeps 4 / e.

## Current state (0.6.14)

- **0.6.14:** the GI constants' history slot (FadeEnd = `GiMaxHistory`) is min(`giRestirHistory`, `giHistory`) while ReSTIR GI runs, else `giHistory`. Next if confirmed: loosen the 4x-exposure clamp on GI rays (bright small sources), now that ReSTIR handles them.

## Current state (0.6.13)

- **0.6.13: ReSTIR GI (P2).** Reservoirs: 32 B per trace cell, two halves (Frame parity), after the emitter list: `GiResAddr` = GiPrevOffset + 512 + 2^19*16 + 16384 + 2^18*16 + 65536 (= cacheOff + cache + 64 KB); bufNeed + cellBytes x 4. Layout: pos xyz (escaped rays: direction) + PackNormal, light rgb half + M half, W, flags (1 valid, 2 sky). `GiTrace` picks one of its rays by weight pi x lum(L) (target lum x cos over source pdf cos/pi) and stores the reservoir; on-screen hits get their normal from the triangle (`GiTriNormal`). `GiRestirTemporal` reprojects as `GiTemporal` does (same surface tests on last frame's history cell) and merges last frame's reservoir, M capped so the total is <= 20. `GiRestirSpatial` merges 4 neighbours within 10 cells (normal dot >= 0.9, same plane), with the solid-angle Jacobian (capped at 10), biased 1/M weights, one shadow ray to the chosen sample if it was borrowed (blocked: keep the cell's own reservoir), and writes L = Lsel x cos x W / pi into the trace cell (count, dist, normal kept). `GiTemporal` and `GiResolve` are unchanged. The next frame reads the temporal reservoirs, not the spatial result. GI LocalShadowMax: bits 0-4 (unused lamp-ray count in the GI pass) are masked off; bit 0 = on, bit 1 = skip temporal reuse (just switched on). Off in raw mode. 4x-exposure clamp still on (could loosen later). Untested in game.

## Current state (0.6.12)

- **0.6.12:** `EmitterUpdate` scores each qualifying emitter (lum(Le) x k^2 / max(d_cam^2, k^2), within 60 m of the camera), bitonic-sorts the 1024 slots in groupshared memory and lists the best `kEmUse` = 64; only those are "listed" (so GI subtracts only those). Counter +40/+44 = the strongest one's luminance and camera distance (log). `EmPick` uses 16 candidates and caps only the geometry term (cos x cos x A / d^2 <= pi) before dividing by the pick chance; 0.6.11 capped E after, at Le x 2 pi, which removed the RIS weight (~count / M) from the few pixels that picked a near screen. Untested in game.

## Current state (0.6.11)

- **0.6.11: screens and signs as lights.** Data lives after the GI light cache's counters (GI buffer, `g_giCacheOff + 2^18*16`; the tail is now 64 KB): an emitter table at +256 (1024 slots x 32 B: tag, instance, seen frame+1, listed, Le rgb) and a list after it (count, then up to 256 x 32 B: origin + k, Le + instance). `GiTrace` ray 0 on 1 cell in 4 notes glowing hits (`EmNote`, CAS insert; LocalShadowMax bit 6 = 0x40). `EmitterUpdate` (one 1024-thread group after `GiTemporal`) computes Le = learned glow + material emission x glow boost, drops entries under 0.2 or not seen lately, compacts the list and writes the qualifying count to counter +36. The lamp pass binds root 20 to the cache (Flags bit 18) when the list is under 250 ms old; `DlShade` calls `EmPick` (RIS over 8 list entries, random triangle and point via the BuildInstances quaternion transform, E capped at Le x 2 pi) and one `LampShadowHit` to a point 5 cm short, adding `emD = E/pi`. GI subtracts the listed emitters' radiance at its hits (bit 5 = 0x20) while the lamp pass used the list in the last 250 ms, so the light is not counted twice. Off via `bScreenLights=0`, Ctrl+Alt+Numpad 7, or RT lamps off. Readback is now 48 B. Untested in game.

## Current state (0.6.10)

- **0.6.10:** `main.cpp` key handlers: removed branches listed in the CHANGELOG; `kCtrl` / `kAlt` read once, and every kept branch checks its exact modifiers so a removed combination does nothing. Kept for open work: Numpad 8 (water check, item 1 below), Alt+Numpad 2/6/9 (parked exploding shadow, OPEN ISSUES item 0), Alt+Numpad 1 (issue 11, detail swaps), Ctrl+Numpad 3 (sun debug views). The removed features' toggle functions in `Reflections.cpp` / `RtShadows.cpp` stay (unused), so a key can be re-added in one line. ini: `iGlassSeparateKey`, `iSoftToggleKey`, `iAlphaToggleKey`, `iReflectionBrighterKey`, `iReflectionDarkerKey` removed (the code still reads them, defaults unused).

## Current state (0.6.9)

- **0.6.9:** Cache epoch at counter +32: `GiCacheLookup` and `GiCacheWrite` treat entries with frame word < epoch as empty. `ToggleCacheOffscreen` / `ToggleGiSky` set `g_giCacheRestart`; the next GI constants carry LocalShadowMax bit 7 (free in the GI pass: it reads bits 9..15 and 16..31 only), and `GiTemporal` thread (0,0) stores Frame + 1 there. `LogGiCache` also treats any counter dropping by more than 2^31 as a reset (the GI buffer was recreated; the GI frame at +28 keeps counting, so the 0.6.7 test missed it). 0.6.8 log: 98-99% answered while standing still (learning rays 90-93%), GI 6.61 ms, reflections 4.05 ms, RT lamps 3.15 ms (Ultra, 3440x1440). Why the visible change is small: on-screen GI hits use last frame's image (already the game's full multi-bounce light); the cache only replaces the ambient stand-in at off-screen hits.

## Current state (0.6.8)

- **0.6.8:** `GiCacheLearnOffscreen` (before `GiTrace`): in GiTrace's off-screen hit branch, on ray 0 of 1 cell in 4 per frame (`(q.x*3 + q.y + Frame) & 3`), with LocalShadowMax bits 14 and 15 set, one cosine ray leaves the hit along `g_shNormal` (new: the normal ShadeHit used, facing the ray). Same skips as GiTrace (own object within 0.1 m, passable back faces, stand-ins within 1.5 m). Its hit is lit from last frame's image if visible (`GiPrevScreenLight`, a copy of GiTrace's projection test), else `ShadeHit` (which reads the cache: multi-bounce) plus the learned glow; misses take the game's ambient or the sky map. Clamped to 4/e and written with `GiCacheWrite` at the first hit's cell and facing. Counters: +20 learning rays that hit and needed ShadeHit, +24 those that found the cache; writes are added to +16. Bit 15 = `bGICacheOffscreen` and not toggled off (`g_giNoOffscreenLearn`, Ctrl+Alt+Numpad 5); Ctrl+Alt+Numpad 1 (`g_giNoSky`) also clears it. Unverified in game: watch for leaks and runaway brightness (albedo < 1 and the 4/e clamp should keep it bounded).

## Current state (0.6.7)

- **0.6.7:** `LogGiCache` took any counter going down as a reset and printed raw totals; the 32-bit counters wrap about every 80 s at ~50 M lookups/s, so some lines read 200-1100%. Now deltas are plain unsigned differences, and only the GI frame counter (+28) going backwards means the buffer was recreated. 0.6.6 in game: cache answered 27-56% for both GI and reflections, ~35 M cells written per 10 s.

## Current state (0.6.6)

- **0.6.6:** The shared root signature (`g_sig`) is 25 root constants + 1 table + 19 root descriptors x 2 = 64 DWORDs, the D3D12 limit. 0.6.5's root 20 made it 66 and `CreateRootSignature` failed (log: `reflection root signature failed: ?`, then `pipeline unavailable` for every pass). The C++ constant structs still hold 27 DWORDs; `PushConstants` packs DWORD 16 = VegMaterialCount (16 bits) | AlphaParamsCount (13) << 16 | TraceScale (3) << 29 and drops DWORDs 19/20, so everything up to Flags (DWORD 7, also written alone at offset 7) is unmoved. The shader reads them through `#define`s on `PackedCounts`. Any further root parameter needs the constants moved into a CBV, or another packing.

## Current state (0.6.5)

- **0.6.5:** (1) The GI light cache is its own root parameter: root 20 = UAV u2 (`GiCache` in the shader), bound at the cache's start in `g_giBuf` (`g_giCacheOff` = cells x 3 + 512 + 2^19 x 16 + 16384). Every other pass on `g_sig` binds a placeholder (its root-14 UAV). The GI pass binds it always; the main reflection pass binds it with Flags bit 18 when `bGILightCache` and `bReflectionLightCache` are on, GI 0.7 isn't toggled off, and a GI pass ran in the last 250 ms. In `main` (reflections) `g_shUseCache` = Flags bit 18, so `ShadeHit` (off-screen hits) replaces its ambient (`probe x ProbeAmbient`) with the cached light. Age test uses `g_shCacheNow`: the GI frame + 1 that `GiTemporal` stores at counter +28 each frame. (2) Counters after the 2^18 entries (+256 B to the GI buffer): GI lookups tried / found, reflection lookups tried / found, cells written (wave-aggregated atomics); copied to `g_giCacheRb` every 64 GI frames, logged by `LogGiCache` as `[gicache]` every 10 s. (3) Shadow terminator: `LampShadowHit` passes hits on the pixel's own object past the self-gap, up to `termReach` = 0.75 m x saturate(30 x (1 - N_drawn.N_facet)) x saturate(1 - N.L / 0.3). The facet normal comes from a lazy camera ray (`PixelFacet`). DlShade Flags bit 19 = off (`bRTShadowTerminatorFix=0` or Ctrl+Alt+Numpad 3). Sun shadows have no terminator fix (the sun pass has no G-buffer normal). Unverified in game.

- **0.6.4 (decal shadows):** probes 20:45-20:47 on painted wall decals. Family 7 decals (material 423/928) already had mask 0x08 (no shadow rays); the one that did cast was instance 126996, family 0 material 1682, flags +108 = 0x12 (see-through), 8 cm in front of the drawn wall. Its low glass coverage made `GlassScoreUpdate` set the drawn-solid bits (0.5.126/0.5.225) -> mask 0x03 -> lamp shadows. The glass pass now votes "decal" on the rotating sample pixels when the glass copy sits 3 cm + 0.2% of the distance to 0.15 m + 3% in front of the drawn depth (`GlassDecalBase` = stats + 24 cap, score at + 28 cap; glass stats grew to 32 B per record, `GlassReflBase` = + 32 cap). Decal score > 0.5 (or this frame's ratio > 0.5) clears the record and material drawn-solid bits and sets the record's see-through bit. Unverified in game. Family 7 decal shadows (the first 3 probes) not explained: lamp rays at the probed pixels all reached their lamps except one weak lamp blocked by instance 117127 (family 0 material 942); need a probe on the shadow itself.

- **0.6.2:** test skipped by the owner. **0.6.3 (0.7.0 step 2, GI light cache):** a 2^18-entry hash grid (16 B: check key, half RGB, half count, GI frame + 1) after the sky map in the GI buffer (`GiCacheBase() = Mode + 512 + 2^19 x 16 + 16384`; buffer +4 MB). Key = world cube (0.25 m, doubling per distance band from the camera: 8, 16, 32 m ..., up to level 7) + one of 6 facing directions, linear probing over 4 slots, claimed with `InterlockedCompareExchange` (empty or stale > 1200 frames). `GiTemporal` writes settled cells (history count >= 4, 1 cell in 4 per frame): running mean up to 32 samples, reset if older than 600 frames. `ShadeHit` (only with `g_shUseCache`, set in `GiTrace`) replaces its `ambient` (was `gameL x GiBounce`) with the cached light at the hit (geometric normal facing the ray) when found with >= 2 samples and < 600 frames old. GI-pass `LocalShadowMax` bit 14 (`[RT] bGILightCache`); Ctrl+Alt+Numpad 1 (`g_giNoSky`) toggles sky light and cache together. No log counters yet.

- **0.6.1 result (New Atlantis, log 20:27-20:30):** "stuff was more yellow" with the sky light on; no errors, GI 3.5-6.7 ms. **0.6.2:** `GiSkyLearn` skips sky pixels within 25 degrees of the sun (`dot > 0.906`, when Flags bit 0 = sun valid) and caps learned luminance at 0.5 / exposure (was 1). If it's still yellow, log the sky map's average colour next.

- **0.6.1 (0.7.0 step 1, GI sky light):** in `GiTrace`, sky cells (no G-buffer surface) on 1 cell in 8 per frame read last frame's image (`PrevFrame`, view distance > 1e8 = sky), rebuild the pixel's view direction from rows 13..16 and blend the colour (radiance = colour / exposure, luminance capped at 1 / exposure so the sun disc doesn't count) into a 32 x 16 longitude/latitude sky map (Z up) plus an average cell, at `GiPrevOffset + 512 + 2^19 x 16` (after the glow memory; GI buffer +16 KB). Cells are (float3 radiance, GI frame + 1); 5% blend (average 1%) while updated within 600 frames. Escaping GI rays use their direction's cell if updated within 300 frames, else the average (upper hemisphere only), divided by `GiStrength` like screen light, and only when brighter than `gameL` (never darkens). GI-pass `LocalShadowMax` bit 13 = on (`[RT] bGISkyLight`, Ctrl+Alt+Numpad 1, `g_giNoSky`). Next: 0.7.0 step 2, the world-space radiance cache (multi-bounce).

- **0.6.0 (2026-12-04):** the owner called the phase done after 0.5.290 ("I think we can move to 0.6.0 already"). Same code as 0.5.290. The 0.6.0 checks (PLAN step 6) move to the 0.7.0 test runs. Last 0.5.290 run (log 20:12-20:14, Medium then Ultra): owner \"everything looked good\". PERF RT lamps on Ultra: about 5.3-5.4 ms with sampling on vs about 6.4 ms in the window spent mostly on the old way, but the key was flipped every few seconds inside 600-frame windows, so the saving (~15%) isn't a clean number. Hold it 15+ s per side for a clean one.

- **0.5.290 (0.6.0 step 5, presets):** `kLampShadowsSampled[5] = { 2, 1, 2, 3, 4 }` in `ApplyQuality` (main.cpp) -> `refl.lampShadowsSampled`; in `RecordDirectLights`, while sampling is on, DlShade's shadow count (`LocalShadowMax` bits 0..7) is capped to it. With sampling off (ini or Ctrl+Alt+Numpad 2) the old `kLampShadows` count (Ultra 8, High 4) applies, so the key is a full old/new A/B, cost included (`PERF RT lamps`). The quality log line shows the effective count. Custom quality (ini -1) keeps `iReflectionLocalShadowRays`.

- **0.5.289 result (log 2026-12-04 19:58-19:59, Medium):** owner: "everything looking good". Indoors about 1 neighbour per pixel passed the surface check and a neighbour's blocked lamp was merged on 33-38% of pixels (outdoors/open areas 0.1-0.4 neighbours, 3-12%). Blocked picks carried over 19-21%, dropped 1%. RT lamps pass 2.4-3.9 ms GPU on Medium (0.5.288 run: 2.1-3.3 ms, different scenes). 0.6.0 steps 1-4 done; next step 5, presets.

- **0.5.289 (0.6.0 step 4, spatial reuse):** the reservoir header grew to 256 B (adds rows 13..16, written by pixel 0,0, to rebuild last frame's positions like `PrevSampleWorld`); pixels start at +256. DlShade now holds 3 reuse entries (`hIdx/hHash/hM/hW/hSeen/hPick[3]`): 0 = temporal (as 0.5.287/288), 1-2 = random neighbours of the reprojected pixel within `max(Size.y / 90, 4)` px, accepted if their rebuilt world position is on this pixel's plane (`|dot(d, n)| < 0.03 + 0.01 x dist`, `|d| < 0.5 + 0.05 x dist`). Each is merged like the temporal one (blocked: weight `w x W x min(M, 6)`, matched by position hash; unblocked: adds M). `LocalShadowMax` bit 15 = spatial on. Counters +984 (neighbours accepted) and +988 (a neighbour's blocked lamp merged), in `[lampreuse]`.

- **0.5.288 result (log 2026-12-04 19:15-19:17, Medium, 2 lamp shadows):** fixed. Blocked picks carried over 5-30% of pixels, dropped 0-1% (was 7-14% dropped, 1-3% carried). Nearly every carried pick was found under a new index, which confirms the game reorders its lamp list every frame. No errors. Owner (Ctrl+Alt+Numpad 2 flipped ~15 times on Medium): "a few little differences, nothing big". So leaks from weaker lamps are rare; the value of 0.6.0 is speed (fewer full shadow rays at High/Ultra, the sampled ray covering the rest), more than looks.

- **0.5.287 result (log 23:06-23:08, Medium from 23:06:46, 2 lamp shadows):** reprojection worked (found 50-60%), but of the blocked picks carried over only ~1-3% merged and 7-14% were dropped: the game's lamp indices are not stable between frames. **0.5.288:** DlShade matches the stored hash against every lamp in the tile list (only on pixels whose history was blocked, `hW > 0`) and takes that lamp's current index; counter +980 (`found under a new index`) is logged in `[lampreuse]`.

- **0.5.287 (0.6.0 step 2-3, temporal reuse):** per-pixel reservoirs, two planes after the image in `g_dlSpec` (DlShade's `Rad`), plane = `Frame & 1`; each plane starts with 128 B (camera row 0 and rows 5..8, written by pixel 0,0), then 8 B per pixel: x = lamp index (12 bits) | M (4 bits, 0 = empty) | lamp position hash (16 bits, `DlLampHash`, world position in 0.5 m cells), y = half W | half view distance. DlShade reprojects the pixel into last frame (like GiTemporal), accepts the reservoir if the stored distance matches within 5% + 0.1 m, and if that lamp shows up again as a candidate (same index and hash, `hSeen`/`hPick`) merges it with weight `w x W x min(M, 6)`. W is stored only when the pick was blocked (visibility reuse on the correction), so unblocked history only adds M: the correction is averaged over up to 6 frames. Slot 8's scale is `wsum / (M x w)`. Host: `LocalShadowMax` bit 14 = history valid (previous lamp pass, same size, < 200 ms; `g_dlResFrame/W/H/Ms`), `[RT] bRTLampReuse`. Counters on 1 pixel in 16 at debug tail +960 (pixels, found, merged, dropped, unblocked), logged every 10 s as `[lampreuse]` (`LogLampReuse`). Unknown: whether the game's lamp indices stay stable between frames; the found/merged % in the log tells.

- **0.5.286 (0.6.0 step 1, hybrid estimator):** in `DlShade`, every game-shadowed lamp that ends up unshadowed (rejected by the top list, or evicted from it; never the flashlight) feeds a streaming weighted reservoir (`LampPick`, `LampPickFeed`, weight = the same `w` as the top list, random from `GiHash(pixel, Frame, lamp index)`). The pick lands in slot 8 of the top arrays (now [9]) with its light scaled by `wsum / w_pick`, `topW[8] = wsum`. The final loop traces slot 8 like the others (same 3% cut, against the group's total) but subtracts `topD/topS * (1 - wl)` instead of adding, since its light is already in the unshadowed sums; the sums are clamped at 0. `flashlightSlot`'s "none" is 0xFF now (was 8). Enabled by `LocalShadowMax` bit 13 (set only for DlShade, from `[RT] bRTLampSampling` and the Ctrl+Alt+Numpad 2 toggle `g_dlNoSampling`). Not done yet: reservoir buffers, temporal and spatial reuse, presets (PLAN 0.6.0 steps 2-6).

- **0.5.285 result:** still exploding. The owner parked it (2026-12-03). Then in a new location it happened with human enemies too (log 22:42-22:43): the shadow hits were 97%+ inside a 2 m column on the copies' feet, so the copies are the right shape. The flashlight's shadow of a correctly shaped character is what goes wrong. Leading theory: the flashlight rides on the camera, so recoil shakes it, and the character's sharp shadow on the walls behind swings wildly (magnified by distance) while DLSS RR smears it; the game's own flashlight casts no shadows. The flashlight is involved (Alt+Numpad 2 stops it), but cutting its shadow rays 1.2 m short of the shoulder didn't help, so the gun theory is unproven. Next time: log what the flashlight's shadow rays hit (blocker instance, hit group, distance) for every hit group while it happens (the `[charshadow]` log only counts characters and leaves flashlight samples out), or try "the flashlight casts no character shadows".

- **0.5.284 result (recording 22:32:06):** Alt+Numpad 2 (RT flashlight off) fixed the explosion. The recording is aimed down the sights the whole fight, with the gun filling the lower middle of the screen. Cause: the flashlight's shadow rays end at the shoulder (`kFlashlightOffset`). The alpha ray (`LampTailBlocked`, lenA = tail end = dist - 0.3 m) and the opaque ray (30% rule) both crossed the first-person gun and arms. Recoil moved them every shot, so a huge jumping shadow. Not seen in third person (no flashlight there). The `[charshadow]` log only counts hit group 2, so it missed it.
- **0.5.285:** in DlShade, `flashCut = topDist[t] - kPlayerBodyGap` (1.2 m) for the flashlight slot. Both `len` (opaque) and `lenA` (alpha) are clamped to it.
- **Also reported:** with Alt+Numpad 2 the flashlight "would go away intermittently". That's expected: the key removes the RT flashlight, and the game's own one is switched off while RT lamps run; frames without the lamp pass may show it. Not investigated.
- **Cleanup later:** the 0.5.277-0.5.284 lamp rules (own light 1.5 m, camera lamp 2 m) didn't fix this; they're harmless but could go. The `[charshadow]` log can be removed before release (OPEN ISSUES item 33).

## Previous state (0.5.284)

- **0.5.283 result (log 22:25-22:26):** still exploding. The first-person tag held (88/116/91/92 parts), and "at the camera" let-throughs were 0 while the flashlight was on: the arms theory is wrong. In third person (flashlight count 0) the camera rule let 0.1-0.9 M pixel-lamps/s through, so the player lost lamp shadows.
- **0.5.284:** the `kPlayerBodyGap` rule applies only to the flashlight (nearSelfGap > 0): hits within 1.2 m of it or of the camera. `LocalLights` is back to the 0.5.278 rules.
- **Where it stands:** the robot copy's thrown and jumping pieces are caught (0.5.282: 2-4 m buckets mostly 0), yet the owner still sees the explosion. In recording 21:34 (seq_a, bottom row) the robot and the wall to its left go dark in a big blob while it's hit. That fits the shoulder flashlight's shadow of the robot on the wall right behind it (offset right/down, so the shadow lands left/up), made jumpy by the copy blinking out under the 30-frame hold. Alt+Numpad 2 was reported not to stop it back at 0.5.276, when the jumping pieces were still there, so it's worth re-testing.
- **Next:** the owner's Alt+Numpad 2 A/B. If the flashlight is it: consider no character shadows from the flashlight, softer ones, or only beyond a distance.

## Previous state (0.5.283)

- **0.5.282 result (log 22:19-22:20):** still exploding in first person; owner says not in third person, where the flashlight seems off. The jump check worked (2-4 m buckets mostly 0 now). Key lead: the TLAS log line "N first-person player parts" (hit group 1 tag, BuildInstances 0.2.67/0.5.65) reads 88, 0, 102, 0, 0, 24, 85, 0 during first-person play. With the tag off, the player's first-person arms and gun copy are hit group 2, so the flashlight's shadow rays (ending at the shoulder, `kFlashlightOffset`) and nearby lamps get blocked by them. Earlier, Alt+Numpad 2 (flashlight off) was reported not to stop it. Ceiling lamps can still be shadowed by the arms, so this may be the whole story; needs the test.
- **0.5.283:** in `LampTailBlocked`, a hit-group-2 candidate whose hit lies within `kPlayerBodyGap` (1.2 m) of the camera is skipped (why 3, counted with the "at the camera" let-throughs) for every lamp. For the flashlight (nearSelfGap > 0), so is one within 1.2 m of the lamp. `LocalLights` skips hits within 1.2 m of the camera too.
- **Follow-up if confirmed:** find why the first-person tag drops (BuildInstances: actor under the camera / tilted drawn rig within 2.5 m). The skip here hides the symptom only for lamps; the sun and reflections still see the untagged arms.

## Previous state (0.5.282)

- **0.5.281 result (log 22:15):** still exploding; 2-4 m buckets up to 2.8 M/s. The far-hit lines show small parts (0.45-0.8 m) whose learned `pmn/pmx` spans 3.5-4 m per axis after 10 frames (mesh 17397: (-2.58, -1.27, -1.33)..(1.24, 2.34, 2.63)), and one part learned as 5.2 m in an 11 m area. Hits were at 1.5-2.7 m sideways. The parts jump between frames within ~2 m of the body, so neither the learned area nor the 2.5 m rest-pose check catches them.
- **0.5.282:** `kJumpOff` = kBindOff + 8192 (two parity banks, 32 B per slot: frame, instance, mesh, jumped; centre xyz). `kSkinStateBytes` = kSkinBoundsOff + 6 × 4096. In `CullStretched` (before the pre-skinned and hold returns), every thread compares this frame's posed-box centre with the other bank's record. If the record is the same instance+mesh from 1-3 frames ago and the centre moved more than `kMaxJump` (0.6 m) per frame, the copy is dropped and flagged 1, so the CPU holds it 30 frames. Thread 0 writes this frame's record every frame, including held frames, so a part that keeps jumping stays out.
- **Risks:** a part that appears from a collapsed state (its box centre jumps) blinks out for 0.5 s; very fast motion at low frame rates.

## Previous state (0.5.281)

- **0.5.280 result (log 22:10):** still exploding. The over-4 m bucket dropped (≤ 0.19 M/s, mostly 0), but 2-4 m still peaked at 4.8 M/s against 1-4 M inside. Likely, copies that joined mid-fight (new instance ids) learned `pmn/pmx` while already displaced (the column allows 3 m sideways and 5 m up).
- **0.5.281:** in `CullStretched`, per triangle: `disp` = max distance of a corner from its `BindPosition` (object space, both feet-at-origin). A triangle with `disp > kMaxDisplace` (2.5 m) collapses like a stretched one, with no learning. Diagnostic: DlShade stores a far-hit sample (reach ≥ 2 m) at tail+512+416 (blocker, object hit). `LogCharacterShadows` prints it with `DescribeGuard(instance)` (Blas.cpp; `g_guardLock` now guards `g_guardBoxes` against the lamp-pass thread).
- **Risks:** ragdolls (dead bodies) whose parts end up > 2.5 m from the rest pose lose those triangles. Pre-skinned copies are skipped by the check, as before.

## Previous state (0.5.280)

- **0.5.279 result (log 22:05):** still exploding. The reach buckets confirmed the theory: in calm seconds, hits beyond 2 m of the column were 0. While shooting, 2-4 m reached 0.3-2.9 M per second and over 4 m up to 0.14 M, against 0.1-3.7 M inside. Samples showed (-0.55, 5.30, 2.9), (-1.47, 1.53, 4.50) and (-4.25, 3.33, 0.50) on the copy. The 0.5.215/0.5.217 vertex clamp in `main()` uses `bs * 1.5 + 0.5` from the int16 bind range: metres for robot parts, so it never acts.
- **0.5.280:** `GuardBox.pmn/pmx/nP` in Blas.cpp hold the union of posed bounds over good frames. The first `kGuardLearn` frames inside the column, then only frames within 0.5 m of the box. `GuardConstants` packs the box as int16 cm pairs into c[12..14] (GuardMinZ, GuardMaxX, GuardMaxY), and c[15] (GuardMaxZ) bit 0 = learned. In `CullStretched`, `away` drops the copy (flag 1, so the 30-frame hold applies) when a learned copy's posed box exceeds it by more than max(`kAwayMargin` 1 m, half the box's size), or when an unlearned copy with bind size ≤ 2.5 m leaves the column |x|,|y| ≤ 3 m, z in [-1.5, 5] m.
- **Risks:** false catches on big moves (a shadow blinking off for 0.5 s); big creatures whose parts sit > 3 m from their root (unlearned rule; their frames aren't learned either, so they'd stay out).

## Previous state (0.5.279)

- **0.5.278 result (log 21:59-22:00):** still exploding. `[charshadow]` lines: the blocked lamps are game-shadowed ceiling spots (colour 4074/3563/2045, flags 0x6131xxxx, near offset 1.23; some 215.6 spots, near 0.15), about 6.3 m above the camera and 8-12 m from it, at many indices. They were blocked 4-9 m from the lamp. Let-throughs were nearly zero (near lamp: 5104 once; camera lamp: 56), so the own-light and muzzle-flash theories are disproven; the rules stay (harmless). Character-blocked pixel-lamps per second: usually 0.2-0.7 M, spikes of 1.5-3.5 M during the fight. Soak CHAR lines: every EXPLODED copy logged was LEFT OUT; COLLAPSED (0.00 m) copies kept.
- **Theory now:** parts of the copy are displaced (a wrong bone moves a piece metres away) while keeping their size, so neither the size guard (`CullStretched`) nor the per-triangle stretch test catches them.
- **0.5.279 (diagnostic):** on a character block, `LampTailBlocked` stores the object-space hit (`g_tailObjHit`). DlShade buckets the reach outside a 2 m column on the copy's origin (<1, 1-2, 2-4, >4 m) at tail+512+400. Samples are now 64 B (+48: object hit, sideways reach); the let-through sample is at +336. Logged as a second `[charshadow]` line.
- **Next:** if the 2-4 m / >4 m buckets spike while shooting, drop character hits outside a learned per-copy box. Either clamp in `SkinVertices` against the position (not just the size) of `GuardBox.mn/mx`, or reject hits on the GPU by reach. Mind large creatures.

## Previous state (0.5.278)

- **0.5.277 result:** still exploding. Cause of the miss: `to` (lenA) ends `max(0.3, nearOff + 0.1)` m short of the lamp (DlAtten's `g_dlTailEnd`), 1.33 m for the near-1.23 suspect lamp, so `to - candT < 1.2` never covered the robot.
- **0.5.278:** DlAtten sets `g_dlLampDist` (the real distance; 1e9 for box lamps). DlShade keeps `topIdx/topDist/topCamD` per shadowed lamp and sets `g_tailLampDist` / `g_tailLampCamDist` around `LampTailBlocked`. There a hit-group-2 candidate is skipped (not for the flashlight) when it is within `kCharOwnLightGap` (now 1.5 m) of the lamp itself, or when the lamp is within `kCharCamLampDist` (2 m) of the camera (new theory: the player's muzzle flash, robot in front of the gun). `LocalLights` does the same with `topLD/topCD`, which now covers the flashlight there too.
- **New diagnostic:** the lamp-pass debug tail is now 1 KB (g_dlDiff `need + 1024`, readback 1024). At tail+512: 4 running counters (char blocked non-flashlight / flashlight / let through near lamp / let through lamp at camera), +16 a 64-entry per-lamp histogram (index & 63), +272 a 48 B sample of a block, +320 a sample of a let-through. `LogCharacterShadows()` in Reflections.cpp diffs them once a second and logs `[charshadow]` lines.
- **Next:** if it still explodes, the `[charshadow]` samples name the lamp (index, type, flags, distance from camera, near offset). Remove or quiet this log before release (OPEN ISSUES item 33).

## Previous state (0.5.277)

- **0.5.276 result (recording 21:41:22, probes 21:41:12-15):** still "exploding". The probe's flashlight ray was blocked by the robot (144168) at a normal distance: the copy is fine now. Owner key test while shooting: Numpad 2 (RT lamps off) stops it, Alt+Numpad 2 (flashlight) doesn't. So it's a non-flashlight lamp shadowed by the robot: a light on/in the robot (hit or fire flash, its own lamp). The probes also listed a very bright warm game-shadowed spot (colour 4074/3563/2045, flags 0x613100cd, near 1.23 m) 7-9 m from the pixels, at a changing index; not confirmed as the culprit.
- **0.5.277:** `kCharOwnLightGap` = 1.2 m. In `LampTailBlocked`, a hit-group-2 candidate within 1.2 m of `to` is skipped (only when nearSelfGap == 0, i.e. not the flashlight). In `LocalLights`, a committed hit-group-2 hit within 1.2 m of the lamp end passes, unless that end is within 1.5 m of the camera.

- **0.5.275 result (soak 21.32.18, recording 21:34:26):** one robot, not breaking apart; its shadow explodes when shot; Alt+Numpad 6 fixes it. Video frames 41-43: the robot and the wall behind it darken under a huge shadow for several frames. Kept EXPLODED copies: parts with "usually ~0.0-0.1 m" (hidden damage pieces?) posed at 2-12 m: `hi` was ~0, so `GuardMinX > 0` failed. Others were caught before 20 learned frames.
- **0.5.276:** `GuardConstants()` in Blas.cpp fills c[10] = max(hi, 0.02) once nHi >= `kGuardLearn` (10), and c[11] = 1 while frame <= lastDrop + `kDropHold` (30). `CullStretched` drops the copy when GuardMinY > 0.5 and writes 2 (held) to the bind entry's dword 7; 1 = caught (renews `lastDrop`), 2 = held (doesn't renew; no learning).

- **0.5.274 result (soak 21.14.32):** frame rate held (RT 14-19 ms, guides ~0.6 ms), but the owner saw lots of exploding. About 41 left out, 61 kept: parts usually 0.0-0.7 m posed at 2-17 m with bind boxes of about the same size, not filling the int16 range (wrong data rather than random).
- **0.5.275:** `GuardBox.hi` / `nHi` in Blas.cpp: the largest span over good frames (not left out, all finite), max-only for the first 20 samples, then grows with a 0.998 decay when within 1.5x + 0.5 m. Passed as `GuardMinX` (c[10]) to both skin dispatches once nHi >= 20. `CullStretched` leaves the copy out when posed > 2x hi + 0.75 m. Keyed by instance + mesh, so a mesh switch starts over.

- **0.5.273 result (soak 21.09.09):** frame rate a lot better (RT ~18 ms, guides ~0.6 ms through the fight). Still some exploding shadows: 44 EXPLODED copies left out, but many kept with bind boxes 1.9-7.6 m (usual 0.1-1.3, posed about the bind size): random data short of 85% of the range on some face.
- **0.5.274:** garbage test edge = 50% of the range on all six faces. If misses remain: pass the CPU-learned guard box (`g_guardBoxes`, per instance + mesh) as `GuardMin/Max` and drop a copy whose bind or posed span far exceeds it; or find why the position handle goes stale (robot break-apart) and hold the last good BLAS instead.

- **0.5.272 result (soak 21.05.27):** still exploding and slow; only 3 copy-frames left out. The CHAR lines' bind-pose sizes for the exploded robots were exactly 2.0 / 4.0 / 8.0 m (cubes; usual 0.1-0.8 m), i.e. the full int16 range x mesh scale on every axis. So the position stream decoded as random numbers: likely a freed/reused buffer after the robot broke apart (stale bindless handle). Random triangles filling a cube = worst-case BVH and the exploding shadow.
- **0.5.273:** `CullStretched` also leaves the copy out when its bind bounds pass 85% of +-range on all six faces (`range = |mesh scale| x (x2) x 32767`). Root cause (why the handle goes stale) not fixed: the copy is dropped, not repaired.

- **0.5.271 result (soak 20.46.41):** Alt+Numpad 6 (characters out) -> RT 13-16 ms flat; back in -> spikes to 60-80 ms, `g_guides` up to 8.6 ms. Owner: robot shadows got huge and freaked out in the slow moments. CHAR lines: dozens of EXPLODED copies (usual 0.1-0.7 m -> 2-10 m, once 48 m), most with no stretched edge (scattered islands), plus many COLLAPSED.
- **0.5.272:** `SkinVertices.hlsl` main() also writes bind-pose bounds per slot (`kBindOff` = kBoundsOff + 8192, two parity banks, 32 B per slot; dword 7 = left-out flag). `CullStretched` reads the posed and bind bounds of this frame. If posed longest axis > 1.5 x bind + 0.75 m, every triangle of the copy collapses to index 0 (copy left out this frame). `kSkinStateBytes` + 8192; the bounds readback is 16384 B. Soak CHAR lines add "LEFT OUT of RT this frame" / "kept (bind-pose size)"; Starlight.log's guard line counts left-out copy-frames.

- **0.5.270 result (soak 20.35.57):** the CullStretched guard fired (CHAR lines "the guard acted N times"; Starlight.log totals up to 34M), but fights still hit 5-10 FPS. `g_guides` was 0.5 -> 15 ms, so traversal is still slow. Some exploded copies still had "the guard did not act" (spans 8-16 m, no stretched edges). Also seen in both runs: many records of one mesh (581, ~3.5 m, materials 1723/1729) at 0.3-3 m from the camera, flipping hit group 0 <-> 1 (player-weapon rule). Their record ids sit next to the robots' skinned records (1440xx in the 20.24 run).
- **0.5.271:** BuildInstances AlphaTest bit 7 (Alt+Numpad 6): skinned copies left out. Bit 8 (Alt+Numpad 9): rigid records within 64 of any skinned slot left out (loops over all slots for every rigid record; debug only). `rt::SceneLeaveOut()` / `ToggleSceneLeaveOut()` in Blas.cpp; overlay rows. Purpose: bisect the firefight cost in game.

- **Firefight frame rate (owner, 0.5.269):** 3-20 FPS fighting robots. Soak 20.24.38: RT 17 -> 50-400 ms/frame. Every pass slowed, including `RrGuides` (one opaque ray, no lamps): 0.5 -> 33 ms. So it was BVH traversal, not light count. CHAR lines: robot part copies EXPLODED (usual 0.2-0.7 m, spans 4-24 m), "the guard did not act": inside the 0.5.217 bind-pose box (`bs * 1.5 + 0.5`).
- **0.5.270:** `SkinVertices.hlsl` `CullStretched`, a second dispatch per slot after skinning (UAV barrier, `g_skin.psoCull`, `[RT] bCharacterShadowGuard`). One thread per triangle compares skinned edges with bind-pose edges (`BindPosition`). An edge > 2x rest + 0.5 m collapses the triangle onto its first vertex. Skipped for pre-skinned (game-skinned) copies. Counted in the bounds entry's high half (soak "the guard acted N times"). Not yet tested in game.
- **If firefights are still slow:** then look at lamp counts (combat lights). `LocalLights` walks up to 512 lamps per reflection/GI hit; the soak HB line has no light count yet (the lamp debug tail in `g_dlDiff` is full: 512 B).

- **0.5.268 result (20:21 probes):** almost gone; far probe 17.6 m: blocker 0xb847 (47175) at 0.107 m while the pixel is on 47178 (a neighbouring rock piece), closer probe clear.
- **0.5.269:** `LampTailBlocked` takes `nearOtherGap`: flashlight only, `0.015 * max(viewDist - 4, 0)`; alpha candidates of any world instance (hit group 0) closer than that are skipped. Zero under 4 m. **Owner confirmed: rocks look much better.**
- **0.5.267 result (20:17 probes):** patches gone up close, back further away; grates and objects still shadow. Far probe (16.4 m): live flashlight alpha ray hit the receiving rock (instance 11463 = 0x2cc7) at 0.110 m, just past the 0.10 m gap; a 13.9 m probe was clear.
- **0.5.268:** the flashlight's self-hit gap in `DlShade` is `0.10 + 0.012 * viewDist` (LOD mismatch between the game's drawn rock and our LOD0 grows with distance).
- **0.5.267:** The 00:28:48 dark probe hit the same rock as the 00:28:49 lit probe (instance 63234). The live flashlight alpha ray hit that same instance at 0.051 m and removed the flashlight contribution. The lit sample was clear. The alpha ray now skips hits within 0.10 m on its receiving instance for the flashlight only. The 16-candidate budget is unchanged. Recheck the rock and nearby grate/object shadows in game.

- **0.5.266:** `DlShade` logs the live flashlight's shadow result at the crosshair, with blocker, distance, and light weight. On 0.5.265 the 00:21:07 dark and 00:21:09 lit probes hit the same rock (instance 46155, mesh 12888, material 656). Pre-shadow flashlight irradiance was nearly identical, but final red diffuse from the lamp pass was 0.001042 vs 0.296. Both legacy flashlight centre rays and their near-lamp stretches were clear. Reprobe on 0.5.266 to see which live shadow test stops the flashlight.

- **Earlier rock-shadow observations (23:50 probes):** F8 and Numpad 2 cleared the patch, and the owner reported it appeared to clear with the flashlight switched off. Screenshots showed irregular dark patches across the lit rock. The early probes hit rock (family 0, material 1290) with no glass pass at the sampled pixels. Instance 128035 blocked a weak spotlight in both diagnostic traces, but that spotlight was not flagged as game-shadowed. The later 0.5.266 live probes identified a flashlight self-hit, as recorded above.
- **0.5.264 result:** glass still blinks; G3 crosshair history steady (our reflection fine), so the game's cube leaks on some frames.
- **0.5.265:** removed three session-long water exceptions that the descriptor ring turned into glass exceptions: `BlankIfMaterialCube` now runs before the `t_noBlank` thread-flag return and without `ProtectedSlot`; `g_protected` ranges carry a tick and count for 100 ms (refreshed on every water bind, `ProtectFromCubemapBlanking` called each bind); `HideGlassProbe` no longer returns on `IsWaterTable` (session set). **Owner confirmed: glass no longer blinks.** Water not yet re-checked with these changes.
- **0.5.264: renamed everything to Starlight** (owner: nothing had gone to testers). `Starlight.dll` / `.ini` / `.esm` (xmake target and SFSE plugin name "Starlight"), log `SFSE\Logs\Starlight.log`, archive folder `Starlight Logs`, captures `Documents\Starlight Captures`, log prefix "Starlight:". Kept: the GitHub repo name (JerKnuts/Starlight), the MO2 dev mod folder `C:\GTS\mods\Starfield RT (Dev)`, the esm's editor IDs (`SFRT_*`) and the script `SFRT_OptionsQuest`. Old logs before this version are in the old `Starfield RT Logs` folder.
- **Name decided (owner, 2026-12-02): "Starlight - Starfield Ray Tracing".** 0.5.263 changes only what players see: on-screen messages ("Starlight - ..."), the overlay row, the Gameplay Options group (esm NNAM), the tester zip name and readme. File and log names followed in 0.5.264. Nexus page text: `NEXUS DESCRIPTION.txt`.
- 0.5.262 glass material-cube blanking: still waiting for the owner's check.
- **0.5.261 result:** still blinking; no "[G2] glass slot ... inside water span" lines, so the water check was not the cause. Every swap in that run was a material cube (TEXTURECUBE, not the probe array).
- **0.5.262:** `HideGlassProbe` registers each glass material cube with `rt::AddCubeBlanking` (DeviceHooks, up to 256, AddRef'd); `BlankIfProbe` now also replaces any SRV create/copy of those cubes with the black cube (same `t_noBlank` / `ProtectedSlot` exceptions: water passes, GatherIndirect). Watch: water still fine; opaque metal surfaces that shared the cube.
- **0.5.260 result:** cubemaps gone, but they blinked back for single frames (clip 22:25).
- **0.5.261:** `WaterSlotRecent` only skips a slot inside a water span from the same frame (the descriptor ring reuses older slots for the glass); logs the first 20 overlaps with their frame age. If "left alone" (same frame) never shows up, the water check can go entirely.
- **0.5.260:** `HideGlassProbe` no longer pauses for 120 frames after any Water pass bind (`g_lastWaterFrame`, 0.5.235). The game binds the Water pass every frame in any cell with water, so the swap and the global probe blanking (registered from inside it) never started there: owner saw cubemaps on a display case (family 13 material 14), log "0 blanked", 0 swaps. Now `ProtectWaterTable` records each water table's 32-slot heap span per frame (`NoteWaterSpan`), and the swap skips only a +7 slot inside a span seen in the last 4 frames (`WaterSlotRecent`). Risk: the 0.5.234 water flicker may come back (its cause was never pinned down); test water.
- **0.5.258 result (22:11 probes):** the red was lamp #9/#22/#24/#29, a spot with flags 0x6811xxxx, colour (4074, 0, 0), 17-20 m away, game-shadowed; it added 12-82 red at the centre against the flashlight's ~18.
- **0.5.259 fix:** `DlShade` weighs lamps for the shadow-ray list and the 3% cut by `max channel(d * diffuseColour + s)` instead of the Rec.709 luminance of the irradiance. The red lamp had dropped under 3% (red = 0.21, specular ignored), went unshadowed and leaked through walls. **Owner confirmed: red gone, red-lit rooms unchanged, no noticeable frame drop.**
- **0.5.257 result:** red still there.
- **0.5.258 (diagnostic):** `DlShade` records up to 6 contributing lamps at the centre pixel (debug tail +192, 48 B each: index | type, flags, att, N.L, colour, distance, s + d, r4y); debug tail now 512 B; logged as "lamp at the centre".
- **Red glare solved (probe 21:58):** flashlight terms neutral (E (58, 62, 64), F 0.60, s 0.25) while addD had +1.7 R: another noInvSq spot (red, > 8 m, not in DumpLamps' 8 m list). 0.5.248's fade replaced the game cone with smoothstep(r4y..1) over the whole outer cone; a red noInvSq spot with a narrow inner cone (coneEnd/pLo) got spread wide.
- **0.5.257:** `DlAtten`: cone = gameCone x lerp(1, smoothstep^FlashlightFade, 1) x FlashlightScale (never wider than the game's). 0.5.253's RT0 routing of type-0 specular reverted. Debug (Alt+Numpad 2, lamp pass centre record, flashlight terms) kept.
- **0.5.255 result:** `DlShade` adds red itself: metal desk addD (1.96, 0.02, 0.02) (spec only; f0 (0.609, 0.598, 0.590)); white panel addD (3.86, 1.01, 1.02) = white diffuse + red spec. Inputs neutral.
- **0.5.256 (diagnostic):** the flashlight's E, D, F, vis, s, att, d, N.L at the centre pixel (debug record +128), logged as "flashlight terms there".
- **0.5.254 result:** Alt+Numpad 2 removes the flashlight entirely (the game's own flashlight is off while RT lamps run), so inconclusive. Red = only in the flashlight's specular (glossy white panel rough 0.10; metal desk), diffuse stays white.
- **0.5.255 (diagnostic):** `DlShade` writes a debug record at the screen centre after the image in g_dlDiff (offset pitch*height, tag 'DPAL'): addD, addS, RT0/RT1 before/after, albedo, f0, rough, metal, type; copied to `g_dlDbgRb` every run; `LogLampPassCentre` prints it with the lamp probe.
- **Red flashlight glare, tests:** Numpad 2 removes it; gun holstered (no laser) still red; Ctrl+Numpad 0 (RR off) still red; 0.5.253 didn't change it. Probe data at red spots: flashlight colour neutral, albedo grey/white, game reflection (GameSpec) grey; G3 "screen colour" (HDR target before our glass pass) already red (2.1 / 0.04 / 0.04).
- **0.5.254 (debug):** Alt+Numpad 2 sets lamp pass Flags bit 23: `DlShade` skips noInvSq spots (the flashlight). Next decision depends on whether the red survives it.
- **Probe 21:39 (lamp colours):** flashlight #50/#42 colour (281, 298, 308) neutral; desk albedo grey; a red point light (18.5, 0, 0, k 0.38) 5.5 m away, att 0. Screen HDR (2.1, 0.04, 0.04) only with RT lamps on. Conclusion: Composite#0 tints Indirect SV_Target1 (where DlShade added lamp specular) per material for this surface (G-buffer type word 0xdef0; mat.w 1.0).
- **0.5.253:** `DlShade` adds the lamp specular to RT0 (indirect diffuse target) instead of RT1 for G-buffer type 0; other types (skin 1, hair 8, ...) unchanged. Unverified side effects: the composite's multi-bounce AO now scales lamp highlights on type 0.
- **0.5.251 result:** red still there; owner: shadows much better. The F8 dump at the desk (21:23 probe) shows albedo (0.59, 0.59, 0.59): grey, so the achromatic F0 was moot; reverted. Only the flashlight (#41) lights that spot: suspect its record colour.
- **0.5.252:** `DumpLamps` 96 B per lamp (max 32): +80 = colour float3; `LogLampDump` prints "colour (r, g, b)".
- **Owner test:** the red on the metal desk side goes away with Numpad 2 (game lamps) -> our lamp specular. **0.5.251:** `DlShade` F0 = luminance of lerp(0.04, albedo, metal) (achromatic); `RrGuides` keeps the tinted F0. Matches the game's direct specular, packed as log luminance + light chroma (RT_FINDINGS, Composite#0).
- **0.5.249 result:** flashlight shadows visible for a cup and the companion, not for a thin shelf (probe 21:23: flashlight #29 at 1.38 m, shadow ray 0.97 m clear; a second flashlight record 0xc710045 at 3.79 m = the companion's). Desk side under the flashlight strongly red (screen HDR 2.19/0.25/0.25; G-buffer type 0, rough 0.32, metal 1.0, mat.w 1.0; RT reflection there grey 0.61): cause open, owner asked to test Numpad 2.
- **0.5.250:** `DlShade` keeps a per-entry soft radius `topRad`: noInvSq spots (the flashlight) use `DlAlphaRadius` (grate softness), others `DlLampRadius`.
- **0.5.248 confirmed:** the flashlight looks fine. No visible shadows: it sits ~0.15 m in front of the eye, shadows fall behind their objects. Owner shared "Vanilla Flashlight Improved" (Nexus 701): fomod with 3 texture presets (.ba2, the projected beam pattern) + a 732-byte esm.
- **0.5.249:** `DlAtten` moves the camera lamp (`IsCameraLamp`) by `kFlashlightOffset` (0.22 right, -0.18 up, camera space) for RT lighting and shadows (DlShade, LocalLights, DumpLamps). Shader constant; could become an ini setting / own flashlight mod later.
- **Flashlight record (probe 21:14):** spot, flags 0xc710000, ~0.15 m in front of the camera, noInvSq, game-shadowed (bit 20), k 0.0016, near 0.20, pHi 4, pLo 0.33, r4 0.423/0.906, coneEnd 0.959, lum 295. Owner's RT on/off shots: RT = saturated white flat disc, game = dim soft beam (projected pattern texture not applied by us).
- **0.5.248:** `DlAtten` spot branch: for noInvSq spots, cone = lerp(game cone, smoothstep(r4y..1)^FlashlightFade (1.5), 1) x FlashlightScale (0.3). Shader constants for now (no ini). 0.5.247's `IsCameraLamp` stays (harmless; the flashlight is game-shadowed anyway).
- **0.5.246 confirmed:** shadows meet the feet. Owner asked for a ray-traced flashlight.
- **0.5.247:** `IsCameraLamp(type, pos, axis)`: spot (type 2) within 1.2 m of the camera (lamp records are camera-relative) with axis.z > 0.8 (pointing forward) = the flashlight; it gets shadow rays in `DlShade` and `LocalLights` like game-shadowed lamps; `DumpLamps` flags +16, logged as "FLASHLIGHT". Unverified: that the flashlight is in the lamp list at all, and its near offset (shadow rays stop max(0.3 m, near + 0.1, 30%) short of it).
- **Owner probes 20:58 (0.5.244, interior):** foot pixel: crosshair ray hits character instance 62537 (mesh 8094, hit group 2) at 2.41 m vs depth 2.42 (copy aligned). Gap pixel: both shadow-casting lamps "reach the lamp"; GI rays from the gap hit 62537 at 0.23-0.31 m. Shadow pixel: blocked by 62537 at 0.21 m.
- **Cause:** since 0.5.232 characters (non-opaque) are skipped by the culled main lamp ray and only `LampTailBlocked` sees them, which skipped hit group 2 within kCharSelfGap (0.2 m) for every pixel.
- **0.5.246:** `PixelOnCharacter(posRel)` (short camera ray around the depth, CULL_OPAQUE, hit group 2) sets `g_lampPixelOnChar` in `DlShade`; `LampTailBlocked` skips characters within kCharSelfGap only then, else within 0.02 m. `DumpLamps`/`LocalLights` unchanged (probe still uses the old rule).
- **0.5.244 result:** feet and shadows still don't meet (owner screenshot: shoe on a grate). 0.5.242/0.5.243 contact rays didn't help, so suspect the copies' placement.
- **0.5.245 (diagnostic):** Blas.cpp skin bounds readback logs every 600 frames, for the nearest 8 character instances, the lowest object-space z over all their slots ("[chars] copies' lowest point relative to their origin"). ~0 = soles at the origin.
- **0.5.243 run (20:51):** owner probed a shadow "freaking out" (lamp #29/#31, spot, game-shadowed, 3.1 m): the same spot's shadow ray was blocked by record 62791 (family 0, 0.40 m) in one probe, by plant 62558 (family 3, 1.24 m) in another, and reached the lamp in others; journal: 62791 switched mesh 1019 -> 614 at 3.2 m from the camera.
- **0.5.244:** BuildInstances scene hold: `kSwapDwell` (30). When the requested mesh differs from the traced one (LodPrev +16 .x) and both have a BLAS and the place hash is unchanged, keep the traced mesh and count (+16 .w) until 30 consecutive frames; a request for the traced mesh resets the count. Caveat as for the hold: hit shaders read `RecordMesh()` for the held BLAS during the wait.
- **0.5.242 result:** gap at the feet unchanged. Owner found a chair with the same gap under a lamp (tfc 1 probes 00:13): the only lamp there (#62 spot, game-shadowed, 7.8 m) "reaches the lamp" from the gap point.
- **0.5.243:** lamps: `kLampCoverGap` 0.1 -> 0.03; the parallel-face self skip in `LampShadowHit` now also needs `|t * dot(dir, surfN)| < 0.01 + 0.006 * viewDist`. Sun: `ContactShadow` (RtSunShadow.hlsl) over the bias stretch (BiasBase + viewDist * BiasPerUnit + 3 cm) from the depth point: front faces only (CULL_BACK_FACING), skips `g_pixelInst` (camera ray hit at the depth), hit groups 1 and 3; combined with `CharContactShadow`; not on character pixels. Watch for acne at floor seams / decals.
- **0.5.241 confirmed:** no gun flashes. Owner: character shadows start a few inches below the feet (screenshot).
- **0.5.242:** RtSunShadow.hlsl: `ShadowRayOrigin` sets `g_pixelOnChar` (camera ray's committed hit is hit group 2); main traces `CharContactShadow` (CULL_OPAQUE, characters only, 1 m from the depth point + 1 cm toward the sun) for non-character pixels; a hit = fully shadowed (soft path: lit 0, blocker distance 0.15 for a sharp edge). Cause: BiasBase 0.1 m toward the sun + kCharSelf 0.2 m skip of hit group 2 in TraceSun cut the shadow at the feet.
- **Log review (22:15-22:41 soak runs, Va'ruun'kai):** pops 92k-124k per hour of live RT, in bursts of 100-250/s while walking outdoors; few tied to scene changes. Concrete bug: first-person gun records (68913-68917) flipping hit group 0 <-> 1 at 1.7-1.9 m. **0.5.241:** BuildInstances first-person weapon radius 1.5 -> 3.0 m (still requires a player skinned copy within 1.2 m of the camera). Other: glass -> drawn-solid flips still ~77/run (mixed materials, new copies); character copy anomalies are the player's own first-person copies (0.4-0.6 m), out of shadows anyway; a 22.6 s frame with 89 ms of scene CPU (ScanMeshes after a load).
- **RT water parked (owner, 0.5.240 run):** still hardly noticeable; far water seems to reflect, near water not. Left ON (`bRTWaterReflections=1`, owner's call). Work continues on 0.5.x; 0.6.0 is reserved for when water reflections work. Next steps are in docs/PLAN.md (open issues).

- **0.5.239 result: no visible RT water at all.** Cause: the Water pass writes depth (DSV bound), so `GlassDepthIndex` depth at water pixels is the water surface; the 0x40 camera ray stopped 0.05 m + 0.5% short of it. 0.5.240: TMax = depth + 0.15 m + 0.5%. Watch for reflection on the bank just above the waterline (water tile under the ground within the margin).
- **Water survey (Water pass, 22:34):** graphics root 4 (water material table): +0 1024x1024x5 R16_UNORM (56), +1 1024x1024 R16_FLOAT (54), +3 2292x960 R11G11B10 6 mips (scene colour, refraction), +10 probe array, +11 192-slice R16 cube array, +12 512x512 R11G11B10, +14 9x9x96 and +24 256x192x96 RGBA16F arrays, +17/+23 2292x960 targets; graphics root 3 +28/+29/+30: 1024x1024x5 arrays R16_UNORM (56), **R8G8_SNORM (51) = likely the wave normal cascades**, R16_UNORM. Root 3 +0 53248 B CBV, +3 1280 B CBV, +4 256 B CBV (probably the water parameters: cascade sizes / scroll). Next: find the cascade world sizes and sample the R8G8_SNORM array in the Glass water block instead of the procedural ripples.
- **Owner: companion not reflected in the water** (0.5.237; owner in first person, so the player's absence is by design). Likely cause: the physical Fresnel weight (F0 0.02) made the RT reflection invisible under the game's own cubemap reflection. 0.5.239: k = saturate(lerp(fRTWaterReflectivity 0.35, 1, F) x strength); `WaterRough`/`WaterBase` packed as halves in the GlassRoughScale field. Crosshair ring stage 6 = WATER (ringInst = water tile, ringT, ringHit/HitLod = reflection hit, ringValid = k, ringLum). The water survey (0.5.238) has not run yet.
- **0.5.237 run:** survey cap used up by WaterMV (compute/graphics root 1/3: big scene buffers, 3440x1440 depth/MV textures, 64x64 and 4x4 placeholder textures, a 32x32x32 R16 3D texture). Owner: "characters should also reflect in the water" (first person: the player body is hit group 1, skipped by all reflection rays, by design 0.4.4/0.5.49).
- **0.5.238:** `WaterBindSurvey` only for `t_curPass == g_waterPass`, textures + CBVs, 300 lines.
- **0.5.236 run (22:22):** clean, thin glass + water 0.42 ms. No visual feedback yet; owner asked to continue the water.
- **0.5.237:** `Glass` water block: procedural ripple normal (4 directional waves, slopes summed, scaled by `WaterWaves` = high half of SmoothTypes; strength = low half) when the tile faces up. `WaterBindSurvey` (main.cpp) logs every distinct binding of the Water* passes (first 160: "[water-survey] pass kind root +entry: SRV/UAV texture/buffer/CBV, size, format") to find the wave normal / displacement textures (WaterDisplacement_ConvertNormals output). Next: map the game's wave texture (needs its UV mapping from the water shader's constants) and replace the procedural ripples.
- **0.5.236: RT water reflections prototype.** Owner: if water reflections work, bump to **0.6.0**. Water tiles (family 12 material 38) get mask 0x40 (BuildInstances `water`); 0xEB/0xF6 trace masks became 0xAB/0xB6 so other passes still skip water. In `Glass` (RtReflectDebug.hlsl), Flags bit 22: camera ray mask 0x40 up to the opaque depth; a hit = water pixel: GeometricNormal (flat tile), Fresnel F0 0.02, fixed per-pixel GGX jitter (`WaterRough` = GlassRoughScale field), reflection ray kReflectMask, ShadeHit + ShadeCache/glow + last-frame lookup; scene dimmed by `F x WaterStrength x WaterReplace` (MinWeight field), RT added via the glass reflection layer (GlassComposite blur). Sky misses keep the game's colour. Settings `bRTWaterReflections`, `fRTWaterStrength` (SmoothTypes field as float bits), `fRTWaterRoughness`, `fRTWaterReplace`. Missing: wave normals (WaterDisplacement_* passes), glass in front of water, needs thin glass on.
- **0.5.235 confirmed in game:** water steady and normal with RT on; grate shadows "perfect" at fRTLampGrateSoftness 0.012. Owner asked about RT reflections on water (not started): water is forward-drawn (not in the G-buffer), its waves come from the WaterDisplacement passes, and its tiles are mask 0x10 since 0.5.228; an RT water pass would be a new feature like the thin-glass pass (camera ray to the water tile, the game's wave normal, composite after the Water pass).

- **0.5.234 result:** grate shadows too soft at 0.04. Water flicker stops with Numpad 8 (glass swap) off. Slot log: the water binds graphics root 4 with the probe array at +10 (198 slices) and a 192-slice cube array at +11 (and per-material cubes via compute root 1/3, graphics root 5), always "real" at bind; glass swaps hit other slots (glass table +7). Mechanism of the interference unknown.
- **0.5.235:** `HideGlassProbe` returns while `g_lastWaterFrame` (set by `ProtectWaterTable` for binds in the `Water` pass itself) is within 120 frames. `fRTLampGrateSoftness` default 0.012. Open: whether the Water pass binds tables when no water is on screen (then the glass swap would never run): check the "[G2] glass cubemap swap paused" line and glass in Neon/Jemison.
- **0.5.233 result:** water back but flickering (screen recording 22:05). Log: only 4 restores, each at a different table and offset (+18, +31, +10): the water's tables move per frame; likely a race between `HideGlassProbe` (glass, in place) and `ProtectWaterTable` on the same slot, decided by recording order across threads. Unverified.
- **0.5.234:** diagnostics: "[water] graphics/compute root R table T (heap H) +E = heap slot S: cube ..., real / OUR BLACK CUBE" (first 60) and "[G2] glass swap: table T +7 = heap slot S" (first 40). Compare the slots. Grate softness: `fRTLampGrateSoftness` (0.04 m, `rtLampAlphaRadius`, passed in the lamp pass's Ambient field = `DlAlphaRadius`), jitter of the `LampTailBlocked` ray in `DlShade`.
- **Water cause found** (owner's one-by-one test: Ctrl+Numpad . then each key; Numpad 0 and Numpad 8 each bring the black back): the global probe blanking (on with RT reflections) and `HideGlassProbe` (Numpad 8, in-place black cube at table +7 during the OIT transparency pass) both reach the water's cubemap. The table is shared (in-place write affects every user of it).
- **0.5.233:** `ProtectWaterTable` (main.cpp), called from the root-descriptor-table hooks during any `Water*` pass: records the table (`g_waterTables`), protects its 32 slots from blanking (`rt::ProtectFromCubemapBlanking` -> `ProtectedSlot` in `BlankIfProbe`), and rewrites any of our black cubes there with the original (`g_swapOriginals`, recorded by `HideGlassProbe`, or the probe array). `HideGlassProbe` skips water tables. Log: "[water] gave the water its cubemap back". Trade-off: glass sharing a water table gets the game's cubemap reflection again.
- **0.5.232 confirmed in game:** grate shadows work (no hang reported). Water: none of Numpad 0/1/2/3 brings it back (so not reflections, GI, lamps, sun or the cubemap blanking, which Numpad 0 also switches off), but F8 does. Remaining F8 parts: DLSS Ray Reconstruction (Ctrl+Numpad 0; water is forward-drawn, not in the G-buffer, so RR's guides at water pixels describe the lake bed), thin glass (Numpad 4), the game lamp list swap. Next test: Ctrl+Numpad 0, then Numpad 4.

- **0.5.231 result:** grid shadow on the lower wall only. **GPU hang 21:43:30 (reason 0x887a0007 reset, whole PC locked)** in the grate room, ~1 s after three probes; the 21:31 hang (Numpad 0) was in the same room. Three hangs today: 21:01 load (0.5.227), 21:31 (0.5.230), 21:43 (0.5.231).
- **0.5.232:** `LampTailBlocked` uses ACCEPT_FIRST_HIT + Abort after 16 candidates (was a nearest-hit PROCEED_ALPHA through every grate layer). `DlShade`: `LampShadowHit` runs with `g_lampRayFlags = RAY_FLAG_CULL_NON_OPAQUE` (opaque only, soft), then `LampTailBlocked` from kLampCoverGap to max(tailEnd, range) toward the lamp centre (alpha-tested + characters, hard). Box lights: tail end = range. `LocalLights` and `DumpLamps` unchanged. If hangs continue, suspect the 0.5.225-0.5.227 GPU changes (SolidBits material/see-through bits, want list, entry fallback) and bisect.
- **0.5.230 probes (21:30, grate room):** wall 4.19 m: lamps #36/#44 (spot, game-shadowed, near 0.25, dist 2.2-2.8) shadow ray clear, near-lamp stretch clear at the crosshair; #37 stretch BLOCKED by an alpha-tested surface. Grate (instance 44060, mesh 5029) ~0.42 m from lamp #37. Cause of the missing grid: soft lamp shadows (DlLampRadius = fRTLampSoftness 0.25 m) blur a grate 0.4 m from the lamp over ~1 m.
- **Numpad 0 crash (GPU hang 21:31:22):** RT ON -> "debug: world normal" (kCycle 0,5,1,...), hang 2 frames later; DRED shows only FG pacer / DXGI lists (same signature as the load hangs). Debug views not used in the last 30 logs; cause not found. Now `[Debug] bReflectionDebugViews=0` (default): Numpad 0 toggles 5 <-> 0 only.
- **0.5.231:** `DlShade` traces `LampTailBlocked` toward the lamp centre (unjittered `topL`, from `topRange` to `topTail`).
- **Water:** still open; waiting for the Numpad 0/1/2/3 test at the lake.
- **0.5.229 result:** water still black; grates still no RT lamp shadow. Log: "[cubes] probe views so far: 954 blanked, 212 kept, 106 of them while a water pass ran": the water passes read the probes and keep them, so blanking is not the water problem. Water-area pixels are G-buffer type 11 (only ever seen at this lake), rough 0.75-0.84; the camera ray misses them (lake bed not in the TLAS; hit at ~73 m behind).
- **0.5.230 (diagnostic):** `DumpLamps` traces `LampTailBlocked` per lamp and packs +4 (stretch exists) / +8 (blocked) into the flags float; `LogLampDump` prints "near-lamp stretch a-b m: BLOCKED/clear" or "no near-lamp stretch". Asked the owner for: a Numpad . probe with RT on at a grate-lit wall; at the lake with RT on, Numpad 0 (reflections), Numpad 1 (GI), Numpad 2 (lamps), Numpad 3 (sun) one at a time to see which brings the water back.
- **0.5.228 result:** water still flat although the Water pass hook ran (log: "[G1] Water executes", 2 draws + 2 dispatches). Grate room (probes 21:19, RT off): ceiling grates are alpha-tested (inst 34590 material 1067 tex 1348 threshold 0.1; 34970 material 858), lamps just above them.
- **0.5.229:** (a) `DlAtten` also sets `g_dlTailEnd` (dist - max(0.3, nearOff + 0.1)); `DlShade` traces `LampTailBlocked` (RAY_FLAG_CULL_OPAQUE, alpha tested) over [range, tailEnd] after a lit `LampShadowHit`: only alpha-tested surfaces block in the 0.5.42 skipped stretch. Not in `LocalLights` (hit shading). (b) WaterPrepare/WaterMV/WaterRenderGraph hooked too; `g_keepProbesPass` marks every `Water*` pass; `CubemapKeptCount` (DeviceHooks) and `g_waterProbeViews` are logged every 1800 frames ("[cubes] probe views so far"). If water views stay 0, the probes aren't the water's problem: test `bHideGameCubemaps=0`, then look at what else RT changes under the water (GI / specular at the lake bed, the TLAS water tiles are already out since 0.5.228).
- **Load hang at 21:01 on 0.5.227** (device removed during the first load, ~5 s after the TLAS grew to 393,216 for ~208k active; DRED names only the FG pacer and DXGI lists, the same signature as the 0.5.208-0.5.210 load hangs). The next load of the same save (21:03) was clean. Cause unknown; watch for a repeat.
- **0.5.227 run (21:02, Va'ruun'kai):** fast lane: 1,506 meshes, no-BLAS out time 6-8 frames (was 10). Water: the visible "surface" under the crosshair is the lake bed (G-buffer type 11, rough 0.8); the water tiles (family 12 material 38, mesh 1928, 41.6 m, 2 tris) were in the TLAS at mask 0x01 and flipped 0x01 <-> 0x10 via the phantom detector (54 pop events).
- **0.5.228:** (a) the game's `Water` pass (vtable 0x4EE3618, Execute 0x2B737F0, from tools/pass_vtables.py) is hooked at the end of `g_passes`; `PassScope` suppresses cubemap blanking in it (`g_waterPass`), as for GatherIndirect. (b) `BuildInstances`: family 12 material 38 -> glowCard (mask 0x10). Unverified: whether the water pass copies its probe descriptors inside its Execute (as GatherIndirect does); if the water still reflects black, the blanking has to be skipped another way.
- **0.5.226 run (20:40, soak + probes at 20:47):** 42.5 fps avg, plugin GPU 15.1 ms. Probes in a sunken plaza at (385, 381, 101): camera and sun rays met instance 66465 (mesh 630: 864 indices / 146 vertices = ground tile, LOD dword 0xdff7ffff, family 31) 0.6-2.8 m above the floor, front faces shadowing, reflection rays hitting it (HDR 0.08 vs game 0.6). Glass flips: 0x02->0x03 171 (was 1,245) but materials 76/1545 ~2,400 flips each way (0.5.225's material bit driving see-through copies). "no BLAS yet" joins 185 (0.5.226 entry fallback didn't help: new objects have no built LOD at all).
- **0.5.227:** (a) `BuildInstances` phantom rule: `UsePhantomBits == 2` covers `fam12 || terrain`. (b) `GlassScoreUpdate` keeps a third bit array, "known see-through" per record (after the material bits, +64 KB); `drawnSolid = recordBit || (materialBit && !knownSeeThrough)`. (c) Fast lane: `BuildInstances` appends meshes with no BLAS within 60 m at Counter `kWantOff` 3456 (count + 150), read back at +7168; `CheckWanted` (Blas.cpp, every frame, not while the scene settles) settles them for `kSettleFramesWanted` (3) and pushes them to the queue front; `g_wantedQueued` in the BLAS log line.
- **0.5.226: (2) late joins:** in `BuildInstances`, after the scene hold, a rigid record whose chosen mesh has no BLAS traces LOD entry 0's or 1's mesh if that one has a BLAS (AlphaTest bit 64). Soak data: "no BLAS yet" left->joined gaps were 10-16 frames (kSettleFramesQuiet + scan), queue almost always 0, so build order wasn't the issue. Like the hold, the hit shaders still read `RecordMesh()` (entry 1) for the substituted BLAS for those frames. **(3) material 862** is a glass-tagged 12-triangle 4 m panel: a real window, not a phantom; the sweep's 0x03 camera ray hit glass that has no depth. RtProbe now stores at +1516 whether the first hit is see-through glass (a 0x01-only ray goes further); Soak's SWEEP counts those as "through glass" instead of IN FRONT.
- **Pop causes from the 0.5.224-era soak run (20:09):** (1) glass <-> drawn-solid flips (journal: 1,245 x 0x02 -> 0x03, 136 back; materials 672/141/261/105 next to pops); affects lamp shadows, reflections and GI only (the sun pass traces 0x03). (2) 182 objects joining with "no BLAS yet" (the hold covers mesh switches only). (3) Sweeps: family 0 material 862 mesh 3191 (12 tris, ~4 m) in front of the visible surface 71 times: a phantom candidate. Plus 165k mesh switches and a noisy light watcher.
- **0.5.225 fixes (1):** `GlassScoreUpdate` keeps a drawn-solid bit per material (`family << 15 | material`, 128 KB after the record bits; `kSolidMaterialBytes`), set with a record's bit and cleared when any record of the material scores see-through; record bits are now cleared only by the smoothed score (`s > 0.5`), not one frame's ratio. `BuildInstances` gives drawn-solid when the record bit or the material bit is set. Next: (2) BLAS build priority for new objects near the camera, (3) identify material 862.
- **Tester build for an RTX 5090 owner:** `py -3 tools/make_tester.py` writes `build/tester/Starlight <version> Tester.zip` (DLL, an ini with every key but F8 off, Ultra only, overlay off, soak monitor on without event pictures, no esm so the in-game Quality option doesn't exist, and a README). Their feedback comes back as `Starlight.log` plus the `Starlight Logs` folder with the `Soak <time>.log` files (run `tools/soak_report.py` on them).

- **0.5.223 confirmed fine in game.** Owner: fps "rougher lately", performance next. Soak 20:09 run: 31.7 fps avg, plugin GPU 22.3 ms (gi 7.71, refl 5.77, lamps 4.67 p95 12.64, tlas 1.95, sun 0.93), plugin CPU 11.4 ms (scene 5.74, skin 3.48, tlas 3.75, glass 2.72, soak 2.70). Across runs GI is ~4-5 ms outdoors and ~7 ms in interiors (lamp-heavy).
- **0.5.224 performance:** `LocalLights` rejects point/spot lamps with k d^2 >= 1 or behind the surface reading only rows 0 and 2 (was: full `DlLoad` of all up to 512 lamps per hit). `LocalLights` and `DlShade` skip the shadow ray for a lamp under 3% of the surface's total lamp luminance. Next candidates if still slow: GI rays per cell (Ultra 4), lamp shadow rays (Ultra 8), the soak monitor's own cost (~2.7 ms CPU, thumbnails) which goes away for release, TLAS CPU with many characters.
- **0.5.223: hit lamp model = on-screen lamp model.** `LocalLights` (RtReflectDebug.hlsl; used by `ShadeHit` for reflection, glass and GI hits) now uses `DlLoad`/`DlAtten` (moved up from the lamp pass), the Lambert 1/pi that DlShade applies (it was missing: hits 3.14x too bright), and shadow rays for the strongest `min(iHitLampShadowRays, 4)` game-shadowed lamps (was: first found above a threshold), with DlAtten's range (stops short of the fixture and skips the last 30%) and a one-time cover-gap skip. Neon probe that motivated it: floor 31607 hit, "game lamps" 5.99 of HDR 6.2 vs screen 0.5-1.6, three game-shadowed spots (lum 6.6k-21.7k). Not yet done vs DlShade: light channels (a hit has no G-buffer channel mask), metalness (albedo used as diffuse colour). The 0.5.222 cap stays. **Watch GI:** lamp bounce dropped ~3x.
- **0.5.222 confirmed in game (Neon):** the second wall's reflected floor looks right, and the ceiling light stays in the floor reflection when off screen. Still to confirm: carried-item shadows (0.5.220); watch elsewhere for off-screen lamp-lit reflections that became too dark under the 2x cap.
- **0.5.221 fixed the first Neon wall.** New probes (22:37-22:39): (1-2) another glossy wall (material 304/216, roughness ~0.03-0.06): rays hit floor 31607/31698 (material 1040) at 6-11 m, our shading HDR 8.1-9.0 vs the real floor ~0.5 (probe 3: floor 31652, screen HDR 0.51), used 0.96-2.1 after the 4x-probe cap; three game-shadowed spot lamps (lum 6.6k-21.7k) within 8 m of the wall. (4) a ceiling light (instance 39479, material 454: +0 191, +4 3.5 EV, +16 0xe41 emissive) vanished from the floor reflection off screen: the 0.5.193 cap also scaled emission/glow. **0.5.222:** the cap applies to `radiance - own` (own = `g_shEmission` x correction + `GlowOf`), and is 2x the probe luminance (was 4x). Root cause of the over-lit floors (our hit-lamp model vs the game's) still open.

- **Neon probes (0.5.220, 22:33):** a glossy red wall (material 473, roughness 0.04-0.06) reflected the floor bright. [R] dumps: reflection rays passed through floor records 32681/32669 (family 0, material 628, flags 0x11) listed as "hidden from reflection rays" (mask outside 0x09): probe 1 no hit -> game probe HDR 3.1 vs the floor's ~0.2; probe 2 hit instance 39677 at 18.9 m. Entry 0's bucket classifies the floor as solid (0x01), so the 0.5.214 entry-1 bucket classified it as effect/other. **0.5.221:** BuildInstances classification and the journal material back to entry 0; the 0.5.216 sticky kind stays as the flip guard. `RecordBucket()` remains in AlphaTest.hlsli but nothing calls it. The 0.5.220 carried-item fix is untested in game (no item seen in Neon yet).

- **0.5.219 confirmed by the owner: full character shadows.** Exploded copies dropped to 656 counted (from 2,286-6,258), guard nearly idle. Carried-item probes (22:19-22:21, NPCs ~3 m away): primary rays passed through the item and hit the wall 1-2 m behind ("behind the visible surface"); the [skin] dump shows attachments such as record 51873 (mesh 12788, 243 verts, `inst +4` = 0x01000f29: one bone, entry 0 handle game-skinned, entry 1 handle not). `SkinVertex` skinned only via the weight stream, so a weight-less attachment stayed at its rest pose at the root. **0.5.220:** no weights + bones != 0 -> transform by bone `first`.

- **Owner, 0.5.218: character shadows fine far away, lose arms and legs up close** (screenshot: head and torso only). Cause since 0.5.197: SkinCands hand the CPU entry 1's mesh (index list, vertex count, weights) but `SkinVertex` read positions via entry 0's handle (LOD +8): up close entry 0 is the detailed LOD, a different vertex buffer. **0.5.219:** `fromLod = Lods[+4] == Mesh`; positions from LOD +8 only then (bit 30 = game-skinned, pre-skinned path), otherwise from the mesh record's own handle (mesh +0; bit 30 = scale x2 only, skinned here). The guard's bound uses the same handle. Possibly also the cause of many "exploded" copies. 0.5.218's revert of `LoadAlphaMaterial`/`HitAlbedo`/`DumpMaterial` to entry 0 stays (the owner saw partial shadows before and after it; whether 0.5.213 contributed is unknown).

- **0.5.217 didn't fix the partial NPC shadows** (owner screenshot, Jemison plaza). Its log: guard pulled only 441 vertices all session, so the guard wasn't the cause. Cause: `RecordBucket` in `LoadAlphaMaterial` (0.5.213): skinned copies are FORCE_NON_OPAQUE (hit groups 1/2), so their shadow rays run the cutout test, and entry 1's material cut the body away. 0.5.218: `LoadAlphaMaterial`, `HitAlbedo`, `DumpMaterial` read entry 0 again; BuildInstances classification and the journal keep entry 1 (`RecordBucket` stays for future use). Not yet verified in game.

- **Owner, 0.5.216 run: "character shadows don't contain their whole bodies anymore"** (screenshot: Jemison plaza, an NPC's ground shadow missing limbs). Cause: 0.5.215's learned guard boxes (`g_guardBoxes`) learned from collapsed frames (CHAR "usually ~0.1 m" for whole bodies) and then clamped normal bodies. **0.5.217:** the shader box is the mesh's bind extent (|mesh +48| x (bit 30 ? 2 : 1) x 32767) x 1.5 + 0.5 m on each axis; C++ only passes GuardOn (constants 10-15 unused). The CPU learning still runs (feeds the pulled-vertex log) but isn't used for clamping.

- **0.5.215 run (21:36-21:39): clean.** Guard: 3.7 M vertices pulled in over 2,078 copy-frames; CHAR lines show it holding (e.g. a copy at 22 m bursting to 5 m kept to 1.5 m). Collapses (copy to ~0 m) aren't guarded (shadow just disappears). Kind flips down ~4x (63/s vs 257/s); remaining: records 52377/52479/52584/52699 (family 12, entry-1 material 7 <-> 83/84/105). Journal: groups leaving with "no BLAS yet" and rejoining (family 0 material 316 ~160 each way). 37 fps, RT GPU 15 ms.
- **0.5.216: scene hold** (`[RT] bHoldSceneChanges`, `BlasSettings::holdScene`, AlphaTest bit 6). LodPrev is now 32 B per record (16 MB) and allocated whenever the hold, the census or the journal is on. +16: last traced mesh + 1, sticky kind word, place hash (t to 25 cm), frames held. BuildInstances: if the selected mesh has no BLAS and the record's place is unchanged, use the last mesh with a BLAS for up to `kHoldFrames` (120); `effect` must differ for `kStickyFrames` (30) before it changes. Census and journal offsets moved to the 32 B stride.

- **0.5.215: character shadow guard** (`[RT] bCharacterShadowGuard`, `BlasSettings::skinGuard`). The skin bounds read-back (`g_skinBounds`) runs whenever the guard is on; `UpdateSkinned` learns `g_guardBoxes[(instance << 32) | mesh]` (EMA of min/max, k 1 / 0.3 / 0.05; frames bigger than max(1.8x, +1.5 m) of the usual size or with non-finite vertices are not learned) and passes the box widened by max(0.35 x size, 0.3 m) as SkinVertices root constants 9-15 (GuardOn + 6 floats; root signature now 16 constants). The shader clamps raw positions to the box (non-finite -> centre; without a box non-finite -> 0) and counts pulled vertices in the high half of bounds word 7; bounds stay raw. Soak CHAR lines report the pulled count. Untested in game.

- **0.5.213 run (21:27-21:31, all soak passes on): clean.** Three clean runs since 0.5.211's marker fix, so the hangs were most likely the after-load marker bug. Flips continued with the journal now recording the traced bucket: family 12 materials 10/19/30/15/11 "solid -> effect" ~15,000 and material 90 "effect -> solid": entry 0 alternated between the same mesh as entry 1 (with a built-in material) and another mesh. 0.5.214: `RecordBucket` / BuildInstances / journal use entry 1's bucket whenever entry 1's mesh is traced. **CHAR:** 234 logged / 6,258 counted exploded copies, mostly 22-27 m, usually no slot change nearby, up to 32 m spans (likely distant-character animation LOD: stale or partial bone palettes). Next: a guard (per-slot learned bounds passed to SkinVertices, clamp or drop out-of-bounds vertices). Light watcher: GI 3,818 / lamps 3,857 jumps, probably the same object flips; re-check after 0.5.214.

- **0.5.212 run (21:20-21:24, thumbnails on): clean** (no device removal). 71k pops/h in a busier place (3,607 pops in ~3 min live), 139 of 160 detailed pops next to a journal change; CHURN: family 12 materials 8/9/11/16/30 flipping solid/hidden <-> effect (~4,000), family 0 material 574 switching mesh / leaving with "no BLAS yet". The 0.5.212 either-entry rule didn't help (entry 1 has a content material; entry 0 swaps to a built-in one). **0.5.213:** `RecordBucket()` in AlphaTest.hlsli (entry 1's bucket when the traced mesh is entry 1's and entry 0 points at another mesh) used by `LoadAlphaMaterial`, `HitAlbedo` (RtReflectDebug), `DumpMaterial` (RtProbe); BuildInstances classification and the journal's material use the same rule inline; the 0.5.212 block removed. Debug dumps (RtReflectDebug ~1260, ~1741, 1159, 1692, 2656) still read entry 0. `bSoakCharacterSizes=1` again (last bisect step).

- **0.5.211 run (2026-11-30 20:51-21:04, 12.7 min, thumbnails and character sizes off): clean**, no device removal, no stuck-marker warnings. ~30 fps, RT GPU 21 ms, plugin CPU 4.4 ms (scene 3.5). Journal works: 27 of 41 detailed events had a scene change next to them. Top: family 12 material 22 records (37157-37415) flipping mask 0x10 <-> 0x04 (~7,800 in the CHURN lines), 0x01 <-> 0x04 (solid <-> effect), 0x02 <-> 0x03 (glass drawn-solid bits). Cause: BuildInstances classifies by LOD entry 0's bucket (material/type) while the mesh is entry 1 (RigidLod1). 0.5.212: effect also when entry 1's material is built-in (types 0/12 materials 1-15, type 12 materials 1-31; entry 1 bucket 0 not used). Not yet done: the glass drawn-solid flips (SolidBits), and the post-load scene CPU spikes (~30 ms every 10 frames: `ScanMeshes`). Bisect: `bSoakThumbnails=1` again in 0.5.212, `bSoakCharacterSizes` still 0.

- **Whole-PC freeze during the 0.5.210 run (2026-11-30 02:50).** Logs saved to `%USERPROFILE%\Desktop\Starlight Tests\Crash 2026-11-30 0250\`. Soak log last line 02:50:10.476 (frame 5276); device removed 02:50:13.778 (0x887a0005, DRED page fault VA 0; the unfinished-list part of the DRED dump was never written); then the system hung (Kernel-Power 41, bug check 0, power button). FG on since 02:49:21.7, last load ready 02:49:28; RT GPU ~26 ms, 23 fps. No Display/nvlddmkm events before it. The 0.5.210 journal worked (CHANGE lines listed). **Bug found:** `FrameDone`'s stuck rule (rec - gpu >= 300) fired on the first record after every load (log 02:48:13: slots 2-6 "786 frames behind (recorded 1600, GPU 814)"), so for a few frames after each load retired buffers and ring slots were not waited for. Fixed in 0.5.211 (`g_markWaitFrom`/`g_markSeen`: stuck = no GPU progress while 300 newer frames are recorded; the wait clock restarts in `MarkRecorded` when the slot had caught up). Also: two GPU failures in three runs since 0.5.208, none in the 0.5.200-0.5.207 runs, so `bSoakThumbnails` and `bSoakCharacterSizes` are 0 in `dist/` until runs are clean; re-enable one at a time.

- **0.5.209 run (02:41-02:42, Jemison, Frame Generation on): no hang.** All seven additions worked: 15 pictures (good quality; the POP/RPOP boxes sat on NPCs walking at the screen edge, so moving NPCs are a big share of the events), place/menu/RES lines, CPU per section, settings. Findings: (1) **CHAR: 48 exploded character copies** at 22-30 m right after the load (typical 0.2 m parts spanning ~2 x 2 x 2 m, 1.5 m bodies spanning ~5 m), during 408 slot handovers and ~6,100 mesh switches: a real lead for the shadow freak-outs. (2) **Scene update CPU ~27-28 ms per frame right after a load** (HITCH lines with "scene 28"; skin and TLAS only ~3 of it): the mesh scan (`ScanMeshes`, every 10 frames) after loads; worth making incremental. (3) The light watcher was noisy (hundreds of jumps, many in dark sky tiles). (4) The journal list still empty: word 7 read 0 while the totals counted, though the DXIL is right. (5) Location empty. 0.5.210: journal uses fixed per-record slots (`id & 127`, kind word cleared in pass 0, no counter); CHAR lines name the last slot event for that instance (`g_charHist`, `CharEvent(..., instance, oldMesh, newMesh)`); place via `GetCurrentLocation()` + `cellWorldspace` (SEH-guarded); light tiles darker than 4x eps in both frames are skipped. Plugin CPU on the render thread averaged ~7 ms (scene 2.7, glass+capture 1.7, soak 2.0).

- **GPU hang on 0.5.208 (02:36:21), right after the first load.** Frame Generation switched on at 02:36:18.8 during the load; scene ready at 21.200; at 21.208 the GPU hadn't finished frame 1402 (`[gpu]` skip); device removed 21.386 (hung). DRED: page fault at VA 0, unfinished lists only `nv.sl.dlss_g.cmdCtx.pacer` and an internal DXGI list (same signature as the 0.5.187 screenshot hang and the old FG hangs). 0.5.208's new GPU work (thumbnails after the GI capture, skin bounds copy) starts with RT at scene ready, so it is not ruled out. 0.5.209 adds `[Soak] bSoakThumbnails`, `bSoakCharacterSizes`, `bSoakGameState` to bisect. The journal DEBUG line showed "left 1" with the count word at 0: the count moved to word 7 (`kJournalOff + 28`).

- **Jemison test (0.5.207, 02:21-02:23, owner: "pretty nailed down", one mark).** 31.8 fps rendered, RT GPU 23 ms (sun 6.0, reflections 6.5, GI 5.7: heavy outdoors). Still no journal entries listed (totals only) and no CHURN lines. The mark's character events show instances 52777 / 52780 / 53942 (the player at 0.6 m and two NPCs) switching mesh **every frame** between ids 256 apart (257<->1, 258<->2, 259<->3): the game seems to double-buffer skinned mesh records. Suspect for character shadow glitches if one buffer is mid-write when we skin it.
- **0.5.208: seven soak additions.** `Soak.cpp` rewritten around one detector (`Feed`/`Evaluate`) for four channels (sun shadow from the 192x108 mask grid; reflection, GI and lamp luminance from the thumbnails) with camera-turn reprojection (PerScene rows 13, 14, 16 via `NoteCamera`; `Dir`/`Project`/`Invert`, translation not compensated; still = lined-up change under 2% / 0.12 stops, turn < 4 deg, move < 0.15 m). Thumbnails: `shaders/SoakThumb.hlsl` + `RecordSoakThumb` in Reflections.cpp (after the GI capture dispatch, `g_giPrevColor` as SRV, `g_out`/`g_giOut`/`g_dlDiff` as UAVs, 384 wide, 12 B/px, 32-slot read-back ring, `CollectThumbs` -> `soak::NoteThumb`; thumbnail frame = scene frame + 1, `kThumbLag`). Pictures: stored-deflate PNG writer, three frames with the cluster boxed, folder = log name. Character bounds: `SkinVertices.hlsl` `kBoundsOff` (two banks by frame parity, cm ints, non-finite count), copied per frame in `UpdateSkinned` (`g_skinBounds`) and judged in `NoteCharacterBounds` (typical size EMA per instance+mesh after 20 frames; >1.8x or +1.5 m exploded, <0.3x collapsed). Game state: `PollGameState` (main.cpp) every 60 frames via the SFSE task interface (player cell/location names, `RE::UI::IsMenuOpen` for 20 menus, SEH-guarded); FOCUS from the foreground window. CPU: `soak::CpuScope` around the scene update, skinning, TLAS, sun, reflections, GI, lamps, glass/capture and the monitor. Settings: `SettingsSnapshot` (ini sections at start; quality changes from `ApplyQuality`). Journal DEBUG lines (first 3 non-empty headers). Report: light watcher, events by place, CHAR list, CPU, pictures embedded in the HTML. Built; tested outside the game: the PNG writer and the reprojection round trip. Not yet tested in game.

- **First soak test (0.5.206, 2026-11-30 02:00-02:06, 5.5 min, crowded area near camera (-1851, -684, 41), Frame Generation on):** monitor and overlay ran (overlay at x 2796); no device removal or warnings; RR resumed after every load. ~45 fps rendered, RT GPU ~12 ms (reflections 3.5, GI 3.4, sun 1.7, TLAS 1.7); 199k instances, 19.5k within 50 m; ~450 characters nearby for 128 slots (skin_over up to 453, ~86 mesh changes and 2-4 unusable meshes per second). **Lead 1:** while standing still, tiles around screen (0.41, 0.31-0.39) and (0.53-0.55, 0.31-0.39) flipped shadow/lit every ~0.5 s (surface ~17 m away, record 146491, family 0, material 813); suspects: crowd shadow slots, or the ~1,000 ray-mask changes per second within 60 m the journal counted (all below the in-view filter, so unnamed). **Lead 2:** a 55 ms hitch every 10 frames for ~4 s after a load (BLAS scan interval 10). Detector problems fixed in 0.5.207: probe hit the first-person body, unnamed journal entries, start-up memory counted as a leak. The first soak log itself was deleted by `ArchivePreviousLog` (it pruned every `.log` in the archive folder); its report `.md` survives.
- **0.5.207:** `ArchivePreviousLog` prunes only `Starlight *.log`; RtProbe primary ray TMin 0.4; Soak CHURN lines every 5 HB (`g_churn`, all entries keyed by kind/family/material/masks/groups/reason), pops list the nearest changes of any size when none pass `Visible`, `soak::CharEvent(kind, dist)` (per-frame gained/lost/reshaped/unusable with nearest distance) for `CharContext`, flickers queue 3 probes; report: settled memory trend, Hot spots, CHURN summary. Next: a second short test at the same spot.

- **0.5.206: overlay window (owner request).** `src/Overlay.h/.cpp`: a WS_EX_TOPMOST | LAYERED | TOOLWINDOW | NOACTIVATE popup on its own thread (GDI, double-buffered, 50 ms timer polls the key, repaints 4x a second), opened at the first DeferredComposite (`std::call_once`). It never activates (MA_NOACTIVATE), so the game keeps focus. Pages come from callbacks in main.cpp: `OverlayLive()` (fps from `g_frameCounter` deltas, `rt::VramInfo`, `K32GetProcessMemoryInfo`, `soak::GpuMsRecent` (smoothed, kept with the monitor off), `soak::GetSummary`) and `OverlayKeys()` (every hotkey via `VkName`, state from getters, or the last `Announce` text via `overlay::LastState`). Feed: `Announce` -> `overlay::Notify` + `NoteState`; soak `Write` -> `overlay::Notify` (except HB, CHANGE, START, KEY, sweep probes, empty sweeps). New getters: `rt::DepthOriginOn`, `rt::LocalLightScaleNow`. Links gdi32/user32. Tested outside the game with a stand-alone harness (both pages render); not tested in game yet.

- **0.5.205: soak monitor (the owner asked for "the ultimate log" before the soak run).** `[Soak] bSoakMonitor=1` (on in `dist/` for now; **set it to 0 before the release**, PLAN step 6). Code: `src/Soak.h/.cpp` (writer, heartbeat, tile watcher, probe queue, marks); `RtShadows.cpp` `SoakMask`/`CollectSoakMasks` (sun mask copied every frame into an 8-slot read-back ring, reduced to 48 x 27 tiles once `FrameDone`) and the probe request queue (`g_probeReq`: user key first, then `soak::TakeProbeRequest`; the probe's `Pixel` is now the request's screen point); `BuildInstances.hlsl` `JournalNote` (AlphaTest bit 5: per-record state in `LodPrev` +8, now 16 B per record, 8 MB; changes within 60 m counted and listed at Counter `kJournalOff` = 4096 + 4 MB, read back at +512); `Blas.cpp` parses it into `soak::NoteChanges(frame - kRing, ...)` and feeds `NoteScene`, the character counters and GPU waits. GPU pass times come from GpuTimer `Collect`, Reflections `CollectTime` and the PassTimers. The soak log format is `wall | seconds | frame | TAG | text`; tags HB, POP, FLICKER, SHIMMER, CHANGE, PROBE, SWEEP, HITCH, LOAD, RR, KEY, GPU, MARK. **Reading a run:** `py -3 tools\soak_report.py [log]` writes `Soak Report <time>.md/.html` next to the log; read the `.md`. Pop detection needs a steady frame (screen change under 2%, camera turn under 0.7 deg), so most events come while standing or walking slowly. Not yet tested in game.

- **Second audit (ChatGPT re-audit of 0.5.203, 2026-11-29, kept by the owner outside the repo).** Its findings were checked against the code. Fixed in 0.5.204: the 0.5.201 null `SetName` on census allocation failure; H3 `rrOk` kept across mode/size changes, null colour resource accepted, `GetRrGuides` without `g_lock`; H2 stale history after skipped updates (state stamps its frame at +20; `history` requires st.z + 1 == Frame); H1 marker capability check (D3D12_OPTIONS3 direct), atomic `g_marks`, GpuTimer waits for frame - kRing + 1, stuck-slot logging. **H1 is improved but not complete:** markers are per pass category with frame numbers, not per-submission queue fences; RR guide use by Streamline after our marker isn't covered; Reflections' own profiler rings (`CollectTime`, PassTimer) still read after a fixed count; the 16-slot camera buffer (`g_camBuf`) is written before the gate. Lock order is g_rrLock -> g_lock (SetConstants -> GetRrGuides); nothing takes them the other way round.

- **0.5.203 tested (2026-11-29, 22:37 log): "game runs fine".** Markers ready; no device removal; the ring wait (`[gpu] ... scene build skipped`) logged twice (frames 1455 and 2073; logged at most once per 600 frames), the GPU 5 frames behind, likely around loads.
- **0.5.203: audit H1 fixed.** No queue hook: `rt::MarkRecorded(list, slot, frame)` (Blas.cpp) writes the frame number with `WriteBufferImmediate` (MARKER_OUT) into a mapped 256 B readback buffer, one slot per pass (`kMarkScene`, `kMarkSun`, `kMarkReflections`, `kMarkGi`, `kMarkLamps`, `kMarkRrGuides`, `kMarkGlass`, `kMarkGiCapture`), called in main.cpp after each pass that applied. `FrameDone(f)` = every active slot's GPU value >= f (slots more than 300 frames behind are ignored as never-executed; true when markers are unavailable). Gated: Blas graveyard and pending frees, the start of `BlasFrameUpdate` (FrameDone(frame - kRing), else skip the build), Reflections `SweepRetired`, RtShadows old vis buffers, GpuTimer `Collect`. `kRing` 3 -> 5. **All three audit highs (H1-H3) and M3 are done; next is the soak run**, then M1/M2 (descriptor mirror races, per-list compute state).

- **0.5.200-0.5.202 tested (2026-11-29, 22:26 log):** no hang or device removal; RR comes back after loads, menus and Frame Generation switches; owner: "fine, RR seemed fine". TLAS 0.5-0.7 ms early in the run (1.0-1.2 ms in the 21:36 run; busy scenes still 1.4-1.8 ms).
- **0.5.202: audit H3 fixed.** `ViewportDlss` holds `tagged`, `tagTick`, `res[4]`, `cbt`, `cbtKeep`; `H_slSetTag` sets or clears the viewport's flag; `H_slEvaluateFeature` needs `have && rrOk && tagged` and a tag under `kTagFreshMs` (500 ms); `H_slDLSSSetOptions` clears `tagged` on mode or size changes and marks invalid viewports instead of erasing them (the 64-entry safety clear remains). `g_rrTagged` is now log-only. Next per the audit order: H1 (fences).

- **0.5.201: audit M3 fixed** (not yet measured in game). BuildInstances AlphaTest bit 3 = diagnostics (`VerboseLog()` and the census buffer exists): the hash clear (pass 0 dispatch shrinks to 1 group), duplicate hashing and the LOD census run only then; `[lodswap]` logs only then; a failed `lodPrev` allocation no longer fails the TLAS. Next per the audit order: H3 (per-viewport RR state), then H1 (fences).

- **0.5.200: audit H2 fixed** (not yet tested in game). `SkinVertices.hlsl` reads the frozen-pose state from the frame-parity copy written last frame and writes the other (copy B at `kSkinStateB` = 8192 + 128 x 176; `kSkinStateBytes` grew by 4 KB). The `[skin]` probe dump still reads copy A only. Next per the audit order: M3 (gate diagnostics), then H3, then H1.

- **External audit (ChatGPT, 2026-11-29, report kept by the owner outside the repo).** Verified against the code: H1 no fence-based GPU lifetimes (frame/time delays only: Blas retire/rings, Reflections Retire, GpuTimer); H2 `SkinVertices.hlsl` reads and updates the frozen-pose state in one multi-group dispatch (mixed live/zeroed vertices in one BLAS, a likely cause of leftover character shadow glitches); H3 `g_rrTagged` (StreamlineHooks) is global and never cleared, while DLSS options are per viewport. Also M3: the 0.5.183 LOD census, dup hashing and watch data run every frame, and a failed census allocation fails the TLAS. **Agreed order: H2 (split or double-buffer the slot state), M3 (gate diagnostics behind bVerboseLog; never fail the TLAS on them), H3 (per-viewport RR state, cleared on missing tags/resize/load), H1 (fences), then the soak run.** Hold 0.6.0 until H1-H3 are done.

- **0.5.188 confirmed (floor line gone); 0.5.189 "a little better" on the bar front.**
- **0.5.190 confirmed: the railing glass looks better.**
- **0.5.191 result:** hangar still too bright with Numpad 5 on; right with it off, but reflections lose too much. Reflections cost 4.1 ms (unchanged).
- **0.5.194 result:** "looks fine for now", lamp brightness and cap to be tuned later.
- **0.5.197 confirmed: the character shadow blobs are fixed.**
- **0.5.199 confirmed: The Eye "looks better".**
- **0.5.199, The Eye:** Probes 21:40: reflection rays hit instance 10308 (family 12, material 17, 8 m, 1496 tris) 0.21-0.36 m out; the sun blocked by it 0.26 m above the floor; GI rays 12/15 back faces. BuildInstances: family 12 materials 1-31 -> effect (mask 0x04). Sun elevation there is -4.8 deg (orbit); if blotches remain, consider keeping the game's cascades in interior cells (min mode) rather than replacing them.
- **0.5.198 confirmed: the rug looks "much better".**
- **0.5.198, rug sheen:** probe 21:35, rug roughness 0.486 (boosted to 0.267), albedo ~0.01, weight 0.056. LoadSurface now fades the gloss and strength boosts with 1 - smoothstep(0.3, 0.5, original roughness).
- **0.5.197, character shadow blobs:** Recording `Screen Recording 2026-11-29 212909.mp4` + probes (21:28); owner: this is what character shadows freaking out looks like. `[chars]`: 202-478 candidates, 128/128 slots every frame, 1,184-13,868 mesh changes and 0-117 handovers per 600 frames. Cause: skinned candidates carried LOD entry 0's mesh, which swaps constantly, and are read back kRing frames late, so a slot skinned a stale mesh with current bones; also RecordMesh returned entry 1 for characters (RT_RIGID_LOD1) while their BLAS used entry 0. Fix: BuildInstances writes entry 1's mesh into SkinCands when AlphaTest bit 2 is set. Still open: 128 slots for up to 478 nearby characters (far ones get no shadow; handovers).
- **Neon billboard reflection: resolved, no fix needed (2026-11-29).** Probe 2 (21:21) showed floor rays blocked by billboard piece 24543 (family 0, material 772, drawn-solid glass, mask 0x03), and a later screenshot shows the billboard reflected correctly with the screen cut off at its edge. The yellow patch was the real reflection of a screen past the billboard's edge.
- **0.5.195 result (21:20):** floor reflection ray hit family 7 screen 40222 at 4.57 m; the only mask-0xF6 object along it is 40150 (family 0, material 577, flags 0x12, a glass cover) at 4.58 m, behind the screen. So no mask rule hides the billboard. 0.5.196: the [R] dump's crosshair ray (Resolve MDMP) now traces mask 0xFF and skips hit group 1, to check whether the billboard is in the TLAS (compare its distance with the depth).
- **0.5.195, Neon billboard missing from reflections:** Probe 21:15: floor reflection ray hit family 7 screen 44540 at 4.1 m through a billboard. The [R] dump now adds a mask-0xF6 trace (everything kReflectMask 0x09 leaves out) at db+112..143: instance, t, LOD dword, hit group, face, material +108 and +16 flags. Likely suspects: glowCard (glass-tagged + emission -> mask 0x10) or the family 12 phantom rule.
- **0.5.194:** owner: 25% made some scenes too dark, set 50% as the default. The 0.5.193 probe cap is still untested in game (0.5.193 was never installed: the game was running).
- **0.5.193:** owner picked 25% -> `fReflectionLocalLightScale` default 0.25 (main.cpp, Reflections.h, dist ini). Ceiling probes 20:55-20:56: hit instance 131189 at 24 m, ShadeHit 2.6 HDR with lamps / 0.035 without, game probe 0.036. Off-screen (ShadeHit) reflection radiance is now capped at 4 x probe luminance + 0.05/e, after the metal probe floor. Not applied to the glass pass (no probe there).
- **0.5.192:** Numpad 5 cycles `localLightScale` 1 / 0.5 / 0.25 / off (`rt::CycleLocalLights`). Waiting for the owner's pick to set the `fReflectionLocalLightScale` default. Open question: why our hit lamps are brighter than the game's (more lamps than the 2 shadow-tested, unshadowed fill lamps, or a brightness mismatch); a lamp probe in the hangar would tell.
- **0.5.191, hit-lamp shadows:** A Cydonia hangar: RT much brighter than the game; only Numpad 5 (game lamps at reflection/GI hits) restored the dark look. `LocalLights` now shadow-tests the strongest lamps at hits only when the game shadows them (r0.x bit 20) and steps past hit-group-3 stand-ins (closest-hit query, 3 tries). `iHitLampShadowRays` default 0 -> 2 (main.cpp + dist ini). Watch the PERF reflections cost and for over-dark reflections.
- **0.5.190, Cydonia glass railing square:** G3 probe 20:37: glass instance 48277 (family 13), reflection hits floor instance 43546 (screen colour lum ~0.3; our shading: lamps 4.3 HDR). The Glass entry now applies the ShadeCache correction (same Flags bit 20 condition as the glow memory). Recurring theme: ShadeHit's unshadowed lamps (iHitLampShadowRays 0) over-light off-screen hits; a hit-lamp shadow ray at Ultra may be the real fix.
- **0.5.189, Cydonia bar reflections:** Recording `Screen Recording 2026-11-29 203210.mp4` + 3 probes (20:32): bar front roughness 0.149 (boosted to 0.082), weight 0.05-0.08; reflection hits instances 57527/57353/57524 (family 0, materials 65/59) 0.8-1.2 m below: screen 0.065, ShadeHit 7.6-16 HDR, used 1.9-2.5 off screen (correction floored at 0.25). The shade-correction floor is now 1/64 at both the learn and the apply sites. Root cause is probably unshadowed lamps in ShadeHit (iHitLampShadowRays defaults to 0); consider 1 shadow ray at Ultra if over-bright hits keep turning up.
- **0.5.188, Cydonia floor line, waiting for the in-game test.** Lamp probes 20:27: spot lamp (5.9 m, cos(axis) 0.98) blocked 0.17-0.40 m out by instance 142625 (hit group 3, family 6, material 28408; GI rays hit it 0.08-0.33 m out). `LampShadowHit` now skips every hit-group-3 hit (any face); both GI loops skip group-3 hits within 1.5 m. The sun keeps the back-face-only rule. The probe printed no PROBE sun/primary lines indoors there (no sun pass?).
- **0.5.186 + 0.5.187 confirmed in game (2026-11-29):** the Akila path shadow and the puddle "cylinder" are fixed.
- **Crash on 0.5.187 (20:24, GPU hang) right after a screenshot:** DRED shows only DLSS-G's pacer list and an internal DXGI list unfinished (none of ours), page fault at VA 0. At 20:24:06 DLSS went to mode 0 on viewport 0 and every RT buffer was reallocated at 2560x1440; at 20:24:07 the scene went to "loading" (1908 records settling); hang at 20:24:13. Same signature as the 0.5.81 hang (DLSS mode switch with Frame Generation). Not yet reproduced; asked the owner how the screenshot was taken and whether it repeats, and with FG off.
- **0.5.187:** reflection and GI screen reuse (PrevFrame lookup) accept hit-group-3 hits (ground tiles, giant blocks) within 10% + 2 m instead of 3% + 10 cm, for the Akila puddle's bright "cylinder". Off-screen tile hits still get ShadeHit. Waiting for the in-game test together with 0.5.186.

- **0.5.186, ground tiles (Akila), waiting for the in-game test.** Probes 20:06 and 20:07: outdoor ground in the TLAS is only coarse landscape tiles (mesh record +32 = 864 indices, +44 = 146 vertices, identity rotation, 16 or 32 m; materials vary). The drawn near terrain matches no record (camera ray hit the tile 1.25 m in front of depth on a path, 4 m behind it at a puddle). BuildInstances tags these tiles `terrain` -> hit group 3, so TraceSun passes their back faces (giant rule) and `LampShadowHit` now passes group-3 back faces too. Open: reflection rays still hit the coarse tiles' front faces (the bright "cylinder" in an Akila puddle: instance 20484 hit 0.9 m above the water, our shading HDR 8.6 vs the game's 0.1). Options: drop ground tiles from reflection rays near the start, or fall back to the game's reflection when the hit is a ground tile that disagrees with the screen.

- **0.5.185, character-shadow event log, collected opportunistically:** the glitch is too rare for a dedicated run. The owner presses Alt+Numpad . whenever it happens during normal play; search the archived logs (`SFSE\Logs\Starlight Logs\`) for `[mark]` and `[chars]`.
- Details: `UpdateSkinned` (Blas.cpp) records slot events with `NoteChar` into `g_charEvents` (20 s, 2000 max): gains, handovers (stale slot reused), drops (stale), mesh changes for the same instance, unusable meshes, allocation failures, and the over-the-slot-limit count when it changes. Alt+Numpad . sets `g_charMarkRequested`; the next UpdateSkinned logs the last 8 s plus the active slots (`[mark]`). `[chars]` sums every 600 frames. Next: read the marks against the owner's descriptions and fix the slot logic (likely suspects: candidates are kRing frames old, the 30-frame stale window, the slot limit, the player/T-pose tagging in BuildInstances).

- **0.5.183 census result (log 19:40-19:44):** per 600 frames within 150 m: family 0 about 1,500-2,900 down and up, family 3 up to ~3,000 (now harmless), family 7 ~100-500, family 12 and 13 up to ~45; 0 reloaded. So LOD entry 0 swaps everywhere.
- **0.5.184 tested (2026-11-29):** "flickering and pop-ins are definitely better, not completely fixed". Remaining pops could be TLAS membership changes (MinAngle size cull, CullDistance) or BLAS rebuilds; not yet measured.
- **0.5.184, rigid objects on LOD entry 1:** `rt::RigidLod1()` (default on, Alt+Numpad 1 toggles) reaches BuildInstances (AlphaTest bit 2) and every ray pass in the same frame: sun AlphaFlags bit 9, reflection Flags bit 21 (set in PushConstants), probe ProbeFlags bit 0. `RecordMesh()` uses the `RT_RIGID_LOD1` macro each includer defines from its own constants. Next sweep: character shadows (skin slots), with an always-on event ring and a "mark" key that dumps the last seconds.

- **0.5.182 confirmed:** the probed tree no longer pops. The owner reports many other popping objects and wants bigger sweeps, not one object at a time.
- **0.5.183, detail-swap census, waiting for a walk-through.** BuildInstances keeps each record's last LOD entry 0 and entry 1 (`LodPrev`, u5, 8 B x 2^19, `g_tlas.lodPrev`) and counts entry-0 changes for rigid records within 150 m (same entry 1 = same object): down (to one of entries 1-3), up, reloaded (another mesh at the same level), per family 0-15, at Counter + 3264 (192 B), read back at readback + 256 (readback slots are now 512 B). `[lodswap]` logs the sums every 600 frames. Next: per family, choose a fix: entry 1 like vegetation (0.5.182), or keep the old BLAS through reloads.

- **0.5.182, vegetation on LOD entry 1, waiting for the in-game test.** Owner: game shadows (Numpad 3) don't pop, RT tree shadows pop as you move (also with soft shadows off and with Alt+Numpad 3). LOD entry 0 switches full <-> entry-1 mesh as the game streams; entry 1 is stable. `RecordMesh()` in AlphaTest.hlsli (family 3 -> entry 1 mesh at +24, else entry 0 at +4) replaces every hit-mesh lookup (AlphaValue, ShadeHit/HitAlbedo meshB, glass meshB, probe), and BuildInstances applies the same rule inline. No new bindings. The BLAS scan covers every mesh record, so entry-1 meshes have BLASes. If trunks (family 0) still pop, consider the same rule for objects whose entry 0 equals one of entries 1-3 at times (needs a stable choice the shaders can recompute).

- **0.5.181 reverts 0.5.180.** The reflection root signature (Reflections.cpp `CreatePipeline`) is at the 64-DWORD limit: 27 root constants + 18 root descriptors x 2 + 1 table = 64. 0.5.180's extra root UAV made it 66, so CreateRootSignature failed and reflections, GI, lamps and glass were all "pipeline unavailable". Any new root parameter there first needs the 27 constants moved into an upload-ring CBV (PushConstants, plus the 4 single-dword updates of c.flags at dword 7). The owner also saw tree shadows still shifting with 0.5.180's sun side working, so LOD fallback isn't the whole tree story. Next: tree shadows with soft shadows off (Numpad /): the soft-ray pattern (InterleavedGradientNoise on screen pixels) is screen-anchored and slides over leaf shadows.
- **0.5.180 (reverted), full-detail mesh memory.** Tree probes (19:15): instance 1330's LOD entry 0 mesh switched 0x34d4 / 0x3739 (1404 tris, same mesh re-streamed) and 0x3c16 (658 tris), and 0x3c16 is exactly LOD entry 1. So entry 0 falls back to a lower level. New `Keep` buffer (Blas.cpp `g_tlas.keep`, 16 B x 2^19 records, u5 in BuildInstances, u7 space1 in the sun, probe and reflection root signatures): x = this frame's override (mesh + 1), y = last full-detail mesh + 1, z = `MeshPrint` fingerprint (mesh record +32, +44, +48), w = LOD entry 1 mesh (identity check). Full detail = entry 0 not equal to entries 1-3. Every hit-mesh lookup goes through `RecordMesh()` in AlphaTest.hlsli. Risk: if the game frees the full mesh's pool data while its record stays, alpha/UV reads of the kept mesh would read stale data (wrong leaves); the fingerprint guards against slot reuse only.

- **0.5.179 tested (2026-11-29): RT08 is "barely noticeable now but still doing it a little bit"; the owner parked it as good enough for now.** Residual: a faint panel brightness change as the shell swaps detail levels. If it comes back up, probe the panel lit vs normal again and look for the lamp's real occluder.
- **0.5.179, RT08 lamp fix:** Probes at 19:07: probe 1 (panel normal) had spot lamp #32 (2.8 m, cos(axis) 0.95, game-shadowed) blocked 0.55 m out by instance 18825 (320 tris, 16 m, the depth point 0.20 m inside it); probes 2-3 (panel lit) had the lamp and the sun reach. The 16 m piece is a coarse distance shell that swaps LOD meshes. New: `g_shellInst` (RtSunShadow, set in `ShadowRayOrigin` from the windowed camera ray when it hits more than 2 cm + 0.2% in front of depth) and `PixelShell` (RtReflectDebug, lazily in `LampShadowHit`): back faces of that instance never block, at any distance. Watch for light leaks through single-sided meshes. Caveat: the game's own lamps leave the panel dim, so the shell's blocking matched the game; if 0.5.179 leaves the panel always lit, the real occluder is missing from the TLAS (find it with a lamp probe and the [near]/SUSPECT lines) and the shell rule may need reverting for lamps.

- **0.5.178:** the depth start for sun shadow rays is the default (`g_depthOrigin{ true }`). The owner confirmed with 0.5.177 that Alt+Numpad 3 (depth start) stops RT08's lattice lines from jumping. Still open at RT08: a lamp below the panel sometimes lights the whole panel. Lamp shadow rays already start at depth + n * (0.03 + 0.001 d), which is still inside our proud copy of the panel (9 or 19 cm depending on the LOD), so suspect `LampShadowHit` self-hit handling there. Next test: Numpad 2 (RT vs game lamps). Watch for new sun-shadow acne anywhere with the depth start.

- **0.5.176 didn't fix RT08.** Probes at 18:53: the panel record (now 19273, same place) switches its LOD-entry-0 mesh between 14398 (320 tris, depth point 0.19 m inside it) and 19775 (626 tris, 0.09 m inside). So LOD entry 0 follows the game's current detail level, and our copy changes shape. The lattice record also switched (20139, 128 m, mesh 13987). 0.5.177 adds Alt+Numpad 3: SoftFlags bit 28 makes `ShadowRayOrigin` return the depth point (`g_depthOrigin`, `rt::ToggleDepthOrigin`). If the depth start fixes RT08 without new acne elsewhere, make it the default (or use it whenever the TLAS hit is in front of depth).

- **0.5.176, RT08 fix, waiting for the in-game test.** 0.5.175's `[watch]` showed the lattice (record 22385) unchanged. Six probes at one panel spot (~18 m): the depth point sits ~12 cm (about 1%) behind our copy of the panel (instance 21552; the sun ray hits its back face at 0.12 m). Its LOD0 mesh index flips 14096/13949, but both have 626 triangles, so it's a re-stream, not a shape change. `ShadowRayOrigin`'s camera ray could stop on plain glass (the arch's glass in front of the panel) and fall back to the deeper depth point. Fix: the camera ray searches only [depth - tol, depth x 1.1 + 1] with tol = max(0.15, 5%), mask 0x01. If RT08 is steady, also look at why depth reconstruction is ~1% deep (projection or jitter in PerScene rows 13-16), since every fallback pixel still has that error.

- **RT08 investigation (lattice shadow lines jump on a wall panel, "as if the panel indents for a second"):** Numpad 3 (game shadows) stops it. Still jumps in the one-ray hit-distance view (so not the soft rays or the filter) and with reflections off. The alignment view stayed white (the RT copy of the panel matches depth within 2%). Theory: the lattice swaps detail levels (new instance records with simpler meshes). 0.5.175 run: probe a lattice shadow line on the panel with bVerboseLog=1, then read `[watch]` for the blocker going NOT SEEN / REJECTED / changing mesh when the lines jump.

- **0.5.174:** the RT03 diagnostics (`[mask]` readback, `[scene]`, `[watch]`, `[sun]`, `[shadowmaps]`) now run only with `[Debug] bVerboseLog=1` (`rt::VerboseLog()`, defined at the end of main.cpp).
- **0.5.173 confirmed in game (2026-11-29): RT03 and RT07 are fixed**, and distant New Atlantis buildings flicker less. Lesson: any ray that passes through some hits must not use ACCEPT_FIRST_HIT and then restart past the hit; re-trace for the nearest hit instead.
- **0.5.173, RT03 fix:** The 0.5.172 `[watch]` log showed the roof instance (record 39255, mesh 15565, 32 m, mask 0x1) identical every frame; only its TLAS slot changed (instances are packed in GPU order). Cause: `TraceSun` (and `LampShadowHit`) use ACCEPT_FIRST_HIT, which returns any hit, not the nearest. When that hit was a pass-through (giant hit-group-3 back face, or a self-hit), the retry set `TMin = hitT + 0.01` and skipped everything closer, including the roof. The TLAS layout changes with the instance order every frame, so which hit came first changed too. The probe uses closest hit, so it always said blocked. Fix: after the first pass-through hit, re-trace from the start with a closest-hit query and step forward in order. If RT03 is steady, remove or quiet the `[watch]`, `[scene]` and `[mask]` diagnostics, and re-test RT07 (flashing ceiling shadows, likely the same lamp-shadow bug).

- Installed in the dev mod: DLL 0.6.34 (Starlight.dll, verified against the build), ini 0.6.25 (matches `dist/`; all soak passes on, guard and hold on, [Overlay]), esm 0.5.263 (group renamed "Starlight - Ray Tracing").
- **First regression run done (2026-11-28, 0.5.157, Ultra, RT Clean).** Results are in the record table in [docs/TESTING.md](docs/TESTING.md); the screenshots are in `Desktop\Starlight Tests\`.
  - Pink reflections after F8 came from render-size changes (every screenshot or alt-tab makes the game render one view at 2560x1440 with DLSS off). The buffers kept the larger size, and their size-dependent caches (glow memory, correction cache) went stale. **0.5.158** reallocates on any size change (at most once a second) and frees retired buffers after 3 s. They used to leak about 0.5 GB per alt-tab. Checked in game (2026-11-28): no pink after screenshots or alt-tabs. The VRAM line still rose (7.1 GB to 9.7 GB over 4 alt-tabs in about a minute), but it counts the game's own memory too. A longer alt-tab test is needed before calling the leak fixed.
  - RT03 "sunlight going crazy" (clip `Screen Recording 2026-11-28 230001.mp4`; Numpad 3 stops it). The area under the roof flips between sunlit and shaded every 1-2 s. The TLAS snapshots alternate between the right scene (about 105k instances, 5.6k within 50 m, the player's parts present) and a scene culled around a camera about 1 km away (86 within 50 m, no player parts). The build's camera comes from BlurY's table 3 (or the scene table's +34 copy), and sometimes it isn't the main view's. **0.5.159** reads the main view's camera on the CPU (the graphics table 3 PerScene at the reflection pass) and swaps it in when the two differ by more than 30 m, logged as `[camera]`. **Tested: still flipping.** `[camera]` only fired in menus (the "far" snapshots were menu frames). The probe of a sunlit wall (log at 23:07:27) found the sun ray blocked by the roof (instance 39386, ~24 m up), 144/144 grid samples blocked, and 0 frames without RT lighting. So the RT sun mask says shade, and the light comes from elsewhere. Main suspect: GI's last-frame image feedback under the skylight (bright frame, brighter GI, brighter frame), pulsing on a 1-2 s cycle. Clip `Screen Recording 2026-11-28 231207.mp4` (it ends at 23:12:07): it still flips with GI off, so GI is cleared. The bright phase looks like no sun shadow at all.
  - **Cause found (0.5.160):** `t_contactDataVa` (the ContactShadows CBV with the sun direction) was thread-local, so the RT sun pass was skipped ("contact-shadow constants not found") whenever ContactShadows and BlurY ran on different worker threads. With the game's cascades emptied (`bReplaceGameSunShadows=2`), those frames were fully lit. 0.5.160 shares the newest CBV across threads (this or last frame), only empties the cascades while the RT sun pass applied within the last 2 frames, and logs skip counts every 600 frames. **Tested: still flips**, and the 0.5.160 log shows no skipped frames, so that wasn't it either. Region brightness from clip 231207: sky and far corridor steady, people and floor under the roof jump between about 120 and 220 for seconds, including with GI off. So the RT shadow result changes. 0.5.161 logs `[sun]` lines: sun-direction jumps over 2 deg (the direction is the ContactShadows CBV row 5, camera space, rotated by the BlurY PerScene rows 13/16), and how often ContactShadows runs per frame. If the direction jumps, the fix is picking the right ContactShadows execution. If not, look at the TLAS for that roof (dedupe of the 51k "sharing a place" instances, BLAS replacement) using probes taken in the bright and dark phases.
  - **0.5.161 result (log 23:25-23:27):** the sun direction is steady (within 1 deg; the one 41 deg jump came at load), ContactShadows runs once per frame on the same thread, and no frames are skipped. Six probes at one floor spot under the roof (the first in a bright phase, per the owner) all show the sun ray blocked (by roof pieces whose instance and mesh ids change between probes: LOD swaps), 144/144 grid samples blocked. **So the RT sun mask is right on bright frames, and the extra light comes from a pass that doesn't use it.** GI is ruled out (it flips with GI off). Next: toggle Numpad 2 (RT lamps), Numpad 0 (reflections) and Ctrl+Numpad 0 (RR pause) while it flips, to find the pass. Also check what else Numpad 3 changes besides the sun pass (`ToggleSunShadows`: do lamps, reflections or the cascade drop depend on the sun mode?).
  - **Cause confirmed (2026-11-28):** with `bReplaceGameSunShadows=0`, RT03 is steady. Dropping every `ShadowMapInstance` run's draws also empties another light's shadow map (likely a shadowed spot or "sunbeam" light under the skylight), and that light shines through the roof. 0.5.162 logs `[shadowmaps]` lines (the depth texture, size and slices per run). Next: from that log, empty only the runs that draw the sun cascades and keep the rest.
  - 0.5.162 result: all runs use the same four 4096x4096 single-slice textures (about 8 runs per frame, about 2 per texture), so the other light shares the cascade textures. Its 80-line budget was spent while loading. 0.5.163 logs one line per run once RT is live, with every viewport set during the run. Expected: cascades are full 4096 viewports and focus/spot shadows are sub-rectangles. If so, drop draws only for full-texture viewports.
  - 0.5.163 result: wasted on loading frames again (the TLAS exists before fade-in). All 200 lines were "kept" runs with full 4096 viewports. 0.5.164 logs only emptied runs (40), with the viewports and the first 8 rows of every bound CBV (graphics and compute root CBVs and tables), to find an ortho (sun cascade) vs perspective (spot/focus) signature or another field that tells them apart.
  - **0.5.164 result (log 23:53):** all 40 emptied runs are orthographic, with one light rotation (rows 4-6 of the table 4 +0 CBV: (0.716, 0.425, -0.554), (0, 0.794, 0.608), (-0.698, 0.435, -0.568)) and four scales (0.00083, 0.0046, 0.014, 0.040). So they are the 4 cascades of one directional light, and **the "other light's shadow map" theory is wrong**: nothing but the sun cascades goes through ShadowMapInstance. Still certain: `=0` is steady, `=2` flips, and the RT trace (probe) says blocked on bright frames. New clue: the cascade light's elevation is about 34.6 deg, while the contact-shadow sun the RT pass uses is 30 deg with a different azimuth (the `[sun]` lines show the RT direction starting at elevation 34.6 and jumping to 30 at frame 1278). The game may light this area with a sun direction that the contact mask, and so the RT shadow, doesn't cover. Open options: (a) more rounds (log the lighting pass's sun direction vs the contact one; check the RT pass extent per frame); (b) for the beta, default `bReplaceGameSunShadows=0` (keep the game's cascades, RT adds detail on top via min), which is steady. **The owner chose (a), keep digging.**
  - 0.5.165: the `[mask]` readback (blur table +2, R8_UNORM, copied after the RT sun and denoise passes every 20 frames, 90 samples, read back 6 frames later). Compare the mask's lower-left shadowed share across samples with the flipping the owner sees. The first run produced nothing: the mask is R8_TYPELESS (format 60), and 0.5.165 only accepted R8_UNORM. 0.5.166 accepts any R8, but it still logged nothing (the sun pass applied normally). 0.5.167 logs each early exit once and the first successful copy. It showed that the copy works (2292x960, format 60) but Map failed: the read range was pitch x height, 12 B past the buffer. Fixed in 0.5.168.
  - **0.5.168 result (log 00:09-00:10): the RT mask itself flips.** Same spot, standing still: the lower-left third reads 100% shaded on some samples (frames 1720, 1780, 2140, 2240-2280) and about 50% on the rest. Maps: on the lit frames the left third (under the skylight) is lit, while the screen centre stays shaded in every sample (which is why every centre probe said "blocked"). So something above the left side drops in and out of the RT sun rays for seconds at a time.
  - Suspect: the phantom detector (`bPhantomDetect=2`, family 12 only, hysteresis at 16 of 32 samples), toggling a skylight pane between traced and mask 0x10. **Tested: still flips with `bPhantomDetect=0`** (lower-left 100% vs 49%), so it's not the detector. The installed ini is back to `dist/` defaults. Next (0.5.169): probes every second while the mask samples every 10 frames. The probe grid covers the whole screen with the same rays and TLAS; earlier probes always said all-blocked, even one in a bright phase. If a probe says blocked while the mask is lit at the same moment, the shadow pass differs from the probe (ray origin from TLAS vs depth, soft disc rays, the denoise filter, the vis-buffer layout). If the probe sees the left side unblocked, its SUSPECT and blocker lines name what dropped out.
  - **0.5.169 result (log 00:15-00:16): the shadow pass disagrees with its own probe.** The probes at frames 3135 and 3226 found 144/144 blocked; the masks at 3130/3140 and 3220/3230 have the lower-left about 50% shaded (58% of the whole screen at 3220). Same frame, TLAS and sun direction, so it's in RtSunShadow.hlsl: ShadowRayOrigin (TLAS camera-ray start vs depth fallback), the soft disc rays (8 rays, SunTanRadius, TMax = MaxDistance and ACCEPT_FIRST_HIT), or the denoise pass (StoreVis/LoadVis at lowSize, traceScale). 0.5.170 adds the sun mode to `[mask]` lines; next run: 15 s normal, then Ctrl+Numpad 3 (mode 4: one unfiltered ray, written straight to the mask) for 15 s, then Ctrl+Numpad 3 twice (mode 5 alignment, then back on). Mode 4 steady means the soft or denoise path is at fault; mode 4 flipping means the ray origin or trace.
  - **0.5.170 result (log 00:19-00:20):** mode 4 flips as well (lower-left 98%, 14%, 70%...). Its maps show the whole lower half switching between `+` (blocked 15-50 m up: the roof at ~24 m) and `.` (no hit), so the roof drops out of the TLAS on some frames. The one mode-5 sample was 98% aligned. Ruled out: dedupe (BuildInstances only counts duplicates), the instance limit (active x 1.25 + 4096), and BLAS builds (0 queued/failed/skipped/stale; "held" only means a retained streamed buffer). Rejection rules that could flip: the mesh from LOD entry 0 (`Lods.Load(id*80+4)`, which the game rewrites as it swaps detail levels) having no BLAS address, k > MaxExtent, MinAngle, CullDistance. 0.5.171 logs `[scene]` counts per frame (300 changes max, tagged with the counted frame, which is the readback frame minus kRing=3). Next: line up drops in the "within 50 m" count with lit `[mask]` frames. If they match, instrument BuildInstances for the roof instance (watch id, reason).
  - **0.5.171 result (log 00:24-00:25):** the counts are identical across frames 1650-1760 (103158 / 5664 / 43148) while the mask flips 48 -> 99 -> 48%. The roof stays in the scene; its instance changes. 0.5.172 adds `[watch]`: the probe's sun blocker (`WatchInstanceRecord`) is passed to BuildInstances in `UseSolidBits` bits 1+ (bit 0 is the SolidBits flag). The shader writes 64 B at Counter+3200 (seen, valid, LOD0 mesh, hit group / BLAS, k, flags / t, s / mask, slot, hit group, written), read back at readback+128, and logged on change. fix the detector (e.g. never mark objects that shadow lit, visible surfaces, or freeze bits for objects that flip). If it still flips, look at LOD swaps of the roof pieces (probe blockers changed ids between probes).
  - Note: the browser method for recordings fails while the app's browser pane is hidden (every frame is the first one). `py -3` with OpenCV (`cv2`) decodes them locally. The 225328 clip probably wasn't menu-only after all.
  - Still open from the run: RT03 sun too bright ("going crazy"), RT05 floor-reflection shapes (blocker 10), RT07 flashing ceiling shadows (new), RT08 panel shift (confirmed in the clean profile, so it's our bug).
  - **Performance on Ultra is the big beta risk:** GI 4-9 ms and sun shadow rays 4-8 ms outdoors. Outdoors, RT halves the rendered fps (RT03: 26-41 fps vs 57-86 with RT off).
- **0.5.157:** Ultra is the default again (owner's call), and each game run's log is archived to `SFSE\Logs\Starlight Logs\` at start-up (newest 30 kept).
- **Beta hardening in progress** (from the 2026-11-28 review). The plan:
  - Day 1, hardening. Done in 0.5.156: quiet log (`bVerboseLog`), a clean no-DXR path, a Streamline file check that switches RR off with an on-screen warning. (High was made the default here; 0.5.157 went back to Ultra.)
  - Day 2: clean MO2 profile (game + SFSE + Address Library + Streamline + RT), about 8 regression spots with F8 on/off, High/Ultra PERF numbers.
  - Day 3: packaging (FOMOD, readme, Streamline guide), video and screenshots.
  - Day 4: 0.6.0 beta on Nexus.
- **0.5.156 confirmed in game (2026-11-28):**
  - the Streamline check passed (all 2.14.16, nvngx_dlssd 310.9.16) and RR runs;
  - DXR tier 1.2;
  - no warnings;
  - a probe press is now about 750 lines, down from about 8,000. About half of that is the skinned-character dump.
- Confirmed in game:
  - 0.5.153: the night window reflection is dark (phantom detector limited to family 12, `bPhantomDetect=2`).
- Waiting for in-game results:
  - 0.5.152: the plant is less reflective and noisy; the dimpled metal panel is less noisy.
  - 0.5.154: the atrium tree no longer glows (leaves exempt from the gloss and strength boost).
  - Whether the Neon family 12 screen still glows.
- **Investigating: the wall panel's shadows shift as the camera moves** (recording `Screen Recording 2026-11-28 005434.mp4`, two probes).
  - The roof-lattice shadow on the main wall is stable, but the line pattern on the panel in front of it changes with the camera. A real shadow can't do that.
  - The probes: the panel is instance 21265 (family 0, material 21, solid, matches depth). Its sun ray is blocked by the roof lattice (instance 19479, 11 m up). Reflection weight 0.05-0.12, with roughness boosted from 0.51 to 0.28.
  - Asked the owner for two clips while strafing in front of the panel: one with Numpad 3 (the game's shadows), one with Numpad 0 (reflections off).
    - If Numpad 0 stops it: it's a reflection of the lattice shadow. Tone down the gloss or strength on rough dielectrics.
    - If Numpad 3 stops it: something in the sun pass depends on the camera. Check the bias per view distance, the drawn-solid glass mask, and the denoise filter.
- **Proposed, not built:** fade shadow changes over a few frames to hide pops when the model detail changes. Waiting on a clip.
- **Working tree:** local `main` and the recorded `origin/main` both point to 0.5.264 (`231106a`). The glass fix, flashlight changes, and Nexus-page work are uncommitted. The owner decides when to commit.

## Next steps

**2026-12-05: no fixed beta version** (owner): the beta goes out when the owner feels it is ready, not at 0.8.0. Until then, get as many features and fixes done as possible. Earlier: **2026-12-03: the beta was set to 0.8.0** (owner). 0.6.0 and 0.7.0 are big additions first; see docs/PLAN.md "Before the beta". Owner's picks: **0.6.0 = every lamp shadowed** (ReSTIR-style lamp sampling in `DlShade`), **0.7.0 = richer bounce light** (world-space radiance cache + sky light for GI). **0.6.0 is done** (2026-12-04: sampling 0.5.286, temporal reuse 0.5.287/288, spatial reuse 0.5.289, presets 0.5.290). **Next: 0.7.0, richer bounce light** (world-space radiance cache + sky light for GI, docs/PLAN.md).

Updated 2026-12-03. First check that 0.5.267 removes the flashlight's black patches on the rock and keeps nearby grate and object shadows. If a patch remains, probe it and compare the `live flashlight shadow` line. The working tree contains the uncommitted glass and flashlight changes and Nexus-page updates. GitHub is current through 0.5.264 (`231106a`, pushed at the owner's request).

1. **Check visible water on the installed build:** glass no longer blinks, but the shortened water cubemap protection introduced in 0.5.265 has not been checked. Look for black water or flicker with RT on. Numpad 8 isolates the glass cubemap swap. If water is good, record the confirmation in this file and `OPEN ISSUES.txt` without another version bump.
2. **Soak run for the beta** (the gate for the 0.8.0 beta, see docs/PLAN.md): an hour on Ultra with save/loads, fast travel, menus, photo mode and a screenshot with Frame Generation on, then off. 0.5.205's soak monitor records it: afterwards run `py -3 tools\soak_report.py` and read the report, then the soak log around each event. A screenshot on 0.5.187 hung the GPU (DLSS-mode-switch signature); still unreproduced.
3. **Recheck the old blockers on the current build:** MAST floor shadows (#10), Jemison distant shadows (#9), Neon walkway shadows (#8), NPC shadows (#6, now `[chars]` + Alt+Numpad . mark), the tram at night (#11), photo mode (#12).
4. **Release preparation:** gather outdoor performance numbers, turn off the soak monitor in the shipped ini, decide which diagnostics/debug keys remain, check NVIDIA redistribution terms, and finish packaging plus the Nexus page.
5. **Known open / tuning later:** 128 character-copy slots vs up to 480 nearby characters; remaining minor outdoor pops; RT05 floor-reflection shapes; lamps at reflection hits (`fReflectionLocalLightScale` 0.5); the 4x-probe cap on reflection shading; working near-water reflections (a B bump when they work).

## Known weak spots in the code

- `src/main.cpp` (about 2,700 lines) mixes settings, hotkeys, PIX support, descriptor tracking and the pass hooks. `HookedExecute` alone is about 800 lines. Splitting it into modules (settings, input, pass hooks) is worth doing between test rounds, but it needs an in-game regression pass afterwards.
- `shaders/RtReflectDebug.hlsl` (about 2,800 lines) holds reflections, GI, lamps, glass and RR guides. Its name dates from the first debug view.
- Comments carry version tags (`// 0.5.121: ...`) as a running history. They're useful for archaeology but noisy. The CHANGELOG is the real history.
- Engine RVAs are hard-coded for 1.16.244 (`g_passes` in `main.cpp`). A game update breaks them, so the version check refuses to load on any other build.
- No automated tests: everything is verified in game. The probe, the debug views and the PERF lines are the test tools.

## Open issues list as it stood at 0.6.115 (full investigation notes)

```text
STARLIGHT - OPEN ISSUES
As of version 0.6.115 (2026-12-09). Mod name: Starlight - Starfield Ray Tracing (files renamed to Starlight.* in 0.5.264). Newest problems first within each group.
Kept up to date with every version (see AGENTS.md). Closed items move to the "RECENTLY CLOSED" list at the
bottom, with the version that fixed them.


=== BEING WORKED ON NOW ===

- RT switching off for 5-11 s every 10-20 s while walking through a big dungeon (0.6.91 log, Lair of the Mantis):
  mesh streaming bursts (1000-1800 changed meshes, no loading screen) were taken for loads. IN TEST (0.6.92): a burst
  counts as a load only with a loading screen / teleport / interior change in the last 3 s, or over 5000.
  0.6.92 log: works (1 burst let through, real loads paused as before).
- Underwater window into a pond turned yellow with RT GI on (owner, 0.6.92; Numpad 3 cleared it): the GI sky map
  learned the water-tinted "sky" seen through the water, and the pond bed got sky light. 0.6.93: STILL YELLOW. Probes
  (Abbas Seaweed Farm, 21:02:37-44): pane 2 m away, sunlit ground 165 m behind, no water; the game lights the pane
  with the indirect light behind it. 0.6.94: STILL YELLOW (reverted in 0.6.95). Numpad 3 is the SUN key: the game's
  see-through passes are shadowed only by its sun shadow maps, which RT sun shadows empty, so indoor panes get full
  sun. 0.6.95: Alt+Numpad 3 keeps the maps: CONFIRMED (owner). IN TEST (0.6.96): the maps are set aside for the
  lighting and put back for the see-through passes (bReplaceGameSunShadows=4; 2 = old behaviour).
  0.6.96/0.6.97: FAILED (video memory leak, terrible frame rate); removed in 0.6.98. OPEN again. The game uses
  several 4096 shadow textures; a retry needs a fixed set of copies. Alt+Numpad 3 = game look meanwhile.
- Pond by a walkway did not reflect (owner, 0.6.92 probe 20:54:16): its water plane (family 6 material 7) was treated
  as a never-drawn stand-in. 0.6.93: counted as water (mask 0x40). CONFIRMED (owner: "reflecting correctly").
- Glass/solid switching still causes shadow pops (0.6.92 soak: 198 pops from 104 records, about 2 flips each;
  materials 63, 2121, 2508, 1229, 2995). Not worked on yet.
- One 600 ms frame on the first loading screen (0.6.91): our GI took 279 ms of it (likely the full-resolution GI
  buffer setup on Insane). Behind a loading screen, so left for now.
- Hanging vines on the same wall cast shadows up close that vanish a few steps back (owner 2026-12-08). Cause found
  with the 0.6.70 probes: the sun pass skipped the vine's back face within a gap that grows with view distance.
  IN TEST (0.6.71): leaf and vine cards always block. Check the vines from 5-10 m back, and that distant trees,
  hedges and grassy ground did not get darker.
- Fights (robots and NPCs): shadows exploding, worse the more loads (owner, 0.6.75). Alt+Numpad 6 stops it; Alt+9,
  Ctrl+2 and Alt+2 don't. Cause: the copy guard's learned sizes survived loads (reused ids) and the 0.6.56 banner
  exemption matched broken parts; a robot copy had learned 19-21 m as normal. IN TEST (0.6.76): cleared on every load,
  exemption narrowed. Check the flagpole banners still shadow fully. 0.6.76: STILL EXPLODING (fresh load): two robot
  parts were broken from their first frame and learned 22-26 m as normal, reaching 6-7.6 m below the feet. IN TEST
  (0.6.77): copies reaching 2.5 m below their feet are left out. 0.6.77 log (NASA fight 21:32-21:34): far-off-body
  blocks fell from up to ~18 M/s to at most ~0.1 M/s; total character blocks peak ~1.9 M/s, almost all inside the
  body column (normal robot shadows). Left: ~900 copy-frames/s left out by the guard (copies blinking in and out), and
  one piece kept while exploded (instance 144019 mesh 11736: usually ~0 m, posed 3-5 m, rest 3.8 m, never learned).
  Probes (7) did not land on a character shadow. Owner: still exploding. IN TEST (0.6.78): caught copies stay out
  5 s (was 0.5 s), and until the next load after 4 catches. 0.6.78: still exploding; probe 21:40:46 found it: a 37 m
  cube of random data centred on the robot (copy 144151 mesh 15160) that passed as a flagpole banner while learning.
  IN TEST (0.6.79): such clouds are left out before the banner exemption.
  0.6.79 (owner: "still exploding, maybe less"): no second over 1.4 M char-blocked pixel-lamps (0.6.76-0.6.78 peaks:
  14-49 M); far-off-body hits <= 0.86 M in one second, otherwise ~0; the rest sits inside the bodies' columns (real
  robot/NPC shadows). 306 copies banned, 1 exploded copy kept (0.3 m). Next: Alt+Numpad 6 and Ctrl+Alt+Numpad 2 during
  the fight, plus a short recording, to see whether what remains is broken copies or real shadows moving fast.
  ON HOLD (owner, 2026-12-08): 0.6.79 kept; pick up with the two key tests and a recording.
- Shadows flicker and pop in more and more as you go through loads, short and long (owner 2026-12-08). The 0.6.65 reset
  missed the character copies, the sun pass's phantom memory (per record, records reused), the sun shadow history and
  DLSS history, and short loads without a loading screen. IN TEST (0.6.76): the reset covers all of it.
- Robot fight, NASA Launch Facility: shadows exploding again (owner, 0.6.74). Cause: 0.6.74 shadowed the fight's effect
  lights (shots, impacts, robot lights). 0.6.75 (only placed lamps get the new shadows): NOT FIXED, and neither
  Ctrl+Numpad 2 nor Alt+Numpad 2 stops it, so it is neither fill lamps nor the flashlight. 0.6.75 log 21:13:19-45: the
  blocked lamps are game-shadowed ceiling spots (0x6131..../0x6811...., 6-24 m away); character blocks peak at
  1.2 M pixel-lamps/s, hits mostly within 1 m of the copies' bodies; the guard left out ~30k exploded copy-frames and the
  soak caught robot copies EXPLODED (2-5 m spans, "no learned box yet") and COLLAPSED; once (21:13:38) 26k blocks came
  from parts 2-4 m+ off a body (mesh 13715, normal size 12 m from 3 frames, not learned). Next: Alt+Numpad 6
  (characters out of RT) and Alt+Numpad 9 (attached objects / shots out) during the fight, a probe on the shadow.
- Lamps the game leaves unshadowed cast no shadows (owner 2026-12-08: "they should"). 0.6.74: every lamp shadowed on
  screen; owner saw little difference and nothing went dark, kept on. 0.6.75: placed lamps only. Ctrl+Numpad 2 compares.
- Spaceport wall materials 1481 / 1493 (and 1492, 1499, 200) switch between glass and drawn-solid while playing (soak
  0.6.71: GI and lamp pops on record 25849, ~111 m). Should settle as solid.
- Fern near (-829, 1637, -160) casts no sun shadow: the whole area is in the shade of material 633 panels ~7 m
  overhead, so no sun reaches it. Next: F8 there; if the game shows sunlight, those panels are not drawn by the game.
- Spaceport at night (0.6.69): ~23 fps rendered, RT passes ~30 ms; the 128 character-copy slots were full with
  ~320 skinned meshes left over.
- One 258 ms stutter inside the lamp pass shortly after loading in (0.6.68, 00:12:58; our CPU time 244 ms).
- Visuals go wrong the longer a session runs and the more loads it has had (owner 2026-12-06; cannot recreate on
  demand; likely links CJ's room and the cafe shards). A quick search found loads detected (SceneSettling) but no
  step that clears learned per-object state or BLASes then; the game reuses object slots. Not confirmed. Plan:
  IN TEST (0.6.65): that state is cleared after every load; Ctrl+F8 (0.6.66) clears it by hand. If the key
  does not cure a bad state, the theory is wrong.

- Table tops flicker as the camera moves (video 220026): ~14% brighter for a frame or three, table tops only.
  No single toggle changes it, RR off makes it worse, and some remains with all RT off. Next: check with
  the mod disabled in MO2.
- CJ's room: dark with RT on and slow. IN TEST (0.6.66): invisible 9-12 m sheets were blocking the ceiling lamps.
  Intermittent: fine on the next load. If it returns, probe before reloading and note how you got in.

- 0.6.47 fixes the earlier two-sided pole, but a different one-sided pole near The Viewport still casts a rectangle.
  The 23:21 pair identifies the alpha blocker as the lit fixture itself. The owner reports the rectangle
  stayed during the lamp comparison, and both paired probes were captured with lamps and sun on. Compare
  F8 at the rectangle to see if Starlight is responsible. The printed alpha stretch endpoint uses the
  falloff coefficient instead of the near offset; correct the probe print before tuning the cap.

- Bad-record churn still present in the 0.6.47 soak, especially material 421/588 mesh swaps. Split the journal's
  rejection reason to distinguish scale, rotation, position and mesh. Scene CPU work also reached ~27 ms in
  several 55–58 ms frames around the 23:16 probe.
- Garbage family 12 objects at the camera (0.8 m away, 30 m to 10 km "across", in and out every 50-100 ms) and
  invisible family 6 panels on the ground. IN TEST (0.6.41): both left out of the RT scene.

- Fixes from the 0.6.37 run, IN TEST (0.6.39): a 28 m glass-marked object blinking in and out (caused by
  0.6.37; now judged once per frame), the player's gear popping its shadow at 3 m in third person (holds to
  3.6 m now), and never-drawn family 6 stand-ins (27-98 m quads) shadowing the ground (now removed).

- Strange shadows on New Atlantis floors (owner screenshots 21:45-21:47): a big angular shadow around the player and
  a dark area in a polished floor. Cause: never-drawn ~16 m objects (material 314, see-through flags) floating 1-3 m
  up, scored "drawn solid" because no glass is ever seen there. IN TEST (0.6.37): the not-drawn detector now
  also removes such objects.

- Dotted, wavy reflections on polished surfaces (owner video 21:12, metal counter material 482, rough 0.06-0.11).
  Cause: the reflection ray offset came from a fixed, correlated screen pattern that RR kept as detail. IN TEST
  (0.6.32): random per pixel + an even sequence per frame. Owner: much less noise; some swimming while moving
  that settles.
- Reflections moving in squares (owner video 21:18, copper panel material 460 reflecting off-screen walls): the
  light cache was read from one 0.5 m cube per hit; 0.6.33 blends 4 cubes, but the owner still saw squares. Real
  cause: the off-screen floor/cap copied the game's blocky screen-space reflection per pixel. IN TEST (0.6.34):
  the game's value is averaged over the surrounding area first. Owner on 0.6.34: blocky flicker still there.
- Dark "shadow" moving with the camera on a polished copper wall, with a blocky, flickering edge (owner
  screenshot 21:29, material 407). Cause: the wall reflected a dark floor; on-screen parts took their real dark
  colour, off-screen parts of the same objects were raised to the game's bright reflection (30x). IN TEST
  (0.6.35): objects seen on screen in the last ~30 s are no longer raised. Probably the same cause as the
  blocky flicker above. Owner on 0.6.35: less blocky but still heavy flicker standing still; the black
  shadow now only shows on the reflected floor. Cause: the off-screen floor was lit from a light grid whose cells
  were either black or missing (fill light, 10x too bright), flipping as cells expired. IN TEST (0.6.36): off-screen
  hits on objects seen recently stay between 0.5x and 3x of their average colour on screen.

- Leaf shadows blinking on the planter wall under the big New Atlantis tree (owner probes, 0.6.30; ~1 per second,
  still camera, no scene change). IN TEST (0.6.31): the sun history ignores one-frame dropouts (~20% instead of
  full). Cause of the dropouts still unknown: probe at a dark moment next.
- Family 12 records switching solid <-> effect: moving ones IN TEST (0.6.38: the half-second hold now survives
  moving; 0.6.36 soak record 53043 flipped 40 times).
- (older note) Family 12 records switching solid <-> effect (0.6.30 soak: records 54143 / 54139, ~3.5 m, 56 m away, material
  10/13/157/162 and mask 0x01 <-> 0x04 every few frames): they drop in and out of shadows. To look at next.
- Giant overhead glass structures (443-887 m, 100-140 m up) switch glass/solid 2-3 times on first scoring:
  bounce light and lamp pops below them (not sun shadows).

- NPC shadows blinking between people in crowds (0.6.29 soak: 119 slot handovers in 600 frames, 542 characters
  nearby, 128 slots). IN TEST (0.6.30): a slot stays with its character while they stay nearby; a newcomer only
  takes the slot of someone much farther away. Check the [chars] "handed to another character" count.

- Ground shadows blinking in the lower area (owner probes, 0.6.28; 425 sun pops in 20 s, camera still). Cause:
  0.6.27's giant-block phantom check flipped several times a frame (a giant gets thousands of detector samples).
  IN TEST (0.6.29): sun rays keep giant blocks as before (only GI, reflections and lamps drop phantom giants), and
  the detector counts a giant at most once per frame. Check still-camera sun pops near (-710, 1690, -160).

- Objects dropping out of RT for a frame (0.6.25 soak): the game sets a record's scale to 0 for 1-2 frames while
  the object stays put (~60 times in 4 min within 60 m; trees ~60 m away), so its shadow vanished and came back.
  IN TEST (0.6.26): the last scale is kept up to 8 frames; 0.6.30: 30 frames (19 objects ~43 m away were at
  scale 0 longer during a detail swap). Check still-camera VANISHED pops and 'bad record' lines.
- Giant ground block floating above the ground (0.6.25 probes, lower area near (-700, 1700, -160)): record 88920
  (~256 m) 1.3-1.5 m above the visible ground; GI and reflection rays hit its top. 0.6.27: the phantom detector
  removes giant blocks where the camera keeps seeing them in front of the drawn ground; 0.6.28 run: gone (probe
  samples with our copy in front 88 -> 8-14). 0.6.29 keeps it for GI/reflections only (sun keeps the block).
- Buildings switching glass/solid in batches (~110 in 4 min, 8-11 copies of one material at once). IN TEST
  (0.6.27): each copy takes its material's verdict once, on entering the scene. Check soak "ray mask" lines.
- Region shadow blinks (25-82%, up to 15 tiles, 1-2 frames) under foliage 19 m away with no listed scene change.
  Likely the same scale drops beyond the journal's 60 m: IN TEST with 0.6.26's scale hold.

- Flickering (owner, 0.6.13 run). 0.6.16 fixed the main cause (glass mask flips: 5-8k per 5 s -> 75-238).
  Owner probed two remaining flickers on 0.6.16: one dominant lamp at a soft-shadow edge, lit or dark per frame.
  0.6.17: two shadow rays for a lamp giving >= 35% of a pixel's lamp light; glass panels that flip twice stay
  solid. Owner on 0.6.17: still flickering. The soak showed ~400 one-frame glass solid <-> see-through flips
  with the camera still (material 117 panels, ~7 m, 8 m away), through the decal test, which 0.6.17's limiter
  didn't cover. 0.6.18 closes that route. 0.6.18 run (New Atlantis): worked, the worst panel flipped 8 times
  in ~4 min (was 166 in 40 s); CHURN is now mostly distant objects streaming in/out (switched mesh, joined).
- Distant sun shadows shimmering in low sun (owner probes, 0.6.18: a roof 83 m away, sun 2.8 deg up). Cause:
  the depth buffer reads ~1% too far (0.8 m at 83 m), so sun rays started inside the object's own RT copy.
  0.6.19 starts them 1% closer (fRTDepthScale=0.99). CONFIRMED by the [depth] log: the world is drawn into
  depth 0..0.99, the first-person view into 0.99..1. 0.6.21 applies it to GI, lamps, reflections, RR guides
  and probes: CONFIRMED in game (far probes match within 0.1%). Still raw: the glass and water passes (their
  standoff/decal margins were tuned with the offset); next to fix, carefully, watching the soak CHURN lines.
- Grazing sun on coarse distant meshes (sun 3 deg up, 256 m distant-detail blocks 50-160 m away): the sun ray
  hits the object's own copy 0.01-0.6 m out (soak probes). Likely more shimmer at sunrise and sunset. Idea: a
  sun shadow terminator fix like the lamps' (0.6.5).
- Noisy reflections on polished surfaces (owner: 0.6.19 metal panel, material 548, rough 0.06; 0.6.21 video of
  an oval panel: smooth in the game, sparkling with RT; soak: ~20 reflection tiles doubling for 1-3 frames with
  a still camera). 0.6.22 caps each polished pixel by its neighbours and keeps half of last frame's value
  before RR (still-camera flickers 20 -> 4, but the owner's panel still sparkled). 0.6.23 adds specular
  anti-aliasing: bumpy normal maps (sub-pixel bumps + DLSS jitter) widen the roughness (IN TEST: smooth glow
  instead of dots; mirrors and glossy floors must stay sharp). Owner on 0.6.23: better than at first, leave it
  for now. Later if needed: widen the RR roughness guide too.
- Sun shadow blinking at seams between parts of one object (owner probes, crate 15 m away, 0.6.23): the contact
  shadow took the neighbouring part (same placement, 1 cm away) as a blocker. 0.6.24 skips same-placement parts.
  Owner on 0.6.24: "one was fixed".
- Distant trees shimmer (owner probes on 0.6.24, New Atlantis plaza at dusk): every far probe landed on trees ~45 m
  away (family 3, material 40, 528-6926 tris, alpha-tested leaf cards). With the camera still, the soak logged ~320
  tile jumps in sun shadow, lamps, GI and reflections, spread over the view, none tied to a scene change. Leaves
  that far are smaller than a pixel, so with the DLSS jitter each pixel sees leaf or background from frame to
  frame, and every RT effect follows. The sun shadow pass keeps no history at all (fixed ray pattern + spatial
  filter only), and the GI/reflection history checks drop history when the depth jumps. IN TEST (0.6.25): sun
  shadow temporal filter (fSunShadowTemporal=0.2) and a 3x3 history search in GI/reflections. Check still-camera
  soak pops, ghosting behind moving shadows, smearing on trees. Also: lamp reuse reads 0% outdoors because
  there are only 0-2 lamps per tile (nothing beyond the always-traced list to reuse); not a bug.
- Distant sun shadow band blinking (0.6.23 soak, 02:36): up to 17 tiles at once, 100-165 m away under the big
  overhang, 2-4 frames, still camera, no scene change. Not understood yet; probe it if it shows again.
- GI and lamp light at a few fixed spots dropping and creeping back (~20-25 frames apart, still camera): 0.6.25
  soak shows two spots on the overhead structure alternating (one darker, the other brighter, same frame), so
  most likely the game's blinking beacon lights. Reopen only if it shows where there are no such lights.
- Reflection rays hitting foliage: our leaf shading was 1.2-65x brighter than the game's (one fixed green for every
  plant). IN TEST (0.6.28): leaf colour and AO learned per vegetation material from the screen. Check reflected
  trees and light bounced off hedges. If some leaves stay too bright, the rest is sun through canopy gaps.
- PERF in crowds (0.6.21, 500+ characters nearby, 102k RT objects): ~20 fps rendered; GI 10.6 ms, RT lamps 7.8,
  reflections 6.5, sun shadows 7.2. Look at what grows with the crowd (GI cache answered only 22-54% there).
- Sun shadows skipped "no blur bindings" (0.6.21: 98/600, 0.6.22: 161/600): only while the DataMenu is open
  at full size (3440x1440). Menu only; low priority.
- Colour shift walking through a doorway (owner video, 0.6.18, New Atlantis shop with Sarah): the picture goes
  from yellow to pink/magenta over ~0.7 s inside the room and back outside, mostly in the shadows. Probably the
  game's own colour grading for that room, not RT: the soak thumbnails (our lit image, before the game's
  post-processing) show no pink in that room at the same moment (01:49:01). To confirm: stand in the room and
  press F8 (all RT off); if it stays pink, it is the game's.
- PERF RT lamps 6.9-7.0 ms since 0.6.17's second shadow ray for a dominant lamp (was 3.4-6.5). Keep it only
  if it visibly helps soft shadow edges; otherwise limit it to the brightest lamp or drop it.
- Player body copies (records 1694/1725, 0.5 m away) "collapse" for a frame when their mesh slot switches
  (soak CHAR lines). Harmless so far (the player is skipped by reflections); watch for a shadow blink.
- RT sun shadows skipped on 116-600 of every 600 frames in some places ("PerSceneConstants not found"), so
  sun shadows switched between RT and the game's own. 0.6.20 falls back to the scene table's copy of the
  camera constants. To check: the log's "used the scene table's camera copy" vs "skipped" lines.

- Painted decals on walls casting lamp shadows (owner, 0.6.3). 0.6.4 stops see-through-flagged decals (family 0,
  e.g. material 1682) being promoted to solid. To check: the striped decal walls, close and from further back. If a
  family 7 decal (video-screen family, materials 423/928) still leaves a shadow, probe the dark patch itself.
  Owner (0.6.4): some decals fixed; will probe the others next run.
- 0.7.0 "richer bounce light": step 1, sky light, is in 0.6.1 ([RT] bGISkyLight, Ctrl+Alt+Numpad 1 to compare).
  To check: outdoors by day under overhangs and in doorways, indoors near windows (brighter, sky-tinted bounce light;
  nothing too bright, blotchy or flickering), and no change where there's no sky. 0.6.1 made things more yellow in New
  Atlantis (the sun's glow was learned); 0.6.2 leaves out the sky near the sun (test skipped). 0.6.3 adds the bounce
  cache ([RT] bGILightCache): check rooms lit from one side, corners and ceilings, no glow or leaks through walls;
  Ctrl+Alt+Numpad 1 now switches sky light and cache together. Owner: no visible difference from the cache (0.6.3).
  0.6.5: reflections read the cache too ([RT] bReflectionLightCache) and a [gicache] log line shows how often it
  answers: check it's non-zero, and that off-screen reflected things stay about as bright as on screen.
  0.6.6 in game: works (cache answered 27-56%), owner sees no difference. 0.6.8: the cache also learns off screen
  ([RT] bGICacheOffscreen, Ctrl+Alt+Numpad 5): check interiors for light leaking through walls, glowing corners or
  breathing brightness, GPU time, and that [gicache] "cache answered" rises. 0.6.8 in game: it rose to 98%, but the
  owner saw no difference with Ctrl+Alt+Numpad 5: learned light stayed in the cache ~10 s after switching off. 0.6.9:
  Ctrl+Alt+Numpad 1 and 5 now empty the cache; wait 2-3 s after pressing before comparing.
- Shadow terminator fix (0.6.5, [RT] bRTShadowTerminatorFix, Ctrl+Alt+Numpad 3): lamp-lit pipes, tanks, round pillars
  should lose the jagged dark band at the edge of the light. Check nothing lights up on the side facing away. Lamps only
  (the sun pass has no G-buffer normal).
- 0.6.0 "every lamp shadowed" is RELEASED as 0.6.0 (2026-12-04). Owner's last run: "everything looked good"; Ultra lamp pass ~5.4 ms new vs ~6.4 ms old (rough). Checks still open: a clean speed number (hold each side 15+ s), Neon, lamps behind walls, grate rooms, flashlight and characters. History: step 1 is in 0.5.286: one sampled shadow ray
  per pixel for the lamps outside the strongest few ([RT] bRTLampSampling, Ctrl+Alt+Numpad 2 to compare). To check:
  lamp-heavy rooms (light through walls with it on vs off), new noise or speckles, frame rate. On Ultra no visible
  difference (owner, 0.5.286): Ultra already shadows 8 lamps; test on Low/Medium. 0.5.287 adds reuse across frames
  ([RT] bRTLampReuse, [lampreuse] log): less grain, check for shadows lagging behind moving people. Its first log lost 9 in
  10 remembered lamps (the game reorders its lamp list); 0.5.288 matches them by position: confirmed working in the log
  (2026-12-04: carried over 5-30%, dropped 0-1%); owner: "a few little differences, nothing big". 0.5.289 adds reuse
  across neighbours ([RT] bRTLampSpatialReuse): owner "everything looking good" (2026-12-04). 0.5.290: presets
  give fewer full shadow rays with sampling on (High 3, Ultra 4): compare PERF RT lamps on Ultra with Ctrl+Alt+Numpad 2,
  and look for grainier or weaker shadows. Then the 0.6.0 checks (Neon, lamps behind walls, grate rooms, flashlight).

- PARKED: exploding robot shadow (item 0 below): cause confirmed by the 0.5.279 log (pieces of the robot copy thrown 2-5 m
  off the body while it's shot). PARKED by the owner (2026-12-03) after 0.5.285 still exploded. See item 0.


=== NEEDS CONFIRMING IN GAME (fixed, not yet checked) ===

- 0.6.64: huge flickering dark shapes on The Viewport cafe floor (flag banners must still shadow fully).

- 0.6.63: Reflection Amount Less / Default / Maximum, default 20% stronger than before.


0. PARKED: exploding shadow when shooting a robot (still there in 0.5.285). Known: first person only, while
   shooting; human enemies too, not just robots (owner, 0.5.285, 22:43); Alt+Numpad 2 (RT flashlight off) stops it,
   as do Numpad 2 and Alt+Numpad 6. In the human fight the copies' shapes were fine (shadow hits 97%+ on the body). Ruled out by logs or tests:
   a robot or muzzle-flash light (0.5.277/278), robot copy pieces thrown or jumping (caught since 0.5.282), your own
   arms' tag (0.5.283), your gun within 1.2 m of the flashlight (0.5.285). Left to try: what the flashlight's
   shadow rays actually hit while it explodes (log the flashlight's blockers of every hit group, not only
   characters), or no character shadows from the flashlight at all. The firefight frame rate was fixed in 0.5.273.
0c. With Alt+Numpad 2 (RT flashlight off) the flashlight blinks in and out (owner, 0.5.284). Debug key only.
0b. The first-person player tag (TLAS log "first-person player parts") read 0 at times in first person (0.5.282 log);
   it held in the 0.5.283 run. Watch it.
1. Water with the 0.5.260-0.5.265 cubemap changes: the water's cubemap protection now expires after 100 ms
   and the glass swap no longer pauses near water. Check visible water: no black water, no flicker.
2. Detail-level flips no longer reach shadows (0.5.244): watch for a shadow that keeps its old shape
   for up to half a second after walking past.
3. Contact shadows for the sun (0.5.243): watch for new speckles on floors and walls, at seams, rugs, decals.
4. First-person flashlight from the shoulder (0.5.249): offset may look odd; could move left or onto the helmet.
5. Flashlight softness and brightness (0.5.248/0.5.257): soft edge, about 30% of the game's stored brightness.
6. Character copies: lowest-point log (0.5.245) still running; no floating copies seen so far.
7. Older untested items from the plan: plant and dimpled-panel reflections (0.5.152), atrium tree glow
   (0.5.154), Neon family 12 screen glow.


=== STABILITY ===

8. (Again 2026-12-09 on 0.6.102, 0.6.104, 0.6.105: in the reflection trace. 0.6.106: one session with load and alt-tab fine; watch.) GPU hang during a save load (21:01 on 2026-12-01, version 0.5.227). One-off so far, cause unknown;
   the same save loaded cleanly right after.
9. GPU hangs in the grate room (0.5.230/0.5.231, one froze the whole PC). Likely fixed in 0.5.232
   (grate check capped); no repeat seen since, but not proven.
10. Reflection debug views (Numpad 0 cycle) hang the GPU. Hidden behind [Debug] bReflectionDebugViews=0;
    the hang itself is not fixed.


=== VISUAL BUGS ===

11. Shadow pops from objects switching detail level (family 7 materials 105/108/127/158 and others
    switch meshes constantly). Partly covered by 0.5.244.
12. Pop bursts while walking outdoors among plants (Va'ruun'kai: 100-250 per second); mostly not tied
    to a scene change.
13. Glass-tagged objects still switch between glass and solid about 77 times a run (new copies and mixed
    materials).
14. Sun shadows on a wall panel shift with the camera (seen 0.5.154; waiting on a clip).
15. Distant building shadows in Jemison are wrong (beta blocker 9).
16. Random shadows on the floor in MAST (beta blocker 10).
17. Tram very bright at night in Jemison: F8 fixes it, so RT causes it (beta blocker 11).
18. Photo mode blurry and laggy (beta blocker 12).
19. Video screens (family 7 flipbooks) don't light their surroundings or show in reflections properly
    (beta blocker 5, parked). 0.6.11: screens and glowing signs now light their surroundings through the RT lamp
    pass (bScreenLights, Ctrl+Alt+Numpad 7). To check: Neon at night, cockpits, monitors; speckle or flicker near
    screens, things lit far too bright, PERF RT lamps. Animated flipbook screens may still not count.
    0.6.11 in game: no visible difference (list held a random 256 of up to 688; a cap removed most of the light).
    0.6.12: best 64 near the camera, cap fixed. Recheck with Ctrl+Alt+Numpad 7.
    0.6.102 (screens learn from the camera view): GPU hang on save load; switched off in 0.6.103 (the save then loaded).
    0.6.104: back as an opt-in test (Ctrl+Numpad +, waits 10 s after any load).
    0.6.105: on by default (the 0.6.104 hang happened with it off). IN TEST.
    0.6.106: moved into its own passes (0.6.105 hung in the reflection trace). IN TEST.
    0.6.107: no change in game (the cause was wrong). Neon advert floor reflection still static.
    0.6.108: black-metal advert panels show in reflections: CONFIRMED by the owner. Floor pink = a game lamp, static.
    Neon soak 22:31 (also 22:20): small lamp-light pops (94) and 1-frame flickers (59), mostly single tiles, camera still.
    GI 18.5 ms and RT lamps 6.9 ms at that spot (Insane).
    Neon soak 22:24: 242 GI pops, 181 reflection pops, 53 reflection flickers; not yet looked into.
20. Thin-glass flicker under smoke on the Neon walkway (parked; Numpad 4 removes it).
21. Reflections of off-screen objects: our lamp lighting at reflection hits ignores light channels
    (dialogue face lights can light walls) and metalness; a brightness cap hides the rest.
22. Light watcher reports thousands of reflection/GI/lamp jumps per run; many are the game's own
    blinking lights. Not sorted yet.


=== FEATURES / PARKED ===

23. RT water reflections (prototype, on, parked): barely noticeable; far water seems to reflect, near
    water not. To do: probe near water, use the game's own wave normals (Water pass texture found),
    glass in front of water, water when thin glass is off. Working water reflections = a B bump.
    0.6.80: New Atlantis water (owner: "no difference with RT on or off", "a different water"): not a family 12
    material 38 tile, so the RT water pass never runs there; the probes hit a 32 m type 0 material 76 mesh at the
    surface. The probe now lists everything on the camera ray; next: give that water mask 0x40.
    0.6.81: the water surface is a family 6 material 5 plane (hidden as a stand-in since 0.6.41). CONFIRMED: the
    pools reflect. Owner: very blurry, lily pads under the reflection. IN TEST (0.6.82): own water blur (1.5 px),
    roughness 0.03, ripples 0.05; the water ray reaches only 3 cm + 0.1% past the visible surface.
    0.6.82: a little too sharp; pads still reflected. IN TEST (0.6.83): blur 2.0, roughness 0.04; a solid ray over
    the last 0.5 m above the water keeps floating objects out of the water. CONFIRMED (lily pads clean).
    0.6.84: blur 2.5, roughness 0.05 (owner: 25% softer). Left: game wave normals, glass over water, lakes check.
24. Flashlight settings (fade, brightness, shoulder offset) are fixed in the shader; could become ini
    settings or our own flashlight mod.
25. North star (after the beta): every light shadowed (ReSTIR), emissive surfaces as lights, multi-bounce
    GI cache, sky light, one combined path tracer, better characters, lit fog and smoke.
26. Per-effect settings in Gameplay Options: On/Off for each effect done in 0.6.42 (owner: on and off only, no
    per-effect quality). Needs an in-game check.


=== PLANNED FEATURES (found in research; details in docs/PLAN.md "Planned features from research") ===
Every idea found while researching goes here, so none is lost. P numbers stay fixed; done ones move to
RECENTLY CLOSED with the version.

P1. Screens and glowing signs as lights: WORKS (0.6.12, owner: visible in a few places, looks good). Later:
    tweak brightness, video (flipbook) screens, and their light in reflections.
P2. ReSTIR GI (IN TEST, 0.6.13-0.6.14; bGIRestir, Ctrl+Numpad 1): bounce light reuses its best samples from
    last frame and neighbours. 0.6.13: runs cleanly but no visible difference (the 48-frame history hid it).
    0.6.14: history 16 frames while on, so GI reacts ~3x faster. 0.6.15: bright small sources bounce more
    (cap 16x instead of 4x, fGIRestirMaxBright). Check: reaction speed, noise when still, more bounce from
    screens and sunlit patches, no flicker spots or drifting blobs (if so, try fGIRestirMaxBright=8).
P3. Bounce cache quality: IN TEST (0.6.38): stored and fill light blended instead of switched, cells fade
    out instead of vanishing, cells 6x off their neighbours ignored, faster reaction to big changes. The
    0.6.33 4-cell blend already hides the grid, so no jittered lookups.
P4. GI ray-length jitter: CHECKED (0.6.38), not needed: bounce rays reach 100 m, no visible ring.
P5. NOT ADVISED (0.6.97: our nudges cover the gap between the drawn mesh and the RT copy, not rounding error;
    precise offsets would bring the LOD rings back). Robust ray start offsets (instead of fixed nudges): fewer self-shadow specks and light leaks at contacts.
P6. Both detail levels in RT during the game's detail swaps: no shadow pops when an object swaps detail level.
    0.6.109: measured, not built: back-and-forth swaps are gone (the holds work); revisit if a spot shows pops.
P7. Fog and smoke lit and shadowed by RT lamps (light shafts that match RT shadows). STARTED (owner, 2026-12-09):
    0.6.109 logs the fog lamp pass. Sun in fog is unshadowed while RT sun shadows are on.
    IN TEST (0.6.110, Ctrl+Numpad -): RT lamp shadows in fog. Ran, no visible difference.
    0.6.111: removing the game's lamps from the fog: no visible change. 0.6.112: green paint test of the volume.
    Owner (2026-12-09) wants the Neon steam shadowed too: it is particle sprites, not the fog volume, so it needs its
    own work.
    0.6.113: green showed on steam and fog.
    WORKING (0.6.114, owner: "looked fine"; Ctrl+Numpad -; ON by default since 0.6.115): RT lamp shadows on steam and fog.
    Left: cost not measured; sun shafts in fog.
    0.6.114 run (23:04): no errors; 37 fps average, 119 hitches, bounce light 24 ms, like earlier Neon runs today.
    0.6.109 run (22:40): no errors; heavy stretches (about 55 ms frames, bounce light 26 ms) like the 22:20 and 22:24
    runs, plugin CPU 7-21 ms in those frames, so mostly graphics card load. Not new; compare with fog shadows on.
P8. Speed-ups for leaves and fences (opacity micromaps) and ray sorting (SER). Blocked: the game ships
    D3D12 1.608, they need 1.619. NVAPI might allow micromaps anyway (unchecked).
P9. Glass refraction: what is behind glass bends as through real glass. Big change; after 1.0.
P10. IN TEST (0.6.97, Numpad /). Roughness-dependent reflection ray range (research 2026-12-05): keep mirrors long range and shorten
     rough-surface rays first. A/B the GPU time, distant detail and brightness transitions.
P11. IN TEST (0.6.97, Numpad +; fixed half rate on rough surfaces). Adaptive reflection ray density (research 2026-12-05): use fewer rays on stable rough surfaces, keep
     polished surfaces and newly revealed pixels full-rate. Test with Ray Reconstruction on and off.
P12. MEASURING (0.6.97, Numpad - timing switch). Clustered lamps for secondary hits (research 2026-12-05): profile the per-hit light-list walk first,
     then try a conservative 3D light grid with a fallback for overflow and hits beyond the grid.
P21. IN TEST (0.6.99). Turn the game's remaining light off (owner 2026-12-09): Ctrl+Numpad * = its ambient fill in
    bounce light, Ctrl+Numpad / = its fill lamps (0.6.100: all on / spot lamps stay / all off, since
    real fixtures are flagged as fill too). 0.6.101: owner chose "spot lamps stay" as the default (fire lamps stay too). Glass, water, smoke and fog
    are still lit by the game.
P19. Glow light range and strength as settings (2026-12-08, from the "Rabbit's Real Lights" RT WIP 04 post on
    r/starfieldmods): it advertises emissive lighting with on/off, strength 0-16 and range 6-200 m. We have the
    light itself (P1, bScreenLights, fScreenGlowBoost, fEmissiveScale) but no range setting and no menu entry. Idea:
    a range setting and a clearer strength scale, then put both in the P17 menu.
    0.6.85: range done, as part of the quality level, not a setting (owner): Ultra 200 m, other levels 60 m.
    Strength left as is (fScreenGlowBoost in the ini).
P20. Side-by-side shots at the same spots (2026-12-08, same post): Jemison Mercantile kiosk (cyan sign spill on the
    wall, floor reflecting people), Terrabrew Coffee (yellow strips lighting the room, window reflections) and the
    lounge with the orange sofa (mirror floor reflecting the lit table rim). Take ours, RT on and off, to compare
    and fix gaps: the coloured spill from big signs onto nearby walls is the most visible thing in theirs.
    IN TEST (0.6.88): the 8 strongest signs near the camera are always considered per pixel (was ~25% of pixels
    with 128 listed), so the spill next to a sign is steadier and shows. Shots still wanted to compare.
P18. Plants cast shadows from every lamp (owner 2026-12-08, ferns in the spaceport planters): RT lamps only shadow the
    lamps the game shadows; the ferns' wall lamps are unshadowed fill lights. Idea: leaf and fern shadows only, for the
    strongest such lamp per pixel. DONE (0.6.73, owner confirmed); 0.6.74 shadows every lamp (Ctrl+Numpad 2 off).
P17. Settings menu in OSF Settings (owner, 2026-12-08), with screenshots showing what each setting does. OSF
    Settings 1.2.0 can host the settings but cannot show pictures. Owner asks its author (ozooma10) for that, and
    decided 2026-12-08 to wait for pictures before moving the settings.
P16. Better logs for beta reports (2026-12-07): PC and driver at the top, other injected overlays and SFSE
    plugins, player position and cell with every probe, a one-line session summary, user name removed from paths.
    In test (0.6.68).
P15. Fireplaces and fires flicker (owner idea 2026-12-06; the game itself holds them steady): vary the fire
    lamp's light over time in the lamp pass, so lighting, shadows and reflections move. Needs a probe by a fire to
    tell fire lamps from other warm lamps. DONE (0.6.61, owner confirmed).
    Reopened 2026-12-09 (owner, braziers by The Keep: "should flicker more often and more noticeably"): their lamps
    have 8.8% blue and failed the 2% fire test. 0.6.91: 10% test, +-85% three-layer flicker, fires out of step.
    CONFIRMED (owner, 0.6.91: "fire looks good").
P14. IN TEST (0.6.97, Numpad *). Glowing window panels light the room (found 2026-12-06, greenhouse): bounce rays pick up the light of a
    backlit pane they pass through, learned from what is on screen. Not started.
P13. NOT ADVISED (0.6.97: needs a noise texture the root signature has no room for, and structured noise made a dot
     grid under Ray Reconstruction in 0.6.31). Spatiotemporal blue-noise sampling (research 2026-12-05): A/B against hash + R2 on glossy reflections
     at the same ray count; check grain while still and crawl while moving.


=== PERFORMANCE ===

- Insane quality cost (0.6.87 run, 2026-12-09, New Atlantis, 3440x1440 DLSS Quality, RTX 5080): GI 21.6-22.8 ms
  (Ultra 4.5 ms), RT lamps 6.6, reflections 5.4-6.0, TLAS 2.2-2.9 (Ultra 1.6); frame 31-42 ms rendered (24-32 fps,
  about double shown with Frame Generation). VRAM rose to 11.6 of 14.5 GB (80%; at 90% the scene range shrinks).
  The 256 character slots are still full (760-1246 characters within 100 m); the copy guard left out up to 5849
  exploded copy-frames and banned 26 copies after the second load (hidden, not drawn). Options if it is too slow:
  GI 3 rays at full resolution (~-25% GI), or characters within 60 m. Owner: Insane looked better; keeping it.
- First start after a shader change: the RT pipelines took 55 s to build (0.6.87), so GI, lamps, reflections and
  glass were off for the first ~30 s in game. Once per update; later starts use the cache.
  0.6.88: compiled in parallel: no gain, the lamp shader alone takes 56 s (all others < 0.5 s); the note fired on the
  main menu, unseen. IN TEST (0.6.89): every other RT effect starts at once, the lamps follow when compiled; the
  note shows only in game. Cause found: the lamp loop unrolled 9x (138 inline ray traces). IN TEST (0.6.90): a real
  loop; measured 64.6 s -> 3.5 s cold. CONFIRMED (0.6.90 log): 3.0 s in game, lamps 2-6 ms as before.

26b. New Atlantis plaza (0.6.37 run): 23 fps with RT vs 56 with F8 off. RT passes ~26 ms: sun shadows 5.8,
    bounce light 6.9, lamps 5.3, reflections 4.9 (300+ people around). IN TEST (0.6.40, part 1): sun shadows
    send 2 rays first and only shadow edges get all 8; reflections from rough surfaces skip lamp shadow rays.
    Part 1 measured: sun shadows 5.8 -> ~2 ms, plaza frame 43 -> 37-42 ms. IN TEST (0.6.41, part 2): bounce
    light checks only the strongest lamp at its hits, and Ultra uses 3 bounce rays per block instead of 4.
    Lamps (4-6 ms) are next if needed.

27. RT costs about 9-22 ms of GPU time per frame (GI and reflections largest). Options when needed:
    fewer GI rays or lamp shadow rays at Ultra.
28. CPU spikes after loads (mesh scan, ~30 ms every 10 frames for a while).
29. The soak monitor itself costs ~2-3 ms CPU per frame (off for release).


=== RELEASE / HOUSEKEEPING (beta checklist; the beta ships when the owner says, no fixed version since 2026-12-05) ===

- Nexus page draft: text in "NEXUS DESCRIPTION.txt". To decide: bundle the Streamline/DLSS files or link to
  them (licence check, item below); push to GitHub before the page links to the source.

30. A full one-hour soak run on the latest version (Neon, New Atlantis, outdoors, loads, menus, photo mode).
31. Outdoor performance numbers for the Nexus page.
32. Shipped ini: set [Soak] bSoakMonitor=0; decide what to do with debug keys (e.g. Alt+Numpad 2).
33. Remove or quiet the temporary diagnostics before release: water survey and cube slot logs, the
    lamp pass centre record and flashlight terms, the character lowest-point log, the [charshadow] log (0.5.278).
34. Check what NVIDIA's licences allow us to bundle (Streamline is MIT; nvngx_* has its own terms).
35. Tester feedback: the RTX 5090 tester build (zip in build/tester) is waiting to go out / come back.
36. GitHub (JerKnuts/Starlight) is current as of 0.6.45 (pushed 2026-12-05).


=== RECENTLY CLOSED (for reference) ===

- Ferns under the spaceport planter wall spots cast no lamp shadow (the game leaves that lamp unshadowed): fixed in
  0.6.73 (P18, plants block unshadowed lamps; owner confirmed). 0.6.74 goes further: every lamp shadowed.

- Dark blocky patches on the New Atlantis spaceport planter wall: the wall's glass-tagged pieces were not known as
  the pixel's own object, so the contact ray shadowed the wall with itself. Fixed in 0.6.72 (owner confirmed).

- "Reflection Amount: Default / Maximum" menu option: added in 0.6.62 (owner confirmed).

- Greenhouse far darker with RT on (roof blocked its box light): fixed in 0.6.59 (owner confirmed).

- Reliant Medical hologram far too bright with RT on: fixed in 0.6.58 (owner confirmed).

- Lamps showing twice in polished floors (RT-reflected fixtures plus our lamp highlights): 0.6.57, needs an in-game check.
- Lights flickering in the New Atlantis roof glass: 0.6.57 averages the glass reflection while the view is still. Needs an
  in-game check, standing still and moving.

- Flagpole banner shadow vanishing from ~20 m away (only the pole's thin line left): the banner is skinned and lost its
  RT slot to nearer NPC parts (0.6.54 ranks big skinned props by distance / size), and the exploding-robot guard
  deleted its triangles (0.6.56 skips big few-bone props). CONFIRMED fixed by the owner.

- Game freezing and getting closed at the first RT frame after loading a save (0.6.52, also 0.6.48-0.6.51): the
  lamp shader's first driver compile takes ~40 s and ran on the render thread. 0.6.53 builds the RT shaders in the
  background; RT switches on when they are ready. CONFIRMED in game (0.6.53 loaded; RT on after 56 s). 0.6.55 starts
  the build at the main menu so RT is ready when the save loads.

- Light poles throwing dark rectangles on the ground at both sides (the arms blocking the lamps inside them):
  0.6.45/0.6.46 missed it; 0.6.47 fixes the real cause (the near-lamp check ran past the lamp's near offset).
  CONFIRMED fixed by the owner in game (2026-12-05) for the T-shaped poles. The single-arm poles: 0.6.52 (lamp inside
  its pole's bounds no longer shadowed by it) did not fix it (owner screenshot 21:22, still there); 0.6.54 raises the
  pole size limit 6 -> 12 m and the probe prints the test's inputs. CONFIRMED fixed by the owner (0.6.55). 0.6.48-0.6.51 (ChatGPT) crashed on save load and
  were rolled back.

- Shadows vanishing 1-3 frames as objects left the scene as "bad record" during detail swaps (49 of 198 pops in
  the 0.6.43 soak): 0.6.44, needs a soak to confirm.

- One numpad key per effect (Numpad 0-5, plain on/off): 0.6.43.

- Per-effect On/Off switches in Gameplay Options: added 0.6.42 (Reflections, Bounce Lighting, RT Lamps, Sun
  Shadows, Glass Reflections, Ray Reconstruction).

- [gicache] log line sometimes showing over 100%: fixed 0.6.7 (counter wrap was read as a reset).
- All RT effects gone in 0.6.5 ("reflections are gone"): fixed 0.6.6. The new cache input pushed the GPU program
  past the 64-slot root signature limit, so it failed to load; three constants now share one slot.
- Black patches on rocks under the flashlight: 0.5.267-0.5.269 (confirmed 2026-12-03). The flashlight's shadow
  ray hit the lit rock (and, far away, neighbouring rock pieces) right at its start; small allowances that grow
  with distance.
- Glass showing (then blinking) the game's baked cubemap reflections: 0.5.260-0.5.265 (confirmed 2026-12-02).
  The water exceptions lasted all session and the game reuses descriptor slots, so the glass inherited them.
- Red glare on glossy and metal surfaces under the flashlight: 0.5.259 (confirmed 2026-12-02). A pure red
  lamp 17-20 m away in another room fell under the 3% shadow-ray cut once the flashlight was on and lit
  desks through the walls; lamps are now weighed by what they really add (strongest colour, shine included).
  Rooms with red lights still look right, no noticeable frame drop (confirmed 2026-12-02).
- Feet and their shadows didn't meet (lamps): 0.5.246 (characters skipped near the shadow ray's start only
  on character pixels).
- Grate shadows missing, then too soft or too sharp: 0.5.229-0.5.234 (fRTLampGrateSoftness=0.012).
- Flashlight: blinding hard-edged disc 0.5.248; no visible shadows 0.5.249 (shoulder offset); thin objects
  lost their shadow 0.5.250 (small softness).
- Water black / flickering with RT on: 0.5.233-0.5.235 (water keeps its cubemaps; glass swap pauses while
  water is on screen).
- First-person gun flashing in shadows and reflections: 0.5.241.
- Chairs and objects standing on floors: shadow gap at the base: 0.5.243 (lamps: 3 cm cover skip; sun:
  contact ray).
- Detail-level flips making shadows jump: 0.5.244.
- Ground tiles poking through floors, water tiles in the RT scene: 0.5.227 / 0.5.228.


=== REFERENCE: HOW WE TEST ===

- Logs: Documents\My Games\Starfield\SFSE\Logs\Starlight.log (current run); older runs and the soak logs
  ("Soak <date time>.log") in the "Starlight Logs" folder next to it.
  Soak report: py -3 tools\soak_report.py "<soak log>" -> .md and .html next to the log.
- Keys (NumLock ON): F8 all RT off/on | Numpad . probe (lamps, reflection ray, GI rays, lamp pass at the
  centre) | Alt+Numpad . mark | Numpad 0 reflections | Numpad 1 GI | Ctrl+Alt+Numpad 1 GI sky light + bounce cache (0.6.1/0.6.3/0.6.5) | Ctrl+Alt+Numpad 3 lamp shadow terminator fix (0.6.5) | Ctrl+Alt+Numpad 5 cache learns off screen (0.6.8) | Numpad 2 RT lamps | Alt+Numpad 2 RT
  flashlight off (debug) | Ctrl+Alt+Numpad 2 sampled shadows for the other lamps (0.5.286) | Numpad 3 sun shadows | Numpad 4 thin glass | Numpad 8 glass cubemap swap |
  Ctrl+Numpad 0 Ray Reconstruction | Ctrl+Numpad . everything off (then turn effects on one by one) | F7 overlay.
- Isolating a problem: F8 first (RT or game?), then the effect keys one at a time, or Ctrl+Numpad . and switch
  effects back on one by one (finds problems caused by two effects together).
- Freezing a scene: tfc 1 in the console (free camera, time stopped); companions: "Wait here".
- Build: tools\build_shaders.ps1 (if shaders changed), xmake f -p windows -a x64 -m release -y, xmake -y;
  install to C:\GTS\mods\Starfield RT (Dev)\SFSE\Plugins\ only while Starfield is closed;
  then py -3 tools/make_tester.py (tester zip in build\tester).
- Lessons: a probe beats a theory (several wrong guesses this week: 0.5.251, 0.5.253, 0.5.226); a light at
  the camera hides its own shadows; the probe's lamp list only shows lamps within 8 m (the lamp pass centre
  record shows the ones actually used).
```

## Handoff notes moved here 2026-12-30 (0.93.3 to 0.116.0)

### As of 0.116.0

**0.116.0 (built, not run in game):** menu switch "Start With Ray Tracing Off" (schema key `startOff`), and two fixes to the
start-off path (`PollGameOptions` and the F8 handler). Check: switch on, restart, F8 once turns everything on.

**0.115.5:** cockpit refraction is on by default again (P95 done; the owner saw 0.115.4 look fine in the pilot seat). Not
reported: walking up close to a window on foot.

**0.115.4 (built, not run in game):** the cockpit patches were the player's own helmet, taken for a window (owner: free
camera shows the canopy fine; probes hit a surface 0.11 m away). Glass nearer than 0.35 m is now skipped. If it checks
out, turn `bRTCockpitRefraction` on by default (P95 done).

**0.115.3 (built, not run in game): cockpit glass (P95).** In space only patches of the canopy bend. The coverage
test (fThinGlassMinCoverage=-1) left the same patches: not the cause. Next: `bRTRefractionView=2` (Dev ini) in space and
read the colours at the unbent parts. Also: the bend fades at the screen edge.

**0.115.2 (run 2026-12-30: no crash; P7 sun shafts and P93 skin glow checked good; P95 canopy picture still to take; a load hang at 18:25 in the next run, see OPEN ISSUES):** the crash report lists all eight kept scene builds (0.115.1 listed four; the GPU can be
five frames behind). Second look at the 5090 hang: it froze about 12 s after the effects came back (last normal frame 14:38:34.4).
Ruled out: a low frame rate before it (that scene ran at 37-44 fps in the player's other sessions, once with RT off), mesh table growth, the
soak monitor's probe sweep (none in the seven saved hangs). New evidence on the owner's PC: Windows event 13 entries from
nvlddmkm, see "DRIVER ERRORS BEHIND THE HANGS" in OPEN ISSUES. The player's soak log of that session exists and was not sent: ask for it.

**0.115.1 (built, not run in game): from an RTX 5090 player's report.** Hang in "SFRT Blas tlas #6" 18 s after a load on
0.87.6 (logs in analysis/hang_20261230_5090). Cause unknown; not fixed. Added: build inputs in the crash report
(`LogSceneBuilds`), `bStartAllOff` wins over a menu left On, no slow-frame guard after a device removal. 0.87.6 has no
64 MB people's memory blocks and no hair shader, and Frame Generation was off, so if this is the load hang, none of those
three is needed for it (OptiScaler was loaded: not a clean case). Waiting on the player: their reply about the bright
cockpit (screenshots, probe) and the crash log of the second crash.


**0.115.0: the four A-rated planned features, waiting for the owner to check.** Sun shafts on by default (mode 2,
strength 3). P93 red light through skin (shader surfTest bit 19, `bRTSkinGlow`, log "[skinglow]"; counter at +1056 of
the lamp debug tail, now 1088 B). P95 view (`[Debug] bRTRefractionView`, glass pass flag bit 23): next, owner flies a
ship with it on to see which parts of the canopy bend. P39 script `dist/Install-Streamline.ps1`: tested with NVIDIA's real
zip on a throwaway folder (install and restore pass); its own download step has not run; check Nexus rules on scripts
before shipping it.

**0.114.1: P98 dropped (owner) and its test removed.** 0.114.0 sent Ray Reconstruction a disocclusion mask (tagged, per
the log) and marking half or all of the picture changed nothing visible. P78's two other masks did nothing either.

**0.113.3: P85 dropped (owner) and its counting code removed** (measured: about 28% of copies never reached; at most 0.2-0.35 ms).

**0.113.1: the owner saw the bloom work; default strength 0.4** (code and `dist\Starlight.ini`).

**0.113.0 (P96): neon bloom, built and installed, not yet seen in game.** `src/Bloom.cpp`, `shaders/NeonBloom.hlsl`, after
`slEvaluateFeature` on DLSS's output (R11G11B10). Dev ini has strength 1; default 0. The log says "[bloom] glow added" when it runs.
Unknown: the output's brightness units, so the threshold (5 x the average) is a first guess.


**Owner 2026-12-29: the split view works** (0.112.1). Asked about more bloom on neon signs: P96, not started.

**0.112.1 (owner): a thin white line at the split** (`compare::Line`, on DLSS's output from the evaluate hook).

**0.112.0 (owner: split view completely RT on and off): fog, glass and water split. Built and installed, not yet seen in game.** Fog:
`SplitFog` in main.cpp. Glass and water: `SplitDraw` (each draw twice, scissored; `rt::CloneTable` copies table 4 to spare descriptors).
The log proves both: "[compare] ... copied for the ray-traced side: N of 64 entries exact", "drawn twice so far", "fog N" in the put-back line.
Few exact entries or wrong textures on glass would mean the game writes those views straight into its shader-visible heap.


**0.111.1 (owner: canopy clean; split view works): piloting is detected by SpaceshipHudMenu or a ship camera mode** (the camera modes alone missed the pilot seat).
Check the log: "ship HUD open" in the seat and "closed" on foot.

**0.111.0 (NOT RUN YET; installed in Dev and Showcase): split view in the developer copy**, Ctrl+Alt+Numpad 1 / 2 / 0 (/ * + -). `g_showcase || g_devCopy`; the dev copy now
reserves the 128 spare descriptors too.

**0.110.15: test keys Ctrl+Alt+Numpad + (P86, dropped) and Ctrl+Alt+Home removed.** Sun shafts: ini only. Older notes that name these keys or
wait on P86 are out of date.

**0.110.14: test keys Ctrl+Alt+Insert, End and Numpad - removed** (older notes below still name them). Skin blur route is off by
`kSkinBlurRoute` in Reflections.cpp. Still in: Home (shafts mode), Numpad + (P86), F6, views, camera track.

**0.110.13: cockpit refraction off while piloting, parked as P95** (owner). The 0.110.11 / 0.110.12 changes are reverted. Free cam is not
"piloting", so the canopy still warps there.

**0.110.12 (NOT RUN YET; installed in Dev and Showcase): refraction shift capped at Size.y/80** (GlassComposite), because 0.110.11 still looked cracked: large shifts make the
8-direction edge taper crease the whole pane (reproduced offline). Smooth normals (0.110.11) kept. If clean: default `bRTCockpitRefraction` on.

**0.110.11 (NOT RUN YET; installed in Dev and Showcase): refraction uses smooth vertex normals** (`SmoothNormal`, mesh stream +16 = R10G10B10A2 normals). If the owner confirms
the canopy is clean, make `bRTCockpitRefraction` default 1 or remove the setting and the piloting check.

**0.110.10 (built, not installed: game open): owner wants to catch the cockpit distortion.** The owner's Dev ini has `bRTCockpitRefraction=1` (default 0). Waiting for a screenshot
and a Numpad . probe of a bad window; then fix the cause and drop the setting.

**0.110.9 (NOT RUN YET): no glass refraction while piloting** (ship camera states; `rt::SetPiloting`). Check the log's "[camera] piloting" line
appears in the pilot seat. Walking around or sitting elsewhere in a cockpit keeps refraction.

**0.110.8 (NOT RUN YET; installed in Dev and Showcase): test A is the normal look** (lamp light on people in RT0, soft skin off; owner: "a looks good") and helmet lights 50%.
Owner 2026-12-29: bare faces and eyes look right. Next build: retire the Ctrl+Alt+Insert route test. Why RT1 light does not show on a face behind a
visor is unknown. Ctrl+Alt+Insert = previous route and back.

**0.110.7 (NOT RUN YET; installed in Dev and Showcase): faces in helmets, light or shadow?** 0.110.6 did not help: step 3 had counted skin lamp light twice (RT0 + skin blur),
so it misled. Ctrl+Alt+Insert: normal -> A (old RT0 route, new surfTest bit 18) -> B (no lamp shadows, bit 17). If A: the RT1 / skin-blur light
does not reach a face behind a visor. If neither: probe the face (Numpad .). Revisit whether 0.110.6 and the 0.110.4 visor removal stay.

**0.110.6 (NOT RUN YET; installed in Dev and Showcase): no worn-part lamp shadows on skin and hair** (`g_faceNoGear`; step 3 of Ctrl+Alt+Insert lit the face). Once the owner
confirms: turn Ctrl+Alt+Insert back into a plain on / off, and decide whether the 0.110.4 visor removal stays (it did not help by itself).

**0.110.5 (installed in Dev and Showcase): 0.110.4 did not fix dark faces in helmets (owner).** Ctrl+Alt+Insert now turns off one part per press (1-8, 9 = all). Owner reports
which number lights the face; then fix that part. The 0.110.4 visor removal stays until then (effect unconfirmed).

**0.110.4 (NOT RUN YET; installed in Dev and Showcase): helmet visor left out of the RT scene** (BuildInstances, mesh 252/70), because faces in helmets were dark with RT on and
fine with Ctrl+Alt+Insert (owner). If it does not launch, go back to 0.110.3. If a face is still dark, probe the visor (Numpad .) for its mesh.

**0.110.3 (NOT RUN YET): more probe pictures for "another person shows on skin"** (also seen as the wall sign on faces). Seen by the
owner 2026-12-29 (skin only; hair and collar clean; shifts slightly with the camera; Numpad 5 / RR makes no difference; skin light off removes it).
Probes 21:30:46 (on) / 21:30:52 (off): every blur input saved by 0.102.2 was clean. NEXT: probe with it showing, then
`py -3 tools/skin_dump.py`: look at "10 final t.." (all Composite reads, incl. the blur's output) and "AO" / "albedo".

**0.110.2 (NOT RUN YET; installed with 0.110.3): helmet lights 10% -> 30%** (`kTinyLampScale`, owner: too dim). Judge against RT off; if faces glow, lower it.

**Shafts in game (0.110.1, 2026-12-29 21:22, RTX 5080):** pass applied, sun direction 0.0 deg from the sun shadows', 0.08-0.11 ms, 6-59% of the
haze blocked, one start-of-session "[flicker] RT passes skipped" warning and no other. Owner tried 4x and 2x and picked **3x**: the owner's Dev
ini now has `iRTSunShafts=2`, `iRTSunShaftsStrength=3` (so memory-test starts from here on also create the shafts pipeline). Shipped defaults
unchanged (off, 8x). Owner: "looks good" at 3x (2026-12-29). Decided: keep 3x in the owner's Dev ini; mod defaults stay off and 8x.

**0.110.1 (NOT RUN YET; installed in Dev and Showcase): strength for the shafts** (8x to start, Ctrl+Alt+End), clearer "sun shadows are off" banner, direction check fixed.
0.110.0 ran 2026-12-29 21:10 (RTX 5080): pass applied, 4-7% blocked, 0.08 ms; then Sun Shadows were switched off (Numpad 3). Look not judged;
direction not yet confirmed ("90.0 deg" was the broken check).

**Sun shafts in fog (0.110.0, P7; NOT RUN IN GAME; off by default: `iRTSunShafts=0`).** Test with Ctrl+Alt+Home in the Dev copy, outdoors in
fog or dust with the sun behind something: off / 1 ray per 4 cells / per cell / blocked sun red. READ in the next log: "[shafts] pipeline
ready", "[shafts] sun shafts in fog: applied" (else the reason: "bindings differ" would mean another variant of the fog pass), "[shafts] one
frame: ... % blocked ... deg from the RT sun shadows'" (near 0), "PERF sun shafts" (cost, unmeasured). First use creates the pipeline (a
~0.25 s stop). `shaders/SunShafts.hlsl`, `src/SunShafts.cpp`; how it works: docs/ARCHITECTURE.md "Fog and steam lamp shadows".
Leaving it off keeps the memory test's starts comparable: the new code creates nothing until it is switched on.

**Showcase mod (0.109.1: RUNS IN GAME, owner 2026-12-29 01:15, Neon, 2 min, all modes but the clock hand; keys work).** Log: lamp shader split, bounce, reflections and glass put back
every frame, no errors. Cost at one spot in Neon Core: 50.9 fps before, 48-51 with it on. The first key press of a session stops the game for 0.27 s (pipelines).
NOT RUN: sunlight (sun put back 0 times). 0.109.2 (NOT RUN YET) keeps only left / right and the sweep (owner); the other shapes: analysis/compare_modes_0.109.1. "[standin]" (0.107.4) counted 1715 in this run:
Neon objects whose material flips between built-in 1 and 149/165/396, hidden from normal rays either way (mask 0x10 / 0x04), so harmless; no slowdown. The live comparison for videos has its own MO2 mod, `C:\GTS\mods\[NoDelete] Starlight Showcase`
(zip: `py -3 tools/make_dev.py showcase` -> build/showcase). Same DLL; the empty file `Starlight.showcase` next to the ini switches the keys on
(`g_showcase`), so copy each new DLL there too. Its installed ini is a copy of the owner's Dev ini (bCharacterMemoryBlocks=0 included). Only one
Starlight mod enabled at a time. `src/Compare.cpp`, plain Numpad 0 1 2 / * + - (every other key but F8 is off there); docs/ARCHITECTURE.md "Live comparison". The split passed a stand-alone
test (WARP, all modes). Only the game can show the lamp shader run twice (`CompareLighting`) and the sunless table. READ in the next log:
"[compare] game lighting: split" and "the game's picture put back". At start it still makes the game's descriptor heap 128 larger (Showcase only).
No line and labels (owner adds them to the video); the old code is in analysis/compare_labels_0.108.0.

**Brown picture and GPU hang on 0.108.0's first start (2026-12-29 00:52, Neon, logs in analysis/hang_20261229_0052). Cause not proven.** No comparison
key had been pressed. Streamline loaded sl.dlss.dll at slInit, then dropped it: every slGetFeatureFunction(DLSS) returned 31 (feature missing) from the first
one, so the game rendered 3440x1440 with no upscaler and Ray Reconstruction never started. Not in any of the 13 other logs checked. New at start in 0.108.0:
hooks on CreateDXGIFactory2 / slUpgradeInterface / CreateSwapChainForHwnd (now removed) and 128 more descriptors (now Showcase only). A stand-alone
program with the game folder's Streamline files kept DLSS with the factory hook in place, so the hook is a suspect, not the cause. The hang came 4.6 s after
the effects started, like the load hangs, but its page fault address was not 0 (0xb1e45530000), as it was in those. bCharacterMemoryBlocks was 0: don't
count this start for or against the memory test. 0.109.0 Dev, first start (01:07): DLSS and Ray Reconstruction loaded, picture normal (owner), no errors. One start, so not proof. If "Streamline dropped DLSS" shows in a log without Showcase, the cause is something else.

**Sudden slowdown, one cause fixed (0.107.4, not run in game: the owner skipped the test run, 2026-12-29; check the next play log).** Caught 2026-12-29 00:26:14 (0.107.3, starting mine, RTX 5080), logs in
analysis/slowdown_20261229: RT 19 -> 286 ms for 10 frames, sweep: record 32911, family 0 material 7, mesh 13758, 12952 triangles, ~32 m, 391
triangles crossed per ray. Built-in materials 1-15 get mask 0x04 (no ray), but the sticky kind (`kStickyFrames`, BuildInstances.hlsl) kept the
first frame's "solid" for 30 frames: the game rewrites a slot in pieces (inferred from the 10-frame length, which fits 30 minus the ~20 it takes to
join). Now effect && family 0 && k > 8 counts at once. Look for "[standin]" in the log and "(a ray pass turned slow)" in the soak log. The
earlier slow objects had content materials (2023, 2006, 845, 109), so expect other cases.

**Character creator (0.107.3; owner 2026-12-29 00:20: new game, creator opened, no crash).** "ChargenMenu" added to `PollMenuPause`, so ray tracing pauses there. The
player report (OPEN ISSUES, "CRASH ON A NEW GAME") says the crash came BEFORE the creator, with no log, so the cause is not proven. In the log
look for "full-screen menu opened ChargenMenu: ray tracing paused" and "closed: ray tracing back on".
That run: the pause came 80 ms before the game freed its DLSS / Frame Generation viewport and opened a new one at 2560x1440, the pattern of the old
menu hangs (0.49.5). Without the pause, ray tracing would have resumed there at once ("DLSS back on (viewport 1)" in the same millisecond): a likely
cause, not proven. Closing it at 00:26:05: ray tracing came back at once, no errors, one frame of 139 ms. Not covered: the long walk before it.


**Keys (0.107.2).** Settled comparison keys are gone (list in the CHANGELOG; the map at the top of dist/Starlight.ini is complete). Older notes and
docs/HISTORY.md still name them: use the ini setting. When a test is settled, remove its key in the same version. Free with Ctrl+Alt:
Home, End, Page Up / Down, Numpad 0-9, *, / . Also free: plain Numpad *, + and -. The sources before the clean-up: analysis/keys_before_0.107.2. Not checked in game: the owner skipped it (2026-12-29).

**Skin colour strength (0.107.0): 0.3 by default since 0.107.1, `fRTSkinColor`; owner: that's it.** In `DlShade`
(`DlSkinColour`, carried in `GlassMomentIndex` as percent): addD and RT0 on type 3 x albedo^(1+x) / albedo at equal brightness.

**Grey faces (owner, 0.106.0): FIXED in 0.106.2 (owner: colour is back).** The shadow side took red bounce light away from skin. `DlShade`: on type 3
`shareKept` goes through the game's rule share / (1 - (1 - share) x albedo), RT1 there x `shareKept`, lamp shine x `DlSkinShare`
(= SkinPercent), albedo ^ (1 + k x (1 - AO)) with k from the game's lamp shader's root constants (`NoteLampConstants`, main.cpp). READ in the next
log: "[skin] constants of the game's lamp shader" and "the game's skin colour setting is"; no second line = k not found, that part is off.
If faces are still pale: the game's light through skin (P93), or Ctrl+Alt+Numpad - to off at the same spot.

**SIXTH LOAD HANG (0.106.0, 23:48; logs in analysis/hang_20261228_2348).** Lamps and GI had not run (0 / 0), so the hair shader's size does NOT
explain it; the paragraph below was wrong to call that likely. First driver error (nvlddmkm 153) 0.07 s after effects started; GPU stopped in
an execute indirect of one of the game's lists. No banner had been shown before any of the hangs. Next: count starts with
`bCharacterMemoryBlocks=0` (people's memory as before 0.101.3), about 14 clean ones needed to mean much; on a new hang read "game passes
recorded on it". Then Frame Generation off, then bBounceCache=0. No tester zip goes out until this is settled.
TEST RUNNING since 2026-12-28 23:55 (owner's yes): bCharacterMemoryBlocks=0 in the owner's installed ini (backup Starlight.ini.before-memtest).
Count starts with "bCharacterMemoryBlocks=0" in the log; clean so far: 7 (0.106.2 00:03, 0.107.0 00:07, 0.107.3 00:20 and 00:24, new games; 0.109.0 Dev 01:07, short: RT ran 5 s before the pause menu; 0.109.0 Showcase 01:10 also clean, 40 s of RT; 0.109.1 Showcase 01:15, 2 min, clean; 0.110.0 20:58, 20 min, and 0.110.1 21:20, both with RT: 9). Set it back to 1 afterwards: the crowd stutter is back meanwhile.

**Compare key for character work (0.106.0, developer copy): Ctrl+Alt+Insert.** `g_charOld` / `SetCharOld` (Reflections.cpp): people lit as
in 0.53.4; fixes stay. Goes through the settings' accessors, plus surfTest bit 131072 (DlShade) and Flags bit 14 in the AO pass. A new
feature for how people look must be added to it. Log: "[charold]". Ran in game both ways (23:49).

**GPU hangs after a load (2026-12-28, 0.102.0, two starts of two, Neon Core, DLAA 3440x1440 + Frame Generation).** Cause not known.
0.102.1 to 0.102.4 ran one start each without a hang, three of them with the hair test on. 0.103.0 made the hair lamp shader at startup and
hung on its first load (22:56, logs in analysis/hang_20261228_2256). 0.104.1 made it 20 s after RT lamps first run: 3 starts,
no hang. 0.104.2 makes it at startup again, now with the shader cut from 32 to 28 ray queries (one copy of the shadow ray code): 3 starts
so far, no hang (logs in analysis/starts_0.104.2), so its size is the likely cause. If it still hangs, size is ruled out: set iRTHairShadowDelay=20 again. DON'T SHARE a tester zip until
several starts have passed. If a hang comes back, try bRTHairShadows=0 first (that gives the 0.101.5 shaders), then Frame Generation off, then
bBounceCache=0, one at a time, and read the new "recorded after it" and "last frame recorded / finished" lines. Details: LOAD HANG in OPEN ISSUES.txt.

**Hair shadows on the face (P90): on by default since 0.103.0, `bRTHairShadows`.** Owner picked "soft". NEXT: the owner runs the short
benchmark (Alt+F11, kRound 41/42), then record the cost, empty kRound and set kChartRun back to true. Close clothing too (P91) by default
since 0.105.0, `bRTClothingShadows`, step 7: `g_closeSolid` (bit 32768) + darker (bit 65536: `clothHit`, 0.7 of the bounce light). Owner: necks look better.
HAIR FLASH (0.105.1): `StrandReady` decides whether the game's hair data is good for the frame; owner: gone. No "[hair] frame" line in that run, so the trigger is unknown. Shader: `DlShade` with `HAIR_SHADOWS` (RtDlShadeHairCS 4 slots, RtDlShadeHair8CS 8), made in
the background at startup, or `iRTHairShadowDelay` seconds after RT lamps first run (`MakeHairPipelines`: see the hangs above); the lamp shaders without it stay as the fallback. `g_hairClose` in `LampTailQuery`: 3 =
four short cone rays (hair within 20 cm), 4 the normal ray leaving that hair out. `PixelPart`: which part the skin pixel is on.
surfTest bits 1024 on, 2048 show, 4096 + 8192 softness, 16384 count, 32768 clothing too, 65536 its shadows darker. Log: "[hairshadow]" (debug tail 1024..1055).

**Under investigation: a wall sign's picture on people's faces (OPEN ISSUES).** Back in the 0.102.1 run; Ctrl+Alt+Numpad - to "off" (skin
light not sent through the game's skin blur) removes it. 0.102.2 saves the blur's inputs on the probe key; waiting for the owner's probes,
then `py -3 tools/skin_dump.py`.

**All on-screen messages are in a top banner (0.101.5; ran in game 2026-12-28, look not commented on yet).** `Announce` (main.cpp) -> `rt::bench::Message` (BenchShot.cpp,
the benchmark banner's window): up to 5 stacked lines, one per key, 6-20 s. Falls back to the game's corner message in exclusive full
screen, under Wine or without a window; the log says which once ("[message]").

**DLAA tip and Insane skip (P89, 0.101.0).** The tip came up in game 2026-12-28 (3440x1440, 23.4 fps); since 0.101.5 it is a
20-second line in the banner. The Insane skip has not run yet. From an RTX 5070 Ti report at 4K DLAA (docs/BENCHMARKS.md).
`DlaaTip()` in main.cpp: DLSS mode 6, 3.5 million pixels or more, under 30 rendered fps for 10 s, once per start ("[tip]" in the
log). The benchmark sets `g_skipInsane` after its first row under 15 fps ("Insane left out" in the log and info.txt).

**P87 done and measured (2026-12-28, 0.101.0 run):** darker shadows on people cost 0.18 ms (Ultra, 3440x1440 DLSS Balanced, people on
about a tenth of the screen). On by default: `bRTCharacterShadowSide` (`sideOn` in DlShade, 80%) and `bRTCharacterCloseShadows`
(`g_charSelfGap`). The full benchmark is back (0.101.1).

**Crowd stutter fixed (0.101.3, confirmed in game 2026-12-28).** `MakeCharBuffer` (Blas.cpp) places people's buffers in 64 MB heaps
(`g_charBlocks`; docs/ARCHITECTURE.md). First switch to Ultra in Neon: character step 99.7 -> 7.4 ms, frame 129 -> 33 ms. Left over: one
60-80 ms frame as Ray Reconstruction starts on a new viewport, after loads and full-screen menus. Studied, nothing built: cause,
possible fix and risks in OPEN ISSUES; the owner chose to leave it (2026-12-28).

**Not seen in game yet (0.99.4, P88):** people close to the camera are no longer taken for the player's own body: `SetOwnBodyRadius`
(main.cpp `NoteViewCamera`, 0.6 m, 1.2 m at a run) feeds `OwnRadius()` in BuildInstances; a newcomer takes the slot of a holder
1.25 x + 1 m away. Watch for the player's own head or body in reflections and shadows (running, sitting).

**Waiting for the owner, 2:** P86, Ctrl+Alt+Numpad + near clothed people and plants under lamps: off / game's lighting /
types marked (cyan 5, green 2, magenta 4, red 3 skin, yellow 1 and 8 hair, white others). Suits are none of them (plain
formula); ordinary clothes and plants not seen yet. Hair lighting (P83) is on by default; eyes (P84) dropped.

### Before that (0.93.3)

P42 (cheaper lamp shadows) is closed: the lamp step is measured (docs/PLAN.md) and nothing tried saved 0.5 ms. The full
benchmark is back. Seen in three runs on 2026-12-27: one RT frame skipped at frame 20 ("TLAS was built on a different
command list").

Lamp step measured (docs/PLAN.md "P42"): the grate and character shadow ray costs 0.82 of 3.63 ms and is the next
target (idea: do its work in the soft ray, or trace it only for lamps that matter at the pixel); waiting for the owner.
The full benchmark is back (`kRound` empty, `kChartRun = true`). The 0.92.0 run's log: no errors, one skipped RT
frame ("TLAS was built on a different command list"), 5 hitches (worst 93 ms).

**Next: hair under RT lamps (P83, owner said "Start on hair", 2026-12-26; stopped for the night, no code yet).** The game's
TiledDeferredLight shaders are extracted to `analysis/lamp_shader/` (fx.py pulls them from Shaders.ba2; not yet
disassembled). Read the branch for G-buffer types 1 and 8, build it into the lamp pass behind a developer key.

**Both soft settings on by default (0.91.0, built, not committed; owner picked 25 cm and 50%).**
`fRTCharacterShadowSoftness=0.25` (characters-only cutout ray, lamp pass `FadeEnd`/`g_tailOnly`) and `fRTSkinSoftness=0.5`
(`rt::MergeSkinLight`). MEASURED 2026-12-26 (RTX 5080, Ultra, 3440x1440 DLSS Balanced, Neon Core): soft character shadows cost 0.35 ms (lamp pass 3.56-3.65 ms on, 3.20-3.27 off; frame 22.8 ms, about 1.5%). The skin path's cost is too small to see (frame times on and off overlap). The benchmark is back to the chart run.

**P80 measured (0.88.0; 0.88.1 puts the benchmark back; neither committed):** the guides' mirror ray costs 0.22 ms.
The owner dropped P80. 0.87.6 is what is public (GitHub release and `build/release` zip).

**Now:** getting ready for a GitHub and Nexus update (owner, 2026-12-26). Audited, texts checked, committed and pushed to
GitHub as 0.87.6. **Not yet uploaded to Nexus** (the owner does that); the public Nexus version is 0.64.2. The Nexus post draft is
"NEXUS UPDATE 0.87 (BBCode).txt"; the version number the release goes out as is the owner's call.

**Installed:** 0.116.0 in (and in `[NoDelete] Starlight Showcase`) `C:\GTS\mods\[NoDelete] Starlight Dev\SFSE\Plugins\`. Tester zip:
`build/tester/Starlight 0.116.0 Tester.zip`. Player zip: `build/release/Starlight Ray Tracing.zip` (`tools/make_release.py`).
The owner's installed `Starlight.ini` is never replaced (it has `iRefitCharacters=8`).

**Not run in game:**
- 0.87.3 size-jump filter (`BuildInstances.hlsl`, reason 7) against the slowdown the trap caught. Look for "size jumped"
  and "(a ray pass turned slow)" in the soak log. It does not cover an object that is already big when first seen; the
  RTX 3080's case may be that.
- 0.87.4 / 0.87.5 (texts only).

**Watch:** the load hang seen twice today on 0.83.2 / 0.85.0 (OPEN ISSUES; if it happens a third time, try
`bBounceCache=0`). Bounce cache and character refit are on by default and have not run on AMD or the RTX 3080.

**Settled this week (don't reopen without the owner):** half-rate reflections stay off (owner: "still too active to
include"); lamp grid off (no gain on NVIDIA); the Ray Reconstruction mask idea (P78) is dropped.

**Owner's direction:** make ray tracing cheaper, AMD very important; "we can't just keep turning things off"; "we need
everything to reflect". Cyberpunk: observe and learn only, copy none of its code or assets.

**Benchmark:** the development copy runs the chart list (`kChartRun` in `src/main.cpp`: menu settings and levels, no test
rows); testers and players get the menu settings and levels on NVIDIA (16 rows), plus the test rows on other cards (0.87.6). Every new run goes into `docs/BENCHMARKS.md` (`py -3 tools/bench_table.py`).
Five-place averages for 0.87 (RTX 5080, 2560x1440 DLSS Quality, FG off): off 113, Low 57, Medium 48, High 45, Ultra 42,
Insane 18 fps (`tools/make_compare_chart.py`).

Older notes: [docs/HISTORY.md](docs/HISTORY.md).
