# Handoff

The page a new developer or AI assistant reads first. **Keep it short and current:** replace "Current state" with every
version bump (AGENTS.md); older notes go to [docs/HISTORY.md](docs/HISTORY.md), per-version detail to [CHANGELOG.md](CHANGELOG.md).

_Last updated: 2026-12-26, version 0.87.6._

## Current state (0.87.6)

**Now:** getting ready for a GitHub and Nexus update (owner, 2026-12-26). Audited, texts checked, committed and pushed to
GitHub as 0.87.6. **Not yet uploaded to Nexus** (the owner does that); the public Nexus version is 0.64.2. The Nexus post draft is
"NEXUS UPDATE 0.87 (BBCode).txt"; the version number the release goes out as is the owner's call.

**Installed:** 0.87.6 in `C:\GTS\mods\[NoDelete] Starlight Dev\SFSE\Plugins\`. Tester zip:
`build/tester/Starlight 0.87.6 Tester.zip`. Player zip: `build/release/Starlight Ray Tracing.zip` (`tools/make_release.py`).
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

## Open leads

- RTX 3080 run (0.81.2, read 2026-12-26): no crash. Ray-tracing passes sometimes run 2-40x slower at an unchanged scene
  (tripped the slow-frame guard); cause not known. Its benchmarks sit under a 60 fps lock. Details: top of OPEN ISSUES.txt.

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
| Install target (MO2 mod) | `C:\GTS\mods\[NoDelete] Starlight Dev\SFSE\Plugins\` (DLL + ini); the esm sits at the mod root. `C:\GTS\mods\Starlight Ray Tracing` holds the released 0.64.2 |
| Streamline 2.14.16 mod | `C:\GTS\mods\Streamline 2.14.16 (RT)`. The clean SDK copy to restore it from is in `dlls\Streamline-sdk-v2.14.16\bin\x64` (git-ignored) |
| Game folder the game runs from | `C:\GTS\Stock Game\` (MO2 Stock Game copy, not the Steam folder). Streamline loads from here |
| Game INIs (MO2 profile) | `C:\GTS\profiles\<selected profile>\` (not `Documents\My Games`); see `selected_profile` in `C:\GTS\ModOrganizer.ini` |
| Clean test profile | `C:\GTS\profiles\Starlight Clean` (SFSE, Address Library, Streamline, Starlight). The other profile is the `Gate To Stars Origin` modpack |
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

- `src/main.cpp` (about 6,000 lines) mixes settings, hotkeys, capture support, descriptor tracking and pass hooks;
  `HookedExecute` alone is about 1,000 lines.
- `shaders/RtReflectDebug.hlsl` (about 8,000 lines) holds reflections, GI, lamps, glass, RR guides, steam and fog.
- Engine addresses are hard-coded for 1.16.244 (`g_passes`); the version check refuses any other build.
- Descriptor-table offsets and root parameter numbers are bare numbers; a wrong one makes an effect silently do nothing.
- No automated tests: probes, debug views, PERF lines and the soak monitor are the test tools.
