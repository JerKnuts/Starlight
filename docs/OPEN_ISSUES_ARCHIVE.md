OPEN ISSUES ARCHIVE

Entries taken out of OPEN ISSUES.txt on 2026-12-30, word for word, grouped by why. "History" entries belong to a
problem that is still open (load hangs, menu hangs, slowdowns).

## Done

```
- COCKPIT WINDOW REFRACTION looked cracked (owner, 2026-12-29): off while piloting since 0.110.13, detected since 0.111.1 (canopy clean, owner). Getting it back is P95.
```

```
- HELMET LIGHTS TOO DIM (owner, 2026-12-29). Raised 10% -> 30% in 0.110.2. Face lights up with Ctrl+Alt+Insert (owner), so the visor was shadowing it: left out of the RT scene in 0.110.4: still dark (owner). 0.110.5: step 3 (helmet and collar shadows) lights it. 0.110.6 took those off skin and hair: no help (step 3 had doubled the light). 0.110.7 test A (old light route) looks good; made normal in 0.110.8 with brighter helmet lights. Bare faces and eyes look right (owner). Soft skin light is off until the RT1 cause is found.
```

```
9. GPU hangs in the grate room (0.5.230/0.5.231, one froze the whole PC). Likely fixed in 0.5.232
   (grate check capped); no repeat seen since, but not proven.
```

```
- 0.43.14: boxy flicker on water = the glint cap read neighbouring pixels while other threads wrote them (race); now no neighbour reads. OPEN: parts of the held gun show as dark shapes in the water (the water sun ray / reflection hits the weapon); not looked into.
```

```
- 0.43.13 (FIX IN TEST, owner tests Numpad 3/0/4): the circle is the water glint cap (RtReflectDebug.hlsl "0.37.28"), not the sun pass; fade instead of a hard 45-degree cut, second-darkest neighbour.
```

```
26. Per-effect settings in Gameplay Options: On/Off for each effect done in 0.6.42 (owner: on and off only, no
    per-effect quality). Needs an in-game check.
```

```
P83. Light hair under RT lamps the way the game does (found 2026-12-26 after the Cyberpunk face capture, which has its
  own hair data). Our lamp pass shades only skin (type 3) specially; hair (types 1 and 8, "likely hair" in RT_FINDINGS)
  gets the plain formula, while the game's lamp shader (PSO 11809) has its own branch. Read that branch first. Not started.
  READ 2026-12-27 (details in docs/RT_FINDINGS.md "Hair in the game's lamp shader"): the game lights hair by strand
  direction (a three-lobe hair model), ours does not. Needs the strand buffer and the hair material table bound.
  0.94.0 view confirmed in game. 0.95.0 (Ctrl+Alt+Numpad +, off by default): owner 2026-12-27 "looks much better". DONE 0.96.0: on by default (bRTHairLighting); no measurable cost (0.96.0 benchmark, lamps 3.20/3.24 ms on, 3.27/3.17 off).
```

```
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
```

```
P96. Bloom on neon signs (owner asked 2026-12-29: "more bloomy"). Not ray tracing: a glow pass of our own on the HDR picture, taking
  bright, saturated points so tubes glow and white panels mostly don't; strength setting, off by default. DONE 0.113.0 (seen working, owner); on at 0.4 since 0.113.1.
```

```
P91. Closer shadows from clothing on skin under RT lamps (owner's screenshot of a neck in a high collar, 2026-12-28). Collars, chins and gear shade
  skin only from about 7 cm (4 cm rule, 3 cm ray start), so a collar next to the neck does nothing. DONE 0.105.0: on by default (bRTClothingShadows),
  such parts count like hair does (P90, soft), and their shadows are darker (owner). Owner: necks look better. Cost to be measured. RISKS: eyelids, lips, the edge where skin parts meet, sleeves and gloves.
  ALSO FOUND: bounce light rays on people start 5 cm off the skin and ignore the person's own parts within 20 cm, and AO leaves skin
  out, so chins and collars never block bounce light on a neck. Where lamps are blocked, bRTCharacterShadowSide already takes
  up to 80% of it. If necks stay too bright with the test, that is next: probe a neck (Numpad .) for its lamp and bounce share.
```

```
P90. Hair shadows on the head and face under RT lamps (owner's request, 2026-12-28). DONE 0.103.0: on by default, soft (owner's pick), bRTHairShadows. Cost to be measured (short benchmark). Hair blocks as material family 3 or 2, never as a cutout; lamps only. Hair is already a part of
  its own in people's RT copies, and its gaps are tested (AlphaPasses). It shades the face only from about 4 cm away, because on a
  face pixel: the lamp ray starts 3 cm off the skin (originT in DlShade), hits in the first 3 cm are looked past (kLampCoverGap)
  and another part of the person blocks only past 4 cm (kCharPartGap). A fringe or hair by the cheek is closer than that.
  IDEA: on skin pixels (type 3) only, start about 0.5 cm off and let other parts block from under 1 cm; the face itself stays
  ignored as now. RISKS: eyebrows, eyelashes and beards may be parts of their own and would darken the skin under them (not known
  whether they can be told from hair); our copy has no facial movement and can lag, so shadows may crawl when people talk or turn;
  a dark scalp at the hairline. COST: one short extra ray per skin pixel (which part it is on), more steps per shadow ray; to be measured. Lamps only; sun shadows would be a separate step.
```

```
P82. (owner, 2026-12-26) Softer character shadows (on the ground too). DONE 0.91.0: on by default at 25 cm (fRTCharacterShadowSoftness). MEASURED 2026-12-26 (RTX 5080, Ultra, 3440x1440 DLSS Balanced, Neon Core): soft character shadows cost 0.35 ms (lamp pass 3.56-3.65 ms on, 3.20-3.27 off; frame 22.8 ms, about 1.5%). The skin path's cost is too small to see (frame times on and off overlap). Sun and contact shadows unchanged.
```

```
P76. RESULT (RTX 5080, 0.82.0, 2026-12-26 16:56 lounge / 16:59 New Atlantis): bounce pass 4.48 -> 2.44 ms indoors,
  3.65 -> 2.48 ms outdoors with hits unlit; RT total -2.0 / -1.0 ms; fps 33.2 -> 35.5 and 33.5 -> 34.6. That is the ceiling;
  a real cache pass gets less and may blur bounce light. Lamp shadow rays at hits cost only 0.2 ms (indoors; the outdoor
  row was spoiled by a stall). 2 / 3 bounces: +3.1 / +5.7 ms indoors, +1.9 / +3.5 outdoors. Own sparse pass to fill the bounce cache (Cyberpunk capture 2026-12-25): about 1 pixel in 25 traces a full path into
  the cache, then the main passes read it (looks like NVIDIA SHaRC). Ours learns inside GiTrace. Not started.
  Same capture, for older items: P8 micromaps run there through NVAPI without a newer D3D12 (unchecked with our inline
  rays); P72: it refits ~150 moving meshes a frame and rebuilds ~40; P71: its 36k-instance TLAS keeps PREFER_FAST_TRACE.

```

```
P72. Refit character shadow copies: DONE, on by default (every 8) since 0.83.3. See RECENTLY CLOSED.
```

```
P75. Lamp grid for ray hits: sort the lamps into a world grid once a frame, so a reflection or bounce hit reads only
  the lamps near it instead of walking the whole list (LocalLights). Same picture. Measured 0.75.0 (RTX 5080, 22:13): reflections 2.70 ms, 2.69 without lamp shadows, 2.09 without lamp light,
  so shadows ~0.01 and the lamps themselves ~0.6 (upper bound: a grid keeps the maths for nearby lamps). Bounce 2.60 -> 1.88.
  BUILT 0.76.0 (bLampGrid=1). RUN 2026-12-25 22:30 (RTX 5080, Astral Lounge, 73 lamps, 6.7 per cell): NO GAIN.
  Reflections 3.37-3.39 ms with it, 3.24 without; bounce 4.45-4.57 with, 4.18 without. The walk was already cheap;
  the cost is the maths for the lamps in reach. OFF by default since 0.76.1.
  Same run: "character copy problems 8" in the session summary (was 1 outdoors); 35 "frame(s) without RT lighting"
  totals and 20 "no BLAS/TLAS work" lines during the benchmark (not looked into).
  Copy problems looked into (soak 22.27.36): 5 collapsed + 1 exploded logged, all 20-22 m away, one line each. 4 had a
  bind-pose size of 0.0 m (the source mesh data itself was a point); the exploded one was left out by the guard. Effect:
  that character missing from shadows and reflections briefly. Cause of the empty source not found. 0.46.0 had 135 here.
  0.76.2: keeps the last pose when the source reads empty. RUN 22:45 (Astral Lounge): 0 copy problems, but no
  "empty source" line either, so it did not happen this time and the fix is untested. Watch for both.
  LAMP PASS SPLIT (0.78.0, 23:35, Astral Lounge, lamps ms): all 5.81, no shadow rays 2.62, no screen light 4.17,
  neither 1.85. Shadow rays are the biggest part (next saving). Same run: 104 character copy problems (one line:
  instance 13050, mesh 2279, collapsed to 0.28 m after taking a slot); LOOK INTO.
  LAMP BEAM CULL (0.77.0): RUN 23:02 (RTX 5080, Astral Lounge): lamps 5.81-5.90 ms against 6.43 with it off (about
  0.55 ms), 60-69% of in-reach lamps left out, pictures look the same (crowd moves). Stays on.
  Same run: 2 collapsed characters at 8 m in one frame, NOT the empty-source case (bind pose 0.3 and 1.6 m); no
  "empty source" line, so the 0.76.2 fix is still untested.
  Same run: lamp grid on again no gain (reflections 3.48 vs 3.40, bounce 5.07 vs 4.88).
```

```
P61. Bounce light on characters (Nexus player, 2026-12-21; IN TEST 0.55.0 with 8 fixed rays instead: looks alright, slight ghosting on face and suit, which the owner traced to the reflections pass): take it from the world bounce cache, which is stable where per-pixel rays were noisy on faces. Not tried.
```

```
P60. Ray-traced ambient occlusion (owner question, 2026-12-20). Starlight has no AO pass of its own: the game's screen-space AO stays in its G-buffer, bounce light is occluded by real geometry, and leaves keep baked AO (vegAo). An RTAO pass would trace a few short rays per pixel (0.5 to 2 m) over the hemisphere, denoise it with the reflection/GI history or Ray Reconstruction guides, and either replace or multiply the game's AO term (t2.x of the G-buffer, see docs/RT_FINDINGS.md). Needs an on/off switch, a strength setting and a benchmark step; check the cost first, since bounce lighting already gives much of the same look. Research 2026-12-21: the game's Composite shader multiplies indirect diffuse (ours included) by min(baked AO, sampled occlusion x k + 0.1), most likely its GTAO; direct lamp, sun and specular light get none of the sampled part. 0.56.0: switches for the first four made no visible difference. 0.57.0: the AO pass is built (in test). Before an AO pass, A/B what fills dark areas in our lighting: ReSTIR GI visibility ray starting 0.1 m + 2% of distance out, the wide GI resolve blur, unoccluded ambient (fGIBounce) at GI hits, one shadowed lamp at GI hits (g_llShadowCap=1), unshadowed lamps past the strongest 4. Then, if still flat, short-range contact AO only (about 0.5 m).
```

