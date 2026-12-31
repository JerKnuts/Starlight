# Starlight: plan

Target: Starfield 1.16.244 (Steam), an SFSE plugin built with xmake, CommonLibSF and C++23. Hardware baseline: DXR 1.1 (inline RayQuery). Dev machine: RTX 5080, 3440x1440.

Goal: ray-traced **lighting (GI), shadows and reflections**. Reverse-engineering notes are in [RT_FINDINGS.md](RT_FINDINGS.md), and the design is in [ARCHITECTURE.md](ARCHITECTURE.md). For the current state and the next steps, see [HANDOFF.md](../HANDOFF.md).

## Where things stand (0.116.0, 2026-12-30)

The beta is public (GitHub releases and Nexus). Working: sun shadows (planet ground included), reflections, glass with
refraction, RT lamps, bounce light, ambient occlusion, sun shafts, DLSS Ray Reconstruction with Frame Generation, the
OSF Settings menu. Main open problem: the graphics card hang shortly after a load. Open items: `OPEN ISSUES.txt`;
older status notes: [HISTORY.md](HISTORY.md).

## Before the beta: big additions (owner's pick, 2026-12-03)

The owner chose two of four candidates. Per-effect settings and a performance pass were not chosen for now.

### 0.6.0: every lamp shadowed (ReSTIR-style lamp sampling) - DONE 2026-12-04

Today `DlShade` walks the tile's lamp list, keeps the strongest 8 game-shadowed lamps per pixel (fewer below Ultra) with a shadow ray each, and adds the rest unshadowed. Lamps outside the top 8 leak through walls, and the cost grows with the count.

Goal: every game-shadowed lamp is shadowed, at a fixed cost per pixel; Ray Reconstruction cleans up the noise.

1. **Hybrid estimator** (done in 0.5.286, `bRTLampSampling`, Ctrl+Alt+Numpad 2; the top K stays the quality preset's 4 or 8 for now). Keep a deterministic top K (2-4) with shadow rays. The remaining shadowed lamps go through weighted reservoir sampling (RIS: target = the lamp's unshadowed contribution, as `w` today). One shadow ray for the chosen lamp, scaled by the reservoir weight. Fill lamps the game doesn't shadow stay unshadowed, as today.
2. **Reservoir buffers** (done in 0.5.287: 8 B per pixel, two planes after the image in the lamp pass's RT1 copy) (two frames, per pixel at DLSS input size): lamp index, weight sum, M, W.
3. **Temporal reuse** (done in 0.5.287, `bRTLampReuse`; a blocked pick carries over, M capped at 6)**:** reproject last frame's reservoir (the GI pass already reads last frame's screen). Reject on depth/normal change, and clamp M.
4. **Spatial reuse** (done in 0.5.289, `bRTLampSpatialReuse`; two of last frame's neighbours on the same surface)**:** a few neighbour reservoirs, with the same rejection.
5. **Presets** (done in 0.5.290: full shadow rays with sampling High 3, Ultra 4; Low/Medium unchanged)**:** K, candidates and reuse per quality level. A debug key compares old and new.
6. **Checks** (still open; the owner released 0.6.0 before them, so they run alongside 0.7.0 testing)**:** Neon (many lamps), a room with lamps behind walls (no leaks), the grate rooms (alpha shadows), flashlight and characters, GPU ms per preset.

### P42: cheaper lamp shadows by leaning on reuse (plan, 2026-12-26; step 1 measured 2026-12-27)

**Where we are.** The reservoir method (ReSTIR DI) is already in, as a hybrid (0.6.0, section above): every lamp the game
shadows is covered. At High and Ultra the 2 strongest lamps a pixel get their own ray, and one more ray goes to a lamp
picked from all the others, reused from last frame and two neighbours (M capped at 6). On top: a second soft ray for a
dominant lamp, a cutout ray (grates, characters), a plant ray and one screen or sign. The lamp pass is 3.6 ms at Ultra
(RTX 5080, Neon Core). Cyberpunk's path tracer, timed on 2026-12-26 (RTX 5080, a different scene and game, so only a
rough comparison), spends about 2.9 ms on its lamps with picks and reuse alone.

**What differs.** Ours still traces the strongest lamps separately, and looks at every lamp in the tile for each pixel.

**Step 1 result (0.92.0, 2026-12-27, RTX 5080, Ultra, 3440x1440 DLSS Balanced, Neon Core; each step twice).** Lamp pass
3.63 ms as now (3.65 / 3.63 / 3.60). Saved by removing: the grate and character shadow ray 0.82 ms (2.80 / 2.81); the
second soft ray 0.30 (3.33 / 3.33); one top lamp instead of two 0.28 (3.44 / 3.26); every lamp shadow ray 1.77
(1.86 / 1.85 left: list walk, shading, screen lights). So relying on sampling for the strongest lamps (steps 2-3) is
worth about 0.3 ms a lamp: under the 0.5 ms mark for one. The larger target is the grate and character ray: it is a
second ray per lit lamp, beside the soft one.

**Cutout threshold test (0.93.0, 2026-12-27): dropped.** Lamp pass at another Neon Core spot: as now 4.47 / 4.70 ms, over
10% 4.45 / 4.72, over 20% 4.40 / 4.59. Too little to matter there. Back in 0.93.2 (off by default) to try in the Astral Lounge: on by default only if it saves
0.5 ms or more and looks the same.
Astral Lounge result: as now 6.31 / 6.45 / 6.24, over 10% 6.19 / 6.34, over 20% 6.20 / 6.01. Dropped in 0.93.3; P42 closed.

**Steps, each with a way to stop.**
1. **Measure** (benchmark rows only): the lamp pass as now; with no lamp shadow rays (what walking the list costs); with no
   second soft ray; with no cutout ray; with 1 and with 0 strongest lamps (the rest sampled). Stop if the most a change
   could save is under 0.5 ms.
2. **Look**: 1 and 0 strongest lamps on a developer key: noise, shadow edges, grates, characters, the flashlight. The code
   may assume at least one strongest lamp (the plant ray does); check that first.
3. **If it is noisy, better reuse**: a separate neighbour pass on this frame's picks, a visibility check on borrowed
   picks, and tune the M cap. Its own cost counts against the saving.
4. **Only if step 1 shows the list walk is a large share**: look at a few candidate lamps a pixel, chosen by strength,
   instead of all of them in the tile.
5. **Ship** as the High and Ultra default only if the owner sees no difference (cheaper, not off), with an ini switch back.

### 0.7.0: richer bounce light (multi-bounce GI and sky light)

Today GI is one bounce, plus emission and last-frame screen feedback. Rays that leave the screen and hit nothing add nothing.

