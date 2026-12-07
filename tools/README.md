# tools\

## Android runtime harness

All device runners are Android-only and require `adb`, an installed APK, and game data.
Python screenshot tools also require Pillow. Run them sequentially; they may force-stop the
app, but never clear app data, saves, caches, or persistent file logs. Cold boots clear the
logcat ring before live capture; persistent run logs are never deleted. `ADB_SERIAL=<serial>` selects a
device when more than one is connected. Use a fresh, empty output directory for every run;
reused evidence is rejected rather than treated as current.

- `reach_menu.sh` - cold boot toward MAIN MENU using `title_watch.py`; captures boot/menu
  candidates and live-filtered diagnostics. Usage: `tools/reach_menu.sh [outdir]`. Inspect the
  final image for MAIN MENU text; a screenshot or watcher exit alone is not acceptance.
- `menu_profile.py preflight` - validates ADB, the device TOML, and the exact Perfetto CPU/
  native-heap/GPU/scheduler configuration with a one-second trace. It never boots or stops the
  app. Run this before a device capture: `python3 -B tools/menu_profile.py preflight --serial
  <serial>`.
- `menu_profile.py capture` - profiles a verified MAIN MENU. Without `--cvar/--value`,
  it profiles an already-running menu. With one, it first writes and verifies the effective
  override TOML, force-stops and cold-starts the app, uses `title_watch.py` to reach MAIN MENU,
  and verifies the menu with two matching classifications before capture. Either path records
  memory/CPU/GPU/thermal telemetry and a Perfetto trace and restores the original TOML
  byte-for-byte on success and failure. Usage:
  `python3 -B tools/menu_profile.py capture --serial <serial> --duration 30 --out <fresh-dir>`.
  Add `--cvar <name> --value <typed-value>` for one temporary override; without it,
  `gpu_command_wait_untimed` and `perf_baseline` remain at their device defaults. Raw traces and
  run evidence stay in the output directory.
- `summarize_menu_profile.py` - turns a capture into `menu_profile_summary.json` and
  `menu_profile_summary.md`, including memory growth, GPU allocation, per-thread CPU, thermal,
  FPS/command-CPU windows, cleanup state, and screened stability findings. Usage:
  `python3 -B tools/summarize_menu_profile.py <capture-dir>`.
- `profile_menu.sh` - one-command cold boot, verified capture, and summary. Usage:
  `ADB_SERIAL=<serial> tools/profile_menu.sh <fresh-out-dir> [duration-seconds]`. It uses the
  same no-input-after-menu `reach_menu.sh` flow; `menu_profile.py capture` still requires two
  matching MAIN MENU classifications before tracing.
- `summarize_menu_trace.py` - runs scoped Trace Processor SQL for app/system CPU, hot threads,
  leaf callstacks, native-heap dumps, GPU-memory counters, and trace stats. Usage:
  `TRACE_PROCESSOR=/path/to/trace_processor python3 -B tools/summarize_menu_trace.py
  <capture-dir>`. `profile_menu.sh` invokes it automatically when `TRACE_PROCESSOR` or a
  `trace_processor` executable is available.
- `test_menu_profile.py` / `test_menu_trace.py` - offline parser, CPU-delta, synthetic-report,
  fake-ADB preflight, fake-device no-override and cold-boot/override lifecycle (config push
  before `am start`, title navigation, and menu verification), and trace-query tests. The
  preflight test proves no boot/force-stop command is issued. Run with
  `TMPDIR=/tmp/opencode python3 -B tools/test_menu_profile.py -v` and
  `TMPDIR=/tmp/opencode python3 -B tools/test_menu_trace.py -v`.
- `title_watch.py` - sends sustained START only on the verified title signature: the current
  warm/yellow center logo or the legacy cyan fallback, both with a dark outer ring. It rechecks
  before a second press and never intentionally confirms NEW GAME. Usage:
  `python3 -B tools/title_watch.py --out <dir>` (`--dry-run`, `--no-exit`, `--serial`, and
  `--max-seconds` are available). `final_candidate.png` remains a hint requiring visual review.