```
P52. (0.50.0: built.) Select GI neighbors by geometry compatibility from a larger pool at a fixed reuse budget. Check temporal correlation and thin edges. Proposed.
```

```
P51. (0.49.13: built, 4-candidate version; a full per-mesh area table would also fix close range.) Sample glowing mesh triangles by area with the matching probability correction. Test solid-angle sampling for verified rectangular signs. Tested a synthetic panel.
```

```
P49. (0.50.0: built.) Match lamp identity across frames. Reject ambiguous matches and handle reordered lights or changed power without reusing stale corrections. Proposed.
```

```
P48. (0.49.11: done, about 4.5 ms saved on lamps at Ultra.) Use a smaller lamp shader for effective limits of four or two exact lights. Retain the full eight-slot fallback and the sampled shadow slot. Compiled smaller scratch variants.
```

```
P46. Stage only active sign lights per group. Test conservative tile lists if selection still dominates (2026-12-18). DONE 0.49.0 (first part: only live lights staged; tile lists not tried).
```

```
P43. A repeatable picture test: fixed saves, benchmark shots, compared with the last version (audit 2026-12-18). TOOL DONE 0.49.0: tools/compare_pictures.py.
```

```
P1. Screens and glowing signs as lights: WORKS (0.6.12, owner: visible in a few places, looks good). Later:
    tweak brightness, video (flipbook) screens, and their light in reflections.
```

```
P2. ReSTIR GI (IN TEST, 0.6.13-0.6.14; bGIRestir, Ctrl+Numpad 1): bounce light reuses its best samples from
    last frame and neighbours. 0.6.13: runs cleanly but no visible difference (the 48-frame history hid it).
    0.6.14: history 16 frames while on, so GI reacts ~3x faster. 0.6.15: bright small sources bounce more
    (cap 16x instead of 4x, fGIRestirMaxBright). Check: reaction speed, noise when still, more bounce from
    screens and sunlit patches, no flicker spots or drifting blobs (if so, try fGIRestirMaxBright=8).
```

```
P3. Bounce cache quality: IN TEST (0.6.38): stored and fill light blended instead of switched, cells fade
    out instead of vanishing, cells 6x off their neighbours ignored, faster reaction to big changes. The
    0.6.33 4-cell blend already hides the grid, so no jittered lookups.
```

```
P9. BACK ON (0.32.1, owner; thin pane with the edge warp, ini only, iGlassRefraction=1). See P31. 0.32.2: thin 3 -> 10 cm (owner: looks good). 0.32.4: signs bend through glass but not their own face. 0.32.5: water behind a window bends too. Waiting: owner.
```

```
P11. IN TEST (0.6.97, Numpad +; fixed half rate on rough surfaces). Adaptive reflection ray density (research 2026-12-05): use fewer rays on stable rough surfaces, keep
     polished surfaces and newly revealed pixels full-rate. Test with Ray Reconstruction on and off.
```

```
P21. IN TEST (0.6.99). Turn the game's remaining light off (owner 2026-12-09): Ctrl+Numpad * = its ambient fill in
    bounce light, Ctrl+Numpad / = its fill lamps (0.6.100: all on / spot lamps stay / all off, since
    real fixtures are flagged as fill too). 0.6.101: "spot lamps stay" was the default; 0.6.130: all on again (owner), since visible lamps went dark. Glass, water, smoke and fog
    are still lit by the game.
```

```
P19. Glow light range and strength as settings (2026-12-08, from the "Rabbit's Real Lights" RT WIP 04 post on
    r/starfieldmods): it advertises emissive lighting with on/off, strength 0-16 and range 6-200 m. We have the
    light itself (P1, bScreenLights, fScreenGlowBoost, fEmissiveScale) but no range setting and no menu entry. Idea:
    a range setting and a clearer strength scale, then put both in the P17 menu.
    0.6.85: range done, as part of the quality level, not a setting (owner): Ultra 200 m, other levels 60 m.
    Strength left as is (fScreenGlowBoost in the ini).
```

```
P18. Plants cast shadows from every lamp (owner 2026-12-08, ferns in the spaceport planters): RT lamps only shadow the
    lamps the game shadows; the ferns' wall lamps are unshadowed fill lights. Idea: leaf and fern shadows only, for the
    strongest such lamp per pixel. DONE (0.6.73, owner confirmed); 0.6.74 shadows every lamp (Ctrl+Numpad 2 off).
```

```
P17. Settings menu in OSF Settings (owner, 2026-12-08), with screenshots showing what each setting does. OSF
    Settings 1.2.0 can host the settings but cannot show pictures. Owner asks its author (ozooma10) for that, and
    decided 2026-12-08 to wait for pictures before moving the settings.
    IN TEST (0.6.125): OSF Settings 1.3.0 shows pictures; Starlight has its page.
    TO DO (owner, 2026-12-10): a run to take better preview pictures. Needed: Sun Shadows (steady sunlight) and
    Reflection Amount Less / Medium / Maximum (none yet); clearer Bounce Lighting, Ray Reconstruction and Glass pairs.
    Preview shot run built (0.6.127, Alt+Numpad 7). New pictures in 0.6.128. Sun Shadows added in 0.6.129.
    RT Lamps redone in the Lodge (0.6.132). DONE: BC7 pictures from several places (0.6.133-0.6.136).
```

```
P16. Better logs for beta reports (2026-12-07): PC and driver at the top, other injected overlays and SFSE
    plugins, player position and cell with every probe, a one-line session summary, user name removed from paths.
    In test (0.6.68).
```

```
P15. Fireplaces and fires flicker (owner idea 2026-12-06; the game itself holds them steady): vary the fire
    lamp's light over time in the lamp pass, so lighting, shadows and reflections move. Needs a probe by a fire to
    tell fire lamps from other warm lamps. DONE (0.6.61, owner confirmed).
    Reopened 2026-12-09 (owner, braziers by The Keep: "should flicker more often and more noticeably"): their lamps
    have 8.8% blue and failed the 2% fire test. 0.6.91: 10% test, +-85% three-layer flicker, fires out of step.
    CONFIRMED (owner, 0.6.91: "fire looks good").
```

```
P24. DONE (0.25.0 / 0.25.1, owner confirmed). Compact the static BLASes. NVIDIA reports up to about half the memory, no change in frame rate.
```

```
P27. Measure character BLAS cost (rebuilt each frame); if large, refit with a periodic rebuild. Also TLAS build is
     about 2.7 ms in Neon, over NVIDIA's 2 ms budget for all build work: look at instance culling.
```

```
P28. Bounce cache ideas from NVIDIA SHaRC: fill it from a sparse set of rays, and only use it when the ray is longer
     than a cache cell. Ideas only unless its licence allows more.
```

```
- First start after a shader change: the RT pipelines took 55 s to build (0.6.87), so GI, lamps, reflections and
  glass were off for the first ~30 s in game. Once per update; later starts use the cache.
  0.6.88: compiled in parallel: no gain, the lamp shader alone takes 56 s (all others < 0.5 s); the note fired on the
  main menu, unseen. IN TEST (0.6.89): every other RT effect starts at once, the lamps follow when compiled; the
  note shows only in game. Cause found: the lamp loop unrolled 9x (138 inline ray traces). IN TEST (0.6.90): a real
  loop; measured 64.6 s -> 3.5 s cold. CONFIRMED (0.6.90 log): 3.0 s in game, lamps 2-6 ms as before.
```

```
- Nexus page draft: "NEXUS DESCRIPTION.txt". Push to GitHub before the page links to the source.
```

```
- Decide whether to bundle the Streamline/DLSS files; check NVIDIA's terms (Streamline is MIT; nvngx_* differs).
```

```
31. Outdoor performance numbers for the Nexus page.
```

```
35. Tester feedback: the RTX 5090 tester build (zip in build/tester) is waiting to go out / come back.
```

```
- Still view, New Atlantis, same run: the sun shadow mask blinks at screen (0.66, 0.39), on the striped mural of the UC
  Security building, about 42 m away (soak POP / FLICKER, 93 events there). LOOKED INTO 2026-12-26: it repeats every 23
  frames (77 of 102 gaps exactly 23, the rest add up to multiples), which is the DLSS jitter cycle here
  (8 x (3440/1992)^2 = 23.9), with no scene change. Probe: sun ray BLOCKED 0.13 m from the surface by the same mesh the
  camera sees (record 30974, mesh 9356, 86 tris). Guess, not proven: the jitter moves the ray's start across that limit.
  The watcher reads the mask before DLSS. NOT VISIBLE: the owner looked at it in game (2026-12-26), "looks steady". No
  change made. The watcher will go on reporting it; reopen only if someone sees it.
```

```
- LOW SUN SHADOWS LOOK DOTTED (owner screenshot, 2026-12-24, 0.64.7: "nobody would want to use low"). FIX IN TEST 0.64.8: Low and
  Medium use 4 sun rays (was 1 and 2), as High. Check fence / beam shadows on both and the frame rate on Low.
  Still choppy (owner). FIX IN TEST 0.64.9: Low to High trace every pixel (was 1 per 2x2), 2 rays. Benchmark needed.
  Owner on 0.64.9: "shadows are better". Still open: the benchmark for the frame-rate cost (now together with the terrain cost).
```

```
- (0.64.2: works, RT back in 0.5-2.5 s on 11 loads, no load hang; the game closed fine) Near-first mesh building after loads. Test: about 15 loads; log lines '[load] near first'. If one hangs, repeat with
  bRtNearFirst=0. Watch for far shadows or reflections filling in late.
```

```
- SPLOTCHY BOUNCE LIGHT ON LOW AND MEDIUM, owner on 0.57.6: "better. good for now" (Medium 2 rays; 0.57.5 smoothing was not enough; cost measured 2026-12-22, Neon Core: Medium about 7% slower than 0.48.2, bounce 3.0 -> 4.5 ms with character bounce included; owner keeps 2 rays; Low still 1 ray). High and up fine (owner). Dots behind people gone in 0.57.4.
```