1. **World-space radiance cache** (first version in 0.6.3: fed by settled GI screen cells, read at off-screen GI hits; `bGILightCache`) (SHaRC-style hash grid): GI hit points look up and update cached radiance, giving more bounces at almost no extra rays. 0.6.5: off-screen reflection hits read it too (`bReflectionLightCache`), and a `[gicache]` log line counts how often it answers (0.6.6 in game: 27-56%). 0.6.8: the cache learns off screen too (`bGICacheOffscreen`): some off-screen GI hits send one more ray and store what arrives there, so light bounces on between unseen surfaces.
2. **Sky light** (done first, in 0.6.1: a sky map learned from the sky on screen; it only adds light)**:** escaping GI rays outdoors take the sky's colour (the game's sky or ambient term), weighted by sun/sky visibility.
3. **Also from the research (0.6.5):** a shadow terminator fix for lamp shadows on smooth-shaded curved objects (`bRTShadowTerminatorFix`). Still open: ray-length jitter for GI, both detail levels during swaps (issue 11), robust ray offsets.
4. **Checks:** interiors (no light leaks through walls from the cache), outdoors at noon and night, GPU ms.

### Planned features from research

DONE 2026-12-30: P7 sun shafts on by default, P93 light through skin, P95 cockpit refraction (0.115.5). BUILT, waiting
for a check: P39 install script.

DROPPED by the owner 2026-12-30: P20, P29, P41, P44, P47, P54 to P59, P70, P71, P99, P100 (see `OPEN ISSUES.txt`).

P98 Ray Reconstruction disocclusion mask, P97 ready-picked glow and sky samples for bounce rays, P99 one shared
camera-ray pass, P100 pixel lists for later bounces (all from Resident Evil Requiem path tracing, 2026-12-29; details in
`OPEN ISSUES.txt`). P98 tested in 0.114.0 (no visible effect) and dropped in 0.114.1; the others not started. With P100: a random early stop for weak bounce paths (inferred from Requiem).

P96 bloom on neon signs (owner, 2026-12-29): our own glow pass on bright, saturated points; not ray tracing. DONE 0.113.0, on at 0.4 since 0.113.1.
P95 glass refraction back in ship cockpits (2026-12-29): off while piloting since 0.110.13. DONE 0.115.5.

P8 update (2026-12-25): opacity micromaps work through NVAPI with inline rays (tested outside the game); next is
measuring what the alpha test costs now, to size the gain (benchmark row "alpha test off", 0.79.0, not run).

