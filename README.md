# Borderlands 2 (Xbox 360) — static recompilation (ReXGlue 0.10.0)

A project targeting native Windows and Android arm64 builds of the Xbox 360 *Borderlands 2* (Title ID `0x5454087C`; tested `game/default.xex` SHA-256 `0C30B8D4…`). It statically recompiles the game's PowerPC code with the [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk).

**This repository distributes no game code or data.** You need your own legally dumped copy of the game. The current development tree has a local `game.iso` and an extracted `game/` directory; both are ignored by Git. Codegen reads `game/default.xex`, not the ISO.

## Status

Borderlands 2 bring-up is in progress on Windows and Android arm64. On the tested Turnip setup, Android renders the main menu's 3D backdrop and cloudy sky, but foreground artifacts remain. See [android/README.md](android/README.md) for the tested settings and current status. Older revisions of this document described a historical *Borderlands 1* Windows bring-up; only Borderlands 2 is supported now.

## Windows build

1. **Install the prerequisites** (one time):
   - [LLVM/Clang](https://github.com/llvm/llvm-project/releases), installed to `C:\Program Files\LLVM` (`winget install LLVM.LLVM`)
   - CMake ≥ 3.25 (`winget install Kitware.CMake`) and Ninja (`winget install Ninja-build.Ninja`)
   - Visual Studio Build Tools with "Desktop development with C++" (for the Windows SDK)
   - PowerShell 7 is recommended; Windows PowerShell also works
2. **Use extracted game files.** The current development tree already has these in `game\`. For a fresh setup, extract your own `game.iso` there so that `game\default.xex` and `game\WillowGame\` exist. See [game/README.md](game/README.md).
3. **Run `build.bat`.** It checks the prerequisites, downloads and verifies the official ReXGlue SDK 0.10.0, recompiles your `default.xex`, and builds the game.
4. **Run `Play.bat`.** Logs go to `out\build\win-amd64-relwithdebinfo\logs\` and crash dumps to `...\crashdumps\`. Please attach both to bug reports.

Options: `build.bat -ForceCodegen` re-runs the recompile; `build.bat -SkipBuild` only runs codegen.

`build.bat` (via `scripts/Play-Setup.ps1`) compares your `game/default.xex` against the tested Borderlands 2 build and prints a non-fatal warning if it differs. The expected hash is recorded in [game/README.md](game/README.md).

## Android build

Android arm64 is an active Borderlands 2 target. With the extracted game files and Android SDK/NDK prerequisites in place, run:

```sh
android/codegen_goty.sh
android/build_apk.sh install
android/push_game.sh
```

The manifest and codegen wrapper retain `goty` in their filenames for compatibility, but their current target is Borderlands 2. See [android/README.md](android/README.md) for SDK setup, device deployment, GPU configuration, smoke-test capture, and current bring-up limitations.

## Development

| What | Where |
|---|---|
| Engineering writeup: toolchain, manifest rules, gap recovery, SDK bugs and workarounds, crash-debugging recipes; sections 0–10 are historical Borderlands 1 notes | [docs/REXGLUE_PORT_PLAYBOOK.md](docs/REXGLUE_PORT_PLAYBOOK.md) |
| Function-gap recovery scripts (XEX extract → candidates → classify → `functions_gaps.toml`) | [tools/gaps/](tools/gaps/) |
| Project-side hooks: input-race lock, async save-load fix, crash dumps, Android mount/wake/park/media/menu guards | [src/](src/) |
| Hook toggles and the central PPC-registry override list | [src/borderlands_cvars.h](src/borderlands_cvars.h), [src/hook_registry.cpp](src/hook_registry.cpp) |
| Android bring-up and device setup | [android/README.md](android/README.md) |
| Windows ReXGlue manifest + recovered function starts | [borderlands_manifest.toml](borderlands_manifest.toml), [functions_gaps.toml](functions_gaps.toml) |
| Build config | [CMakeLists.txt](CMakeLists.txt), [CMakePresets.json](CMakePresets.json), [generated/rexglue.cmake](generated/rexglue.cmake) (SDK boilerplate from `rexglue init`; everything else under `generated/` is produced locally and never committed) |
| Bounded test launcher | [scripts/launch_test.ps1](scripts/launch_test.ps1) |
| Publish guard | [scripts/check-publish.ps1](scripts/check-publish.ps1). Enable with `git config core.hooksPath .githooks` |

Manual Windows build:

```powershell
& tools\rexglue-sdk-bin\win-amd64\win-amd64\bin\rexglue.exe codegen borderlands_manifest.toml
cmake --preset win-amd64-relwithdebinfo
cmake --build --preset win-amd64-relwithdebinfo
```

## Legal

- Borderlands 2 is © Gearbox Software / 2K. This project is not affiliated with them.
- No game content is distributed.
- License: **BSD-3-Clause** for this repo's own code, scripts and docs; see [LICENSE](LICENSE). The ReXGlue SDK (downloaded, not included) is BSD-3-Clause with its own third-party notices. No game code, data or recompiled output is included, so you must supply your own legally obtained copy. Not legal advice.