```
- AO ON CLOTHES AND HAIR, IN TEST 0.57.2: check eyes close up, collars and cuffs, hair, moving NPCs.
- RT AMBIENT OCCLUSION (P60), owner 0.57.0: looks good, a bit stronger wanted (0.57.1: 1.3). 0.77-0.84 ms GPU. Still watch rings, grain, trails. The 0.56.0 dark spot
  switches made no visible difference (owner) and are removed.
```

```
- CHARACTERS LOOK WORSE WITH RT ON, EYES NEARLY BLACK (BLACK EYES FIX IN TEST 0.53.9: Bounce Lighting off fixed it, resolve now keeps the game value on characters; RT Lamps dimming: fix in test 0.53.10. Still no skin subsurface in RT lamps. 0.53.10 shots: eyes are fine and RT Lamps on is close to off (a little darker in the eye sockets, redder eyelids). Also check the blown-out, orange, glossy face in the owner screenshot of 2026-12-21 (settings not recorded). owner screenshots 2026-12-21, third person, indoors): eyes black with no catchlight in many scenes; the face and suit look harsher and cooler than RT off. Cause not found. Suspects from the code: RT Lamps replaces the game lamp light on skin and eyes with a plain model; with reflections on, lamp highlights are faded on mirror-smooth surfaces (0.6.57, would remove eye catchlights); RT reflections on the eyeball; our morph-less face copy shadowing the eyes. Owner close-ups: with RT Lamps off the eyes and skin look close to RT off; with lamps on (reflections or bounce off) the eye whites are dimmer and the skin redder and shinier, but not black. Everything on at that angle: eyes dim but not black, so the black eyes depend on pose or lighting. Probe outdoors with black eyes (21:01:46, New Atlantis Military Wing; G-buffer type 4, albedo near black, AO 0.024, may be lid or lash and not the eyeball): the pixel was already black before the lamp pass and the lamps added nothing. RT off shows white eyes. Next: with eyes black, turn off Glass Reflections, then Reflections, then Sun Shadows, one at a time (the eye may sample the probe cubes we blank).
```

```
- THIRD-PERSON CHARACTER LOOKS FLAT WITH RT ON (Nexus 2026-12-21). Read from the code, not yet reproduced. (1) FIXED 0.53.8 (owner saw the shadow in game, 2026-12-21; third person and photo mode drop the two lamp rules; robot shooting in third person still to check). Lamp shadows on the character vanish: a character blocks no lamp that is within 1.5 m of them (kCharOwnLightGap, 0.5.277) or within 2 m of the camera (kCharCamLampDist, 0.5.278), and never blocks within 0.2 m of the pixel (kCharSelfGap), so lamps placed close by cast no character shadow and fine self-shadows are lost. Both lamp rules were added for first-person shooting flicker; they are now limited to first person. (2) No bounce light on characters: by design since 0.5.15 (they keep the game's own indirect light, ray noise showed as dots on faces). See P61.
```

```
- OVERLAND UPDATE (0.50.2): later run with 0.50.3 worked, both mods together, deformation visible; earlier failure unexplained, watch for it.
- OVERLAND UPDATE (0.50.2, earlier): RT now works with it, but its snow/ground deformation is invisible while Starlight is loaded (also with F8 off); vehicle physics fine. 0.50.3 adds [audit] vtable logging to find out why.
- OVERLAND (Starfield Offroad) conflict, reported on Nexus: RT did not start because its plugin hooks D3D12CreateDevice first. Fixed in 0.50.2 (chains on top); needs a run with Overland to confirm. Also reported (Nexus, 2026-12-20; view not yet known: first person, third person or photo mode): lights do not shadow the player character; player not lit by bounce light. Known by design in first person: the player's rig is tagged hit group 1 (BuildInstances.hlsl, 0.2.67) and sun, lamp, reflection, GI and glass rays all skip it (0.4.4, 0.5.49: our copy is not animated in first person, so it gave a T-pose shadow); the arms are drawn at depth 0.99..1, which the shading passes treat as "first-person pixels, kept" (RtReflectDebug.hlsl WorldDepth), so their world position is not reliable for lamp shadows or bounce light. Third person: the body is in the scene like any NPC, so the report would be a bug there. To do: ask which view; then probe a lamp and a bounce ray on the player in each view. Key rebinding requested (a Nexus player): ini key settings exist, add in-menu rebinding.
```

```
- Research recheck 2026-12-19. R1 still appears in the installed 0.49.7 RR guide. R2 and R3 reproduced offline on the
  unchanged shader. See docs/Starlight-0.49.5-Ray-Tracing-Research.md for the current evidence and timing limits.
- Research, 2026-12-18 (docs/Starlight-0.48.9-Ray-Tracing-Research.md). Unfixed in 0.48.9. No attribution to the load hangs.
  R1. RrGuides at RtReflectDebug.hlsl 6846 combines mutually exclusive FORCE_OPAQUE and CULL_NON_OPAQUE flags. The installed blob uses 0x281. The opaque-only 0x280 candidate passed pipeline creation.
  R2. GiRestirSpatial at 5413 multiplies a contribution weight by the reciprocal of the forward solid-angle ratio. Independent geometry check in the report. Validate the isolated change against a fresh-ray reference.
  R3. The sign geometry cap loses energy for uneven triangles in a controlled panel test. Measure real meshes before changing the sampler (P51).
```

```
- CAVE PUDDLE REFLECTS A "BUILDING" (0.41.5): water hits large (~28 m) see-through objects, material 2979/1370,
  some learned "drawn solid" (mask 0x03). Nothing real there (owner). 0.41.7: IN TEST.
  STILL THERE in 0.42.0 (Subsurface Garage): water ray hits real modular walls ~25 m off (records 90365/92257,
  material 603; 85758, material 81), so whatever should block it is missing or see-through in RT (masks 0x02:
  materials 1755, 3019, 287). Cause: the ceiling counted as glass (4-layer rock). 0.42.1: owner "Building's gone".
  Watch: mist or haze showing as solid; windows unchanged.
```

```
- VIDEO MEMORY GREW WITH PLAY TIME (starlight.dll 1.5 -> 3.9 GB, 38 loads). Two leaks fixed in 0.41.10: CONFIRMED in a 16 min run
  (stays 1.6-2.3 GB).
```

```
- BIG LAG (0.35.1: FIX IN TEST): one 32-55 m object the game does not draw, traced as a solid shell near the camera, made every ray pass 50-100x slower (22.30.56: record 29767, 535 -> 14 ms when out). F8 off/on does not clear it, only RT off. Phantom detector now covers big rigid objects. Owner has a spot that reproduces it quickly: retest there.
- BIG LAG: 0.35.1/0.35.2 CONFIRMED by the owner (run 22.46.08, 16 min, 0 slow stretches, RT max 49.6 ms, 36 big objects taken out by the detector in 70 events). Watch for big real objects losing shadows ("ray mask 0x01 -> 0x10" over 27 m).
```

```
- 0.27.0-0.27.1: Insane selectable in the menus, with 3 real bounces. Check it can be picked, how slow it is and
  that nothing crashes (driver timeout risk with the lone slow frames). No preview picture for it yet.
- 0.26.4: Ultra bounce light with 2 rays instead of 3 (~2 ms saved): kept, owner couldn't notice.
```

```
- 0.24.14: flickering shadows on rocks (Abbas Seaweed Farm). Owner: better.
- 0.24.15: turret laser as a wide pale band on water: CONFIRMED gone (owner).
```

```
- 0.6.133: preview pictures from several places with labels (OSF Settings 1.3.0 re-release). Check the place bar and
  Split View in the enlarged picture, and whether the mouse now works there. Testers need the re-released 1.3.0.
  0.6.134: pictures up to 1920x1080. 0.6.135: BC7 shows and looks much better (owner).
  0.6.136: 1280x720 to halve the size; owner: sharp enough (done).
- 0.6.130: all of the game's fill lamps are lit again (the Lodge sitting-area lamps went dark with the old default).
  The Lodge sitting area is confirmed lit (preview run 11.00.04; RT Lamps pictures redone in 0.6.132; owner: looks fine).
  Check: rooms now too flat or bright; frame rate in lamp-heavy places (re-run the benchmark: the settings
  page's fps numbers were measured with the fill lamps left out).
- Checked (2026-12-10): the 09.22.12 soak log's ~1100 light-change detections (0.6.125, Low and Medium). No visible pop
  in its 73 pictures; the larger differences are the camera or characters moving. 835 of the 871 camera-still events
  are a single tile of 1296, so the recorder is over-sensitive. Pictures are small stills: shimmer in motion not judged.
- OSF Settings page with preview pictures (F10): pictures show (confirmed); changes apply in game (confirmed). Mouse cannot
  click in the enlarged preview (OSF Settings' bug, owner to report). Every setting has pictures since 0.6.129. Add OSF Settings to the Nexus description once 1.3.0
  is public.
```

```
- Every placed lamp casts shadows (0.6.74/0.6.75): kept on; Ctrl+Numpad 2 compares.
```

## Dropped

```
P78. DROPPED 2026-12-26 (owner). Ray Reconstruction masks to cut ghosting: the bias-current-colour mask had no visible
  effect even on every pixel (0.86.0); a responsivity-mask test was built (0.87.0) and removed unrun (0.87.1).
```

```
P80. (DROPPED 2026-12-26, owner: at most 0.22 ms to gain) Take RR's specular hit distance from the reflection rays we already trace, instead of a second mirror ray in the
  guides pass (about 0.5 ms for that whole pass).
    MEASURED 0.88.0 (RTX 5080, Ultra, 3440x1440 DLSS Balanced): the guides pass takes 0.30 ms with its mirror ray and 0.08 without, so the ray costs 0.22 ms of a 27.5 ms frame (0.8%).
```

```
P85. (DROPPED 2026-12-29, owner) Let rays say which moving shapes matter (found 2026-12-27 in a Cyberpunk recording: its hit shaders count, per
  flagged mesh, how often rays hit it; inferred: that steers which shapes get updated first). For us: count ray hits per
  character copy and spend the copy slots and updates on the ones rays actually reach. Measure what the copies cost and
  how many are never hit first. Count built 0.113.2. MEASURED 2026-12-29 (owner, crowd, up to 300 nearby, 48 slots full): rays reached 48-95% of the copies in a
  frame, about 28% never (13 of 48), so skipping them would save at most about 0.2-0.35 ms of the 0.6-1.3. DROPPED (owner, 2026-12-29); counting code removed in 0.113.3.
    MEASURED 2026-12-27 (owner's Ultra benchmarks of 12-2x, RTX 5080): character skinning plus their ray structures cost
    0.6-0.65 ms in New Atlantis, the Lodge and (latest) the Seaweed Farm, 0.8-1.0 in Neon Core, 1.3 in the Astral
    Lounge (2.6-2.7 in older runs there). That is the ceiling; the share of copies no ray hits is not measured.
```

