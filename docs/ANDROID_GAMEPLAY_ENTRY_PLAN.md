# Android Borderlands 2 Gameplay-Entry Gap Loop Plan

Repeatable workflow for unblocking the Android arm64 *Borderlands 2* path from `CLASS SELECT` -> `Confirm Character` -> gameplay entry on ReXGlue (`0.10.0` SDK + `0.11` codegen semantics backport in `android/patches/08-rexglue-codegen-0.11-semantics.patch`).

See [`AGENTS.md`](../AGENTS.md) for manifest, security, and publishing rules, and [`docs/VALIDATION.md`](VALIDATION.md) for dated run results.
For UE3 engine internals (`Core`, `Engine`, `GFxUI`, `UnCorSc` opcodes, movie teardown), use [`DemonRem/UnrealEngine3` (`2011` branch)](https://github.com/DemonRem/UnrealEngine3) as an external read-only reference via `gh`.

## 1. Gap Recovery (Deterministic 3-Way Closure)

From the newest device log (`<outdir>/logs/borderlands_*.log`) or observed `MISSING_FUNC` addresses:

```sh
# Dry-run inspection (disassembles seeds + computes 3-way closure)
python3 -B tools/register_closure.py --log /tmp/<run>/logs/borderlands_*.log --disasm
# Or by explicit VA(s):
python3 -B tools/register_closure.py --addr 0x82C077E8 --addr 0x82C893D8 --disasm

# Apply to borderlands_goty_manifest.toml (validates with tomllib)
python3 -B tools/register_closure.py --addr 0x82C077E8 --apply --comment "2026-11-22 Confirm Character gap"
```

Closure rules (implemented in `tools/register_closure.py`):
1. Unregistered `*exec*` pairs from active classes in `0x83960000–0x83980000` (excluding `AWillowPawn` bulk natives).
2. Adjacent unregistered `.rdata` vtable slots (`0x82200000–0x822C5000`) for any vtable containing a seed VA.
3. Direct `b` tail-branch targets in `[0x82340000, 0x83560000)` of newly added functions.

## 2. Codegen, Build & Install

```sh
bash android/codegen_goty.sh > /tmp/codegen.log 2>&1
ANDROID_HOME=/opt/android-sdk ANDROID_NDK_HOME=/opt/android-sdk/ndk/29.0.14206865 \
  JOBS=16 android/build_apk.sh install
```

Verify the newly registered symbol(s) appear as `DEFINE_REX_FUNC(sub_XXXXXXXX)` in `generated/default/borderlands_recomp*.cpp`.

## 3. State-Driven Gameplay-Entry Test

```sh
GP_TIMES="3 8 15 25 35 45" bash tools/test_gameplay_entry.sh /tmp/<run>
# Optional: one treatment CVAR and a specific device.
ADB_SERIAL=30c1f958 BL_TEST_CVAR=bl_a29d08_full BL_TEST_VALUE=false \
  bash tools/test_gameplay_entry.sh /tmp/<run>
# Optional: after hud_ready, hold forward for 45 s and exercise movement,
# aiming and actions to reach new areas and surface MISSING_FUNC.
EXERCISE_GAMEPLAY=1 TARGET=gameplay-hud \
  bash tools/test_gameplay_entry.sh /tmp/<run>
```

To record a manual touch session and replay it deterministically via `mnk_mode`
`adb` keyevents, set `bl_touch_input_log = true` in `borderlands.toml`, pull
the log, and convert it with `python3 -B tools/touch_log_to_adb.py --log <log>`.

`EXERCISE_GAMEPLAY=1` (or `true`) makes `gameplay_watch.py` hold the MOVE
touch stick forward for at least 45 s and, on observation-loop ticks, deliver
sprint (L3/`F`), jump (A/`Space`), use (X/`L`), melee (R3/`K`), fire (RT/`E`),
an AIM swipe, and skill (LB/`1`) through `input keyevent` so the held MOVE
pointer is never disturbed. The AIM swipe briefly releases and re-grabs the
MOVE stick because `input swipe` uses the same pointer id. Each delivered
action is recorded as an `exercise_action` event in `events.jsonl` and
`events.log`. The default is off, so existing runs are unchanged.

`tools/test_gameplay_entry.sh` now:
1. Copies the current device `borderlands.toml` to the run directory, applies `bl_intro_frameskip = true` and `bl_a29d08_full = true` idempotently, and optionally changes one `BL_TEST_CVAR`. It pulls the effective file back and requires a byte-for-byte match.
2. Cold-boots through `tools/start_new_game.sh` and `tools/gameplay_watch.py`. Input is sent only after two matching MAIN MENU, CLASS SELECT, or CONFIRM CHARACTER screen classifications; unknown screens and white transitions never receive input. A missed poll is retried only while the same verified source screen remains visible. The app is stopped before the pre-run config is captured, and the launch config is rechecked after the final stop.
3. Requires a fresh output directory. Captures `ng_intro.png`, `confirm_char.png`, and `gp_<t>s.png` across `GP_TIMES`. `post_confirm` requires the positive blue Windshear Waste intro signature after a delivered confirm; black, loading, launcher, and arbitrary unknown screens do not qualify. Observation timing starts after that signature and records actual as well as scheduled elapsed times. This still does **not** prove gameplay or HUD reach.
4. Uses `tools/run_log.py` to collect every new/touched log stem and rotation from the run snapshot, writes chronological composites and a manifest, and records machine-readable milestones in `run_result.json`.
5. Force-stops the app and restores the actual pre-run TOML (not a hardcoded backup), verifying the restored bytes before returning the verdict.

`BOOT_WAIT` and fixed START/A delays are no longer used. If `VK_ERROR_DEVICE_LOST` (`tu_knl_kgsl.cc:837`) occurs due to device thermal throttling, wait 60–90 s to cool down between runs. A timeout or `stuck` result is a harness/navigation failure to investigate, not evidence that the game passed.

## 4. Verify & Milestone Commit

- Require the explicit verdict and milestones:
  ```sh
  bash tools/verify_run.sh /tmp/<run> [0xADDR ...]
  ```
  Missing `run_result.json` is legacy **UNVERIFIED** evidence, not a pass. New `MISSING_FUNC` regressions require a baseline; an existing known seed is not automatically treated as a new regression.
- Inspect `<outdir>/ng_intro.png`, `<outdir>/confirm_char.png`, and `<outdir>/gp_*.png` visually alongside `run_result.json` and the complete log manifest.
- If new `MISSING_FUNC`s appear, repeat from Step 1.
- Current frontier (`1546` entries): Windshear Waste 3D intro reached through `+35 s` (`start-881-batch-r2`); next 32-function closure is queued in `borderlands_883.log`.

## 5. Repeated One-CVAR A/B

Use an isolated campaign directory and keep the same APK, driver, data, and observation settings:

```sh
python3 -B tools/ab_test.py \
  --cvar bl_a29d08_full --treatment-value false --pairs 2 \
  --out /tmp/ab_a29d08
```

Pair count must be even; two pairs run control → treatment → treatment → control (ABBA). Control omits the override; treatment changes only that CVAR from the common harness config. Names and value types are checked against `src/borderlands_cvars.*`, and the installed device APK must match `build/android/borderlands.apk`. `summary.json` records per-role milestone distributions and per-pair outcomes, effective/restored config hashes, APK/device identity, and infrastructure validity. Parsed configs must differ in exactly the selected key. For `gameplay-hud` campaigns it also records post-HUD FPS/command-CPU metrics, paired median deltas against predeclared guardrails, and a cross-arm `confirm_char.png` image verdict; the final scheduled gameplay frame is diagnostic-only. Milestone success alone is not a performance pass. A crash, navigator timeout, or milestone failure can be an experiment outcome; an outer harness timeout, config drift, incomplete logs, invalid records, or failed cleanup makes the paired evidence unusable. `post_confirm` remains a blue-intro milestone, not gameplay.
- On milestone completion (e.g. gameplay HUD / movement / save load), update `docs/VALIDATION.md`, run `pwsh -NoProfile -File scripts/check-publish.ps1 -All`, and commit locally (`git commit`) without pushing.
