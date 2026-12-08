# Agent Guide

IMPORTANT: Prefer retrieval-led reasoning over pre-training-led reasoning for ReXGlue tasks. Where prose differs from scripts or CMake, verify against executable source.

## Project & References

- Active target is Android arm64 *Borderlands 2* (Xbox 360) on ReXGlue 0.10.0 (`game/default.xex`, Title ID `0x5454087C`, SHA-256 `0C30B8D4...`).
- `goty` in `borderlands_goty_manifest.toml`, `functions_gaps_goty.toml`, and `android/codegen_goty.sh` is a legacy filename identifier for the Android Borderlands 2 target, not Borderlands 1 GOTY.
- `game.iso` is only the source dump; codegen reads extracted `game/default.xex` plus `game/WillowGame/`. Keep the ISO and extracted files local and gitignored.

```text
[Docs & Tools Index]|root: .
|docs:{REXGLUE_PORT_PLAYBOOK.md (§0-10 historical, §11 current BL2), ANDROID_BORDERLANDS2_COMPLETION_PLAN.md, ANDROID_GAMEPLAY_ENTRY_PLAN.md, ANDROID_GAP_REPLAY_LOOP.md, ANDROID_MENU_RENDERING_PLAN.md, ANDROID_PERFORMANCE_PLAN.md, VALIDATION.md}
|android:{README.md, codegen_goty.sh, build_apk.sh, push_game.sh, run_test.sh, split_registry.py, patches/}
|src:{borderlands_cvars.h, borderlands_cvars.cpp, hook_registry.cpp, hook_utils.h, ue3_sdk_helpers.h, willow_sdk_layouts.h, engine_state_probe.cpp}
|tests:{tier_a_tests.cpp}
|tools:{README.md, title_watch.py, gameplay_watch.py, test_gameplay_entry.sh, test_android_harness.py, ab_test.py, run_log.py, verify_run.sh, register_closure.py, touch_log_to_adb.py, xex_info.py, reach_menu.sh, despejo_png.py, textura_png.py}
|scripts:{check-publish.sh}
```

| Target | Manifest | Codegen Command | Gap Strategy | Primary Verification |
| :--- | :--- | :--- | :--- | :--- |
| **Android arm64** | `borderlands_goty_manifest.toml` | `android/codegen_goty.sh` | Incremental runtime-proven `MISSING_FUNC` + `tools/register_closure.py` in `[entrypoint.functions.0xADDR]` | `android/build_apk.sh install` then `TARGET=gameplay-hud bash tools/test_gameplay_entry.sh <dir>` or `python3 -B tools/title_watch.py --out <dir>` |

## Build & Verification

Run only one codegen or build at a time (both write to `generated/default/`). There is no CI suite. Compile and run Android smoke tests when game files or a device are available; Android harness logic also has offline tests in `tools/test_android_harness.py`, `tools/test_xex_info.py`, `tools/run_log.py --self-test`, `tools/verify_run.sh --self-test`, and `tools/ab_test.py --self-test`. The rex-free path/address/predicate logic in `src/` has offline unit tests in `tests/tier_a_tests.cpp`: `bash tools/run_src_tests.sh` (no SDK, guest image, or device needed).

### Android Borderlands 2

```sh
android/codegen_goty.sh
ANDROID_HOME=/opt/android-sdk ANDROID_NDK_HOME=/opt/android-sdk/ndk/29.0.14206865 android/build_apk.sh install
android/run_test.sh 45
```