```
P86. DROPPED 2026-12-29 (owner: skip it; test key removed in 0.110.15). Light cloth and leaves under RT lamps the way the game does (found 2026-12-27, the unread branches of its lamp
  shader; docs/RT_FINDINGS.md). Type 5 (likely cloth): wrapped diffuse; type 2 (leaves, also glass): light through from
  behind. Ours lights both like any surface. IN TEST 0.98.0 (Ctrl+Alt+Numpad +, off by default).
  The "clothes are not type 4" result above (0.97.0) is doubtful: that blue marker was faint. 0.98.0 marks every type.
  SEEN 2026-12-27 (type view): a spacesuit is none of types 1-5 and 8 (white), so the game's plain formula: nothing to
  gain on suits. Eyes are type 4, skin 3, hair and beard 1 or 8. Ordinary clothes and plants not seen yet.
```

```
P84. The same for eyes (type 4): the game uses a second normal, a darker rim and its own highlight. The same model
  covers clothes. IN TEST 0.97.0 (Ctrl+Alt+Numpad +, off by default).
  RESULT 2026-12-27: it ran (marker view: eyes green) but the owner saw no difference. Clothes were NOT marked, so
  the clothes seen are not type 4 (the AO pass comment saying so may be wrong). DROPPED in 0.97.1.
```

```
P63. Eyes in RT lamps (2026-12-21): the game's type 4 path uses a second normal from the 4th G-buffer (iris) and a limbal darkening term; not read in full.
```

```
P50. (0.50.0: wider reuse tried; removed in 0.50.1, cost with no visible gain.) Guide lamp selection with tile history and fresh samples. Keep blocked-light correction separate from visible-light sampling (P42). Proposed.
```

```
P42. Fixed lamp ray budget: sample all lamps with reservoirs (ReSTIR DI), a step toward P30b (audit 2026-12-18).
    Cyberpunk capture 2026-12-25: its path tracer does this (RTXDI, one reservoir a pixel). FIRST STEP DONE 0.84.1: High
    and Ultra trace 2 exact rays, not 3 / 4 (0.5 ms indoors, 0.3 outdoors at Ultra, RTX 5080; owner: no difference).
    Sampling with reuse has been in since 0.6.0 for the lamps outside the strongest few. Not started: relying on it
    for all of them. Plan 2026-12-26 in docs/PLAN.md "P42: cheaper lamp shadows by leaning on reuse".
    MEASURED 2026-12-27: of 3.63 ms at Ultra, the grate and character ray is 0.82, the second soft ray 0.30, the second
    top lamp 0.28. The grate and character ray is the next target.
    Neon Core: that ray only for lamps over 10% / 20% saved about 0 / 0.1 ms. Astral Lounge (6.33 ms lamp
    step): 0.1 / 0.2 ms. DROPPED 0.93.3; P42 is closed unless a new idea turns up.
```

```
P4. GI ray-length jitter: CHECKED (0.6.38), not needed: bounce rays reach 100 m, no visible ring.
```

```
P5. NOT ADVISED (0.6.97: our nudges cover the gap between the drawn mesh and the RT copy, not rounding error;
    precise offsets would bring the LOD rings back). Robust ray start offsets (instead of fixed nudges): fewer self-shadow specks and light leaks at contacts.
```

```
P13. NOT ADVISED (0.6.97: needs a noise texture the root signature has no room for, and structured noise made a dot
     grid under Ray Reconstruction in 0.6.31). Spatiotemporal blue-noise sampling (research 2026-12-05): A/B against hash + R2 on glossy reflections
     at the same ray count; check grain while still and crawl while moving.
```

```
P22. TRIED AND REMOVED (0.6.117-0.6.119): distance-aware mips for leaf and fence alpha tests were ~5% slower and the
     owner saw no gain.
```

```
P25. TRIED AND REMOVED (0.25.6-0.25.7): bounce light trace was 1-3% slower. Was: 16x8 thread groups for the ray passes (NVIDIA's suggestion; we use 8x8). Keep only if PERF drops.
```

## Records (measurements and log readings)

```
- Read in the log, 0.113.3 (owner, 2026-12-29 23:47-23:54, Neon, memory blocks on): three clean starts and loads, no hang. Waits of 2.4 and
  2.2 s as loading screens began; right after one load the guard hid a batch of people's parts with garbage positions (working as meant);
  five small one-to-three-frame shadow blinks near the screen's edges at 23:53.
- Seen in the log, 0.113.0 (2026-12-29): the character guard left three moving objects 11.5 m away out of RT for a moment (meshes 9075, 7325,
  10112: jumped / over bind-pose size). Nothing reported on screen; watch for a shadow blinking.
```

```
- FROM THE 2026-12-24 RUNS (0.64.4, 00:46 and 00:58), no device removed, no [E] lines: (1) FIXED 0.64.5 (not run): soak log: the closing line "frames again
  after 34 / 39 / 18 s" is still tagged FREEZE after a menu or alt-tab (0.64.3's MENU tag covers only the "no game frames" lines). (2) One 409 ms frame at 01:03:41 standing outdoors, plugin CPU 4 ms, no builds; cause unknown.
  (3) After the 01:02 load about 30 frames of 50-64 ms as GPU ray time rose 16 -> 45 ms (bounce 19, reflections 14) at
  (840, -792): a heavy spot or settling, not told apart. (4) Many pops and flickers (00:58: 1,688 / 227 in 9 min; 00:46:
  6,834 / 1,148 with 36 toggles); top named change in the 00:58 run: family 12 material 38 ray mask to water (30). Not traced.
```

```
- REFLECTION COST (0.70.0): every level traces a ray per pixel. Half rate is now an option and two benchmark
  steps. RTX 5080: reflections 3.05 -> 1.16 ms, +3 fps Ultra, +4 Low. Judge noise and the AMD saving (AMD has no Ray Reconstruction). Owner: make it cheaper, don't switch effects off.
```

```
- FROM THE ASTRAL LOUNGE BENCHMARK, 0.62.0 (2026-12-22): (1) FIXED 0.62.1: the benchmark's RT ms and CSV left out RT AO. (2) The slow-frame guard switched Bounce Lighting off at 21:54:30, 11 s after DLSS was switched off (menu or settings change, not proven): likely counted a paused game. (3) Video memory ~7.0 GB vs ~4.8 GB at the same spot on 0.48.2, also with RT off; higher in the 0.49.8+ runs elsewhere too; cause unknown. Neon Core run on 0.62.1 (22:11, same session, later): 4.98 GB, same as 0.46.2, so not a permanent rise; leftover from the native-res run just before is a guess. (4) One [AO] line read 101.5% hits (21:59:21, right after the buffers were made).
```

```
- 0.55.0 RUN LOG (2026-12-21 21:30-21:35): 21-24 fps in the heaviest spot (reflections 7.7 ms, lamps 6.5, bounce 6.0, glass 3.5 on an RTX 5080); session totals 17 shadow pops, 1 flicker, 2555 light jumps, 157 hitches across several loads. Not yet traced to a cause.
```

```
- SHADER COMPILER: pinned to DXC 1.8.2502.8 in 0.48.11 (Windows SDK has 1.9). Water ripple speed fixed in 0.48.12.
```

```
- NORMAL SPEED (21.35.05, outside slowdowns): 34 fps median (29.5 ms), RT 17 ms: lamps 4.8, GI 4.0, reflections 3.5,
  glass 2.0, TLAS 1.6; about 97k instances. Pops 15,500 and flickers 2,300 per hour, light jumps 25,700 in 26 min.
```

```
- Confirmed (0.6.144 tester build, run 17.22, FG on): hands-off benchmark never moved, info.txt complete, no user name.
  RT off 83 fps; Low 53, Medium 43, High 40, Ultra 35, Insane 22 (rendered). Medium and High are close.
- Benchmark 2026-12-10 16.52 (0.6.142, by the windows; RTX 5080, 3440x1440 DLSS Quality, FG off):
  glass refraction 0.05 ms (noise) so it stays; 2 real bounces +4.1 ms bounce (33.6 -> 29.9 fps), 3 bounces +7.8 ms
  (27.0 fps). Camera moved from step 45 on: the level steps compare with each other only (Low 56, Medium 47, High 42,
  Ultra 37, Insane 23 fps).
- 0.6.142: real extra light bounces (P30a; Alt+Numpad 5: 1 / 2 / 3). Check what changes in indirectly lit rooms, noise,
  frame rate (benchmark).
- 0.6.142: tester zip out to a few people (F11 = benchmark). Wanted back: logs and benchmark results from other PCs.
```

## Superseded or out of date

```
0c. With Alt+Numpad 2 (RT flashlight off) the flashlight blinks in and out (owner, 0.5.284). Debug key only.
```

```
P40. One per-pixel object buffer per frame, shared by sun, reflections, GI and lamps instead of each casting camera rays (audit 2026-12-18).
```

```
P12. MEASURING (0.6.97, Numpad - timing switch). Clustered lamps for secondary hits (research 2026-12-05): profile the per-hit light-list walk first,
     then try a conservative 3D light grid with a fallback for overflow and hits beyond the grid.
```

```
P23. Opacity micromaps through NVAPI (see P8). NVAPI 520+ has them without a newer D3D12; not confirmed that they work
     with our inline ray queries. Start with a small experiment. Large work, possibly the largest gain in foliage.
```

```
P31. Glass refraction, another try (owner didn't like the look; off, iGlassRefraction in the ini). Findings in
     docs/future/GLASS_REFRACTION.md. Ideas: uneven or rippled glass, or only thick doors and curved glass.
```

```
- Insane quality cost (0.6.87 run, 2026-12-09, New Atlantis, 3440x1440 DLSS Quality, RTX 5080): GI 21.6-22.8 ms
  (Ultra 4.5 ms), RT lamps 6.6, reflections 5.4-6.0, TLAS 2.2-2.9 (Ultra 1.6); frame 31-42 ms rendered (24-32 fps,
  about double shown with Frame Generation). VRAM rose to 11.6 of 14.5 GB (80%; at 90% the scene range shrinks).
  The 256 character slots are still full (760-1246 characters within 100 m); the copy guard left out up to 5849
  exploded copy-frames and banned 26 copies after the second load (hidden, not drawn). Options if it is too slow:
  GI 3 rays at full resolution (~-25% GI), or characters within 60 m. Owner: Insane looked better; keeping it.
```

```
26b. New Atlantis plaza (0.6.37 run): 23 fps with RT vs 56 with F8 off. RT passes ~26 ms: sun shadows 5.8,
    bounce light 6.9, lamps 5.3, reflections 4.9 (300+ people around). IN TEST (0.6.40, part 1): sun shadows
    send 2 rays first and only shadow edges get all 8; reflections from rough surfaces skip lamp shadow rays.
    Part 1 measured: sun shadows 5.8 -> ~2 ms, plaza frame 43 -> 37-42 ms. IN TEST (0.6.41, part 2): bounce
    light checks only the strongest lamp at its hits, and Ultra uses 3 bounce rays per block instead of 4.
    Lamps (4-6 ms) are next if needed.
```

