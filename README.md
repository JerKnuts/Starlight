# Starlight - Starfield Ray Tracing 0.116.0

_Called "Starfield RT" (StarfieldRT.dll, GitHub repository StarfieldRT) before 0.5.264._

An SFSE plugin that adds ray-traced **shadows, reflections, lamps and global illumination** to Starfield, with optional **DLSS Ray Reconstruction**. It needs a DXR 1.1 GPU.

> **Status: experimental beta, on Nexus.** Every effect works in game; it can still crash or freeze. Current work: fixes and performance. See [docs/PLAN.md](docs/PLAN.md) for the plan and [HANDOFF.md](HANDOFF.md) for where work stands right now.

## What works

| Effect | What it does | Toggle (NumLock on) |
|---|---|---|
| Neon bloom | A glow around bright, strongly coloured points such as neon signs (not ray tracing; needs DLSS). On at 0.4 | `fRTNeonBloom` in the ini |
| Sun shadows | Ray-traced, soft (several rays toward the sun's disc plus a penumbra filter), alpha-tested foliage and fences. They replace the game's shadow cascades. On planets the near ground is in the ray-traced scene (0.65.0, `bTerrain`) | Numpad 3 |
| Reflections | Glossy RT reflections at every roughness, replacing the game's cubemaps. Lit by the sun, the game's lamps and emissive surfaces | Numpad 0 cycles off / on / debug views |
| Thin glass | RT reflections on windows and other see-through surfaces, with a smoke filter; what is behind a pane shifts as through real glass, also from a pilot seat (0.115.5) | Numpad 4 (reflections), Numpad 7 (refraction) |
| RT lamps | Every lamp is lit by rays and every lamp the game shadows casts ray-traced soft shadows (0.6.0: the strongest few with a full shadow ray, the rest sampled and reused across frames and neighbours). The game's fill lamps (placed lamps it never shadows) are lit and shadowed by rays too (`iGameFillLamps`) | Numpad 2 compares with the game's lamps |
| GI | One-bounce diffuse GI, with material emission and last frame's lighting at hits | Numpad 1 (Ctrl+Numpad 5 = debug view) |
| Ambient occlusion | Short rays darken bounce light and RT lamp light in creases, under objects and in corners (`bRTAO`, `fRTAOStrength`, `fRTAORadius`). On clothes and hair, not skin, faces or eyes; not on sunlight | Numpad / or the menu: RT Ambient Occlusion |
| Steam and fog | Lamp light in the game's steam, dust and fog is blocked by what is really in the way (up to 60-80 m) | Follows RT lamps |
| Sun shafts in fog | Sunlight in the game's fog is blocked behind buildings and under roofs, so beams stand between the shadows (up to 200 m). On by default since 0.115.0 | `iRTSunShafts`, `iRTSunShaftsStrength` |
| Screens and signs | Video screens and glowing signs light their surroundings with shadows (High and up; `fScreenLightStrength`), learned as they come into view | `bScreenLights` |
| DLSS Ray Reconstruction | NVIDIA's AI denoiser runs in place of DLSS-SR whenever DLSS is on. Works with Frame Generation | Numpad 5 |
- **Soft character shadows (0.91.0):** lamp shadows from characters on floors, walls, faces and bodies are softened (`fRTCharacterShadowSoftness`, 0 = off).
- **Hair under ray traced lamps (0.96.0):** lit as the game lights it, with highlights that follow the strands (`bRTHairLighting`).
- **Hair shadows (0.103.0):** under RT lamps, hair casts soft shadows on the face, head and neck (`bRTHairShadows`). Since 0.105.0 collars and other close clothing do too (`bRTClothingShadows`).
- **Darker shadows on people (0.100.0):** the side of a person that lamps don't reach gets less bounce light (`bRTCharacterShadowSide`), and chins, collars and arms cast shadows from close up (`bRTCharacterCloseShadows`). Both on by default, 0 = off.
- **Softer lamp light on skin (0.91.0): off since 0.110.8**, because it left faces in helmets dark (`fRTSkinSoftness` has no effect).
- **Red light through skin (0.115.0):** ears, noses and faces lit from behind glow softly red under RT lamps (`bRTSkinGlow`).
- **Richer skin colour (0.107.0):** faces and hands get a little more colour under ray traced light, at the same brightness (`fRTSkinColor`, 0 = the game's own colour).
- **Release keys (0.46.7, owner):** the release zip has only **F8**, **Alt+F11** (benchmark), **Numpad 0-9** (the menu's settings: 0 Reflections, 1 Bounce Lighting, 2 RT Lamps, 3 Sun Shadows, 4 Glass Reflections, 5 Ray Reconstruction, 6 Water Reflections, 7 Glass Refraction on / off; **Numpad /** RT Ambient Occlusion; 8 steps Reflection Amount through levels 1-5; 9 steps Ray Tracing Quality Low to Insane) and **Numpad .** (probe). Every Ctrl / Alt combination works only with `Starlight.dev` (development copies keep them). The plain Numpad keys are the same in every copy. NumLock must be on.
- **F8** switches every RT effect off and back on, to compare with the game. Since 0.83.2 it also stops building the ray tracing scene, so RT takes a few seconds to come back, as after a load.
- **DLAA tip (0.101.0):** on DLAA at 2560x1440 or more and under 30 fps, a banner at the top of the screen (20 seconds, once per start) says DLSS Quality or Performance is much faster. The benchmark leaves Insane out when Ultra runs under 15 fps.
- **Alt+F11** runs the benchmark (0.44.7; Alt added in 0.46.7): hands off, about 4 minutes, longer on AMD, it steps through every setting and writes the frame rates to `SFSE\Logs\Starlight Logs\Bench <date time>`. Stand still with the view you want measured; press Alt+F11 again to cancel. `iBenchmarkKey=0` turns the key off.
- Every hotkey shows a short message on screen. The key map is at the top of `Starlight.ini` (the release ini lists only the release keys).

**Known limits:**
- It can crash or freeze, mostly around loading screens and menus. [OPEN ISSUES.txt](OPEN%20ISSUES.txt) lists what is known.
- Screens light the room only once the camera or a ray has seen them.
- Sun shafts need RT sun shadows on, and reach no farther than 200 m.
- Made and tested on an RTX 5080, with a little testing from players with other NVIDIA cards (RTX 3080, 5070 Ti, 5090). AMD has had very little: ray tracing is much slower there, and Bounce Lighting and RT Lamps start off (`bNonNvidiaSafeStart`).
- Lamp shadows from weaker lamps are sampled, so they can be slightly grainy until Ray Reconstruction settles them.

## Requirements

- Starfield **1.16.244** (Steam). The plugin refuses to load on any other version.
- [SFSE](https://sfse.silverlock.org/)
- A GPU with DXR Tier 1.1 (NVIDIA RTX 20-series or newer, AMD RX 6000 or newer). Ray Reconstruction is NVIDIA only.
- For Ray Reconstruction: the NVIDIA Streamline **2.14.16** runtime (not bundled: download it yourself from NVIDIA) with `sl.dlss_d.dll`, plus `nvngx_dlssd.dll` 310.9.16, installed over the game's own Streamline files. Every `sl.*.dll` must come from the same version: a mixed set crashes at start-up. Watch for MO2 Root Builder, which once caused exactly that.

`dist/Install-Streamline.ps1` can do that step: it downloads NVIDIA's release, checks it, backs up your files and copies
the new ones next to `Starfield.exe` (`-Restore` undoes it). New in 0.115.0; if its download fails, pass the zip with `-Zip`.

## Install

Players: take the zip from [Releases](https://github.com/JerKnuts/Starlight/releases) or the
[Nexus page](https://www.nexusmods.com/starfield/mods/19006) and install it as a mod (Mod Organizer 2 or Vortex).

From this repository, after a build (Mod Organizer 2):

1. Put `Starlight.dll` and `Starlight.ini` in a mod at `SFSE\Plugins\`.
2. For the in-game options, put `Starlight.esm` at the mod's root and `Scripts\SFRT_OptionsQuest.pex` in its `Scripts\` folder. Both are in [dist/](dist/).
3. Optional, for [OSF Settings](https://github.com/ozooma10/osf-settings): copy `dist\SFSE\Plugins\OSF` into the mod's `SFSE\Plugins\` and `dist\textures` to the mod's root.
4. Enable the mod, tick `Starlight.esm` in the plugin list, and launch through SFSE.

## Settings

- **With OSF Settings** (optional, 1.3.0 for the preview pictures): open it (F10) and choose **Starlight - Ray Tracing**. It has the options below, applies them live and keeps them across saves. The Gameplay Options are then ignored. It also has **Start With Ray Tracing Off**: ray tracing stays off when the game starts, and **F8** turns it on (0.116.0).
- **In game:** Settings > Gameplay Options > **Starlight - Ray Tracing** has these options. They apply live, are saved with the game, and need `Starlight.esm`.
  - **Ray Tracing** (On / Off; Off is the same as F8).
  - **Ray Tracing Quality** (Low / Medium / High / Ultra / Insane, starts at Medium; the menu's choice overrides the ini's levels). Low has no ray-traced glass reflections; Insane is much slower than Ultra.
  - `iReflectionQuality=5` / `iShadowQuality=5` in the ini selects **Insane** (every range and count maxed, full-resolution GI; much slower) until the menu's quality is changed.
  - **Reflection Amount** has 5 equal levels (0.46.1; level 3 is the default, level 1 the old Low, level 5 the old Maximum).
  - Each switch's hint states its **performance impact** (0.44.1), from five benchmark places at Ultra, 2560x1440 (0.48.x): Reflections, Bounce Lighting and RT Lamps Medium (about 5 to 6 ms, +23-29% fps when off), Glass Reflections and Ray Reconstruction Low (about 1.5 to 1.8 ms, +7%), Sun Shadows Low (0.2 ms, +1%), Glass Refraction and Water Reflections Low (0.2 ms or less, +0-1%).
  - **Glass Refraction** On / Off (0.44.0): what you see through windows shifts a little, as through real glass. Off shows it straight. Works live.
  - One On / Off switch per effect: **Reflections**, **Bounce Lighting**, **RT Lamps**, **Sun Shadows**, **Glass Reflections**, **Water Reflections**, **Ray Reconstruction**. An effect switched Off stays off through quality changes, F8 and Ray Tracing Off/On.
- **Everything else:** `Starlight.ini`, next to the DLL. Every setting is explained in the file. The quality levels (`iReflectionQuality`, `iShadowQuality`) set the individual values unless they are `-1` (custom).

## Logs and reporting problems

- Plugin log: `Documents\My Games\Starfield\SFSE\Logs\Starlight.log`. It shows the settings, the scene size, `PERF` timing lines, and DRED reports after a GPU crash. Each game start moves the previous run's log to `Logs\Starlight Logs\`, named by the time that run ended. The newest 30 are kept.
- Crash logs: `Documents\My Games\Starfield\SFSE\Crashlogs\`
- **Ctrl+F8** wipes the ray-traced scene and rebuilds it (also done automatically after loads; `bResetOnLoad`).
- **Numpad .** (probe) logs what the ray through the crosshair hits and what blocks its sunlight. Take a screenshot at the same moment.
- **Overlay** (**F7**, `[Overlay]`; developers only: needs an empty `Starlight.dev` file next to the ini): a see-through, always-on-top window over the game with RT on/off, quality, fps, VRAM, RAM, the RT GPU time per pass, DLSS/RR/Frame Generation state, everything the soak monitor finds and every on-screen notification (newest first), and a second page (Ctrl+F7) listing every hotkey with its current setting. It never takes focus from the game; drag its title bar to move it (the position is saved), drag its bottom-right corner to resize it, and scroll with the mouse wheel. It needs borderless or windowed mode.
- **Soak monitor** (for long test runs, `[Soak] bSoakMonitor=1`): a second log, `Logs\Starlight Logs\Soak <start time>.log`, with a heartbeat every second (frame times, GPU time per pass, memory, scene and character counts), every shadow pop and flicker it sees on screen with what changed in the scene at that moment, automatic probes, hitches, loads and Ray Reconstruction changes. **Alt+Numpad .** marks a moment you saw something. `py -3 tools\soak_report.py` turns the newest soak log into a report (`.md` and `.html` next to the log).
- If something is missing, an on-screen warning says why once a save is loaded: a GPU without DXR 1.1 means RT stays off, and wrong Streamline files mean Ray Reconstruction stays off.

## Building

You need:
- Visual Studio 2022 Build Tools (MSVC);
- [xmake](https://xmake.io) 3.0 or newer;
- the Windows SDK 10.0.26100, and DXC 1.8.2502 for the shaders (`dxc_2025_02_20.zip` from the v1.8.2502 release of microsoft/DirectXShaderCompiler, unpacked to `..\dxc-1.8.2502\dxc`, or set `STARLIGHT_DXC`).

CommonLibSF and the Streamline headers are vendored in [external/](external/). Build from **PowerShell** (in Git Bash, xmake picks MinGW):

```powershell
powershell -ExecutionPolicy Bypass -File tools\build_shaders.ps1   # HLSL -> src\generated\*.h
xmake f -p windows -a x64 -m release -y
xmake -y
```

Output: `build\windows\x64\release\Starlight.dll`. Re-run the shader step whenever a file in `shaders/` changes. The generated headers are committed, so a C++-only change doesn't need it.

The Gameplay Options plugin and its script are built from source too:

```powershell
py -3 tools\make_options_esm.py
& "C:\Program Files (x86)\Steam\steamapps\common\Starfield\Tools\Papyrus Compiler\PapyrusCompiler.exe" SFRT_OptionsQuest -i="papyrus;<base sources>" -o="dist\Scripts" -f="<base sources>\Starfield_Papyrus_Flags.flg" -op
```

`<base sources>` is `Scripts\Source`, extracted from the Creation Kit's `Tools\ContentResources.zip`.

## Repository layout

| Path | Contents |
|---|---|
| `src/` | The plugin (C++23). `main.cpp`: load, settings, pass hooks, hotkeys. `DeviceHooks`: D3D12 device and descriptor tracking, DRED. `Blas`: BLAS/TLAS. `RtShadows`: sun shadows and the probe. `Reflections`: reflections, GI, lamps, glass, RR guides. `StreamlineHooks`: DLSS-RR. `GpuTimer`: profiler |
| `src/generated/` | Compiled shaders as C headers (from `tools/build_shaders.ps1`; don't edit) |
| `shaders/` | HLSL compute shaders |
| `dist/` | Files that ship: the ini, the esm, the compiled script, the OSF Settings page and its pictures (`tools/make_previews.py`) |
| `papyrus/` | Source of the options script |
| `tools/` | The shader build script, the esm generator, and the reverse-engineering scripts for PIX captures |
| `docs/` | [ARCHITECTURE.md](docs/ARCHITECTURE.md), [PLAN.md](docs/PLAN.md), [TESTING.md](docs/TESTING.md) (regression routine), [BENCHMARKS.md](docs/BENCHMARKS.md), [RT_FINDINGS.md](docs/RT_FINDINGS.md) (reverse-engineering notes), [HISTORY.md](docs/HISTORY.md) (old handoff notes), [OPEN_ISSUES_ARCHIVE.md](docs/OPEN_ISSUES_ARCHIVE.md) |
| `external/` | CommonLibSF (GPL-3.0) and the NVIDIA Streamline SDK headers (MIT) |

### Reverse-engineering tools

In `tools/`, run with `py -3 -I` on a PIX C++ export (`pixtool open-capture <capture.wpix> export-to-cpp <dir>`):

- `frame_map.py <export> [out.txt] [pso_names.tsv]`: the frame's passes, with their render targets and outputs.
- `pso_names.py <export> <shaderspc_dx12_105.fxp> [out.tsv]`: names every pipeline with Starfield's own shader technique names.
- `table_dump.py <export> <heap> <start> <count>`: which resources a descriptor table points at.
- `capture_data.py`: a library that reads resource contents out of an export.
- `extract_shader.py <export> <fxp> <pso> <out.dxbc>`: pulls a pipeline's shader out of the game's archive, for `dxc -dumpbin`.
- `cb_dump.py`, `records.py`, `mesh_dump.py`, `mesh_validate.py`, `scene_rebuild.py`, `pass_vtables.py`: decode and check Starfield's constant buffers, mesh and instance records, and render-pass vtables. They can also rebuild a captured scene as OBJ.

### Frame captures (PIX)

1. Install [PIX on Windows](https://devblogs.microsoft.com/pix/download/).
2. Disable ReShade-based mods (any `dxgi.dll` proxy, including leftovers in MO2's Overwrite).
3. Set `[Debug] bLoadPixGpuCapturer=1` and launch through MO2.
4. Press **F10** in game. The capture goes to `Documents\Starlight Captures\`.
5. Set `bLoadPixGpuCapturer` back to 0 afterwards.

## Versioning

`1.0.0` is the public launch. `0.B.0` marks a new feature, and every other change bumps the last number. The rules are in [AGENTS.md](AGENTS.md), and the history is in [CHANGELOG.md](CHANGELOG.md).

## License

Starlight is free software under the **GNU General Public License v3.0** (see [LICENSE](LICENSE)). It has to be: it compiles in [CommonLibSF](https://github.com/Starfield-Reverse-Engineering/CommonLibSF), which is GPL-3.0.

Third-party code in this repository:

- `external/commonlibsf`: CommonLibSF, GPL-3.0 ([COPYING](external/commonlibsf/COPYING)).
- `external/streamline/include`: NVIDIA Streamline SDK headers, MIT ([license.txt](external/streamline/license.txt)).

Not included: the NVIDIA Streamline and DLSS runtime DLLs (get them from NVIDIA's Streamline SDK), and any game files. Starfield is a trademark of Bethesda Softworks. This project isn't affiliated with Bethesda or NVIDIA.
