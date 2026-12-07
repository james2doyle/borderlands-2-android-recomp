# Android Gameplay Capture & Gap-Closure Loop

Agent runbook for iteratively advancing *Borderlands 2* on Android arm64 (`com.borderlands.recomp`) by recording manual gameplay, triaging crashes/stalls, closing runtime-proven `MISSING_FUNC` gaps, and rebuilding the APK.

Assume a fresh `NEW GAME` each run.

## Session Mode — Ask First

Before launching the app, ask: **Is this a manual play session or a replay?**

- **Manual play:** use Option B. The user controls the game until a crash or
  stall; capture the touch timeline only as diagnostic evidence.
- **Replay / automated baseline:** use Option A for the scripted `NEW GAME`
  path, or run the existing replay script when reproducing a recorded segment.

Never mix the two modes: do not let the automated harness send input while the
user is playing. Always use a fresh output directory for either mode.

---

## Prerequisites & Guardrails

- **Movie skips (set explicitly for faster iteration):**
  - `bl_intro_skip = false` (default, `src/movies_intro_skip.cpp`): startup logo cards (`megaintro`, `nvidia`, `startup`, `2k_logo`, `gearbox_logo`, `_int`) play normally; enabling it skips them while keeping `Attract.bik` intact.
  - `bl_intro_frameskip = true` plus `bl_a29d08_full = true` (both set by `tools/test_gameplay_entry.sh`; `src/load_fail_probe.cpp`): fast-forwards the ~6-minute `NEW GAME` intro video (`MegaIntro.bik`) to EOS in ~10–15 s. The full accessor is required to advance the post-movie UnrealScript frame; frameskip alone reaches the opcode-22 wait.
- **Device config (`/sdcard/Android/data/com.borderlands.recomp/files/home/borderlands.toml`):**
  - `mnk_mode = true` (required so `adb shell input keyevent` / `keycombination` maps to guest XInput).
  - `bl_touch_input_log = true` for manual recording sessions (set back to `false` when not recording).
  - `[borderlands][touch]` `t_ms` counts from the first logged touch state of that app process and resets every launch. Convert only the composite `tools/run_log.py collect` writes from the pre-launch snapshot; never concatenate touch logs from two sessions. The log is diagnostic only: it gives the input timeline for the crash, not a replay.
- **Never** run `adb shell pm clear com.borderlands.recomp` (it wipes game data, saves, and the Turnip driver).
- **Never** bulk-import `functions_gaps_goty_all.toml` / `functions_gaps_goty_final.toml` or register `MISSING_FUNC-GARBAGE` / null / heap addresses.
- **Always** use a fresh output directory per run (e.g. `/tmp/qa-<name>`).
- **Harness preflight:** `test_gameplay_entry.sh` refuses to start if `com.borderlands.recomp` is already running. If it proceeds, its cleanup force-stops the app; set `ALLOW_RUNNING=1` only when intentionally replacing a running instance.
- **Always** verify `sh scripts/check-publish.sh --all` before committing.

---

## Phase 1: Reach Gameplay HUD or Record a Session

### Option A — Automated Replay / `NEW GAME` Baseline (`TARGET=gameplay-hud`)

To verify boot through `MAIN MENU -> CLASS SELECT -> CONFIRM -> Windshear Waste -> hud_ready` without manual input:

```sh
TARGET=gameplay-hud bash tools/test_gameplay_entry.sh /tmp/qa-hud-check
```

`tools/test_gameplay_entry.sh` saves/restores `borderlands.toml`, snapshots and collects all touched log rotations, and writes `run_result.json`. `title_watch` ignores title-like frames for the first 8 s (`--min-title-seconds`) because startup cards match the legacy cyan fallback; `gameplay_watch` retries a reappearing title (up to 2) even with `--skip-title`.

### Option A2 — Replay a recorded CONTINUE (load-save) session

`Option A` drives `NEW GAME`. Loading the existing save is a different path: CONTINUE is already
highlighted, the A press goes straight to the save load, and the run ends in real gameplay. Record
one manual session, then replay it on the current save:

```sh
# 1. Record (manual): bl_touch_input_log = true, cold boot, tap START on the title card,
#    press A on CONTINUE, then move/aim for a minute. Collect the logs afterwards.
python3 -B tools/run_log.py collect --serial "$SERIAL" --snapshot "$OUT/log_snapshot.json" --out "$OUT/logs"

# 2. Replay on the current save (fresh output directory).
python3 -B tools/replay_continue_save.py --log "$OUT/logs/<stem>.log" --out "$REPLAY_DIR" --serial "$SERIAL"
```

`replay_continue_save.py` cold-boots, waits for the verified title card **without sending input**,
runs the recorded timeline, requires the engine's `[borderlands][state] hud_ready` marker plus a live
process, restores the device TOML, and writes `replay_result.json`.

- **The replay is anchored to the first logged pad state**, which is the START tap on the title card.
  It cannot start from the menu or from a boot in progress.
- **Use a tap threshold below the shortest recorded press** (`--tap-ms 20`; the tool refuses a value
  that would collapse one). The converter's default of `150` turns every press under 150 ms into a
  1 ms tap that the guest never samples; a recorded 63 ms START press became a 1 ms down/up and the
  title card ignored it.
- **Do not judge a replay by its own `[borderlands][touch]` log.** `adb input` keyevents arrive
  through the legacy key path, not the touch overlay, so only the first press is logged.
- **The game rewrites the save on every load**, so the save hash changes between runs. The tool
  records it for reference only.
- The touch overlay must stay unused while the replay runs; both paths write the same pad.

For a one-CVAR A/B on this path, use the CONTINUE harness and pass the recording as an identical
per-run environment override:

```sh
python3 -B tools/ab_test.py --cvar bl_d3d9_ring_poll_yield --treatment-value true \
  --target continue-hud --pairs 4 --gp-times "3 8 15" --duration 180 --cooldown 30 \
  --harness tools/test_continue_replay.sh --serial "$SERIAL" \
  --harness-env CONTINUE_REPLAY_LOG="$OUT/logs/<stem>.log" \
  --harness-env POST_HUD_SECONDS=25 \
  --out /tmp/opencode/<fresh-campaign-dir>
```

Repeat `--harness-env NAME=VALUE` for additional settings; every value is identical across arms and
recorded in `plan.json`, so it cannot become a treatment confound. `--target continue-hud` requires
only the `gameplay_hud` milestone plus `title_card.png` and `gameplay_hud.png`, not NEW GAME
character-creation milestones or `gp_<time>s.png` captures. The title card is the cross-arm image
gate; the differently timed HUD frame is diagnostic only and still requires visual inspection.
`test_continue_replay.sh` applies common recording/input CVARs, adds only the treatment CVAR in the
treatment arm, and restores the real pre-run TOML. Two pairs are enough for an initial screen, but
use at least four for confirmation or when the first pairs disagree materially.

### Option B — Manual touch capture

1. Confirm `mnk_mode = true` and `bl_touch_input_log = true` in `/sdcard/Android/data/com.borderlands.recomp/files/home/borderlands.toml`.
2. Snapshot existing device logs, clear logcat, and launch the app:

```sh
OUT=/tmp/touch-rec-session-N
mkdir -p "$OUT/logs"
adb -s "$SERIAL" shell am force-stop com.borderlands.recomp
adb -s "$SERIAL" logcat -c
python3 -B tools/run_log.py snapshot --serial "$SERIAL" --out "$OUT"
adb -s "$SERIAL" shell am start -n com.borderlands.recomp/.BorderlandsActivity
```

3. Have the user play through `NEW GAME` (or up to a crash/stall).
4. Collect every touched log rotation (diagnostics only; no replay is generated):

```sh
adb -s "$SERIAL" exec-out screencap -p > "$OUT/end_screen.png"
python3 -B tools/run_log.py collect --serial "$SERIAL" --snapshot "$OUT/log_snapshot.json" --out "$OUT/logs"
```

> **Note:** Check `ls -t` / `manifest.json` so rotated logs (`.9` .. `.1`, then base `.log`) are concatenated oldest-to-newest (or pass the composite log generated by `tools/run_log.py collect`).

---

## Phase 2: Triage the Crash or Stall

Inspect the collected logs and final screenshot:

```sh
adb -s "$SERIAL" shell pidof com.borderlands.recomp || echo DEAD
grep -h 'MISSING_FUNC' "$OUT"/logs/*.log | sed -E 's/.*MISSING_FUNC (0x[0-9A-Fa-f]+).*/\1/' | sort -u
grep -hiE 'FATAL|VK_ERROR_DEVICE_LOST|unregistered function|Unhandled guest|appErrorf|WATCHDOGNUDGE' "$OUT"/logs/*.log | tail -n 30
```

- **Valid guest code addresses** are in the Xbox 360 code range (`0x82340000–0x83560000`). Ignore `MISSING_FUNC-GARBAGE` (heap/data pointers).
- **Tight `MISSING_FUNC` stall:** If the process is still alive but frozen and one `MISSING_FUNC` repeats across rotated logs, it is spinning in an unregistered helper/polling loop (which can evict earlier `[borderlands][touch]` lines from the 10-file log ring).
- **Guest AV / `appErrorf`:** Note the last `MISSING_FUNC`s before the AV, the faulting guest `lr` / `sub_XXXXXXXX`, and any `[borderlands][loadfail]` line.
- **Async AV after `hud_ready`:** no input for seconds before the AV means an object-update path, not input timing. Record the missing functions on the same thread and the faulting `sub_XXXXXXXX+offset`; a null manager field can be the symptom rather than the missing call itself.

### Harness false positives

When the harness runs, it force-stops the app in cleanup. A timeout with a black screen and an empty `pidof` is therefore not evidence of a guest hang: check `run_result.json` for `"app_stopped": true` before blaming the build. In that case the replay stopped the process it started; use a manual session or the device logs to distinguish a real stall from a harness artifact.

---

## Phase 3: Seed & Close `MISSING_FUNC`s, Rebuild & Install

1. **Dry-run closure** on the newly surfaced valid `MISSING_FUNC` seeds:

```sh
python3 -B tools/register_closure.py --addr 0x... --addr 0x...
```

   The `.rdata` scan walks while words are code pointers (`tools/register_closure.py:88,93`), so consecutive UE3 vtables merge into one run. On 2026-11-23 one seed reported `0x82270638..0x822719E4` (1259 slots, 46 unregistered) and would have added 43 unrelated class slots; use `--no-vtable` when the reported run is that wide and note the seed-only closure in the comment.

   The scan walks the whole `.rdata` section (`0x82000600-0x822C5000`, from the PE section table), so the tables at `0x820B...`/`0x820C...` are found too (2026-11-23: `0x820BF390`, `0x820BFAB8`, `0x820B76A0`, `0x820C07E4..0x820C08D0`). Cross-check the reported table against the runtime call site: `slot = offset / 4`, `base = hit_va - offset`. A call-site-derived base bounds the table; a wide merged run does not. Derive a separate base for each runtime seed, since one merged run can contain several tables used by the same call site. Close only the bounded table for that seed.

   Cross-check tail targets too. The first-16-instruction scan can report an internal unconditional branch label as a tail; if the target precedes the function's `blr`, do not register it as a separate entry.

2. **Apply** and validate TOML:

```sh
python3 -B tools/register_closure.py --addr 0x... --apply --comment "YYYY-MM-DD <session> MISSING_FUNC closure"
python3 -c 'import tomllib; d=tomllib.load(open("borderlands_goty_manifest.toml","rb")); print("TOML_OK count=", len(d["entrypoint"]["functions"]))'
```

3. **Codegen** (never run raw `rexglue codegen` for Android):

```sh
bash android/codegen_goty.sh > /tmp/codegen.log 2>&1
```

   If `codegen_goty.sh` fails validation with `UnresolvedCall: b 0xADDR from 0x...`, register that tail target with `tools/register_closure.py --apply`, re-validate `tomllib`, and re-run `android/codegen_goty.sh`.

4. **Build & install APK:**

```sh
ANDROID_HOME=/opt/android-sdk ANDROID_NDK_HOME=/opt/android-sdk/ndk/29.0.14206865 JOBS=16 android/build_apk.sh install
```

5. **Document & commit locally:** Append a dated bullet to [`docs/VALIDATION.md`](VALIDATION.md), verify `sh scripts/check-publish.sh --all`, and commit locally.