```
27. RT costs about 9-22 ms of GPU time per frame (GI and reflections largest). Options when needed:
    fewer GI rays or lamp shadow rays at Ultra.
```

```
- 0.6.117 ran without errors; 0.6.119 only removes the leaf experiment. GitHub is at 0.6.63.
```

```
- 0.50.1 MEASURED (Neon, one launch): Ultra lamps 8.3..8.6 ms (0.50.0: 9.3..9.7; 0.49.13: 7.7..8.0), fps 21. Low/Medium mostly
  back too. High stayed at 9.5 (0.49.13: 8.3), unexplained. Bounce 9.3..9.4. P50 stays out. Second launch: High 9.2 ms, so High is about 1 ms above 0.49.13 (8.3, one launch); suspects R3's four triangle reads or P49.
- 0.50.0 BENCHMARKED (2026-12-19, Neon, same spot as 0.49.13): all five test switches reached their shaders. No step shows a
  visible difference in stills. P54 saves about 0.3 ms of reflections (near noise). Lamp pass 8.0 -> 9.3..9.7 ms and bounce
  9.1 -> 10.0 ms against the 0.49.13 run; fps 20.5 -> 19.5. The switches cannot measure compiled-code cost. Suspect for lamps:
  P50 larger history arrays (old-sign step shows R3 itself costs little). To test: build without P50. Flicker not yet judged.
- 0.50.0 (not yet run): P49/P50, P52, P54 built; R2 and R3 running for the first time. The 0.49.13 Neon comparison was old
  against old (the switch bit was overwritten by the fade-in). Benchmark has a step per change; read the "[test]" log lines.
  P53 not built: needs the previous state of each lamp.
- 0.49.13 (not yet run): R3/P51 sign light picked by triangle area (4 candidates). Benchmark step "TEST: old sign and screen light". Test near neon signs.
- 0.49.12 (not yet run): R2 bounce light weight fixed; benchmark step "TEST: old bounce light weight" for the comparison. CSV header fixed.
- P48 MEASURED (2026-12-19, 0.49.11, The Lodge, 2560x1440, same launch): Ultra lamps 15.8 ms (8 slots) -> 11.0 / 11.3 ms (4 slots),
  about 21 fps against 19. Low / Medium / High lamps 8.4 / 9.3 / 12.3 ms (10.9 / 12.4 / 15.6 in all earlier launches). Pictures match
  within scene noise. Card steady at about 2900 MHz core, 15001 memory, so no clock drop in this launch. Keep.
- 0.49.11 (not yet run): P48 4-slot lamp shader. Benchmark step "TEST: 8-slot lamp shader" compares in the same launch.
- 0.49.10 (not yet run): benchmark now records card clocks, power, temperature and load. Compare a fast and a slow launch.
- BENCHMARK ODDITY, looked into (2026-12-19), cause not found: quality lines are identical in fast and slow launches; instance and
  character counts match; view within 2 degrees at 2560. Lamps in Ultra read 12.0 or 15.6-15.9 ms per launch, High always 15.5-15.8.
  Game light count seen differs a little (about 22 fast, 17-19 slow). Not logged: GPU clocks and lamp shadow ray counts.
  Next: log clocks with nvidia-smi during two launches.
- P47 VERDICT (2026-12-19): no measurable speed change; kept (harmless). A third 0.49.9 launch at 2560 gave lamps 11.8 ms, the same
  as without P47, so the earlier gap was between launches.
- BENCHMARK ODDITY: the Ultra "everything on" steps read lamps 11.8-12.1 ms in some launches and 15.6-16.0 in others, while High
  reads 15.5-15.8 every time. Ultra should not be cheaper than High. Check what step 1 really applies before publishing numbers.
- P47 at 2560x1440 (two runs per build, one launch each): everything on, 0.49.9 19.0 fps / lamps 15.8 ms (launched first),
  without P47 21.5 fps / 12.0 ms. Quality Low, Medium, High identical between builds (lamps 10.9 / 12.4 / 15.6-15.8). At 3440 the
  order and the winner were reversed, so the later launch won both times: Ultra steps vary between launches. No gain shown.
  Next: one more launch of 0.49.9; if lamps read about 12 ms it is the launch, not P47.
- P47 BENCHMARK at 3440x1440 (2026-12-19, 0.49.8 run 21:19, 0.49.9 run 21:27): no gain shown. Everything on 14.2 -> 16.7 fps and lamps
  20.3 -> 15.5 ms, but unchanged passes moved as much (reflections 13.5 -> 10.5 ms) and lamps did not move in several steps
  (reflections off 20.1 / 20.8, High 20.1 / 20.7). Owner reruns at 2560x1440. A/B DLLs: build/ab/.
- 0.49.9 (not yet run): P47 step 1 done (unused lamp scoring removed). Compare lamp time and pictures.
```

```
- 0.49.0, TO CHECK IN GAME: loads; character shadows in crowds (slot lookup changed); lamps and sign lights unchanged; video memory over a long session (frees can now
  wait longer); run a benchmark for the new p50/p95/p99 columns and compare lamp ms with the last run; read the "[resume]" lines after loads. If a hang or crash
  repeats, one trial with [Debug] bHitNoGameBuffers=1.
  Left from the audit: P40, P41 (needs an outdoor scene with plants and grates), P42, S10.
```

```
- 6th load hang, 22:32 on 0.48.2: a second load 7 s after the first one finished (skin 0/256). Last pass Blas AS build #8. PC last booted 12-16 22:07, so not restarted between hangs. Windows logs GPU reset events (nvlddmkm 153) every day since at least 12-09, so resets are not new with 0.47/0.48 (not all are known to be load hangs).
- 0.48.2 RESULT (Astral Lounge 2560x1440, 22:20, against 0.46.2): Ultra 30.1 -> 35.0 fps, reflections 7.18 -> 2.90 ms. Far-character updates: no gain here (nearly all copies within 20 m; 35.0 on vs 35.4 off). Loaded without hanging. One 528 ms frame in the High step.
- 5th load hang, 22:19 on 0.48.2: during the loading screen 40 s after launch, before any character copy existed (skin 0/256, RT scene empty), so the far-character change is not involved. Stopped at a game DSV clear; last plugin pass soakThumb #1 (3 of the 5 hangs). Next tests: bSoakMonitor=0; load test with Starlight disabled.
- 0.48.2 RESULT (Neon Core 2560x1440, 22:11, against 0.46.2): Ultra 28.3 -> 35.9 fps, reflections 11.35 -> 4.28 ms, Low 46 -> 55, Medium 35 -> 46, High 31 -> 40. Far-character updates alone: 34.8 -> 35.5-35.9 fps, scene 3.23 -> 2.85-2.89 ms. Loaded without hanging.
- 0.48.2 IN TEST: far-character updates on again. Watch distant people and load hangs.
- 0.48.1 RESULT (Ryujin Lobby 2560x1440, 22:01, loaded first try): far characters every third frame: scene 2.73 -> 2.19 ms, 47.4 -> 49.9 fps (end step 47.6). About two thirds of copy updates skipped. Still off by default: needs a look at distant people and more loads.
- 0.48.1: fourth hang at 21:58 on 0.48.0 (last pass rrPso #10, 34 of 39 ops). Far-character updates switched off to tell whether they matter; if 0.48.1 also hangs, they are not the cause.
- GPU HANG ON LOADING, 3 times on 2026-12-17 (RTX 5080, 2560x1440): 21:27 on 0.46.10 (last pass soakThumb #1), 21:43 on 0.47.0 (TLAS AS build #8), 21:57 on 0.48.0 (soakThumb #1, stopped 33 of 3440 ops, 14 frames after load). Starts before 0.48.0, so probably not the far-character change; not ruled out. Still to do: load the same save about 5 times with Starlight disabled.
- 0.48.0 IN TEST: far (over 20 m) character copies re-posed every third frame. Check distant shadows and reflections; compare scene ms with the benchmark step "far characters updated every frame".
- 0.47.0 RESULT (Ryujin Lobby 2560x1440, 2026-12-17 21:45): fast scene build saves nothing (scene 2.60 vs 2.67 ms, within noise) - dropped. Lamps without grate/leaf rays save 0.48 ms (3.88 -> 3.40, ~2% fps) - not worth the shadows. NEXT CANDIDATE: character copies. Scene ms is 0.74 Low / 0.84 Medium / 0.99 High (64 copies) / 2.71 Ultra (256 copies, up to ~350 characters nearby): update far characters less often; measure first. Freezes of 2.4 s and 7.7 s at 21:50:43-48 after the run, processor idle, no menu (cause unknown).
- PERFORMANCE CANDIDATES (audit 2026-12-17, soak log of the 2560x1440 run, not built): scene (TLAS) full rebuild 2.64 ms GPU every frame, FAST_TRACE, 61,450 instances in 80,896 descriptors (also runs with RT off) - measure PREFER_FAST_BUILD (build and trace ms both) and a smaller margin; RT lamps 3.9 ms, two ray traversals per shadowed lamp (solid, then alpha-tested only) - measure the second one share; CPU: cpu_rt 7.5 ms a frame, soak monitor 1.7 ms with bSoakMonitor=1 as shipped (matters only CPU-limited).
- 0.46.10 AT THE SAME RESOLUTION (Ryujin Lobby, 2560x1440, 2026-12-17 21:29, against 0.46.2): Ultra 40.3 -> 47.6 fps (end step 41.1 -> 47.9), reflections 5.34 -> 2.18 ms, Low 69 -> 77, Medium 53 -> 64, High 48 -> 56, Insane unchanged 18.8. No errors; the earlier unexplained freezes did not recur. One 635 ms GI frame when Insane switched back to Ultra (14 Dec had 777 ms there too). Published fps numbers are stale.
- 0.46.10 BENCHMARK (Ryujin Lobby, 2026-12-17 21:18, 3440x1440): reflections ~3.0 ms on every level (0.46.2 at 2560x1440: 3.5-6.7). No errors, no hang, before/after pair 1.5 s (0.46.9 confirmed). Look not yet judged by the owner. Soak log: freezes of 2.4 s and 7.7 s with no menu open at 21:18:16-22, just before the benchmark measured (cause not looked into); a few single slow frames (reflections 32-51 ms, GI 27-50 ms); up to 769 characters nearby for 256 slots.
- PERFORMANCE (0.46.10, IN TEST): reflection passes were identical (wasted); now one pass, same blend. Check ms and look. Mirrors trace again. Next candidates: TLAS fast build (test), RT lamps cost, soak monitor cost in the release. The fps numbers in the settings hints and Nexus text are stale after this.
- RELEASE KEYS (0.46.7, owner; keys confirmed working in game): the release has F8, Alt+F11 (benchmark), Numpad 0-9 = the menu's settings (0 Reflections, 1 Bounce, 2 Lamps, 3 Sun, 4 Glass Reflections, 5 Ray Reconstruction, 6 Water, 7 Glass Refraction, 8 Reflection Amount level 1-5, 9 Quality Low-Insane) and Numpad . (probe). Every Ctrl / Alt combination works only with Starlight.dev. Known quirk: after a key press, setting the menu to the value it already had does nothing (the menu is read only when its value changes). Old entries below that mention Numpad 0-5 or F11 mean the pre-0.46.7 keys.
```