- `gameplay_watch.py` - state-driven MAIN MENU -> CLASS SELECT -> CONFIRM CHARACTER ->
  post-confirm navigator. Two matching frames are required before a milestone or press; unknown
  screens and white transitions receive no input. MAIN MENU sends one 20 ms `Shift+Down` chord and
  requires the NEW GAME highlight before A; a missing highlight fails safely. A missed press is
  retried only while the same source screen remains visible. `post_confirm` requires the positive blue Windshear Waste
  intro signature after a successfully delivered confirm; black/loading/unknown frames do not
  qualify. It is not a gameplay/HUD claim. Observation timestamps start after that signature
  and record both scheduled and actual elapsed times. Useful offline checks: `--selftest` and
  `--classify <png>`.
- `start_new_game.sh` - cold boot to CLASS SELECT through the state navigator; `MENU_ONLY=1`
  stops at MAIN MENU and `--no-restart` uses the current session. It snapshots run logs before
  launch and writes `gameplay_result.json`, timestamped events, and live-filtered `events.log`
  so early fatal/missing-function evidence survives logcat ring rotation.
- `test_gameplay_entry.sh` - runs the complete NEW GAME path and post-confirm observations.
  Usage: `GP_TIMES="3 8 15 25 35" bash tools/test_gameplay_entry.sh <outdir>`. It saves the
  actual pre-run TOML, applies the common CVARs idempotently, verifies the effective on-device
  bytes, restores the original TOML afterward, and writes `run_result.json`. For a one-variable
  treatment, set `BL_TEST_CVAR=bl_name BL_TEST_VALUE=true`; omit both for the control.
  `VERIFY_RUN=0` skips the final verifier and is therefore not a verified pass.
  `EXERCISE_GAMEPLAY=1` with `TARGET=gameplay-hud` holds MOVE forward for at least
  45 s after `hud_ready` and taps sprint/jump/use/melee/fire/skill plus an AIM swipe,
  logging each delivered action as an `exercise_action` event; the default is off.
  `PHASE0_INPUT_PROBE=1` sends one unbound Shift key at fixed menu and HUD poses;
  `PHASE0_BASELINE_INTERVAL_S=1..60` overrides the default 30 s aggregate interval
  for dedicated latency captures.
- `run_log.py` - run-scoped device log collection. `snapshot --out <dir>` records the initial
  stems; `collect --snapshot <dir>/log_snapshot.json --out <dir>/logs` pulls every new/touched
  rotation, writes oldest-to-newest composites per stem, and records a snapshot-bound manifest
  with composite/raw hashes. Pre-snapshot bytes on reused inodes are excluded; vanished or
  changing rotations and empty collections fail. Snapshots/collections are read-only on the
  device. Use the manifest, not just the newest log, when diagnosing a run.
- `verify_run.sh` - converts a completed gameplay run into an explicit verdict using
  `run_result.json`, required milestones, screenshots, config restoration, and a complete
  run-log manifest. Missing screenshots after a timeout/crash are outcome evidence, not
  infrastructure failure; a passing run still requires every mandatory screenshot.
  Legacy directories without a verdict are reported UNVERIFIED, never passed.
  Use `--baseline <log-or-run-dir>` to fail on newly introduced MISSING_FUNC addresses; without
  a baseline, existing/expected addresses remain diagnostics rather than automatic regressions.
