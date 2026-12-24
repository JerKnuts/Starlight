# Handoff

The page a new developer or AI assistant reads first. **Keep it short and current:** replace "Current state" with every
version bump (AGENTS.md); older notes go to [docs/HISTORY.md](docs/HISTORY.md), per-version detail to [CHANGELOG.md](CHANGELOG.md).

_Last updated: 2026-12-26, version 0.81.2._

## Current state (0.81.2)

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

**Installed:** 0.81.2 in `C:\GTS\mods\[NoDelete] Starlight Dev\SFSE\Plugins\`. Tester zip: `build/tester/Starlight 0.81.2 Tester.zip`. **Nothing is committed or pushed since 0.64.2** (commit only when the owner says so). The installed `Starlight.ini` was never replaced; new keys (`bHalfRateReflections`, `bFastSceneBuild`, `bLampGrid`, `bLampShapeCull`) are in `dist/Starlight.ini` and default correctly in code.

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
| Install target (MO2 mod) | `C:\GTS\mods\[NoDelete] Starlight Dev\SFSE\Plugins\` (DLL + ini); the esm sits at the mod root. `C:\GTS\mods\Starlight Ray Tracing` holds the released 0.46.8 |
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
Copy-Item build\windows\x64\release\Starlight.dll "C:\GTS\mods\[NoDelete] Starlight Dev\SFSE\Plugins\"
Copy-Item dist\Starlight.ini "C:\GTS\mods\[NoDelete] Starlight Dev\SFSE\Plugins\"   # only if the ini changed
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