```
- FASTER RT AFTER LOADS AND MENUS (0.41.11): owner "Feels faster". 0.42.0 instant return: owner "almost instant ... good"; keep watching for freezes
  right after loads (bRtFastReturn=0 if so). Watch for freezes right after a load (fRtSettleSeconds=2 if so).
```

```
- SUSPECT LIST CONFIRMED BROKEN (20.40.27): STATE lines read "big objects near you 2909 (suspect list 0)". The counter and the list are filled by the same condition; offsets, constants and copies match on reading. Next: read the list count back a second way (copy it beside the counter in the shader) to tell a GPU-side reset from a bad copy.
```

```
- SLOWDOWN TEST SUSPECT LIST EMPTY (0.37.1: always-on list, in test): printed "0 objects" in every run since 0.33.0. In run 12.17.49 the lag at 12:23 (69 ms, thin glass 31-35 ms, GI rays 20 ms) was proven to sit in big objects near the camera, records 13299-13456 (leaving them out: 13 ms), but they could not be named. Read the SUSPECT lines of the next slow stretch. 20.06.05 had no slow stretch, so still unchecked; 0.37.2 prints the list count on every STATE line.
```

```
- 0.43.3 / 0.43.4: benchmark picture names; moving cancels the run (not yet seen); step 1 waits for calm.
```

```
- Quality Insane ran at a quarter of Ultra's frame rate on 2026-12-14 (11 vs 40 fps, bounce light 71.6 ms vs 4.1),
  not half as the settings page says. Not looked into yet.
- 0.43.0: quick benchmark: HUD hidden and back, weapon holstered, about 4 min, 25 pictures, no crash at the start.
```

```
- 0.6.145: AMD readiness (non-uniform lookups fixed, NVIDIA-only warning hidden). Needs: an unchanged NVIDIA run, then
  any AMD card (RX 6000 or newer): benchmark folder and screenshots. Never run on AMD.
```

```
- Quality levels retuned (0.6.121): check High reflections for noise and rerun the benchmark.
  Also then: the ini comments on the levels are stale (lamp shadow counts, a quality entry in Gameplay Options).
```

## History of problems still open

```
- (RE-RUN 2026-12-16 00:11, 0.44.8: the same benchmark at the same spot finished all 17 steps, Quality Medium 41 fps, no hang: the crash did not repeat; watch.)
- (0.45.2: the soak thumbnail pass and the light copy now skip while a save loads or settles; the "scene ready" log line counts the skips. Check whether the load-screen hangs stop.)
- (2026-12-16 01:45, 0.45.6, hang no. 4 today, after the 0.45.2 load-time skips, so those skips are not the fix. Pattern: both hangs inspected (01:15, 01:45) came 0.4-3 s after the log said
  'slDLSSGSetOptions: Frame Generation ON' at the END of a load, and the DRED lists left unfinished were only 'nv.sl.dlss_g ... pacer command list' (op 0 of 186: the GPU never
  got that far). Sessions that survived show the same ON. FG was ON although StarfieldPrefs.ini says uiFrameGenerationTech=0 (so something else turns it on: check the NVIDIA app / in-game menu).
  Test: Frame Generation really OFF (log must show only 'Frame Generation OFF'), reload the Astral Lounge ~5 times.)
- (2026-12-16 22:27, 0.46.4, hang no. 5: the game had just started and the owner loaded a save into an interior; 'scene ready' at 22:27:29, a second reset 3 s later, then
  DEVICE REMOVED 0x887a0006 at 22:27:33, last pass 'lightCopyPso #9'. The log has NO Frame Generation lines, so Frame Generation was OFF: the Frame Generation theory
  above is not the whole story. Changes in 0.46.x touch only the benchmark, pictures and text; the ten benchmark runs before it did not hang.)
- (2026-12-16 21:51-22:29, 0.46.2-0.46.4, hangs no. 5-8 in an hour, every restart after the benchmarks: last plugin pass 'rrPso #10' (21:51), 'Blas tlas #6' (22:03), 'lightCopyPso #9' (22:27),
  'rrPso #10' (22:28). All page faults at VA 0x0, none at a freed or live allocation. The last pass changes every time, so it is not one of our passes. Both 22:2x hangs came
  right after a loading screen ended (the '[reset] ... after a loading screen' lines, 0.1 s and 1 s later); the benchmark sessions (one load each) did not hang. Frame Generation OFF in the 22:27
  log. The windows event 'nvlddmkm 153' has appeared daily since 12-10. NEXT: owner loads the same save 5 times with Starlight disabled in MO2; if it also hangs, it is the game/driver (RTX 5080, driver 32.0.16.2147).)
- GPU HANGS WHILE LOADING A SAVE (2026-12-16 00:23, 01:04, 01:15; 0.44.9, 0.44.16, 0.45.1): 'GPU DEVICE REMOVED 0x887a0006 (hung)', page fault VA 0, last pass
  'SFRT Reflections lightCopyPso' or 'soakThumb', game in LoadingMenu, no frames for 2+ s, then the driver reset (Windows nvlddmkm 153). Not new: the
  same event ID shows 2-10 times a day on 10-14 Dec (never tied to the reflection levels or the floor changes: the 01:15 one was ~11 s after the level was
  applied but inside the load screen). Windows default GPU timeout (TdrDelay unset = 2 s). Next: look at what the plugin submits on the GPU during a load
  (soak thumb, light copy) and skip it while 'scene loading or settling'.
- WHOLE PC CRASHED DURING THE BENCHMARK (2026-12-15 22:41, 0.44.8, Astral Lounge (-36 150 121), 2560x1440, FG off): steps 1-13 finished (everything
  on 33.5 fps ... Quality Low 49.1 fps). At 22:41:29.73 the benchmark switched Low -> Medium (character slots 16 -> 32, radius 10 -> 20 m; this
  scene has 154 character candidates and ~460 character-slot events per frame); "the GPU hasn't finished frame 14189 yet", a 66 ms hitch,
  no game frames for 2.1 s (22:41:32), then GPU DEVICE REMOVED 0x887a0007 (reset) at 22:41:36.9, DRED page fault at VA 0, last pass 'SFRT Reflections
  soakThumb #1'. Windows logged Kernel-Power 41 (rebooted without a clean shutdown), no BugCheck: the PC froze / reset. The same step passed
  yesterday (0.43.3, Run 1 Astral Lounge). New since then: reflections trace 1 ray per pixel on Low / Medium / High (0.44.4), TLAS 393216 first
  allocation (0.44.5), soak monitor on without pictures (0.44.6). Not diagnosed. Next: re-run Astral Lounge; if it repeats at the Medium step, try
  the same run with the soak monitor off (bSoakMonitor=0), then with iReflectionTraceScale/kScale 2 on Medium.

```

```
- GPU HANG TWICE ON 0.37.8 (2026-12-12; soaks 21.18.47 and 21.19.47): 0x887a0006, last pass "SFRT Blas tlas #6" (TLAS compaction, source unchanged that day) both times: at about frame 60 while loading, and at frame 2953, about 10 s after coming back from alt-tab. 0.37.9 takes the 0.37.8 roof-check change out (may not be the cause). Watch.
8. (Again 2026-12-09 on 0.6.102, 0.6.104, 0.6.105: in the reflection trace. 0.6.106: one session with load and alt-tab fine; watch.) GPU hang during a save load (21:01 on 2026-12-01, version 0.5.227). One-off so far, cause unknown;
   the same save loaded cleanly right after.
```

```
- RT SLOW TO RETURN AFTER A LOAD (owner, 2026-12-23: 7.6 and 8.4 s after the screen closed, 14.5k / 19.1k meshes queued). About 6 s is mesh
  building at 32 a frame, 1.7 s was the fixed wait. 0.62.14 ends the wait when the scene is ready and starts effects one by one; NOT RUN IN GAME.
  Test: about 15 loads without a hang. Then step 2: nearby meshes first (Neon Core: 3,879 of 12,005 are within 40 m), then change the public
  default. 0.63.1: the public default is now the safer, slower return. Do NOT speed this up with bRtFastReturn=1 / iBlasBuildsAfterLoad=0: that setup hung three times (2026-12-22).
```

```
- GPU HANG AFTER A LOAD (owner, 2026-12-24 00:14, 0.64.3, RTX 5080): 0x887a0006 8.3 s after RT came back outdoors, ~7000 far meshes
  still building (near-first). Last pass reached giCapturePso #8; VRAM 36%. About 19 loads ran RT while building; 1 hung. Near-first is
  the suspect, not proven; it is ON by default in the public 0.64.2. 0.64.3's changes add no NVIDIA GPU work. Owner (2026-12-24): keep near-first on.
  SECOND HANG 00:16, same save (~10.7k queued), 0.13 s after RT came back, 8777 builds queued, page fault 0x8000, last pass
  resolvePso #4. That save: 2 hangs in 3 loads on 0.64.x, so it can now be used to test a fix.
  0.64.4 (not run): far meshes wait 10 s after RT returns. Test: load that save 5-6 times.
  First 0.64.4 run (00:25): 3 loads (7k/17k/15k queued), no hang, far release with no stutter. None matches the crash save
  (~10.7k queued, ~9180 meshes in use), so that one is still untested on 0.64.4. The save has since been overwritten: watch for hangs in normal play instead.
  THIRD HANG 00:37, 0.64.4, same spot (9186 meshes in use): 0.35 s after RT returned, with NO far builds running (9458 held,
  near ones done). So concurrent building is not the cause and the hold does not fix it. What is left: RT running with most of
  the scene's meshes still unbuilt, which also hung under instant return (LOAD HANGS below). bRtNearFirst=0 removes that state.
  TESTING (2026-12-24): owner's installed ini has bRtNearFirst=0, iBlasBuildsAfterLoad=128 (backup Starlight.ini.before-build128).
  Owner will not accept 7-8 s. Test: load the crash spot many times; read 'wait over after N frames' and the time to 'effects back'.
  RESULT SO FAR (runs of 00:46 and 00:58 on 2026-12-24, read 2026-12-24): 10 loading screens, no hang. Screen closed -> effects
  back 0.7-2.4 s (4,751 to 25,346 builds queued), no build left queued when the wait ended. Whether any was the crash spot is not
  known from the logs. Public 0.64.2 still has near-first on.
  0.64.5 (not run): these two values are the defaults. Keep watching loads for hangs.
  Same run: one 63 ms hitch at 00:26:05, 51 ms of it character shadow copies (32 slot events right after the load).
```