P81. A strength slider per effect in the menu (seen at Rabbit's Native Raytracing 2026-12-26; owner to decide).
P78. (DROPPED 2026-12-26) Ray Reconstruction mask against ghosting: no visible effect; see OPEN ISSUES.txt.
P79. Ray Reconstruction subsurface scattering guide for skin (same).
    FOUND 2026-12-26: the guide is luminance(colour after the skin blur - colour before it), (r + 2g + b) / 4, not a skin mask (Streamline RR guide). The game has that blur: SeparableSSS (PSO 11880, two full-screen draws). Needs the image from before and after it; not built.
    BEFORE BUILDING (2026-12-26, read from code and notes, not checked in game): the game's blur works on its direct diffuse (#6912/#6911), and with RT Lamps on the game's lamps are emptied from that; our lamp light is added at Composite, after the blur. So indoors the guide would be nearly empty, and skin under RT lamps gets no softening at all. Waiting for the owner.
    PLAN 2026-12-26 (owner: soften lamp skin; not built): put skin's lamp diffuse into the game's direct diffuse just before SeparableSSS. Details in docs/RT_FINDINGS.md "Skin blur and the direct light packing".
    DONE 0.91.0: on by default at 50% (fRTSkinSoftness); cost not measured yet. Run in game: works, faces a tad bright at 100%; 0.89.1 steps 100/85/70%. Owner to pick.
P80. (DROPPED 2026-12-26, owner) RR specular hit distance from the reflection rays instead of an extra mirror ray (same). MEASURED 0.88.0 (RTX 5080, Ultra, 3440x1440 DLSS Balanced): the guides pass takes 0.30 ms with its mirror ray and 0.08 without, so the ray costs 0.22 ms of a 27.5 ms frame (0.8%).
(Cyberpunk capture list closed 2026-12-26: P76 and P42 done; P8 and P77 not planned.)
P85. (DROPPED 2026-12-29, owner: at most 0.2-0.35 ms) Let rays say which moving shapes matter (found 2026-12-27 in a Cyberpunk recording: its hit shaders count, per
  flagged mesh, how often rays hit it; inferred: that steers which shapes get updated first). For us: count ray hits per
  character copy and spend the copy slots and updates on the ones rays actually reach. Measure what the copies cost and
  how many are never hit first. Not started.
    MEASURED 2026-12-27 (owner's Ultra benchmarks of 12-2x, RTX 5080): character skinning plus their ray structures cost
    0.6-0.65 ms in New Atlantis, the Lodge and (latest) the Seaweed Farm, 0.8-1.0 in Neon Core, 1.3 in the Astral
    Lounge (2.6-2.7 in older runs there). That is the ceiling; the share of copies no ray hits is not measured.
P83. Light hair under RT lamps the way the game does (found 2026-12-26 after the Cyberpunk face capture, which has its
  own hair data). Our lamp pass shades only skin (type 3) specially; hair (types 1 and 8, "likely hair" in RT_FINDINGS)
  gets the plain formula, while the game's lamp shader (PSO 11809) has its own branch. Read that branch first. Not started.
  READ 2026-12-27 (details in docs/RT_FINDINGS.md "Hair in the game's lamp shader"): the game lights hair by strand
  direction (a three-lobe hair model), ours does not. Needs the strand buffer and the hair material table bound.
  0.94.0 view confirmed in game. 0.95.0 (Ctrl+Alt+Numpad +, off by default): owner 2026-12-27 "looks much better". DONE 0.96.0: on by default (bRTHairLighting); no measurable cost (0.96.0 benchmark, lamps 3.20/3.24 ms on, 3.27/3.17 off).
P87. Darker shadows on clothes, suits and faces (owner, 2026-12-27). Bounce light on characters (P61) fills them, and
  kCharSelfGap (20 cm) keeps a body from shadowing itself close up. 0.99.0 (60% / 30% bounce light all over): BAD, skin
  went evenly dark (owner). 0.99.1: own shadows from about 5 cm; less bounce light on the side the body itself shades: no
  visible change (owner; the keys arrived). IN TEST 0.99.2 (Ctrl+Alt+Home, off by default): counts only lamps that reach
  the person, 80%, a view of where it acts and [chardark] numbers in the log. RESULT 2026-12-28: nothing seen (owner);
  the person looked at had no copy in the RT scene. IN TEST 0.99.3: close people get a copy first, faces and hair work
  without one, blue in the view = no copy. SEEN 2026-12-28 (owner's screenshot): red on the shaded lower body, neck and
  under the arms, grey on the lit shoulders; 51-72% darkened on average, 0-4% without a copy (10% in the last line).
  Owner 2026-12-28: "About right", 80% stays.
  DONE 0.100.0: both on by default (owner), bRTCharacterShadowSide and bRTCharacterCloseShadows. Cost: 0.18 ms (RTX 5080, Ultra, 3440x1440 Balanced).
P94. Glass and water split cleanly in the live comparison (found 2026-12-29, 0.108.0). DONE in 0.112.0, to be checked in game. Before: both sides kept the game's reflection there and the
  ray-traced side adds its own. Would need the game's glass and water drawn twice, once with its reflection hidden. Glass and water draws are made twice (SplitDraw).
P93. The game's light through skin under RT lamps (found 2026-12-29 while looking into grey faces). The game's lamp shader adds a red glow where skin turns
  away from a lamp and is partly shadowed: (0.667, 0.0133, 0.0033) x 4th G-buffer .w x 6 x (1 - sqrt(shadow)) x saturate(0.3 - N.L) x albedo.
  Our lamp pass leaves it out, so ears, noses and shadow edges lack that red. The 4th G-buffer is already bound for hair. Not started.
P92. Hair flicker (owner's video, 2026-12-28 23:33). (a) One-frame bright flash on top of the hair at 20 s: our hair lighting dropped out for
  that frame and the plain surface highlight showed. FIXED 0.105.1 (StrandReady, hairBare), owner: gone; the trigger is not known
  (no "[hair] frame" log line in that run). (b) At 35 s the hair smears and changes while the head turns fast; no one-frame flash there. Possibly
  Ray Reconstruction on moving hair; to compare with it off (Numpad 5) if the owner still sees it.
P91. Closer shadows from clothing on skin under RT lamps (owner's screenshot of a neck in a high collar, 2026-12-28). Collars, chins and gear shade
  skin only from about 7 cm (4 cm rule, 3 cm ray start), so a collar next to the neck does nothing. DONE 0.105.0: on by default (bRTClothingShadows),
  such parts count like hair does (P90, soft), and their shadows are darker (owner). Owner: necks look better. Cost to be measured. RISKS: eyelids, lips, the edge where skin parts meet, sleeves and gloves.
  ALSO FOUND: bounce light rays on people start 5 cm off the skin and ignore the person's own parts within 20 cm, and AO leaves skin
  out, so chins and collars never block bounce light on a neck. Where lamps are blocked, bRTCharacterShadowSide already takes
  up to 80% of it. If necks stay too bright with the test, that is next: probe a neck (Numpad .) for its lamp and bounce share.
P90. Hair shadows on the head and face under RT lamps (owner's request, 2026-12-28). DONE 0.103.0: on by default, soft (owner's pick), bRTHairShadows. Cost to be measured (short benchmark). Hair blocks as material family 3 or 2, never as a cutout; lamps only. Hair is already a part of
  its own in people's RT copies, and its gaps are tested (AlphaPasses). It shades the face only from about 4 cm away, because on a
  face pixel: the lamp ray starts 3 cm off the skin (originT in DlShade), hits in the first 3 cm are looked past (kLampCoverGap)
  and another part of the person blocks only past 4 cm (kCharPartGap). A fringe or hair by the cheek is closer than that.
  IDEA: on skin pixels (type 3) only, start about 0.5 cm off and let other parts block from under 1 cm; the face itself stays
  ignored as now. RISKS: eyebrows, eyelashes and beards may be parts of their own and would darken the skin under them (not known
  whether they can be told from hair); our copy has no facial movement and can lag, so shadows may crawl when people talk or turn;
  a dark scalp at the hairline. COST: one short extra ray per skin pixel (which part it is on), more steps per shadow ray; to be measured. Lamps only; sun shadows would be a separate step.
P89. Help players on DLAA or no upscaler at high resolutions (found 2026-12-28, RTX 5070 Ti log at 4K DLAA, 9 fps): a short
  on-screen tip when ray tracing is on, the render size is very large and the frame rate low ("DLSS Quality or Performance makes ray
  tracing much faster"). And the benchmark should skip Insane when Ultra ran under about 15 fps: that step reset this GPU.
  BUILT 0.101.0, both. The tip came up in game 2026-12-28; a 20-second banner line since 0.101.5 (ran 2026-12-28). Insane skip: not run yet.
  DLAA only: with no upscaler or another one the plugin doesn't know the render size.
P88. People close to the camera without a copy in the RT scene (found 2026-12-28, 0.99.2 log): no RT shadow, reflection or
  own shadow. Likely: anyone within 1.2 m counts as the player's own body, and in crowds a slot is only given up by someone
  1.5 x + 5 m away. Tried only inside the P87 test in 0.99.3 (0.5 m standing still; 1.25 x + 1 m); if good, for everyone.
  CONFIRMED 2026-12-28 (0.99.3 log): the player's own parts sat within 0.29 m of the camera (standing or walking, no
  running seen), the person 0.79-0.96 m away. With the test off that person counted as the player and had no copy; with
  it on, every part had one. Slot handovers 3-76 per 600 frames (0.99.2 run: 0-96). DONE 0.99.4: on for everyone (0.6 m, 1.2 m at a run),
  also for things people carry. CHECK in game: the own head or body in reflections or shadows, running and sitting.
P86 (dropped by the owner 2026-12-29) . Light cloth and leaves under RT lamps the way the game does (found 2026-12-27, the unread branches of its lamp
  shader; docs/RT_FINDINGS.md). Type 5 (likely cloth): wrapped diffuse; type 2 (leaves, also glass): light through from
  behind. Ours lights both like any surface. IN TEST 0.98.0 (Ctrl+Alt+Numpad +, off by default).
  The "clothes are not type 4" result above (0.97.0) is doubtful: that blue marker was faint. 0.98.0 marks every type.
  SEEN 2026-12-27 (type view): a spacesuit is none of types 1-5 and 8 (white), so the game's plain formula: nothing to
  gain on suits. Eyes are type 4, skin 3, hair and beard 1 or 8. Ordinary clothes and plants not seen yet.
P84. The same for eyes (type 4): the game uses a second normal, a darker rim and its own highlight. IN TEST 0.97.0 (also clothes).
  RESULT 2026-12-27: it ran (marker view: eyes green) but the owner saw no difference. Clothes were NOT marked, so
  the clothes seen are not type 4 (the AO pass comment saying so may be wrong). DROPPED in 0.97.1. Not started.
P82. (owner, 2026-12-26) Softer character shadows (on the ground too). DONE 0.91.0: on by default at 25 cm (fRTCharacterShadowSoftness). MEASURED 2026-12-26 (RTX 5080, Ultra, 3440x1440 DLSS Balanced, Neon Core): soft character shadows cost 0.35 ms (lamp pass 3.56-3.65 ms on, 3.20-3.27 off; frame 22.8 ms, about 1.5%). The skin path's cost is too small to see (frame times on and off overlap). Sun and contact shadows unchanged.
P77. Per-cell lamp reservoirs for hits (ReGIR; Cyberpunk capture 2026-12-25; see OPEN ISSUES.txt).
P76. (DONE 0.83.1, on by default. Sized 0.82.0: at most 2.0 ms indoors, 1.0 outdoors on an RTX 5080. First build 0.83.0, off by default; on a 5080 saves 1.8 ms in the lounge, 0.8 in New Atlantis.) Sparse bounce-cache update pass (Cyberpunk capture 2026-12-25; see OPEN ISSUES.txt). Also informs P8 (opacity
micromaps through NVAPI), P71 and P72.

Every feature found while researching goes in this list (owner, 2026-12-04), with the same P numbers as the
"PLANNED FEATURES" group in `OPEN ISSUES.txt`; keep both in step. Done items keep their entry here with the version.
Already done from earlier research: sky light (0.6.1), the bounce cache (0.6.3, 0.6.8), the lamp shadow terminator fix (0.6.5).

P65-P70. Replace what is still the game's (owner, 2026-12-24: "plan all the gaps"). Ordered by how visible each is likely
to be; the order is a judgement, not measured. No code yet.

P65. TERRAIN (planet surfaces). Size: large. Sun shadows built 0.65.0. The drawn near ground matches no instance record; the RT
scene holds only coarse 16 / 32 m landscape tiles (HISTORY 0.5.186), so sun shadows from hills and banks are approximate and
reflections can hit a tile above or below the real ground.
  a. Measure: probes on three planets (flat, hilly, water edge): distance between tile and drawn depth; and what the game's
     TerrainShadows pass still adds with RT on (drop it with a test key).
  b. Find the drawn ground's geometry. STARTED 2026-12-24: the game draws it from a heightfield (RT_FINDINGS "Terrain
     draws"); capture done and shaders read (RT_FINDINGS "Terrain geometry"): a 1024x1024 height clipmap with a plain world mapping.
     Step c BUILT 0.65.0 (one BLAS, five grids, sun rays only; first run 2026-12-24 fine, probe matches depth). Left: reflections, bounce, lamps; holes.
  c. If found: one BLAS per terrain block, built as blocks stream, replacing the tiles near the camera.
  d. If not: keep the tiles and fall back to the screen where a reflection hit on a tile disagrees with the depth.

P66. REFLECTION FALLBACKS. Size: medium. A reflection ray that hits nothing shows the game's probe; off-screen hits take
ambient from the probe (fReflectionProbeAmbient 2.5) and are floored / capped against it.
  a. A test view that colours each pixel by where its light came from, to see how much is the probe. BUILT 0.67.0 (Alt+Numpad 0).
  b. Misses outdoors: the sky map already learned for bounce light (0.6.1), probe only for directions never seen.
  c. Off-screen hits: the bounce cache where it has coverage, probe only where it has none.
  d. Keep the floor / cap until b and c are confirmed (they stop bright spots and dark circles).

P71-P73. AMD COST (research 2026-12-25; see OPEN ISSUES.txt): P71 TLAS build flag, P72 character BLAS refit (DONE 0.83.3, on by default), P73 shader tuning.

P74. AMD LAMP SHADOWS (2026-12-25; see OPEN ISSUES.txt): measure with rays removed, then fewer rays or half resolution.
P75. Lamp grid for ray hits: sort the lamps into a world grid once a frame, so a reflection or bounce hit reads only
  the lamps near it instead of walking the whole list (LocalLights). Same picture. First measure walk vs shadow rays.

P67. LAMPS ON SEE-THROUGH THINGS (glass, smoke, particles, holograms). Size: medium to large. The game lights these with its
own lamp list and shadows; only steam and fog are blocked by our rays.
  a. Confirm from a capture which passes read the lamp range buffer (RT_FINDINGS: unknown).
  b. Smoke and particles: the fog lamp-shadow method (dim by ray visibility) applied to their passes.
  c. Glass: same, at the pane's own depth (the glass pass already finds it).
  Replacing the game's forward shaders is the full version; not proposed yet.

P68. SUN ON GLASS AND WATER. Size: large, risky (0.6.96's attempt leaked video memory). Indoors the game still draws its sun
maps (bIndoorGameSunMaps=1) for see-through passes. Water outdoors already gets our own shadow ray on top of the game's water.
  a. Idea: fill the game's sun cascade maps from our rays instead of its draws, so every see-through pass reads RT shadows.
     Needs the cascade matrices and a way to write the depth maps; neither is checked.
  b. Fallback: per-pane and per-water-pixel sun rays applied after their passes.
  Includes the parked "water shadows slide with the crosshair" bug.

P69. BOUNCE FALLBACK. Size: small to medium. Bounce rays that escape take the game's ambient unless the learned sky is
brighter; hits with no cached light lean on it too. Builds on P21 (switch to zero the game's ambient).
  a. Compare with the switch on: interiors, shade outdoors, space.
  b. Outdoors use the learned sky alone once seen; indoors use the bounce cache, game ambient only with no coverage.
  Risk: much darker rooms; the owner has found dark areas a problem before.

P70. SMALL LEFTOVERS. Eyes and self-lit screens keep the game's indirect light; after loads the game's lighting shows until
ray tracing starts. Proposed: leave all three (deliberate, small on screen).

P64. Your own character in first-person reflections (owner, 2026-12-22): in first person the game animates only the headless first-person rig; the third-person body stands in a T-pose. Options: reflect the rig (no head), or pose the third-person body from the rig's bones (needs bone matching). Not started. 0.62.9 test: rig = arms and hands only, third-person body = T-pose without a head. Idea: hold its last third-person pose.

Status by P number: P1 screens and signs as lights = item 2 below, working (0.6.12, owner-confirmed); P2 ReSTIR GI = item 1, in test (0.6.13: temporal + spatial reservoir reuse, `bGIRestir`; 0.6.14: 16-frame GI history while on; 0.6.15: ray cap 16x instead of 4x while on; next: owner check, then tune);
P39 easier install (Nexus comment, 2026-12-18): optional script for the Streamline files; see OPEN ISSUES.txt.
P40 shared per-pixel object buffer, P41 sun pass identifies the pixel only after a hit, P42 fixed lamp ray budget (ReSTIR DI),
P43 repeatable picture test: all from the 2026-12-18 audit, see docs/AUDIT_2026-12-18.md.
P44 stutter-aware benchmark, P45 resume on observed readiness, P46 upload only live sign lights: from ChatGPT's audit,
see docs/AUDIT_2026-12-18_COMBINED.md.

New proposals from the [0.48.8 engineering review](Starlight-0.48.8-Engineering-Audit.md), 2026-12-18. All three are unimplemented.

- P44. Record raw frame times, p50/p95/p99, pass activity and sample counts, capture and RR guides. Compare against a matched plugin-disabled baseline. PARTLY DONE 0.49.0 (percentiles and frame count).
- P45. Log when the new scene generation, complete inputs, completed GPU build and real-time stability interval would permit RT to resume. Keep a timed fallback and bring RR back separately. LOG-ONLY STEP DONE 0.49.0.
- P46. Stage only the live prefix of sign lights. Preserve the group barrier. If selection still dominates, test conservative tile lists and verify brightness and small emitters. DONE 0.49.0 (first part: only live lights staged; tile lists not tried).

[Ray tracing research](Starlight-0.48.9-Ray-Tracing-Research.md), 2026-12-18. All experiments are outside the plugin. No in-game gains established.

- P47. Leaner lamp culling. (0.49.9: unused scores removed; the other tests are open.) Remove unused scores while both list limits are 512. Test direct tile writes, wave depth reductions and conservative depth masks separately. Compiled three scratch alternatives.
- P48. (0.49.11: done, about 4.5 ms saved on lamps at Ultra.) Use a smaller lamp shader for effective limits of four or two exact lights. Retain the full eight-slot fallback and the sampled shadow slot. Compiled smaller scratch variants.
- P49. (0.50.0: built.) Match lamp identity across frames. Reject ambiguous matches and handle reordered lights or changed power without reusing stale corrections. Proposed.
- P50. (Wider reuse tried in 0.50.0, removed in 0.50.1.) Guide lamp selection with tile history and fresh samples. Keep blocked-light correction separate from visible-light sampling (P42). Proposed.
- P51. (0.49.13: built, 4-candidate version; to be checked in game.) Sample glowing mesh triangles by area with the matching probability correction. Test solid-angle sampling for verified rectangular signs. Tested a synthetic panel.
- P52. (0.50.0: built.) Select GI neighbors by geometry compatibility from a larger pool at a fixed reuse budget. Check temporal correlation and thin edges. Proposed.
- P53. Compare the same light across frames to detect a local lighting change. Shorten affected history and test responsive cache entries (P28). Proposed.
- P54. (0.50.0: built.) Adapt the rough reflection update rate to reprojection, variance and hit stability. Preserve mirrors and force refresh on disocclusion (P11). Proposed.
- P55. Guide new bounce directions using successful paths and fresh cosine samples with correct mixture weights. Research for P30. Longer-term research.
- P56. Track surface correspondence across detail swaps and test a second sparse history layer behind moving occluders (P6 and P35). Longer-term research.
- P57. Measure pipeline library reuse for repeated launches on the same adapter and driver. Keep ordinary pipeline creation as fallback. Defer pending startup data.

[0.49.5 gameplay and compiler checks](Starlight-0.49.5-Ray-Tracing-Research.md), 2026-12-19. 0.49.7 starts RT immediately with a one-second fade. These diagnostic ideas are parked.

- P62. Skin in RT lamps (2026-12-21; highlights and F0 IN TEST 0.54.0, the rest not done): copy the game's type 3 path (two highlights, F0 0.028, colour deepening, red light through at shadow edges). P63 is the eye path. Details: RT_FINDINGS "Skin and eyes in the game's lamp shader".
- P63. Eyes in RT lamps (2026-12-21): the game's type 4 path uses a second normal from the 4th G-buffer (iris) and a limbal darkening term; not read in full.
- P61. Bounce light on characters (Nexus player, 2026-12-21; IN TEST 0.55.0 with 8 fixed rays instead): take it from the world bounce cache, which is stable where per-pixel rays were noisy on faces (why characters were left out in 0.5.15). Not tried.
- P60. Ray-traced ambient occlusion (owner question, 2026-12-20). Starlight has no AO pass of its own: the game's screen-space AO stays in its G-buffer, bounce light is occluded by real geometry, and leaves keep baked AO (vegAo). An RTAO pass would trace a few short rays per pixel (0.5 to 2 m) over the hemisphere, denoise it with the reflection/GI history or Ray Reconstruction guides, and either replace or multiply the game's AO term (t2.x of the G-buffer, see docs/RT_FINDINGS.md). Needs an on/off switch, a strength setting and a benchmark step; check the cost first, since bounce lighting already gives much of the same look. Research 2026-12-21: the game's Composite shader multiplies indirect diffuse (ours included) by min(baked AO, sampled occlusion x k + 0.1), most likely its GTAO; direct lamp, sun and specular light get none of the sampled part. 0.56.0: switches for the first four made no visible difference. 0.57.0: the AO pass is built (in test). Before an AO pass, A/B what fills dark areas in our lighting: ReSTIR GI visibility ray starting 0.1 m + 2% of distance out, the wide GI resolve blur, unoccluded ambient (fGIBounce) at GI hits, one shadowed lamp at GI hits (g_llShadowCap=1), unshadowed lamps past the strongest 4. Then, if still flat, short-range contact AO only (about 0.5 m).
- P58. Isolate lamp capture with a dev-only bypass before any GPU work or descriptor edit. Pair markers around the dispatch and barrier. Trace self-sourced views and slot reuse. Deferred until the menu hang is revisited.
- P59. Trace RR evaluations, viewport generations, tags and command-list submission before release. Defer frees only if an outstanding evaluation is confirmed. Deferred until the menu hang is revisited.


P3 cache quality = item 3, in test (0.6.38: coverage blend, age fade, outlier rejection, faster reaction); P4 GI ray-length jitter (checked 0.6.38: not needed, rays reach 100 m), P5 robust ray offsets (Wachter and Binder 2019, "A Fast and Robust
Method for Avoiding Self-Intersection"), P6 both detail levels during swaps = the 0.6.5 leftovers in 0.7.0 item 3 above;
P7 lit fog = item 4; P8 opacity micromaps and SER = item 5; P9 / P31 glass refraction = item 6; P30 path tracing = item 7.
P37 helmet visor reflections and refraction (owner, 2026-12-13): 0.41.0-0.41.2 failed, the last crashed on launch.
P36 RT in the inventory and character menus (owner, 2026-12-13): the character preview there is not ray traced.
P38 a separate "log everything, read by an AI" diagnostic mod (owner, 2026-12-17): see OPEN ISSUES.txt. Reuse the soak monitor's sampling, place tracking and report writer, minus the Starlight parts. Do after the beta settles; check Nexus and the SFSE plugin list first.
P35 screen memory, DONE for water 0.39.0 (2026-12-13): off-screen spots keep the look they had on screen.
P34 layered materials at ray hits (2026-12-13): hits read only the first layer of a material.
P33 normal maps on off-screen metal in reflections (2026-12-13): patterned metal goes flat when off screen.
P32 thin laser-beam reflections (2026-12-10): beams are left out of ray tracing since 0.24.15 because our copy was metres thick.
P17 settings in OSF Settings (2026-12-08): its JSON schema + C++ API would replace our `.esm` gameplay options; 1.2.0 has no picture field and its menu loads no images, so screenshot previews need the author (ozooma10, github.com/ozooma10/osf-settings). Owner decided (2026-12-08) to wait for pictures before moving. 1.3.0 added them (`preview`, .dds): page built in 0.6.125, in test. To do: a run for better preview pictures (see OPEN ISSUES P17).
P16 better logs for beta reports (2026-12-07): PC and driver, overlays and plugins, position with each probe, session summary, no user name in paths. In test (0.6.68).

Details, ranked by fit with what Starlight already has (written 2026-12-04, during 0.6.8 testing):

1. **ReSTIR GI (reuse of bounce-light samples).** Ouyang et al. 2021. Each GI cell keeps a reservoir of its best ray hit (position, normal, light) and reuses last frame's and its neighbours', as the 0.6.0 lamp reservoirs do. Less noise, and small bright things (screens, lamp panels) light a room evenly instead of in rare spikes, so the 4x-exposure clamp from 0.4.6 can loosen. Builds on the 0.5.287/0.5.289 reservoir and reprojection code.
2. **Screens and neon signs as real lights (north star item 2).** Add the instances with a learned glow (0.5.109/0.5.145) or material emission to the lamp sampler as area lights, with one sampled shadow ray (RTXDI handles mesh lights this way). Neon would get coloured, shadowed light from its signs; today it only comes through GI rays that happen to hit them. **Started in 0.6.11** (`bScreenLights`): GI rays find glowing instances, a per-frame list keeps the brightest 256, the lamp pass samples one with RIS and one shadow ray; GI subtracts their light so it isn't counted twice. Next: in-game check, then flipbook screens and reflections.
3. **Cache quality (SHaRC practice).** Jitter the lookup position by up to half a cell (hides the cube grid), cap accumulation lower where the light changes, and drop entries whose neighbours disagree strongly (hash collisions). Small; do it if 0.6.8 shows blocks, leaks or breathing.
4. **Fog and smoke lit by RT lamps** (lamps done 0.6.114; sun shafts built 0.110.0, off by default, not yet run in game). The game's volumetric fog is shadowed by its own shadow maps, not by our RT shadows, so light shafts can disagree with RT shadows. Needs the game's froxel volume found first. Post-beta.
5. **Speed: opacity micromaps and shader execution reordering.** Up to 2.3x / 2x in Microsoft's best cases; alpha-tested foliage would gain most. Both need Agility SDK 1.619 / Shader Model 6.9, but the game ships D3D12Core 1.608 and its exe pins that version. NVAPI's own micromap API might work on RTX 40/50 regardless; unverified. SER only applies to raygen shaders, not our inline RayQuery compute passes.
6. **Glass refraction (P31).** A slab shift (0.6.137-0.6.142), shelved, on again by default since 0.32.0 (ini only).
   Findings: `docs/future/GLASS_REFRACTION.md`.
7. **Path tracing (P30, owner 2026-12-10).** a) Real 2-3 bounce paths for bounce-light rays that land off screen (chosen
   first; being built). b) One path-traced mode replacing GI, RT lamps and reflections. c) A photo-mode path tracer that
   accumulates many bounces while standing still.

**Research follow-up (2026-12-05, 0.6.47):**

- Status 0.6.97: P14, P10, P11 in test; P12 has a timing switch; P13 and P5 advised against (see OPEN ISSUES).
- **P21. Turn the game's remaining light off** (owner 2026-12-09). In test 0.6.99: Ctrl+Numpad * (game ambient in GI),
  Ctrl+Numpad / (game fill lamps). 0.6.101: fill lamps default = spot (and fire) lamps stay; ambient switch still undecided.
- **P10. Roughness-dependent reflection ray range.** First performance prototype. Keep the existing range for mirrors and reduce it smoothly on rough surfaces in `TraceGlossy`, which currently sends every ray to `MaxDistance`. Start with an A/B switch and the existing smoothed probe fallback. Check distant reflected objects, brightness transitions, and reflections GPU time at a fixed view. [Ray Tracing in Control, §46.2.1](https://developer.download.nvidia.com/ray-tracing-gems/rtg2-chapter46-preprint.pdf#page=5).
- **P11. Adaptive reflection ray density.** Use the existing rotating 2x2 trace grid as the starting point. Keep polished surfaces and newly revealed pixels full-rate; try lower ray density on stable rough patches. Add variance-guided promotion only after the fixed-rate version is clean. Check depth and normal boundaries, camera motion, and both Ray Reconstruction modes. [AMD FidelityFX SSSR tile classification](https://gpuopen.com/manuals/fidelityfx_sdk/techniques/stochastic-screen-space-reflections/).
- **P12. Clustered lamp lists for secondary hits.** `LocalLights` still walks up to 512 records per hit, even where shadow rays are capped. Profile loop cost first; if warranted, build a conservative 3D light list reusable by reflections and GI with a full-list fallback on overflow or outside the grid. Validate in a lamp-heavy interior, including off-screen hits. [Ray Tracing in Control, §46.1.4](https://developer.download.nvidia.com/ray-tracing-gems/rtg2-chapter46-preprint.pdf#page=4).
- **P18. Foliage shadows from lamps the game leaves unshadowed** (owner, 2026-12-08, spaceport planter ferns). The lamp
  pass traces shadows only for lamps the game shadows (0.5.38: fill lamps sit inside or behind geometry and darkened whole
  rooms). The ferns' wall spots (flags 0x6a210011 / 0x6a21001f) are such fill lamps, so plants under them cast no lamp
  shadow, while a plant under a game-shadowed spot (0x6a31002d) does. Idea: for the strongest unshadowed lamp at a pixel,
  trace an alpha-tested ray against vegetation (family 3) only, never opaque geometry. Done (0.6.73, owner confirmed the ferns); 0.6.74 then shadows every lamp. Measure PERF
  RT lamps.
- **P19. Glow light range and strength settings** (2026-12-08, competitor post "New Atlantis with Raytracing WIP 04",
  r/starfieldmods: emissive lighting with on/off, strength 0-16, range 6-200 m). Ours (P1 screen lights, GI emission,
  `fScreenGlowBoost`, `fEmissiveScale`) has no range control. Add `fScreenLightRange` (how far the emitter list's
  shadowed light reaches) and one user-facing strength, both in the P17 menu.
  **0.6.85:** range done without a setting (owner's call): it follows the quality level, Ultra 200 m, others 60 m.
- **P20. Comparison shots** (same post): Jemison Mercantile kiosk, Terrabrew Coffee, the lounge with the orange sofa and
  lit table. Take RT on/off shots at those spots; the strongest effect in theirs is coloured spill from big neon signs
  onto the wall next to them, and mirror-like polished floors. Fix what ours lacks.
  0.6.88: near signs always take part in the per-pixel emitter pick (steadier, more visible spill); shots still wanted.
- **P15. Flickering firelight** (owner idea, 2026-12-06). Vary a fire lamp's intensity (and slightly its shadow position)
  over time in the lamp pass and secondary hits. Done (0.6.61, owner confirmed): intensity only, lamps with no blue.
  0.6.91: braziers (8.8% blue) now count as fire (test: blue <= 10% of red); deeper, quicker flicker; fires out of step.
- **P14. Glowing window panels light the room** (2026-12-06, greenhouse probes). Family 13 panes are mask 0x20, which no
  GI ray hits, so backlit panels add no bounce light. Learn each pane's brightness from the screen and add it to GI rays
  that cross it. Not started; first compare with RT off.
- **P13. Spatiotemporal blue-noise sampling.** Compare a 2D blue-noise sequence to the current per-pixel hash plus R2 step on glossy reflections at the same ray budget. Measure visible grain and motion crawl. Start with one pass so gains or regressions can be attributed. [Wolfe et al., Spatiotemporal Blue Noise Masks](https://research.nvidia.com/publication/2022-07_spatiotemporal-blue-noise-masks).

**P5 implementation reference:** NVIDIA's [DXR self-intersection guide](https://developer.nvidia.com/blog/solving-self-intersection-artifacts-in-directx-raytracing/) derives the offset from triangle and transform error. Start with secondary rays spawned from known RT triangle hits. A floating-point offset alone cannot reconcile the game's drawn depth with a different RT detail mesh.


Beta options (owner, 2026-12-07, done in 0.6.67): Ultra only (other quality levels later), Reflection Amount starts at
Maximum, soak monitor on so testers can send data, no overlay for users.

### Research pass, 2026-12-09 (P22-P29)

Already matching published advice, so not listed: compile-time ray flags, stop at first hit for shadow rays, fast-trace
static BLAS and fast-build character BLAS, packed normal/roughness and specular hit distance with camera matrices and
colour-before-transparency for Ray Reconstruction. ReSTIR PT Enhanced's paired spatial reuse is worth a look only if our
ReSTIR GI spatial pass ever costs much. The MegaLights slides were not read (file too large to fetch).

P22 leaf mip level (ray cones; tried, slower, removed 0.6.119), P23 opacity micromaps by NVAPI, P24 BLAS compaction (done, 0.25.0 / 0.25.1), P25 16x8 groups (tried, slower, removed 0.25.7), P26 specular motion
vectors, P27 build costs, P28 SHaRC ideas, P29 AMD denoiser (checked 2026-12-10: FSR Ray Regeneration 1.2.1, RX 9000+, needs separate diffuse and
specular signals, so it goes inside our passes; details in OPEN ISSUES). 0.6.145 did the general AMD readiness fixes. Details in OPEN ISSUES.txt.

Sources:
- https://developer.nvidia.com/blog/best-practices-for-using-nvidia-rtx-ray-tracing-updated/
- https://developer.nvidia.com/blog/rtx-best-practices/
- https://developer.nvidia.com/blog/tips-acceleration-structure-compaction
- https://jcgt.org/published/0010/01/01/paper.pdf (ray cones)
- https://github.com/NVIDIA-RTX/OMM and https://docs.nvidia.com/nvapi/
- https://github.com/NVIDIA-RTX/Streamline/blob/main/docs/ProgrammingGuideDLSS_RR.md
- https://github.com/nvpro-samples/vk_denoise_dlssrr
- https://github.com/NVIDIA-RTX/SHARC/blob/main/docs/Integration.md
- https://research.nvidia.com/labs/rtr/publication/lin2026restirptenhanced/
- https://gpuopen.com/amd-fsr-rayregeneration/

## Next public update (2026-12-26)

The beta is on Nexus (0.64.2). Before the next upload: a play session on the final build (0.87.3's size filter has not
run), the owner's version number, commit and push (with the new source files listed in HANDOFF), upload
`build/release/Starlight Ray Tracing.zip` and the post.

The two sections below are the record of the first release.

## Beta release checklist (DATE SET 2026-12-15: Nexus, Friday 2026-12-18, early evening)

**Schedule (owner, 2026-12-15): FEATURE FREEZE Wednesday 2026-12-16** (fixes, Nexus text, release zip, benchmark numbers only after that).
Wed: owner's benchmark on the final build (+ a run at a pond for water). Thu: owner's one-hour soak on the final build; I read the
log and soak report, crash fixes only. Fri: final in-game check, no code changes, upload in the early evening. The Nexus page links to
GitHub (still at 0.6.63): pushing the source is the owner's call.

The target of the night of 2026-12-11 was dropped by the owner on 2026-12-10, with its feature freeze.
1. Release zip: new tools script (no developer keys but F8, no soak monitor, quiet log, no overlay, preview textures).
2. Nexus text: Insane, Water Reflections, glass refraction, OSF Settings (optional), known issues, new fps numbers.
3. Owner: one-hour soak on the final build (loads, tram, interiors, a fight, map, photo mode) and check the 0.32.x untested
   changes (water, water setting, refraction); anything bad that can't be fixed quickly is switched off by default.
4. Owner: benchmark on the final build for the page's numbers; before / after screenshots.
5. Source for the released version on GitHub (GPL-3.0), only when the owner says to push. Owner uploads to Nexus.

## Beta release on Nexus (decided 2026-11-24; version left open on 2026-12-05: it ships when the owner says)

Why: another modder is posting RT screenshots, so the first working release becomes the reference. Ship a clearly labelled beta, not a dev build. The beta version is no longer fixed (was 0.8.0): the owner decides when (2026-12-05). Owner, 2026-12-03: "Let's make 0.8.0 the BETA release and work on any other big additions we can implement": 0.6.0 and 0.7.0 are big additions first (see "Before the beta" below).

1. **Open fixes.** Done (0.5.82).
2. **Frame Generation menu hang.** Fixed (0.5.86). See "Frame Generation hangs" below for later sightings.
3. **Soak test.** 0.5.205 adds the soak monitor and `tools/soak_report.py` for it (routine in docs/TESTING.md). One hour with everything on (Ultra): Neon, New Atlantis, outdoors, several save/loads, fast travel, menus and photo mode. Pass means no crash, hang or flicker, and a steady VRAM line. The first run (0.5.99) found the blockers below.
4. **Presets and defaults.** 0.5.92/0.5.94: the Gameplay Options menu has Ray Tracing On/Off plus Quality (Low to Ultra); F8 switches everything. Debug keys go in an "advanced" section of the guide. Fold the tuned values into the defaults.
5. **Performance numbers.** GPU ms per effect (PERF lines) and FPS per preset, in Neon and outdoors, for the Nexus page.
   - Neon, 3440x1440, DLSS Quality:

     | Setting | FG | Rendered frame |
     |---|---|---|
     | Ultra | off | 19-24 ms |
     | Ultra | on | 24-27 ms |
     | High | off | 16-19 ms |
     | Medium | off | 15-18 ms |
     | RT effects off | — | ~10 ms |

   - Medium saves almost nothing over High: make it cheaper or drop it.
   - Outdoors is still to do.
   - Recommend DLSS Quality, not DLAA.
6. **Packaging.**
   - Contents: Starlight.dll, Starlight.ini, Starlight.esm, the script, and a readme.
   - **Set `[Soak] bSoakMonitor=0` in the shipped ini** (it is on in `dist/` for the soak run).
   - Streamline 2.14.16 requirement. Check what NVIDIA's licences allow us to bundle: Streamline is MIT, but `nvngx_*` has its own terms.
   - MO2/Vortex guide, including the Root Builder pitfall: mixed Streamline versions crash at start-up.
7. **Nexus page.** "Experimental beta" label, features, before/after shots, known issues, how to report (log path, F8 to compare), GPL-3.0 with a link to the source.
8. **Release.** Tag the beta version on GitHub, only when the user says to push, then upload to Nexus.

## Beta blockers from the 2026-11-25 soak test (0.5.99)

Ultra, DLSS Quality, mostly FG on. Neon, then Jemison / MAST.

| # | Issue | State |
|---|---|---|
| 1 | Big slowdown: the RT scene went from 65k to 275k objects on the Neon walkways, and VRAM reached 97% in Jemison | 0.5.100-0.5.102 cut the scene size and added a VRAM guard. Short runs hold 25-31 ms; **the current build still needs a full one-hour soak** |
| 2 | RT takes seconds to appear after a load | Good enough for the beta (0.5.103-0.5.106: fade-in, the game's shadows kept until then) |
| 3 | High too noisy | Fixed (0.5.107) |
| 4 | NPC hair very shiny | Fixed (0.5.108). Later: real values from the material table |
| 5 | Video screens should cast light and show in reflections | Parked (glow memory 0.5.109-0.5.118). Family 7 flipbook screens still fail; needs the family 7 material table |
| 6 | NPC shadows jumping around | Improved through 0.5.246 (copy stability, LOD hold and contact fixes); confirm in the next long run |
| 7 | Mannequin has no reflection | Fixed (0.5.120) |
| 8 | Random long shadows on the Neon walkways | Likely fixed (0.5.121: invisible glowing cards); confirm in the current regression run |
| 9 | Distant building shadows in Jemison are wrong | Open (see the LOD notes in RT_FINDINGS) |
| 10 | Random shadows on the floor in MAST | Open. Next time: F8 to compare, then probe |
| 11 | Tram very bright at night in Jemison | Open: F8 fixes it, so RT causes it. Waiting on a per-effect toggle test |
| 12 | Photo mode blurry and laggy | Open |

## Open issues outside the blocker list

- **Sun shadows on the wall panel shifted with the camera (RT08).** The 0.5.179 clean-profile run found the lattice lines steady after the depth-start and shell-rule fixes; keep it in regression coverage because the original bug was intermittent.
- **Untested in game:**
  - 0.5.152: plant and dimpled-panel reflections;
  - 0.5.154: atrium tree glow;
  - the Neon family 12 screen glow.
- **Shadow pops when the model detail changes.** 0.5.244 holds the traced mesh until a replacement is stable for 30 frames. Confirm the half-second handover in game; minor outdoor pop bursts remain open.
- **Glass cubemap regression (0.5.260-0.5.265).** The glass no longer blinks after expiring reused descriptor-slot protection and removing session-long water exceptions. Recheck visible water for black frames or flicker before closing the regression.
- **RT water reflections (prototype since 0.5.236, left on, parked 2026-12-01).** Owner on 0.5.240: still hardly noticeable; water further out seems to reflect, up close not. Owner (0.5.240): if water reflections work, that's a B bump. Next steps when resumed: probe (Numpad .) at close water to see the crosshair ring's WATER stage; check the depth test up close; sample the game's wave normals (Water pass graphics root 3 +29, 1024x1024x5 R8G8_SNORM) instead of the procedural ripples; glass in front of water; water when thin glass is off.

### Frame Generation hangs

- Fixed in 0.5.86: options are now kept per viewport, and RR runs only where they are valid.
- Later sightings:
  - 0.5.104: entering an interior. 0.5.105 holds RR during loads.
  - 0.5.122/0.5.123: after menus. Both followed a TLAS buffer growth. 0.5.124 allocates 262144 instances up front.
  - 0.5.123 added DRED labels on every plugin dispatch, so a hang report names our pass if it was ours.
- Watch for it in the soak test.

### Parked: thin-glass flicker under smoke in the Neon walkway (0.3.10)

- Numpad 4 removes it.
- Already tried: fallback margins (0.3.8-0.3.10).
- Ideas: switch off the untagged-window fallback, or fade the glass reflection by OIT coverage instead of a hard threshold.

## North star: the look of Cyberpunk 2077 with path tracing (set 2026-11-20)

Neon is the reference scene. Still missing, by visual impact:

1. **Every light shadowed (ReSTIR DI).** Done as a hybrid in 0.6.0 (strongest lamps traced, the rest sampled with reuse). Open: the cost, see "P42: cheaper lamp shadows by leaning on reuse".
2. **Emissive surfaces as direct light sources.** Put emissive triangles in the light list that item 1 samples. This needs the family 7 material decoded.
3. **Multi-bounce GI with a world-space radiance cache** (a SHaRC-style hash grid).
4. **Sky light and sky visibility** for GI rays that escape.
5. **One combined path tracer feeding Ray Reconstruction raw**, instead of separate passes with their own filters.
6. **Characters:** facial morphs, hair, and more than about 25 at once.
7. **Transparents and fog lit by RT lights:** smoke, holograms, volumetric fog.
8. **Performance:** shader execution reordering, lower-resolution tracing with RR upscaling, per-pass budgets per preset.

Order: finish the beta, including a performance pass. Then items 1, 2, 3 and 5; each is a multi-session project.

## Per-effect settings (user decision 2026-11-25; done as On/Off in 0.6.42)

0.6.42: each effect has an On/Off switch (owner 2026-12-05: "just on and off", no per-effect quality). The rest of this section was the original plan.

Gameplay Options gets on/off plus a quality level for each effect: reflections, thin-glass reflections, GI, RT lamps, sun shadows and Ray Reconstruction. The master Ray Tracing On/Off (same as F8) stays on top. Everything applies live and is saved with the game.

To build it:

- give each effect its own preset table in `ApplyQuality` (today GI, lamps, characters and scene range all follow the reflection level);
- add one GPOF and one global per effect in `tools/make_options_esm.py`, synced by `SFRT_OptionsQuest`;
- have the plugin poll each global;
- use new form ids so saved values never mismatch.

## Cross-cutting rules

- **Fail safe:** if anything expected is missing (pass, table, root signature), skip the effect and leave the game's look in place.
- **Version pinning:** RVAs are for 1.16.244, behind a runtime version check. Move to Address Library IDs where CommonLibSF has them.
- **Shaders:** HLSL, compiled with DXC by `tools/build_shaders.ps1` and embedded in the DLL as headers.
- **After adding a root parameter:** grep the log for "pipeline unavailable". A count mismatch silently disables a pass, as happened to sun shadows in 0.5.134-0.5.135.

## History (phases as first planned)

| Phase | Goal | Done in |
|---|---|---|
| 0 | Foundation: D3D12 hooks, frame map, BLAS/TLAS from engine geometry, debug ray view | 0.1.9-0.1.34 |
| 1 | RT sun shadows | 0.2.0 |
| 2 | RT reflections (R1-R5), glass (G1-G3) | 0.2.24-0.2.56 |
| 3 | RT GI (own per-pixel pass; Bethesda's probe compute is an empty stub in retail) | 0.3.0 |
| 4 | RT lamps | 0.4.0 |
| 5 | DLSS Ray Reconstruction | 0.5.5 |

The full history is in [CHANGELOG.md](../CHANGELOG.md).

2026-12-09 (0.6.109): P6 measured, not built (swap holds already cover it). P7 started: fog lamp pass found, log-only hook.
