# Agent Guide

## Project and references

- The active targets are Windows and Android arm64 builds of Borderlands 2 on ReXGlue 0.10.0. Windows uses `borderlands_manifest.toml`; Android uses the legacy-named `borderlands_goty_manifest.toml` and `android/codegen_goty.sh`. `goty` filenames do not denote a separate Borderlands 1 GOTY target, and the manifests are not interchangeable.
- The local `game.iso` is only the source dump; codegen consumes the already-extracted `game/default.xex` plus game data. Keep the ISO and extracted files local and ignored.
- IMPORTANT: Prefer retrieval-led reasoning over pre-training-led reasoning for ReXGlue tasks.
- Use `docs/REXGLUE_PORT_PLAYBOOK.md` for gap recovery, manifest rules, SDK workarounds, and crash recipes; sections 0–10 are historical Borderlands 1 data and section 11 is current Borderlands 2 guidance. Use `android/README.md` for current Android status and device/GPU setup. Where prose differs from scripts or CMake, verify against the executable source.

## Build and verification

Run only one codegen/build at a time. Close `borderlands.exe` before a Windows link. There is no repository unit-test or CI suite; compile the affected target and use the platform smoke test when its game files/device are available.

### Windows Borderlands 2

```bat
build.bat
build.bat -ForceCodegen -SkipBuild
cmake --build --preset win-amd64-relwithdebinfo --target borderlands
```

- `build.bat` checks prerequisites, downloads the pinned SDK, runs codegen when needed, then configures and builds. `-ForceCodegen` forces regeneration; `-SkipBuild` stops after codegen. The focused CMake build requires prior setup and generated sources.
- `scripts/Play-Setup.ps1` still contains the legacy Borderlands 1 XEX hash. Expect its non-fatal warning for the current Borderlands 2 XEX documented in `game/README.md`; do not replace the input to satisfy that stale comparison.
- For a manual fresh build, run codegen before `cmake --preset win-amd64-relwithdebinfo`. `generated/rexglue.cmake` includes `generated/default/sources.cmake` only if it exists at configure time; otherwise configure again after codegen.
- Smoke test from the repo root:

  ```powershell
  pwsh -NoProfile -File scripts/launch_test.ps1 -Exe out/build/win-amd64-relwithdebinfo/borderlands.exe -GameDir game -Secs 90
  ```

  The launcher leaves the game running on timeout. Only use `-KillOnTimeout` for a confirmed unattended run. Logs and dumps are under the executable's `logs/` and `crashdumps/` directories.

### Android Borderlands 2

```sh
android/codegen_goty.sh
android/build_apk.sh install
android/run_test.sh 45
```

- Always use the legacy-named `android/codegen_goty.sh` for Android rather than invoking generic codegen: it also splits the registry, applies required generated-code branch fixes, and preserves unchanged timestamps for incremental Ninja builds. `REXGLUE` overrides its host tool; `REXSDK_DIR` overrides the Android SDK source tree.
- Codegen is a host step; Android CMake cannot produce it. `android/build_apk.sh` requires existing generated sources plus the Android SDK/NDK described in `android/README.md`. Set `JOBS=<n>` to change its default 16-way native build.
- Both platforms write the same `generated/default/`. Switching between Windows and Android manifests/codegen invalidates the other platform's generated tree; regenerate with the correct workflow before building again.
- `build_apk.sh` only configures `build/android/game` when `build.ninja` is absent. Reconfigure that tree after changing toolchain or SDK paths; do not assume the wrapper picks up cache-affecting changes.
- `ANDROID_NDK_HOME` must name the versioned NDK directory (e.g. `/opt/android-sdk/ndk/29.0.14206865`), not the `ndk/` root, or `android/build_apk.sh` fails its toolchain prerequisite check. If it is exported pointing at the root, override it on the command line.
- `build_apk.sh` compiles the local SDK sources (`tools/rexglue-sdk-android`) into `librexgpu-xenos.so`; project-only rebuilds pick up uncommitted SDK edits. Check packaged strings/BuildID before interpreting a run, and back up SDK files before editing them.
- `run_test.sh` force-stops the app, clears logcat, then captures a screenshot and logs under `artifacts/android/`; it does not assert that the title screen was reached. Do not use it over an interactive device session without warning.
- `tools/title_watch.py` is the reliable menu-reach trigger (Python 3 + Pillow + `adb`): it watches screencaps and sends Enter/START **only** on the verified BL2 title-card signature (center cyan fraction > 0.05 and outer cyan < 0.01; attract video and teal/black menu bands do not match). On a hit it presses START, re-checks after 1.2 s, and only presses again at the 3 s mark if the title is still up (a blind second START can back out of the menu). It never presses on the menu, so it cannot confirm NEW GAME. Usage: `python3 -B tools/title_watch.py --out <dir>`; `--dry-run` watches without pressing. After a run, view `final_candidate.png` and require MAIN MENU text before any verdict.
- The startup/intro movie skip (`src/movies_intro_skip.cpp`) fakes completion only for the named startup cards (`megaintro`, `nvidia`, `startup`, `2k_logo`, `gearbox_logo`, `_int`); it deliberately never matches `Attract`, which must play for the title/menu flow. It affects boot time only, not rendering.

## Editing rules

- Never hand-edit `generated/default/`; it is derivative game code and is ignored. Put durable fixes in a manifest, `src/`, or `android/codegen_goty.sh`. `generated/rexglue.cmake` is generated SDK boilerplate and the only generated file eligible for commit.
- Main manifests must use `[entrypoint.functions.0xADDRESS]`; top-level `[functions]` there is silently ignored. Plain `[functions.0xADDRESS]` tables belong in files listed by `[entrypoint] includes = [...]`. Name recovered functions `sub_` plus eight uppercase hex digits.
- For PC gaps, run the batch pipeline in playbook section 4 instead of discovering one address per launch. For Android Borderlands 2, add runtime-proven `MISSING_FUNC` code addresses to the live manifest; do not bulk-import the experimental `functions_gaps_goty_all.toml` or `functions_gaps_goty_final.toml`, and reject null/heap-like values.
- Shared hooks in `src/` must be registered in both `CMakeLists.txt` and `android/app/src/main/cpp/CMakeLists.txt`. Follow the existing export-shadowing pattern for project-side SDK workarounds.
- `android/fetch_sdk.sh` deletes and replaces the local SDK tree. Back up local SDK work before running it. Avoid `adb shell pm clear com.borderlands.recomp` without a data/cache restore plan.
- Keep `README.md`, `android/README.md`, and the playbook aligned with verified build or runtime behavior changes.

## Publishing and diagnostics

- `.gitignore` is a strict allow-list: explicitly allow-list each new distributable source/script/config file, or it remains invisible to Git. Keep game files, extracted XEX/PE data, `generated/default/`, SDK trees, build output, logs, dumps, and personal absolute paths out of the index.
- Enable the publish guard once per clone with `git config core.hooksPath .githooks`. Check the full index before publishing:

  ```sh
  pwsh -NoProfile -File scripts/check-publish.ps1 -All
  ```

  The guard also rejects tracked files over 512 KiB and common binary/personal-path patterns.
- Do not dump large runtime logs into tool output. Search for focused signatures such as `FATAL`, `MISSING_FUNC`, or `unregistered function`, then inspect a short tail; see playbook section 6 for crash-specific workflows.
