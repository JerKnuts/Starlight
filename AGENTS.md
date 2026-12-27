# Project maintenance rules

Read [HANDOFF.md](HANDOFF.md) first: it has the current state, paths, commands and the debugging playbook.

## Git

- **Never commit or push unless the owner says so in plain words**, and don't offer to. Commits go straight to `main` of the public repo.

## Versioning (`A.B.C`)

- `1.0.0` is the public launch. Until then the major number stays `0`.
- Bump **B** (`0.B.0`) for **every new feature** (owner, 2026-12-10): anything new a player or tester gets, including one that is off by default or a test tool such as the benchmark. Reset C to 0. The beta has no fixed version: it ships when the owner says so (2026-12-05).
- Versions 0.6.0 to 0.6.154 were recounted as 0.24.12 (mapping in the CHANGELOG). Numbers like 0.6.x in older notes and code comments are the old ones.
- Bump **C** (`0.B.C`) for **every** other update: fixes, diagnostics, tweaks, refactors. Every rebuild that changes behavior gets a new C.
- Keep these in sync on every bump: `VERSION`, `set_version` in `xmake.lua`, the version heading in `README.md`, a new `CHANGELOG.md` entry, and the "Current state" in `HANDOFF.md`.
- Always rebuild after a bump so the DLL's embedded version matches, then copy it to `C:\GTS\mods\[NoDelete] Starlight Dev\SFSE\Plugins\`. Copy `dist\Starlight.ini` too when it changed. Only install while Starfield is closed.
- After every build, also rebuild the tester zip: `py -3 tools/make_tester.py` (writes `build/tester/Starlight <version> Tester.zip`), and delete the older tester zips and folders in `build/tester/`.

## Changelog

- Add a dated entry at the top of `CHANGELOG.md` for every version, newest first.
- Say what changed and why, in plain language. Mention crashes fixed and anything the tester should check in-game.

## Docs

- `README.md`: what works, how to install, how to build, where the logs are. Keep it current.
- `HANDOFF.md`: current state, what is being tested, next steps. **Update it with every version bump and whenever an investigation changes direction**, so someone else can pick up the work cold.
- `docs/ARCHITECTURE.md`: how the plugin hooks the frame. Update it when a pass, hook or instance mask changes.
- `docs/RT_FINDINGS.md`: reverse-engineering notes about the game.
- `docs/PLAN.md`: the roadmap, beta checklist and open issues.
- Planned features: every feature idea found while researching goes into the "PLANNED FEATURES" group of `OPEN ISSUES.txt` (P numbers) and "Planned features from research" in `docs/PLAN.md`, the same day it is found. Keep the two in step and mark progress there.
- `OPEN ISSUES.txt`: the owner's running list of every open issue, plus recently closed ones and a testing reference. **Update it with every version**: add new problems, move fixed ones to "RECENTLY CLOSED" with the version, and keep the "As of version" line current.
- **Every new benchmark, the owner's or a tester's, goes into `docs/BENCHMARKS.md`** (owner, 2026-12-25), the same day: `py -3 tools/bench_table.py <tester zips or folders>` (the owner's Bench folders are read by themselves). Name testers and players by graphics card only, **in every file in the repository** (owner, 2026-12-26), never by user name: the repository is public.
- After every chunk the owner plays: read the whole `Starlight.log` (and the soak and light-watcher output), not only the lines for the feature under test. List what it shows (flicker, jumps, errors, slow passes) and make changes for it in the next version; put what can't be fixed yet in `OPEN ISSUES.txt`.

## Benchmark rounds

- The owner's benchmark runs only the steps the current test needs (owner, 2026-12-26): when a test row is added or a question is settled, update `kRound` in `src/main.cpp` to the rows under test. Run the full list only when the owner asks for a real benchmark (`kRound` empty). Testers and players get the menu settings and levels on NVIDIA, plus the AMD test rows on other cards (owner, 2026-12-26).

## Build

- Build from PowerShell (Git Bash makes xmake pick MinGW):
  - if anything in `shaders/` changed: `powershell -ExecutionPolicy Bypass -File tools\build_shaders.ps1`;
  - then `xmake f -p windows -a x64 -m release -y`;
  - then `xmake -y`.
- Output: `build/windows/x64/release/Starlight.dll`.
- After adding a root parameter or changing a shader's bindings, check the log for "pipeline unavailable" on the next run.

## Notes

- Target runtime is Starfield 1.16.244 only. The plugin refuses to load on any other version.
- Use `py -3` for Python (`python` is a Store stub that hangs).
