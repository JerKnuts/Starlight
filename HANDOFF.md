# Handoff

The page a new developer or AI assistant reads first. **Keep it short and current:** replace "Current state" with every
version bump (AGENTS.md); older notes go to [docs/HISTORY.md](docs/HISTORY.md), per-version detail to [CHANGELOG.md](CHANGELOG.md).

_Last updated: 2026-12-16, version 0.48.3._

## Current state (0.48.3)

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
| Install target (MO2 mod) | `C:\GTS\mods\Starlight Dev\SFSE\Plugins\` (DLL + ini); the esm sits at the mod root. `C:\GTS\mods\Starlight Ray Tracing` holds the released 0.46.8 |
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
Copy-Item build\windows\x64\release\Starlight.dll "C:\GTS\mods\Starlight Dev\SFSE\Plugins\"
Copy-Item dist\Starlight.ini "C:\GTS\mods\Starlight Dev\SFSE\Plugins\"   # only if the ini changed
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