- `ab_test.py` - repeated one-CVAR control/treatment pairs with ABBA ordering, identical input
  and observation settings, isolated run directories, config/APK-drift checks, and milestone
  distributions. Project `bl_*` and typed SDK CVARs are accepted; names and value types are
  checked against `src/borderlands_cvars.*` and the Android SDK sources. The
  installed device APK must match `build/android/borderlands.apk`. Example:
  `python3 -B tools/ab_test.py --cvar bl_a29d08_full --treatment-value false --pairs 2 --out
  /tmp/ab_a29d08`. Use `--target gameplay-hud --gp-times "30 60" --duration 120`
  for runtime placement/audio comparisons. For load-save comparisons, select
  `--target continue-hud --harness tools/test_continue_replay.sh` and pass the same recording to
  every arm with `--harness-env CONTINUE_REPLAY_LOG=<session.log>`; `--serial <serial>` selects the
  device. `--harness-env NAME=VALUE` is repeatable, applies identically to every run, and is stored
  in `plan.json`; `POST_HUD_SECONDS=25` is another useful harness setting. The CONTINUE verifier
  requires `gameplay_hud`, `title_card.png`, and `gameplay_hud.png`, with no NEW GAME milestones or
  timed-GP screenshots. Its required cross-arm image gate is `title_card.png`; the HUD is
  diagnostic-only. The CONTINUE harness owns the effective config and restores the original TOML,
  while `replay_continue_save.py` runs in embedded mode and never writes that config. Use two pairs
  only for a screen and at least four when confirming a change or resolving noisy pair deltas.
  Pair count must be even; two pairs execute control, treatment,
  treatment, control. Only treatment applies the named override, and parsed configs must differ
  in exactly that key. `summary.json` separates experiment outcomes from infrastructure validity;
  outer harness timeouts, invalid records, and incomplete cleanup/log collection invalidate the
  campaign. Navigator timeouts remain valid negative outcomes. For boot pipeline pressure,
  apply `android/patches/09-vulkan-pipeline-pressure.patch`, rebuild, then compare the default
  auto thread count with one compiler thread:
  `python3 -B tools/ab_test.py --cvar vulkan_pipeline_creation_threads --treatment-value 1 --pairs 2 --cooldown 90 --out /tmp/ab_pipeline_threads`.
  The harness enables `vulkan_pipeline_pressure_log=true` in both arms; inspect
  `[pipeline-pressure]` lines alongside `VK_ERROR_DEVICE_LOST` and milestone timing.
  After the campaign, `python3 -B tools/summarize_pipeline_pressure.py <outdir>`
  groups thread counts, preload duration, queue depth, compile latency, and
  device-loss evidence by role; `--json` emits the full per-run data.
  `summary.json` also includes correctness, post-HUD performance, and cross-arm image verdicts.
  Defaults reject median paired regressions above 5% for mean frame time/command CPU and 10% for
  the worst FPS window; a neutral pass keeps the experimental default off. The current FPS log
  exposes 5-second mean/worst windows, not per-frame p99, so this is not a p99 verdict. The
  gameplay image gate compares `confirm_char.png`; the final scheduled `gp_<time>s.png` is
  diagnostic-only because animation timing can differ. Both use RGB MAE/RMSE and a 64-bit
  perceptual hash; animated intro/HUD frames are not pixel gates.
- `test_ab_perf_verdicts.py` - offline tests for FPS parsing, paired deltas, guardrails, image
  comparison, and campaign screen decisions. Run with `python3 -B tools/test_ab_perf_verdicts.py`.
- `ab_perf_verdicts.py` - recomputes performance/image verdicts for an existing campaign and
  writes `verdicts.json`: `python3 -B tools/ab_perf_verdicts.py <campaign-dir>`.
- `touch_log_to_adb.py` - converts `[borderlands][touch]` lines (recorded with
  `bl_touch_input_log = true` in `borderlands.toml`) into deterministic
  `adb shell input` replay scripts using `mnk_mode` keybindings. Run
  `python3 -B tools/touch_log_to_adb.py --selftest` for offline checks. Use
  `--tap-ms 20` for recorded sessions: the default `150` turns any press shorter
  than 150 ms into a 1 ms tap that the guest never samples.
- `replay_continue_save.py` - replays a recorded CONTINUE (load-save) session on the current
  save: cold boot, wait for the verified title card with no input, run the recorded timeline,
  require the engine's `[borderlands][state] hud_ready` marker, restore the device TOML, and
  write `replay_result.json`. Usage: `python3 -B tools/replay_continue_save.py --log
  <session.log> --out <fresh-dir> [--serial <serial>]`. It refuses a `--tap-ms` that would
  collapse the shortest recorded press. Run `python3 -B tools/replay_continue_save.py
  --selftest` for offline checks.
- `android_cvar.py` - helper for idempotent, duplicate-free, TOML-valid CVAR updates in a local
  config copy. It is not invoked against the device file directly. `--selftest` runs offline
  checks.
- `test_android_harness.py` - offline fake-ADB integration tests for the full shell lifecycle:
  successful verdicts, stale stage-two output, launch-config tampering, restore failure, and
  reused-output rejection. Run `TMPDIR=/tmp python3 -B tools/test_android_harness.py -v`.

## Generated-code checks