```
- 0.49.8 TEST RUN (2026-12-19 21:02-21:08): 3 loads, no hang, no errors (one expected TLAS command-list skip). The lamp
  own-entry line never appeared. Ultra 3440x1440: about 16 fps median; RT lamps rose to about 20 ms in one area (21:06-21:07).
  Earlier 0.49.8 run hung on its one load (above), so 3 of 4 loads clean.
- LOAD HANGS, THREE IN TEN MINUTES (owner, 0.61.3, 2026-12-22 02:37, 02:41, 02:46). Each 5-18 s after the loading screen closed, about 13-14k mesh builds queued:
  two 0x887a0006 (last marker Blas AS build #2 / #8, video memory 40 percent), one Windows app hang with a driver timeout (141). Instant return on (bRtFastReturn=1,
  fRtSettleSeconds=0, iBlasBuildsAfterLoad=0), which the release ini also ships. No camera track keys used in the first two.
  2026-12-22: owner's installed ini set to bRtFastReturn=0, fRtSettleSeconds=3, iBlasBuildsAfterLoad=32 (old: Starlight.ini.before-load-fix). Release ini unchanged.
  Separate: at 02:39:58 the game froze 1 s into a track playback (no device removal, cause unknown).
- LOAD HANGS BACK with instant return (2026-12-19), both 0x887a0006, page fault VA 0:
  20:45:31, 0.49.7, 2 s after the screen closed, last marker soakThumb #1, VRAM 45 percent.
  21:01:45, 0.49.8, 56 ms after the screen closed, last marker Blas AS build #8 (6506 builds queued), VRAM 37 percent.
  No "[lamps] lamp table still holds our own entry" line. Proposed: settle 3, fast return 0, after-load builds 32 again,
  fade stays 1 s. Waiting for the owner.
  Owner (2026-12-19): the uploaded Nexus build (said "48.7", taken as 0.49.7) stays for a couple of days; watch for crash reports.
- 0.49.8 (not yet run): lamp copy ignores our own edited table entry; invalid ray flags in the RR mirror guide removed (report R1).
  Report R2 (GI spatial weight looks inverted, confirmed by reading the code) is not fixed yet; it changes the look.
- 0.49.6: instant return after loads is the default everywhere (owner); the load hang workaround is off. Watch player reports.
```

```
- GPU HANG AT A MENU AFTER A QUICK SAVE, AND FLICKERING LIGHTS (Nexus 2026-12-21, 0.53.4: RTX 5090 617.42, 14900K, 4K, Medium, Frame Generation on).
  Log 22:50:58: 0x887a0006 (hung), VRAM 35%, last marker 'Blas tlas #6'. 5 s before: DLSS off/on twice, our buffers rebuilt at 3840x2160, DLSS-G viewport 0
  freed (result 31). Same shape as the menu-open hang below, but with NO Ray Reconstruction loaded (sl.dlss_d.dll missing, game's Streamline 2.2.0), so RR is
  not needed for it. 0.55.2's menu pause is not in their version. Flicker: lights flicker, F8 stops it; which effect unknown (asked).
  Checked 2026-12-21: on the last DLSS-off (22:50:53.359) the RT passes still ran and rebuilt about 1 GB of buffers at 3840x2160 (render size before:
  2560x1440); nothing logged after 53.415 until the removal. Two earlier menus that session did not rebuild or hang. 0.53.4 pauses only star map, data,
  inventory, skills and mission menus, not the pause menu (added in 0.55.2), so this was likely the pause menu (inference). DRED: stopped at the dispatch
  after marker 'tlas #6' (TLAS instance write); that build used a scene table bound by another pass (first time that session; also happens in good runs).
  0.57.7: built (no plugin GPU work after DLSS switches off, until back on or 3 s). In test.
  Owner run 23:17-23:21: 18 DLSS switch-offs (17 came back; the last was the final menu), no device removal. The log ends in the pause menu: the owner quit from it.
  Same run, Insane: GI 179 ms a frame (5 fps), GI light cache answered ~40% for 10 s after the switch.
  0.57.8: Insane 4 -> 2 bounce rays (owner).
```

```
- CRASH ON EVERY MENU OPEN (Nexus 2026-12-21: 9800X3D, RTX 5070 Ti 16 GB, Medium, save inside a ship). The pause menu (Start) closes the game every time. No log yet: asked for Starlight.log, the crash log, and whether Frame Generation is on. May be the menu-open hang below. TEST BUILD 0.55.2: no plugin GPU work in full-screen menus, pause menu included. Owner 2026-12-21: all working; 25 menu openings, no crash or hang (the owner never saw this crash, so the fix itself is unproven). Same run: 113 shadow pops, 9 flickers, 8 character copy problems, none within 3 s after a menu; one 14 m object (record 105300) keeps changing ray mask. Not traced.
```

```
- PAUSE MENU CRASH, PLAYER (Nexus 2026-12-22, 0.53.4: 5070 Ti 621.24, 9800X3D, Medium): soak log only
  (no Starlight.log, so no DRED). Game's Streamline 2.2.0 with a stray sl.dlss_d.dll 2.14.16, so RR off. About 8 fps,
  105 ms RT GPU time (4K-sized buffers; render resolution not confirmed). RT paused 12:54:33, device removed 0x887a0006
  3 s later. 0.55.2 / 0.57.7 should cover it; neither is in the public version.
- MENU-OPEN HANG, SEEN TWICE (2026-12-19 20:09:29 and 20:16:09, 0.49.5): a full-screen menu opens, the game frees the DLSS /
  Frame Generation viewports, our buffers are rebuilt at 2560x1440, hang within 1 s. Both: 0x887a0006, last marker
  lightCopyPso #9, video memory 48 percent. Idea, not tried: record no plugin GPU work while a full-screen menu is open
  (the lamp copy still runs there; it only skips during loads). Loads with instant return: 6 runs, 1 load each, no hang
  on a load (owner: somewhat stable for now; look again if it starts hanging).

  Research follow-up (parked, P58-P59). Both guide rebuilds preceded the menu-open log by 96 and 27 ms respectively.
  Effects off still allows the lamp copy. Check pending RR evaluation lists separately. Neither cause is established.
- HANG NOT ON A LOAD (2026-12-19 20:09:29, 0.49.5, log "Starlight 2026-12-19 20.09.29.log", old timing): 1 s after alt-tabbing back
  from 5 minutes away; menu open, game had just freed DLSS / Frame Generation viewports and our buffers were rebuilt at
  2560x1440. 0x887a0006, last marker lightCopyPso #9, video memory 48 percent.
- LOAD HANG HUNT (2026-12-19, owner): dev ini set to instant return (fRtSettleSeconds=0, fRtFadeSeconds=0, bRtFastReturn=1,
  iBlasBuildsAfterLoad=0; old copy: Starlight.ini.before-crash-test). Step 1: everything on, load until it hangs. Step 2: all effects
  off in the menu (scene still built). Then halve. About 15-20 clean loads before calling a setup safe.
- 0.49.2 IN TEST (load hang): 32 mesh builds a frame and no scene build between a loading screen and the end of its wait.
  Check how long ray tracing takes to return, and load many times.
  1st load OK (19:37): wait over 542 frames after the screen (about 6 s), queue empty by then.
- LOAD HANG ON 0.49.1 (2026-12-19 19:29:53, log "Starlight 2026-12-19 19.29.53.log"): first load of the session, 2.3 s after the loading screen closed, device
  removed 0x887a0006 (hung), page fault VA 0, Windows nvlddmkm 153. Last plugin marker "SFRT Blas AS build #8" (= the TLAS build). Video memory 46 percent.
  The 0.48.7 delayed resume was on (3 s), so this is inside the wait, while 20527 queued mesh builds and the TLAS were running. Workaround is not enough.
  Untried: spread the builds after a load much thinner and build no TLAS until the wait ends.
- SLOWDOWNS, 2026-12-19 19:06 run (soak 19.06.07, 0.49.0, RTX 5080, 3440x1440):
  a) 19:09:59-19:10:08: every pass 6-60x slower, even the fixed-size RR guides (1.6 -> 94 ms); lamps 11 -> 637 ms. Same scene, video memory 61 percent, Medium, a
     dialogue open. Whole graphics card slow, cause unknown (also seen 01:56 the day before). The automatic test began after it ended. Next: log GPU clocks with nvidia-smi.
  b) 19:20:30-19:21:00: about 10 fps (95 ms) with ray tracing only 24 ms. Video memory 92 percent (13.3 of 14.4 GB; Starfield 10.3, Starlight 2.4). Paging suspected, unproven.
     The range cut to x0.40 did not clearly free memory.
  c) Ultra in the crowded area: 17-19 rendered fps, ray tracing 30-40 ms of 53 (lamps 6-12, reflections 7-9, GI 6-7).
  d) Game stalls of 7-20 s (19:10:25, 19:15:20, 19:18:02, 19:19:46), no disk reads; cause unknown.
```

```
- 0.48.12 RUN, 2026-12-19 (soak 01.46.38, Gate To Stars, 3440x1440, FG on for most of it). Open:
  a) GPU SPIKE 01:56:36-40: every RT pass 10-60x slower for about 4 s (lamps 5 -> 310 ms, reflections 6 -> 74, GI 4 -> 53), 2 fps, then normal. Records in the RT
     scene rose 36500 -> 38200 at the same moment; record 6540 (~55 m, 1 m from the camera, mask solid -> effect) is one change there. Unproven. The automatic
     slowdown test started at 01:56:40, after it had passed, so it measured nothing (13 ms).
  b) SLOW AT ULTRA: 12-17 fps in places (lamps 16-21 ms, reflections 10, GI 9-10 on the graphics card). Video memory 83% of budget by the end.
  c) Game stalls of 37 s (01:51:58, processor idle), 24 s and 12 s (01:54:32, 01:55:14, 2.3 cores busy). All recovered. No cause found; no plugin frames in the stacks.
  d) Sun shadows stayed on the game's own ("PerSceneConstants not found") for about 50 s with no menu open (01:53:09-01:53:56). Check whether that was indoors.
  e) Character skinning: one 42 ms plugin frame (229 slot events at once, 01:53:55). Otherwise the plugin was over 10 ms in 5 of 223 hitches.
  f) Character copy guard: 30801 exploded copy-frames left out, 74 copies hidden until the next load (long-standing).
```