- Do not invoke raw `rexglue codegen` for Android. Always run `android/codegen_goty.sh` (splits the 59k-entry registry, patches unresolved intra-function branches, and preserves unchanged timestamps). Override the host binary with `REXGLUE` and SDK tree with `REXSDK_DIR`.
- Set `ANDROID_NDK_HOME` to the versioned NDK directory (e.g. `/opt/android-sdk/ndk/29.0.14206865`), not the `ndk/` root. Set `JOBS=<n>` to change the default 16-way Ninja build.
- `android/build_apk.sh` configures `build/android/game` only when `build.ninja` is absent; reconfigure after changing toolchain or SDK paths.
- `build_apk.sh` compiles `tools/rexglue-sdk-android` into `librexgpu-xenos.so` and `librexruntime.so`. Back up `tools/rexglue-sdk-android` with `cp -a` before editing SDK files or running `android/fetch_sdk.sh` (which wipes the destination), and verify packaged SHA-256/BuildID (`unzip -p build/android/borderlands.apk lib/arm64-v8a/librexgpu-xenos.so | sha256sum`) before interpreting runs.
- `android/run_test.sh` force-stops the app and clears logcat; never run it mid-session.
- Use `python3 -B tools/title_watch.py --out <dir>` (`--dry-run` to observe without input) to reach the menu. It holds START only on the verified warm/yellow BL2 title-card signature (legacy cyan fallback), re-checks at 1.2 s, and sends a second START at 3 s only if the title card is still up. Always inspect `final_candidate.png` for `MAIN MENU` text before claiming menu reach.
- For NEW GAME testing, use `tools/test_gameplay_entry.sh` and `tools/gameplay_watch.py` as documented in `docs/ANDROID_GAMEPLAY_ENTRY_PLAN.md`. Use fresh output directories. They send input only on verified source screens, collect all touched log stems/rotations, restore the actual pre-run TOML, and write `run_result.json`; `post_confirm` requires the blue Windshear intro and is not a gameplay claim. Use `tools/ab_test.py` for repeated one-CVAR A/B pairs rather than comparing unrelated single runs.
- For GPU/EDRAM/texture dump inspection, run `python3 -B tools/despejo_png.py --selftest` or `python3 -B tools/textura_png.py --selftest` first.
- **Validate load and level transitions with screenshots, not just device data or pixel classifiers.** A load is not closed because a save file opened or a log line appeared. Capture the screen after the input and require a visible gameplay HUD (health/shield, ammo, minimap, objective, crosshair) or a literal description from a vision-capable subagent. A save-menu frame, a loading card, `unknown`, or a dark screen is not evidence of a stall. The 2026-11-26 save/load gate was a false positive: the classifier called the dark gameplay frame `unknown`, the Windshear loading card `title`, and `hud_ready` is absent from both the app log and the filtered logcat, so the screenshots are the gameplay evidence. Keep the screenshots in the run output.

## Procedural Workflows

### Adding or Modifying a Project Hook (`src/`)

1. **Declare & define a hot-reload CVAR toggle** in `src/borderlands_cvars.h` and `src/borderlands_cvars.cpp` (`bl_<feature>`) so the workaround can be A/B tested via `borderlands.toml` or CLI without rebuilding.
2. **Implement the hook** in `src/<name>.cpp` using `src/hook_utils.h` helpers (`GuestPtr`, `ReadGuestU32`, `ReadGuestCString`, `CappedLog`). Never dereference `TranslateVirtual` directly without `IsReadableGuestRange` / `GuestPtr` validation, and never mutate guest caller buffers in place when rewriting paths.
3. **Register dynamic ordinal overrides** in `src/hook_registry.cpp` (`RegisterPPCOverrides` + `REX_EXTERN`) if the guest can resolve the export dynamically via `XexGetProcedureAddress`.
4. **Wire the source file into the Android build**: `android/app/src/main/cpp/CMakeLists.txt` (`add_library(main SHARED ...)`).
5. **Allow-list any new file** in `.gitignore` if it does not match an existing `!/src/*.cpp` or `!/src/*.h` rule.

```cpp
#include <rex/hook.h>
#include "borderlands_cvars.h"
#include "hook_utils.h"

namespace {
borderlands::hooks::CappedLog g_log("MyExport");
u32 MyExport_guarded(u32 guest_ptr) {
  auto* val = borderlands::hooks::GuestPtr<uint32_t>(guest_ptr);
  if (!val) return 0xC0000005u;
  if (g_log()) REXKRNL_INFO("[borderlands] MyExport ptr={:08X}", guest_ptr);
  return 0;
}
}  // namespace

REX_HOOK_RAW(__imp__MyExport) {
  if (REXCVAR_GET(bl_my_export_stub)) {
    rex::ppc::HostToGuestFunction<MyExport_guarded>(ctx, base);
  }
}
```

