# Borderlands (Xbox 360) — PC static recompilation (ReXGlue 0.10.0)

A native Windows build of the Xbox 360 *Borderlands*. It is produced by statically recompiling the game's PowerPC code with the [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk).

**This repository contains no game code or data.** You need your own legally dumped copy of the game. The build recompiles *your* `default.xex` on your machine.

Status (tested on Windows 11, relwithdebinfo build):
- Working: boot, intro movies, menus, gameplay, loading a save.
- Not yet tested: quitting to the main menu and loading again.

---

## Just want to play

1. **Install the prerequisites** (one time):
   - [LLVM/Clang](https://github.com/llvm/llvm-project/releases), installed to `C:\Program Files\LLVM` (`winget install LLVM.LLVM`)
   - CMake ≥ 3.25 (`winget install Kitware.CMake`) and Ninja (`winget install Ninja-build.Ninja`)
   - Visual Studio Build Tools with "Desktop development with C++" (for the Windows SDK)
   - PowerShell 7 is recommended; Windows PowerShell also works
2. **Add your game files.** Copy your dumped Borderlands files into `game\` so that `game\default.xex` and `game\WillowGame\` exist. See [game/README.md](game/README.md).
3. **Run `build.bat`.** It will:
   - check the prerequisites
   - download the official ReXGlue SDK 0.10.0 and verify its SHA-256
   - recompile your `default.xex` (about 5–6 min)
   - build the game (about 10–15 min)
4. **Run `Play.bat`.** Logs go to `out\build\win-amd64-relwithdebinfo\logs\` and crash dumps to `...\crashdumps\`. Please attach both to bug reports.

Options: `build.bat -ForceCodegen` re-runs the recompile; `build.bat -SkipBuild` only runs codegen.

## Development

| What | Where |
|---|---|
| Full engineering writeup: toolchain, manifest rules, gap recovery, SDK bugs and workarounds, crash-debugging recipes | [docs/REXGLUE_PORT_PLAYBOOK.md](docs/REXGLUE_PORT_PLAYBOOK.md) |
| Function-gap recovery scripts (XEX extract → candidates → classify → `functions_gaps.toml`) | [tools/gaps/](tools/gaps/) |
| Project-side hooks: input-race lock, async save-load fix, crash dumps | [src/](src/) |
| ReXGlue manifest + recovered function starts | [borderlands_manifest.toml](borderlands_manifest.toml), [functions_gaps.toml](functions_gaps.toml) |
| Build config | [CMakeLists.txt](CMakeLists.txt), [CMakePresets.json](CMakePresets.json), [generated/rexglue.cmake](generated/rexglue.cmake) (SDK boilerplate from `rexglue init`; everything else under `generated/` is produced locally and never committed) |
| Bounded test launcher | [scripts/launch_test.ps1](scripts/launch_test.ps1) |
| Publish guard | [scripts/check-publish.ps1](scripts/check-publish.ps1). Enable with `git config core.hooksPath .githooks` |

Manual build:

```powershell
& tools\rexglue-sdk-bin\win-amd64\win-amd64\bin\rexglue.exe codegen borderlands_manifest.toml
cmake --preset win-amd64-relwithdebinfo
cmake --build --preset win-amd64-relwithdebinfo
```

## Legal

- Borderlands is © Gearbox Software / 2K. This project is not affiliated with them.
- No game content is distributed.
- License: **BSD-3-Clause** for this repo's own code, scripts and docs; see [LICENSE](LICENSE). The ReXGlue SDK (downloaded, not included) is BSD-3-Clause with its own third-party notices. Borderlands is (c) Gearbox Software / 2K Games; no game code, data or recompiled output is included, so you must supply your own legally obtained copy. Not legal advice.
