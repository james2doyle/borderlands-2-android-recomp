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
- `title_watch.py` - sends sustained START only on the verified title signature: the current
  warm/yellow center logo or the legacy cyan fallback, both with a dark outer ring. It rechecks
  before a second press and never intentionally confirms NEW GAME. Usage:
  `python3 -B tools/title_watch.py --out <dir>` (`--dry-run`, `--no-exit`, `--serial`, and
  `--max-seconds` are available). `final_candidate.png` remains a hint requiring visual review.
- `gameplay_watch.py` - state-driven MAIN MENU -> CLASS SELECT -> CONFIRM CHARACTER ->
  post-confirm navigator. Two matching frames are required before a milestone or press; unknown
  screens and white transitions receive no input. A missed press is retried only while the same
  source screen remains visible. `post_confirm` requires the positive blue Windshear Waste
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
- `run_log.py` - run-scoped device log collection. `snapshot --out <dir>` records the initial
  stems; `collect --snapshot <dir>/log_snapshot.json --out <dir>/logs` pulls every new/touched
  rotation, writes oldest-to-newest composites per stem, and records a snapshot-bound manifest
  with composite/raw hashes. Pre-snapshot bytes on reused inodes are excluded; vanished or
  changing rotations and empty collections fail. Snapshots/collections are read-only on the
  device. Use the manifest, not just the newest log, when diagnosing a run.
- `verify_run.sh` - converts a completed gameplay run into an explicit verdict using
  `run_result.json`, required milestones, screenshots, config restoration, and a complete
  run-log manifest. Legacy directories without a verdict are reported UNVERIFIED, never passed.
  Use `--baseline <log-or-run-dir>` to fail on newly introduced MISSING_FUNC addresses; without
  a baseline, existing/expected addresses remain diagnostics rather than automatic regressions.
- `ab_test.py` - repeated one-CVAR control/treatment pairs with ABBA ordering, identical input
  and observation settings, isolated run directories, config/APK-drift checks, and milestone
  distributions. CVAR names/types are checked against `src/borderlands_cvars.*`, and the
  installed device APK must match `build/android/borderlands.apk`. Example:
  `python3 -B tools/ab_test.py --cvar bl_a29d08_full --treatment-value false --pairs 2 --out
  /tmp/opencode/ab_a29d08`. Pair count must be even; two pairs execute control, treatment,
  treatment, control. Only treatment applies the named override, and parsed configs must differ
  in exactly that key. `summary.json` separates experiment outcomes from infrastructure validity;
  outer harness timeouts, invalid records, and incomplete cleanup/log collection invalidate the
  campaign. Navigator timeouts remain valid negative outcomes.
- `touch_log_to_adb.py` - converts `[borderlands][touch]` lines (recorded with
  `bl_touch_input_log = true` in `borderlands.toml`) into deterministic
  `adb shell input` replay scripts using `mnk_mode` keybindings. Run
  `python3 -B tools/touch_log_to_adb.py --selftest` for offline checks.
- `android_cvar.py` - helper for idempotent, duplicate-free, TOML-valid CVAR updates in a local
  config copy. It is not invoked against the device file directly. `--selftest` runs offline
  checks.
- `test_android_harness.py` - offline fake-ADB integration tests for the full shell lifecycle:
  successful verdicts, stale stage-two output, launch-config tampering, restore failure, and
  reused-output rejection. Run `TMPDIR=/tmp/opencode python3 -B tools/test_android_harness.py -v`.

## XEX identity

- `xex_info.py` - stdlib-only, read-only XEX2 SHA-256 and ExecutionInfo inspector. Use
  `python3 -B tools/xex_info.py --manifest borderlands_goty_manifest.toml`, or pass an XEX path.
  Identity enforcement requires both `--expect-sha256 <64-hex>` and `--expect-title-id <id>`.
  The Android codegen wrapper supplies the documented BL2 values before touching generated
  output. `TMPDIR=/tmp/opencode python3 -B tools/test_xex_info.py -v` runs synthetic-fixture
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