- `codegen_postprocess.py patch <generated-dir>` repairs unresolved branch and
  self-loop stubs only when the destination label is inside the same generated
  function. `--check` fails without writing if a repair or unresolved stub remains.
- `codegen_postprocess.py audit-hooks --source src --check <generated-dir>` fails
  when a direct `__imp__sub_*` call bypasses a project `REX_HOOK_RAW(sub_*)` hook.
  `--write` routes those calls through the overridable symbol. The Android codegen
  wrapper runs both checks after codegen and registry splitting.
- `codegen_fingerprint.py --root . --manifest <manifest> --rexglue <binary> --out
  <generated-dir> --check` skips codegen only when the XEX, manifest/includes,
  generator, SDK codegen inputs, and post-processing scripts are unchanged.
  `--write` records the successful fingerprint; `android/codegen_goty.sh --force`
  bypasses the check.
- `TMPDIR=/tmp/opencode python3 -B tools/test_codegen_postprocess.py -v` runs
  synthetic red/green tests for same-function repair, idempotence, hook discovery,
  bypass detection, and rewrite behavior without game data or the SDK.
- `TMPDIR=/tmp/opencode python3 -B tools/test_codegen_fingerprint.py -v` runs
  synthetic tests for stable hashes and invalidation after manifest, generator,
  SDK, script, or required-output changes.
- `TMPDIR=/tmp/opencode python3 -B tools/test_summarize_pipeline_pressure.py -v`
  runs synthetic tests for pressure-metric parsing, duplicate-log suppression,
  and role grouping.

## Device-free renderer policy tests

- `run_perf_policy_tests.sh` - builds and runs synthetic tests for bounded cache records, pipeline admission, immutable publication, and baseline sample summaries. Requires the local SDK headers but no guest image or device. Use `--benchmark` for cache/admission/publication microbenchmarks, `PROFILE=1` for gprof instrumentation, and `CXX=clang++ SANITIZE=thread` for the concurrent publication stress test.
- `phase0_baseline.py` - summarizes `[perf-baseline]`, pipeline-pressure, audio, config, input probes, raw aggregate samples, and image evidence from a gameplay run into `phase0.json`. Primary input-to-present latency comes from SDK guest-present samples; Android `framestats` is retained separately as an overlay diagnostic. Use `python3 -B tools/phase0_baseline.py <run-dir> --metadata <metadata.json>`.
- `test_phase0_baseline.py` - offline parser tests for baseline counters, audio gaps, input-to-present latency, input probes, and manifest-bounded report generation.

## XEX identity

- `xex_info.py` - stdlib-only, read-only XEX2 SHA-256 and ExecutionInfo inspector. Use
  `python3 -B tools/xex_info.py --manifest borderlands_goty_manifest.toml`, or pass an XEX path.
  Identity enforcement requires both `--expect-sha256 <64-hex>` and `--expect-title-id <id>`.
  The Android codegen wrapper supplies the documented BL2 values before touching generated
  output. `TMPDIR=/tmp python3 -B tools/test_xex_info.py -v` runs synthetic-fixture
  tests without reading game data.

## Analysis and diagnostic decoders

- `register_closure.py` - deterministic 3-way closure tool (`--log`/`--addr`, `--disasm`, `--apply`) for `borderlands_goty_manifest.toml` using `artifacts/gaps/default_image.pe`. Usage: `docs/ANDROID_GAMEPLAY_ENTRY_PLAN.md` §1.
- `gaps\` - function-gap recovery scripts (Python 3). Usage: `docs\REXGLUE_PORT_PLAYBOOK.md` §4.
  - `xex_extract.py` needs `pip install cryptography`. Its output (`*.pe`) is game code; never commit it.
- `rexglue-sdk-bin\` - created by `build.bat`; ignored by Git.
- Local diagnostic decoders (ignored game-derived output must never be committed):
  - `despejo_png.py` - resolve/EDRAM destination dumps (fmt 6 color / fmt 23 depth, XG 32x32
    macro/micro tiling per pixel). Run `python3 -B tools/despejo_png.py --selftest` first.
  - `textura_png.py` - guest texture decoding (Xenos tiling, DXT/DXN and packed formats). Run
    `python3 -B tools/textura_png.py --selftest` first; use `despejo_png.py` for resolve/EDRAM dumps.