```
Open:
- LOAD HANG TEST (2026-12-18, after a PC restart at 18:44): loads without Starlight worked every time (owner). One 0.48.3 run (18:47, 4.7 min) also loaded, no errors. Then 0.48.3: 3 loads fine, 4th HUNG (21:30:16, last pass "SFRT Blas skin #3", RT back 0.6 s before). The restart did not fix it. Windows log nvlddmkm event 13: shader MMU faults on many GPU units, also in the 12-17 21:43 load hang (not all load hangs log event 13). Nsight Aftermath set up; 21:44 hang dump: DMA page fault, no shader running, no Starlight frames in the executing commands. RT had resumed while the loading screen was still up (0.55 s before). 0.48.4 stays paused while the loading screen is open: DID NOT FIX (hung 21:48:23, 0.66 s after RT resumed at screen close). Delayed resume tried: HUNG 21:56:31 while RT was still paused, so resuming is not the trigger. Dump: page fault on a read. Starlight still builds geometry (BLAS / TLAS) during loads. 0.48.5 (no Starlight GPU work while the loading screen is open) has a BUG: the build queue fills with duplicates while held (204,794 entries), hung 22:00:10 as work resumed (timeout, not a page fault). 0.48.6 (duplicates removed, hold still in): 5 runs loaded, 6th hung 22:10:51, 0.4 s after RT resumed (GPU timeout in the GI trace, no page fault). Nothing hung under the screen. IN TEST: delayed resume (bRtFastReturn=0, fRtSettleSeconds=3, owner's ini) on top of the hold: at least 12 loads, none hung (with the Aftermath monitor on; confirm with it off). 0.48.7 IN TEST: it is the default; load about 15 times with the monitor off. Underlying fault not found.
- RAY TRACING IS SLOW TO RETURN AFTER A LOAD (0.48.7 workaround). Owner wants it faster. 0.48.8 fades it in over 3 s for now.
- 0.48.3 RUN (soak 2026-12-18 18.47.23, 3440x1440 DLSS Quality, Ultra): ~29 fps, RT ~22 ms (lamps 6.4, bounce 5.3, reflections 4.8, scene 3.2). Far-character updates skip about two thirds. Up to 788 characters nearby for 256 slots; copy guard left out exploded copy-frames and banned 13 copies (look not judged). Hitches of 166-505 ms with a menu open around the first load.
- 0.48.3: menu performance figures updated from the five runs. The Discord and Reddit drafts still give the 0.46 figures.
- FIVE-PLACE RESULT (0.46.2 -> 0.48, 2560x1440, DLSS Quality; Ryujin, Neon Core, Astral, Lodge, Seaweed Farm): average fps Low 52.8 -> 59.8, Medium 40.6 -> 49.9, High 36.6 -> 43.7, Ultra 33.2 -> 40.5 (+22%), Insane 13.7 -> 15.0.
- 0.48.2 RESULT (The Lodge 2560x1440, 22:34, against 0.46.2): Ultra 30.1 -> 36.8 fps, reflections 10.87 -> 4.24 ms, Low 46 -> 53, Medium 34 -> 43, High 31 -> 37. Far-character updates 36.0 -> 36.5-36.8 fps. No errors, no hang.
```

```
- CRASH (0.34.1, 2026-12-11, 28 min into a normal run; soak 20.58.48): GPU device removed, 0x887a0006 (hung), last pass
  "SFRT reflection trace #1", no slowdown before it (31-38 fps, RT 14-18 ms; scene churn 1300-2500 changes per 5 s).
  Cause unknown; the DRED page-fault line (VA 0) means nothing for a hang. Next: if it repeats, compare the last
  SUSPECT / CHANGE lines; consider a candidate cap on every ray-query loop in RtReflectDebug.hlsl.
- GAME STALL 18.5 s when the Data menu opened (21:01:49, 20.58.48 run): two cores busy, no disk, no plugin log lines;
  the DLSS viewport was freed and the RT buffers rebuilt at 2560x1440 just before. 0.34.2 samples the busy threads.
```

```
- TOP, RELEASE BLOCKER (0.34.3: ONE GROUP FOUND: big objects, 27 m or more across, within 60 m of the camera; leaving
  them out takes 890-940 ms back to 15 ms; next: which ones and why): long slowdowns to 2-10 fps (0.32.5, 40 min new-game soak 22.58.26; owner: borderline
  unplayable). Six stretches of 3-42 s, ray-tracing GPU time 100-550 ms against ~13 ms; every ray pass slows together,
  TLAS build, instance count and non-ray passes stay normal; simple scenes (ship cockpit, empty landing pad). Owner's
  marks 23:16:48 and 23:18:05 are inside them. Four of the six start 1-2 s after records of "material 2006" switch from
  3.5 m to several 55 m meshes at one spot, 2-19 m from the camera (23:09:33, 23:09:59, 23:13:43, 23:17:56; such
  changes happen in only 21 of 2615 seconds). 0.33.0 tests each slowdown automatically (SLOWTEST / SUSPECT). Probes often hit them IN FRONT of the visible surface. Idea, unproven:
  broken or stacked geometry that every ray has to wade through. The other two (23:11:23, 23:16:39) have no such change.
- Video memory grew 3.5 -> 11.9 GB in that run (20 loads), in steps, although DLSS views were released. Cause unknown.
- Same run, three long gaps outside menus (7.4 s at 23:00:15, 22.5 s at 23:06:19, 11.6 s at 23:06:40): could be real
  freezes or the new game's videos / character screens. Ask the owner.
- Normal speed in that run: ~35 fps rendered (median) at Ultra, 3440x1440; ~85-100 fps with F8 off.
```

## Dropped by the owner (2026-12-30, rated D)

```
P20. Side-by-side shots at the same spots (2026-12-08, same post): Jemison Mercantile kiosk (cyan sign spill on the
    wall, floor reflecting people), Terrabrew Coffee (yellow strips lighting the room, window reflections) and the
    lounge with the orange sofa (mirror floor reflecting the lit table rim). Take ours, RT on and off, to compare
    and fix gaps: the coloured spill from big signs onto nearby walls is the most visible thing in theirs.
    IN TEST (0.6.88): the 8 strongest signs near the camera are always considered per pixel (was ~25% of pixels
    with 128 listed), so the spill next to a sign is steadier and shows. Shots still wanted to compare.
P29. AMD: Ray Reconstruction is NVIDIA only. AMD's FSR Ray Regeneration (DX12, RX 9000 and up) is the counterpart.
     After the NVIDIA release.
     Checked 2026-12-10 (Ray Regeneration 1.2.1, FSR SDK 2.4): RX 9000+, DX12 SM 6.6, Windows 11. Denoise only, upscaling
     runs after it. Needs diffuse and specular as SEPARATE noisy signals without albedo (hit distance in alpha for
     indirect), plus linear depth, motion vectors with depth delta, normals + roughness, both albedos. So it would sit
     inside our own passes (replacing our temporal filters), not at the upscaler like DLSS-RR. AMD's table, RX 9070 XT:
     all four signals 3.7 ms at 1920x1080, 7.2 ms at 2560x1440. DLLs may be shipped in binary form with the notice.
     Needs an RX 9000 tester; first confirm Starlight runs on AMD at all.
     https://gpuopen.com/amd-fsr-rayregeneration/
P41. Sun pass: trace toward the sun first, work out what is at the pixel only on a hit (audit 2026-12-18).
P44. Add raw benchmark frames, p50/p95/p99, valid sample counts, capture and guide timings and a plugin-disabled baseline (ChatGPT audit 2026-12-18). PARTLY DONE 0.49.0 (percentiles and frame count).
P47. Leaner lamp culling. (0.49.9: unused scores removed; the other tests are open.) Remove unused scores while both list limits are 512. Test direct tile writes, wave depth reductions and conservative depth masks separately. Compiled three scratch alternatives.
P54. (0.50.0: built, fixed rates when still; no variance test.) Adapt the rough reflection update rate to reprojection, variance and hit stability. Preserve mirrors and force refresh on disocclusion (P11). Proposed.
P55. Guide new bounce directions using successful paths and fresh cosine samples with correct mixture weights. Research for P30. Longer-term research.
P56. Track surface correspondence across detail swaps and test a second sparse history layer behind moving occluders (P6 and P35). Longer-term research.
P57. Measure pipeline library reuse for repeated launches on the same adapter and driver. Keep ordinary pipeline creation as fallback. Defer pending startup data.
P58. Isolate lamp capture with a dev-only bypass before any GPU work or descriptor edit. Pair markers around the dispatch and barrier. Trace self-sourced views and slot reuse. Deferred until the menu hang is revisited.
P59. Trace RR evaluations, viewport generations, tags and command-list submission before release. Defer frees only if an outstanding evaluation is confirmed. Deferred until the menu hang is revisited.
P70. Eyes, self-lit screens, after-load lighting stay the game's (proposed: leave).
P71. Cheaper TLAS rebuild (AMD research 2026-12-25): the per-frame TLAS uses PREFER_FAST_TRACE; PREFER_FAST_BUILD switch BUILT 0.71.0 (RTX 5080: -0.06 ms, no fps; try AMD),
  weigh build time saved against slower rays (timers 0.69.0). No AMD page read recommends either flag.
P99. Find each pixel's surface in the ray scene once per frame and share it (Resident Evil Requiem pass with
     "RecastPrimaryRaysCB"; its use is inferred). We cast camera rays in several passes for self-hit tests. Measure first.
     Not started.
     CHECKED 2026-12-30 (read from the shaders, not timed): short rays near the drawn surface are cast by the sun pass and
     the lamp pass (each pixel), GI (1 per 2x2) and AO (per trace cell). Each tests differently (glass, cut-outs, forced
     opaque), from separate fixes. Rough estimate: sharing saves about 0.3 ms outdoors, 0.1 indoors on an RTX 5080, taking
     Requiem's 0.23 ms for one such ray per pixel at our render size. Suggest dropping; waiting for the owner.
P100. Carry only the pixels that need another bounce in a list (Resident Evil Requiem path tracing appends pixels during
     its main pass, then dispatches over two lists; capture 2026-12-29). May make our 2nd / 3rd bounce cheaper. First check
     how ours runs them. Not started.
     Also seen there: settings that look like a random early stop for weak paths (inferred, "pmfContinueRange"); no such
     stop found in ours. Worth a look in the same work.
     CHECKED 2026-12-30: only matters with 2 or 3 bounces. Low to Ultra use 1 (iGIBounces=1); only Insane uses 3.
     Measured earlier (P76, RTX 5080): 2 / 3 bounces cost +3.1 / +5.7 ms indoors, +1.9 / +3.5 outdoors, so a list could
     save only part of that, on Insane. Waiting for the owner.
```