## Editing & Diagnostic Rules

- **Don't** hand-edit `generated/default/`; it is gitignored derivative output. **Do** put durable fixes in manifests, `src/`, or `android/codegen_goty.sh`. `generated/rexglue.cmake` is the only tracked file under `generated/`.
- **Don't** place top-level `[functions]` tables in `borderlands_goty_manifest.toml` (the loader silently ignores them). **Do** use `[entrypoint.functions.0xADDRESS]` with `name = "sub_XXXXXXXX"` (8 uppercase hex digits) in main manifests, and plain `[functions.0xADDRESS]` only in files listed under `[entrypoint] includes = [...]`.
- **Don't** bulk-import `functions_gaps_goty_all.toml` or `functions_gaps_goty_final.toml` or register null/heap/garbage addresses (`0x0`, `0x94...`, `0x417A95A5`). **Do** add only runtime-proven guest code addresses and statically verified closures from `artifacts/gaps/default_image.pe`: (1) unregistered `*exec*` pairs from active classes in the `0x83960000–0x83980000` native tables (excluding bulk `AWillowPawn` natives), (2) direct `b` tail-branch targets of newly added functions, and (3) adjacent unregistered `.rdata` vtable slots near runtime-proven `MISSING_FUNC`s (always checking `tomllib` validity and `0` unregistered tail targets). `0x82A29D08` (`UGearboxGlobals.execGetGearboxAIFactory`) is registered alongside the `0x82382D78` opcode-0x04 prefix dispatcher, with the full accessor body gated by `bl_a29d08_full` (`src/load_fail_probe.cpp`), because the full body without the dispatcher reproduced the `UnCorSc.cpp` opcode-4 fatal on NEW GAME load.
- **Don't** modify `src/movies_intro_skip.cpp` to match `Attract`. **Do** keep it scoped strictly to startup cards (`megaintro`, `nvidia`, `startup`, `2k_logo`, `gearbox_logo`, `_int`), because `Attract.bik` must run for the title/menu transition.
- **Don't** add unbounded per-call logging in hot guest loops or leave `gpu_traco_*` dump CVARs enabled (they evict boot evidence from the logcat ring and fill device storage). **Do** use `borderlands::hooks::CappedLog` or a strict first-N counter, and check device `files/home/borderlands.toml` before diagnosing runs.
- **Don't** run `adb shell pm clear com.borderlands.recomp` to switch GPU drivers or reset state. **Do** move or back up `files/drivers/turnip/libvulkan_freedreno.so` and any driver `.zip` under `files/drivers/` directly so game data and caches remain intact.
- **Don't** dump full runtime logs into tool output. **Do** search for `FATAL`, `MISSING_FUNC`, `unregistered function`, or `VK_ERROR_DEVICE_LOST`, then read a short tail (see `docs/REXGLUE_PORT_PLAYBOOK.md` §6).

## Publishing Guard

`.gitignore` is a classic deny-list of file types and trees: game data (`game/`, `*.iso`, `*.xex`, `*.pe`, `*.xxx`/`*.tfc`/`*.upk`/`*.bik`), recompiled output (`generated/` except `generated/rexglue.cmake`), build output (`out/`, `build/`, CMake/Gradle scratch, `*.apk`, `*.so`, `*.exe`/`*.dll` and friends), the vendored SDK tree (`tools/rexglue-sdk*/` — local SDK changes ship as patches under `android/patches/`), analysis artifacts (`artifacts/`, `*.dmp`, `*.log`, `*.bin`), signing keys, gap-analysis scratch (`functions_gaps_goty_{all,final}.toml`, `tid`), and editor noise. Everything else is visible by default, so review what `git add` picks up. Never stage game files, `.xex`/`.pe` binaries, `generated/default/`, SDK trees, build outputs, logs, crash dumps, or personal paths — `scripts/check-publish.sh` refuses all of those regardless of `.gitignore`.

Enable hooks once per clone and verify the index before committing or publishing:

```sh
git config core.hooksPath .githooks
sh scripts/check-publish.sh --all
```

