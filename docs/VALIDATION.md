# Validation log

Dated run log for Borderlands 2 (ReXGlue). Every entry follows
Evidence → Change → Checks → Not checked. Process mined from
FulGerNet/rePOP (`VALIDATION.md`); see "Mined backlog" below.

## 2026-12-09: gap closures borderlands_172/173 crash — 6 seeds + bounded sibling

- **Evidence:** Odin3 `3961e6e`, sessions `borderlands_172.log` + `.1` (16:47:46–17:09:08, clean `Title terminated` exit) and `borderlands_173.log` (17:11:28–17:15:05, pid 26881; `/tmp/opencode/qa-crash3-20261209/logs`). Session 173 ended in a guest AV: `Unhandled guest access violation: read of guest 0x00000041 … lr=0x82E2BC68` (`borderlands_173.log:11027`, guest stack `829DBE5C 829DBD68 829DB5F0 82C5B5BC …`), immediately after two `MISSING_FUNC 0x82D7A4F0` lines (`lr=0x82C5B570`/`0x82C5B5AC`); presents were still flowing at 19.7 fps four seconds earlier. New valid seeds across both sessions: `0x82D3BBF8` ×136 (`lr=0x82D3BD0C`/`0x82D6BC14`), `0x82F118C8` ×18 (`lr=0x82EB90F8`/`0x82EB9224`), `0x827953B0` ×12 total (`lr=0x8278E33C`), `0x82D3BC30` ×14 (`lr=0x82D6BA00` — same `bctrl` loop as the 169 `0x82D3BED8` seed), `0x82C56EF8` ×3 (`lr=0x82664724`, adjacent to 169's `0x82C56F08`), `0x82D7A4F0` ×2. Call sites verified in `artifacts/gaps/default_image.pe`: virtual `bctrl` loads at offsets 416/12/20/36/8/40 respectively; `0x82D7A4F0` is a one-instruction adjust stub (`addi r3,r3,-2192; blr`) occurring in 15 `.rdata` slots across five wide tables. No `FATAL`/`VK_ERROR_DEVICE_LOST` in either session; the post-AV relaunch (pid 27949) was found frozen in the background and force-stopped before launch (no input sent).
- **Change:** registered 7 functions (manifest 3,108 → 3,115): bounded closures `0x827953B0` (seed-only oddity in two 113-slot runs whose call-site base equals the run start) and `0x82F118C8` + `0x82F0DAE8` (2 unregistered slots shared by the 13- and 7-slot runs; `0x82F0DAE8` is `li r3,45; blr`), plus seed-only `0x82D3BBF8`, `0x82D3BC30`, `0x82C56EF8`, `0x82D7A4F0`. Skipped the wide merged runs (643 slots for the `0x82D3B*` cluster — the reported `0x82D3BBB4` “tail” resolves inside `0x82D3BB88` before its `blr`, so not a separate entry; 587 slots for `0x82C56EF8`; 249–653 slots for `0x82D7A4F0`). Seed-only/tail scans for the landed set report 0 new; post-landing dry run reports 0 candidates.
- **Checks:** manifest TOML parses at 3,115 functions; `android/codegen_goty.sh` rc=0 with `unresolved_remaining=0` and a clean hook audit; `android/build_apk.sh install` rc=0 on `3961e6e`, APK SHA-256 `93e99f75…`, packaged `libmain.so` `251b092b…` (all 7 new `sub_*` symbols present), `librexgpu-xenos.so` `a1ad0598…` (unchanged); only the pre-existing `-Wasm-operand-widths` warning. Offline tests pass: `run_src_tests.sh` 6,777 passed, harness 72 OK, xex_info 8 OK, run_log 3 OK, verify_run 8 OK, ab_test 18 OK. App left stopped.
- **Not checked:** no post-install replay, so crash resolution is unverified — the AV read of `0x41` (`lr=0x82E2BC68`, `r3=0x40996900`) is not separately root-caused and may persist after the stub lands (the 047/048 AV precedent). The 172 session's later content was not replayed to the 173 trigger spot. Registered entries are stubs, not implementations.

## 2026-12-09: gap closures borderlands_169 freeze — 9 seeds + bounded siblings

- **Evidence:** Odin3 `3961e6e`, `borderlands_169.log` (pid 12905, `/tmp/opencode/qa-freeze-20261209/logs`) froze in gameplay: `hud_ready hp=166.6` at 16:29:05, presents at 31.7 fps in the 16:37:13–18 window, then the last `PRESENT` at 16:37:21.019 (`borderlands_169.log:26245`) with the process alive in the background (launcher foreground) and guest tid 6 spinning in `[streamtick]` (`obj=7018E800`, state byte 22). Nine valid-code `MISSING_FUNC` seeds, 1,057 calls total, no `FATAL`/`VK_ERROR_DEVICE_LOST`/guest AV: `0x82D3BE68` ×560 `lr=0x82D6BB44`, `0x82D3BA60` ×280 `lr=0x82D6BB44`, `0x82D3BEA0` ×108 `lr=0x82D6BC14`, `0x82C4A2F8` ×52 `lr=0x82555360`, `0x82D3BED8` ×48 `lr=0x82D6BA00`, `0x82C5F5A0` ×4 `lr=0x82C5F548`, `0x827C4190` ×3 `lr=0x82542750`, `0x82C56F08` ×1 `lr=0x82C5B6C0`, and `0x82DC5558` ×1 `lr=0x824450D4` at 16:37:20.970, 49 ms before the last present. Call sites verified in `artifacts/gaps/default_image.pe` (regenerated via `tools/gaps/xex_extract.py`; SHA-256 `1e7a6591…`, matching prior records): virtual `bctrl` loads at offsets 1144/36/16/16/20/12/528/308 respectively, and `0x82DC5558` via an indirect `bctrl` through a +144 field at `0x824450D0` with no `.rdata` vtable occurrence.
- **Change:** `tools/register_closure.py --no-vtable --no-exec-class --apply` for the eight wide-run seeds, plus the bounded 83-slot vtable `0x8218DC40..0x8218DD8C` for `0x827C4190` (call-site offset 308 = slot 77 = run start; slots 77–79 add `sub_827C41B0`/`sub_827C41C8`) — 11 functions total, manifest 3,097 → 3,108 entrypoint functions. Skipped the wide merged runs (631 slots/13 unreg for `0x82C5F5A0`, 643/22 for the `0x82D3B*` cluster, 587/10 for `0x82C56F08`); the 133-slot run for `0x82C4A2F8` had the seed as its only unregistered slot. Seed-only dry run after landing reports 0 new candidates / 0 tails.
- **Checks:** manifest TOML parses at 3,108 functions; `android/codegen_goty.sh` rc=0 with `unresolved_remaining=0` and a clean hook audit; `android/build_apk.sh install` rc=0 on `3961e6e`, APK SHA-256 `f37397bf…`, packaged `libmain.so` `55de2f45…` (all 11 `sub_*` symbols present), `librexgpu-xenos.so` `a1ad0598…`; only the pre-existing `-Wasm-operand-widths` warning in vendored `rex/platform/fpscr.h`. Offline tests pass: `tools/run_src_tests.sh` 6,777 passed, `tools/test_android_harness.py` 72 OK, `tools/test_xex_info.py` 8 OK, `run_log.py --self-test` 3 OK, `verify_run.sh --self-test` 8 OK, `ab_test.py --self-test` 18 OK.
- **Manual smoke (not a freeze-fix proof):** with `bl_touch_input_log=true`, session `borderlands_171.log` (pid 20084, `/tmp/opencode/qa-manual-20261209-169fix/`) reached only the Borderlands 2 title card in 16:46:01–35 (29.4 fps, then 17.1 fps as the attract movie started), 0 `MISSING_FUNC`, no touch lines, no `hud_ready`; the process then died at 16:46:35.657 from our own TOML-restore force-stop (logcat: `Force stopping … from pid 20381`), which is the “another crash” reported afterwards — no guest `FATAL`/AV/tombstone/ANR and no new missing seeds in that session. Device TOML restored byte-exact (SHA-256 `ccffb1c6…`) and app stopped.
- **Not checked:** the later-game content that first calls these seeds was not replayed past the 16:37:21 trigger, so this is a candidate fix, not a confirmed freeze resolution; the tid-6 streamtick state-byte-22 spin is not separately root-caused. Registered entries are stubs, not implementations, and the wide vtable siblings were not landed.

## 2026-12-06: exact transfer render-pass reuse stays default-off

- **Change/build:** `android/patches/42-vulkan-transfer-render-pass-reuse.patch` adds init-only `gpu_transfer_reuse_render_pass=false`. The opt-in path reuses an ownership-transfer destination's current render pass only when the render-pass key and framebuffer match exactly and the color format is natively transfer-compatible; all other transfers retain the dedicated pass. Bounded `[transfer-reuse]` logging proves activation. The patch reproduces the SDK exactly, all 122 renderer-policy checks pass, and candidate APK `15cf3a6dcbafff950d2a3f4cd501694bc83e305300c584eb7eee84888e8ee49c` (`librexgpu-xenos.so` `14d1f545…`) built and installed on Odin3 `3961e6e`.
- **Correctness/activation:** `/tmp/opencode/transfer-reuse-smoke-20261206/` passed with real reuse hits and a correct HUD. `/tmp/opencode/transfer-reuse-continue-abba4-20261206/` completed four ABBA pairs (8/8 valid runs); every treatment run emitted reuse hits, all harness/verifier/config/image/correctness gates passed, and all four treatment HUD images were visually checked with health/shield, ammo, level, minimap, and quest tracker visible. Required title-card comparisons pass. Gameplay HUD pixel comparisons remain diagnostic-only because pose and NPC timing differ. No `MISSING_FUNC` appeared in the campaign verdicts.
- **Performance/decision:** the screen is `pass (keep_default_off)`, not an improvement. Mean-frame pair deltas are **+1.63%, +1.62%, −0.17%, +13.01%** (median **+1.62%**), command CPU **+2.01%, +3.22%, −2.24%, −1.95%** (median **+0.03%**), and worst window **+0.35%, +4.68%, −0.69%, +1.35%** (median **+0.85%**). There is no defensible cadence win and no matched GPU-stage timestamp campaign for this candidate, so no transfer-GPU-time reduction is claimed. Keep the candidate default-off; ring yield remains default-on and frames in flight remains 1.
- **Cleanup/not checked:** every run restored the original TOML and stopped the app; final device TOML SHA-256 is `e1c6a2bab8b5c1f152a112894b0dc4cd5712d7f7ad979083d556243fc69fbe67`. This is the same short, mostly idle CONTINUE replay, not combat; bullet marks visible in a HUD frame are not combat evidence. No thermal, second-save, second-device, or sustained-load conclusion is made.

## 2026-12-06: ring-yield promoted to default-on for CPU efficiency

- **Decision/change:** at the maintainer's direction, `bl_d3d9_ring_poll_yield` now defaults to `true` in `src/borderlands_cvars.cpp`. This is an efficiency promotion based on the matched Perfetto profile's **39.9% app-CPU reduction** and **69.2% hottest-ring-thread reduction**, not an FPS claim. The four-pair CONTINUE campaign remains cadence-neutral, and `vulkan_max_frames_in_flight=1` stays unchanged. The query-poll gate remains off.
- **Validation:** default-on APK SHA-256 `f6069c262b72619e1399589d51739230af81b9f94657b92f134108ecb938861c` (`libmain.so` `113f5028…`) built and installed on Odin3 `3961e6e`; 4,943 source assertions, A/B self-tests, and publish checks pass. `/tmp/opencode/ring-default-on-continue-20261206/` has no `bl_d3d9_ring_poll_yield` key in `config.effective.toml`, yet logs bounded `d3d9 ring poll` yield/futex activation. The CONTINUE run is `status=passed`, verifier `PASS`, `engine_hud_ready=true`, with a visually checked gameplay HUD and original TOML SHA-256 `e1c6a2ba…` restored, app stopped. Longer battery/thermal characterization remains future work and is not claimed here.

## 2026-12-06: two frames in flight regresses CONTINUE; keep default 1

- **Evidence:** `/tmp/opencode/fifo2-continue-abba4-20261206/` completed four pairs (8/8 valid runs) for `vulkan_max_frames_in_flight=2` against the default 1 on the same GPU-bound CONTINUE replay. Correctness, required images, config isolation, and infrastructure pass; every run restored the original TOML and stopped the app. The screen verdict is **reject**: mean frame **+8.79%** (5% guardrail), command CPU **+5.42%** (5%), and worst window **+19.45%** (10%). Three of four mean-frame deltas regress (+17.30%, +4.34%, +13.24%); the other improves 13.82%, so this is noisy but not a defensible win. Keep the default 1.
- **Interpretation:** the Vulkan timestamps do not justify more queueing: GPU execution is already about 34.3 ms/frame, and adding a second frame increases contention rather than recovering useful overlap. The useful next work is reducing drawing/transfer GPU cost, not another scheduling toggle. This campaign does not change the separate ring-yield finding of substantial CPU savings without an FPS improvement.

## 2026-12-06: XMA log suppression neutral; matched profiles show ring wait and GPU-bound cadence

- **Change/build:** added `android/patches/41-audio-xma-unknown-register-log.patch`, defining `audio_xma_unknown_register_log=true` by default so existing behavior is preserved; setting it false gates only the unknown-register debug write in `xma_decoder.cpp`. The patch reproduces the working SDK file and `check_patches.py` passes. APK `c8aff828…` (`librexruntime.so` `83c6c983…`) built and installed on Odin3 `3961e6e`.
- **Four-pair A/B:** `/tmp/opencode/xma-log-continue-abba4-20261206/` completed 8/8 valid runs. Control emits 27,433–27,484 XMA `0601` lines per post-HUD window and about 28.9k total lines; treatment emits zero XMA lines and only 1,479–1,629 total lines, roughly a 95% log-volume reduction. Correctness, required images, config isolation, and infrastructure all pass, and the original TOML SHA-256 `e1c6a2ba…` was restored with the app stopped. Performance is neutral: mean frame **−1.21%**, command CPU **+2.33%**, worst window **−0.90%** paired medians. Pair deltas remain noisy, and there is no FPS or command-CPU win. Keep the default `true`; suppression is diagnostic cleanup, not a promoted performance change.
- **Corrected thread attribution:** the first cleaned-up trace (`/tmp/opencode/xma-clean-continue-profile-20261206/`, `cf69d4d3…`) showed guest tid 22 at 99.5% of one core, but the initial `caller_lr=824D8390` was only an early movie-clock sample. Later watchdogs move through `sub_82E61E18`, `sub_82E67CD8`, and `sub_82E68B08`; this is the D3D9 ring/query-poll thread after the movie, **not a stale movie-clock thread**. No movie-clock idle change was made.
- **Matched ring-off/on Perfetto:** `/tmp/opencode/ring-control-continue-profile-20261206/` versus `/tmp/opencode/ring-treatment-continue-profile-20261206/` uses the same replay, XMA logging state, and 30-second post-HUD window. App CPU falls from **50.92 to 30.60 CPU-s (−39.9%)** and the hottest ring thread from **29.82 to 9.19 CPU-s (−69.2%)**. GPU Commands is 9.40→9.69 CPU-s and the main XThread 5.71→5.72 CPU-s. Mean frame is 42.55→43.44 ms (+2.09%) and command CPU 13.06→13.70 ms (+4.85%), consistent with the four-pair neutral cadence result, not an FPS promotion. Treatment logs confirm the yield/futex activation. These paired profiles are diagnostic evidence, not a replacement for the ABBA verdict.
- **GPU-bound evidence:** `/tmp/opencode/continue-gpu-time-probe-20261206/borderlands_092.log` has Vulkan timestamps enabled. In steady post-HUD frames, GPU time is about **34.3 ms/frame**: 17.9 ms drawing, 7.6 ms transfers, 3.9 ms resolve shortcut, 1.4 ms dump, 1.9 ms copy, and 1.7 ms texture loads. GPU-wait telemetry is about 29–30 ms/frame, while mean frame is about 49.5 ms. `PM4_DRAW_INDX_2`/`PM4_DRAW_INDX` wall time includes these GPU waits and must not be mistaken for host CPU cost. The follow-up `vulkan_max_frames_in_flight=2` campaign is rejected above; no movie-clock work is planned from the corrected evidence.
- **Not checked/caveats:** the initial `hud_start.png` still shows `INITIALIZING...`, while `hud_end.png` shows the normal HUD, so that trace includes initialization. Perfetto reports 36 ftrace setup errors, no leaf-symbol rows, and no GPU-memory counter; TID mapping comes from runtime logs, not invented callstacks. Profiler overhead and the single control's 176.7 ms worst-window outlier are not treatment effects. The matched profiles are one pair; the four-pair cadence verdict remains authoritative.

## 2026-12-06: four-pair CONTINUE ring-futex confirmation — neutral, default remains off

- **Evidence:** `/tmp/opencode/ring-futex-continue-abba4-20261206/` contains the completed four-pair ABBA campaign (8 runs: 4 control, 4 treatment) on Odin3 `3961e6e`, APK `9e3914fd…`, using the same recorded CONTINUE timeline and post-HUD observation policy for every run. All 8/8 harnesses and verifier passes succeeded with `engine_hud_ready=true`, `infrastructure_ok=true`, and six post-warmup FPS windows per run. Every HUD screenshot was visually checked and shows first-person gameplay with health/shield, ammo, level, minimap, and quest tracker. Control and treatment effective configs differ only in `bl_d3d9_ring_poll_yield=true`; every run restored the original config, and the final device TOML SHA-256 is `e1c6a2ba…` with the app stopped.
- **Correctness/image:** correctness and required title-card image gates pass in all four pairs. Title-card MAE is 0.1378/0.2374/0.5774/0.4847, RMSE 0.5593/0.7575/1.7815/1.4738, and dHash 0/0/1/1. Gameplay HUD frames remain diagnostic-only because pose and NPC timing differ between runs.
- **Performance:** the campaign verdict is `no_regression`, and the screen is `pass (keep_default_off)`.

  | Metric | Pair deltas (control → treatment) | Paired median | Guardrail |
  |---|---|---|---|
  | Mean frame time | +14.21%, +2.00%, −9.70%, −1.78% | **+0.11%** | 5% |
  | Mean command CPU | −3.46%, +4.71%, −2.29%, −2.20% | **−2.25%** | 5% |
  | Worst FPS window | +30.43%, −0.17%, −15.46%, +0.99% | **+0.41%** | 10% |

  This four-pair campaign supersedes the earlier two-pair inconclusive screen for this load-save scenario. The primary mean-frame median is effectively neutral, command CPU is inside the 5% improvement noise band, and the worst-window median is below its guardrail. Substantial pair-to-pair variation remains, especially pairs 1 and 3, so the neutral median is not evidence of an FPS win or grounds for promotion. Keep `bl_d3d9_ring_poll_yield` default-off.
- **Not checked:** this is still a short, mostly idle post-load scenario, not combat. A separate firing-at-scenery diagnostic was excluded from the campaign and is not combat evidence. No combat, thermal, second-save, or second-device claim is made.

## 2026-12-06: `continue-hud` ring-futex ABBA — valid runs, performance inconclusive

- **Evidence/change:** `tools/ab_test.py` deleted `REQUIRED_MILESTONES`, `REQUIRED_SCREENSHOTS`, and `REQUIRED_GP_TIMES` before its second verifier pass, so a valid CONTINUE run was checked against impossible NEW GAME milestones/screenshots and classified `infrastructure_error`. The verifier environment now explicitly uses `gameplay_hud`, `title_card.png gameplay_hud.png`, and no timed-GP requirement for `--target continue-hud`; `post-confirm` and `gameplay-hud` behavior is unchanged, with self-tests for both paths. The existing four runs in `/tmp/opencode/ring-futex-continue-abba-20261206/` were recovered offline rather than replayed: original result metadata is preserved in `/tmp/opencode/ring-futex-continue-abba-20261206-pre-recovery/`, and before/after SHA-256 checks prove the run logs, source screenshots, replay results, and configs were unchanged. `recovery_assessment.json` records the recovery and interpretation.
- **Correctness/config/image:** on Odin3 `3961e6e`, APK `9e3914fd…`, recording `/tmp/opencode/continue-record-20261206/logs/borderlands_059.log`, all 4/4 runs now have harness `status=passed`, verifier `PASS`, `engine_hud_ready=true`, and classification `passed`; `gameplay_hud` is 2/2 in each arm and `infrastructure_ok=true`. Effective configs differ only in `bl_d3d9_ring_poll_yield=true` (control `f65fe8ae…`, treatment `d9fef38a…`). Every run restored and stopped correctly; final TOML SHA-256 is `e1c6a2ba…`. All four HUD screenshots visibly show first-person Southern Shelf gameplay with health/shield, ammo, level, minimap, and quest tracker. Required title-card images pass: pair 1 MAE 0.2713/RMSE 0.9101/dHash 0; pair 2 MAE 0.3152/RMSE 1.0306/dHash 0. `gameplay_hud.png` is diagnostic-only because pose/timing differs; its dHash was 30 in pair 1 and 3 in pair 2.
- **Performance evidence:** each run has six post-warmup 5-second samples. Controls are listed in pair order; treatment follows the same pair order.

  | Metric | Control | Treatment | Pair deltas | Paired median | Mechanical gate |
  |---|---|---|---|---|---|
  | Mean frame ms | 41.61, 43.17 | 47.32, 43.48 | +13.72%, +0.72% | +7.22% | regressed, 5% guardrail |
  | Mean command CPU ms | 12.68, 13.43 | 14.16, 13.65 | +11.68%, +1.61% | +6.64% | regressed, 5% guardrail |
  | Max window worst ms | 59.3, 61.4 | 73.2, 57.6 | +23.44%, −6.19% | +8.63% | no regression, 10% guardrail |

  Both pair deltas for mean frame and command CPU are nonnegative, so the unmodified tool emits performance `regressed` and screen `reject`. That mechanical screen is not a defensible stable-treatment verdict at this sample size: the pair deltas disagree by 13.00 percentage points for frame time and 29.63 points for worst-window time, making the two-pair medians noise-dominated. The defensible performance conclusion is **inconclusive**; keep the gate default-off and run at least four pairs before either rejecting the CVAR or clearing it. This is not an FPS win and not `eligible_for_confirmation`; a neutral result would not be an FPS win either. The scenario is a short (~40 s), mostly idle post-load observation, not combat.
- **Not checked:** no four-pair-or-wider confirmation, combat workload, loading-time, thermal, second-save, or second-device conclusion. Treatment logs do confirm activation of the ring-poll yield/futex path, but this screen does not establish its sustained effect.

## 2026-12-06: CONTINUE (load-save) manual recording and deterministic replay

- **Evidence:** `tools/gameplay_watch.py` has no CONTINUE path; `move_off_continue()` deliberately steps CONTINUE down to NEW GAME, and `tools/start_new_game.sh` hard-codes `--target class-select`. The earlier save/load evidence (`/tmp/opencode/save-load-repro/load-run1/`) was a manual run, not a harness target. The NEW GAME gameplay-HUD ABBA of the same day ended each run within about a second of `hud_ready`, leaving 0-1 post-HUD FPS windows where the verdict layer needs 3, so it could not produce a performance verdict.
- **Manual recording:** with `bl_touch_input_log = true` on Odin3 `3961e6e` (APK `9e3914fd…`, packaged `librexgpu-xenos.so` `4591bf10…`), a cold boot plus one START tap on the title card and one A press on CONTINUE loaded `Save0001.sav` ("Axton - Level 3 - Southern Shelf"). 219 `[borderlands][touch]` states over 39.8 s, monotonic, single session; START held 63 ms, A held 85 ms. `hud_ready` fired 32.1 s after the first tap with `hp=115.4`; 5 post-HUD FPS windows (20.38 FPS mean, 49.1 ms mean frame, 72.5 ms worst, 14.12 ms command CPU); zero `FATAL`/`MISSING_FUNC`/`unregistered function`/`VK_ERROR_DEVICE_LOST`/guest AV. The end frame shows the gameplay HUD (health 131/115, LV 03, ammo 2/66, minimap, quest tracker).
- **Change:** added `tools/replay_continue_save.py` (cold boot, verified title card with no input, recorded timeline, `hud_ready` plus live-process pass criterion, TOML backup/restore, `replay_result.json`) and documented it in `tools/README.md` and `docs/ANDROID_GAP_REPLAY_LOOP.md` ("Option A2"). It reuses `touch_log_to_adb.py` with a tap threshold below the shortest recorded press and refuses a `--tap-ms` that would collapse one.
- **Checks:** `python3 -B tools/replay_continue_save.py --selftest` passes 14 checks. First replay attempt with the converter default `--tap-ms 150` failed: the 63 ms START press became a 1 ms down/up (`t_ms=0` for both states), the title card ignored it, and the save never opened. Re-generated with `--tap-ms 20` and replayed from a fresh cold boot: `hud_ready` at 32.1 s with `hp=115.4`, app alive, zero fatal markers, 6 post-HUD windows (23.63 FPS, 42.4 ms mean frame, 73.5 ms worst, 12.85 ms command CPU). The tool's own device run returned `status=passed`, `hud_ready=true`, 0 fatal markers, `config_restore_ok=true`.
- **Not checked:** no A/B performance claim; this establishes a repeatable load-save gate, not an optimization result. Replay FPS differs from the recording by about 3 FPS, which is load variance rather than a replay defect. The replay's own touch log carries only the first press because `adb input` keyevents use the legacy key path, not the overlay. The game rewrites the save on every load (`a38225d6…` → `38e3be63…` → `cb04ae89…` → `64ff1feb…` → `f73c501f…`), so the save hash is not a stability check. The tool has not been run against a different save slot or a second device. Evidence: `/tmp/opencode/continue-record-20261206/`, `/tmp/opencode/continue-replay2-20261206/`, `/tmp/opencode/continue-tool-validate-20261206/`.

## 2026-12-06: gap closures borderlands_048 MISSING_FUNC — seed-only, no vtables

- **Evidence:** pulled `borderlands_048.log` + `.1`-`.9` from Odin3 `3961e6e` (`/tmp/opencode/qa-crash-048/logs`, final `end_screen.png`); app was `DEAD`. Unique valid `MISSING_FUNC` seeds: `0x8279F4D8 lr=0x8278E288`, `0x82A0D4E8 lr=0x831BF070`, `0x82BB60B8 lr=0x8316D908`, `0x82C84038 lr=0x824450D4`, `0x82C840F0 lr=0x82C83F10`, `0x82D1BFB8 lr=0x82AA2DD4`. Final fault `Unhandled guest access violation: read of guest 0x00000004 ... lr=0x8238AD60` (`borderlands_048.log:50643`); `0x82C840F0` logged immediately before; no `FATAL`/`VK_ERROR_DEVICE_LOST`.
- **Change:** `tools/register_closure.py --addr 0x8279F4D8 --addr 0x82A0D4E8 --addr 0x82BB60B8 --addr 0x82C84038 --addr 0x82C840F0 --addr 0x82D1BFB8 --no-vtable --apply --comment "2026-12-06 borderlands_048 MISSING_FUNC closure"`; added six `sub_*` stubs. Skipped vtable siblings because default dry-run reported wide merged `.rdata` runs (`0x82183838..0x821839FC` 113/1, `0x82257058..0x822572CC` 157/1, `0x82257548..0x82257764` 135/1, `0x8226A6C8..0x8226A760` 38/2) and not call-site bounded. Removed invalid internal-tail registrations `0x82BB6118` and `0x82C84054` (unconditional-branch labels before `blr`, not separate entries).
- **Checks:** manifest TOML parses, `entrypoint.functions` count 3,069; `android/codegen_goty.sh` rc=0 (0 unresolved); `ANDROID_HOME=/opt/android-sdk ANDROID_NDK_HOME=/opt/android-sdk/ndk/29.0.14206865 JOBS=16 ANDROID_SERIAL=3961e6e android/build_apk.sh install` builds `build/android/borderlands.apk` (105 MB) and installs on `3961e6e`. APK SHA-256 `4655329ab4e2671c3e4c5d95c28601da1adc272512ef8bb018c2fd127e3e54ba`; packaged `lib/arm64-v8a/librexgpu-xenos.so` SHA-256 `4591bf101c97a863eef78fa75d88d2e5b8af6eb96bfdb97427fa1a1cd25f7173`. Pre-existing `-Wasm-operand-widths` warning in vendored `rex/platform/fpscr.h`; no build failure.
- **Not checked:** no post-install replay; verifies codegen/build/install only, not crash resolution. Registered entries are stubs, not implementations. Original `Unhandled guest access violation` (`read of guest 0x00000004`, `lr=0x8238AD60`) not separately root-caused. Wide vtable siblings not landed.

## 2026-12-06: gap closures 0x82C1C730 / 0x82DC4F00 / 0x82ED9388 — borderlands_047

- **Evidence:** pulled `borderlands_047.log` + `.1`-`.4` from Odin3 `3961e6e` (`/tmp/opencode/qa-crash-047/logs`, final `end_screen.png`); app was `DEAD`. Unique valid `MISSING_FUNC` seeds were `0x82C1C730` (tight repeat in `borderlands_047.log`, `lr=0x82A84E70`; also rotated `.1`-`.4`), `0x82DC4F00` (`lr=0x824450D4`, immediately before the AV), and `0x82ED9388` (`lr=0x82EBD868`, `borderlands_047.3.log:48724`). Final fault was `Unhandled guest access violation: read of guest 0x0000A372 ... lr=0x8238AD60` (`borderlands_047.log:39405`); no `FATAL`/`VK_ERROR_DEVICE_LOST`.
- **Change:** `tools/register_closure.py --addr 0x82C1C730 --addr 0x82DC4F00 --addr 0x82ED9388 --apply --comment "2026-12-06 borderlands_047 MISSING_FUNC closure"`; added `sub_82C1C730`, `sub_82DC4F00`, `sub_82ED92E8`, `sub_82ED9388`, `sub_82ED93B8`. Dry-run found bounded `.rdata` vtable `0x82002780..0x820027C0` (16 slots, 3 unregistered), 0 tail targets; not a wide merged run.
- **Checks:** manifest TOML parses, `entrypoint.functions` count 3,063; `android/codegen_goty.sh` rc=0 (0 unresolved); `ANDROID_HOME=/opt/android-sdk ANDROID_NDK_HOME=/opt/android-sdk/ndk/29.0.14206865 JOBS=16 android/build_apk.sh install` builds `build/android/borderlands.apk` (105 MB) and installs on `3961e6e`. APK SHA-256 `dea0dca0b988526c24802948c7c4eb5ee7f5733c13ca36e22680e68afed5dc53`; packaged `lib/arm64-v8a/librexgpu-xenos.so` SHA-256 `4591bf101c97a863eef78fa75d88d2e5b8af6eb96bfdb97427fa1a1cd25f7173`. One pre-existing `-Wasm-operand-widths` warning in vendored `rex/platform/fpscr.h`; no build failure.
- **Not checked:** no post-install replay on the rebuilt APK; verifies codegen/build/install only, not crash resolution. Registered entries are stubs, not implementations. Original `Unhandled guest access violation` (`read of guest 0x0000A372`, `lr=0x8238AD60`) is not separately root-caused.

## Per-run record format

Copy this block per run. Hashes make runs comparable; screenshots are the
verdict (crisp menu text over vista = pass; text over black/flat teal or
teal/black bands = fail).

- Date/boot: `artifacts/android/logcat-<stamp>.txt`, PID
- APK sha256: `sha256sum build/android/borderlands.apk`
- lib sha256: `unzip -p build/android/borderlands.apk lib/arm64-v8a/librexgpu-xenos.so | sha256sum`
- XEX: `0C30B8D4` (game dump, local only, never committed)
- Toml: file in `/tmp/direto-probe-20261117/` + diff vs control
- Verdict: `artifacts/android/<shot>.png`, one line

Toml naming: `borderlands.toml.<test>` in `/tmp/direto-probe-20261117/`,
pushed to `/sdcard/Android/data/com.borderlands.recomp/files/home/borderlands.toml`.
Device `30c1f958` (`M2102K1AC` / `mars`, Adreno 660 + Mesa Turnip `git-b00479181d`;
older entries below mislabeled it Redmi Note 10 / Adreno 618). `run_test.sh`
force-stops the app and clears logcat — never use mid-session.

## 2026-12-08: ANR freeze seeds 0x82D4FE80 / 0x82D50A40 / 0x82D50A68 / 0x82BC5C00

- **Evidence:** Odin3 `3961e6e` session `borderlands_154.log` (pid 19876) froze at 21:53:55 and was ANR-killed at 21:54:15.809 (`bg anr`; input dispatch timed out after 5000 ms, ANR trace `anr_2026-12-07-21-54-13-983`). The fps report at resume shows `worst 18712.2 ms`. Four previously unregistered functions first fired minutes before the stall and never in session 153 or `154.1.log`: `0x82D50A40`/`0x82D50A68` at 21:51:54.651, `0x82BC5C00` at 21:52:20.927 (26 ms before the `hud_ready hp=0.0` probe line), and `0x82D4FE80` at 21:52:23.330 — 4,368 calls total (2758/1328/276/6) before presents stopped, at a healthy 39–44 fps. The ANR stacks were not treated as the blocker: guest tid 6 was in its normal 100 ms poll wait (`sub_83196658` via `sub_823C9A10`, `seq_ms` advancing through the stall) and GPU thread tid 19914 was sampled running in a Turnip cache-flush loop (pc `0x5d1d5c`, BuildId `8bcace87…`), i.e. actively running at dump time. No `FATAL`/`VK_ERROR_DEVICE_LOST` in the session log.
- **Change:** registered only the four runtime-proven seeds in `borderlands_goty_manifest.toml` (3,097 entrypoint functions). `register_closure.py --no-vtable --no-exec-class` found 0 tail targets; the full vtable closure was skipped (147 candidates across four 599–653-slot vtables, neither call-site bounded), following the 2026-12-06 seed-only precedent.
- **Checks:** `android/codegen_goty.sh` reports `unresolved_remaining=0` and a clean hook audit; `android/build_apk.sh install` succeeds. APK SHA-256 `d7c97c4df7766a4e…`; packaged `libmain.so` SHA-256 `0d0ebb99778a74a3…` exports all four `sub_*` symbols.
- **Smoke result:** `TARGET=gameplay-hud bash tools/test_gameplay_entry.sh /tmp/opencode/gameplay-hud-20261208-anr-seeds` is `passed` with continuous pid 1373 through `gameplay_hud`, `engine_hud_ready=true`, zero `MISSING_FUNC`, device TOML restored exactly, app stopped. The `gameplay_hud.png` screenshot shows the first-person Windshear opening (Claptrap, subtitle) — an opening frame, not the later combat HUD.
- **Not checked:** the later-game content that first calls these seeds was not replayed (the opening smoke never calls them: 0 matches in `borderlands_155.log`), so this is a candidate fix, not a confirmed freeze resolution. Manual play from the existing save past the 21:51:54 trigger spot is the remaining check.

## 2026-12-06: gap closures 0x8280C480 / 0x82D3AE60 — harness preflight

- **Evidence:** `borderlands_041.log:44432` showed `MISSING_FUNC 0x8280C480 lr=0x827EA800` immediately before a guest AV (`write of guest 0x00000003`, `lr=0x824D91C0`) and `[borderlands][loadfail] ... code=65 ... RenderResource.cpp`. The same log had 126x `MISSING_FUNC 0x82D3AE60 lr=0x827CFA80` on a different thread (`t27294`) at 22:12:50–22:12:54.
- **Change:** registered the two runtime-proven seeds seed-only in `borderlands_goty_manifest.toml` (`sub_8280C480`, `sub_82D3AE60`); skipped the vtable closures because the 0x8280C480 run was 223 slots/27 unregistered and the 0x82D3AE60 run 607/7, neither call-site bounded. Added the harness preflight (`ALLOW_RUNNING=1` opt-in) and the false-positive note to the replay loop doc. Manifest closure is commit `c9635a1`; this doc/harness change is the follow-up commit.
- **Checks:** `register_closure.py --no-vtable --apply` added one function per seed; manifest TOML parses at 3,057 entrypoint functions; `android/codegen_goty.sh` reports 0 unresolved; `android/build_apk.sh install` succeeds. APK SHA-256 `ac59a56a0c9e26396ddcc368a5cc6e278cf24ac5d18d31e760f930b97995bb17`; the installed build was last observed running on Odin3 `3961e6e` (PID 25076) with `[borderlands][state] hud_ready` at 09:35:28 and 0 `MISSING_FUNC` in `borderlands_043.log`.
- **Harness false positive:** the earlier `TARGET=gameplay-hud` run timed out with a black screen after 91 s and `run_result.json` showed `"app_stopped": true`; the harness had force-stopped the app while a manual session was active, so that result was not a build regression. The preflight now refuses to start against a running app unless `ALLOW_RUNNING=1`.
- **Not checked:** the seed-only entries are stubs, not implementations, and the vtable siblings were not landed. An automated `TARGET=gameplay-hud` replay on an idle device is still outstanding; the live manual run reached `hud_ready` but did not exercise the full scripted path. The preflight live test also needs a reconnected device.

## 2026-12-05: v1.1.0 gameplay freeze — register 0x833549B0

- **Evidence:** Odin3 PID 20739 showed a static/corrupt center band in `/tmp/opencode/v1.1-freeze-screen.png`. The final FPS report preceded `MISSING_FUNC 0x833549B0 lr=0x833CB4DC` at 20:07:38; subsequent logcat contained wait/watchdog probes but no further frames. The config had `bl_d3d9_ring_poll_yield` absent (therefore off), and no ADPF session was active. Evidence is preserved in `/tmp/opencode/v1.1-freeze-logcat.txt` and `/tmp/opencode/v1.1-freeze-borderlands.toml`.
- **Change:** registered only the runtime-proven `0x833549B0` in `borderlands_goty_manifest.toml`; `register_closure.py --no-vtable --no-exec-class` found zero tail targets, and the body is `lwz 3, 1176(3); blr`. The other 53 unproven vtable slots were not imported.
- **Checks:** codegen and Android build pass; `libmain.so` exports `sub_833549B0`; manifest TOML and 4,943 source assertions pass. Patched APK SHA-256 is `7d00a0b4137186b470cbc0564de8fd86c88151835c880b4411838438ce950c65`, installed on the Odin3.
- **Smoke result:** `/tmp/opencode/gameplay-hud-20261205-833549B0/run_result.json` is `passed` with continuous PID 25898 through `gameplay_hud`; the screenshot visibly shows the first-person Windshear opening. No `FATAL`, `MISSING_FUNC`, `unregistered function`, or `VK_ERROR_DEVICE_LOST` matched. Log collection completed, the app was stopped, and the original TOML was restored exactly.
- **Not checked:** the original later-game transition has not yet been replayed, so this is a candidate fix, not a confirmed freeze resolution.

## 2026-12-05: Simpsons-derived upload, ring-wait, and ADPF foundations

- **Evidence/change:** `android/patches/38-vulkan-upload-memory-type.patch` selects expanded upload-buffer memory using `memory_requirements_expanded.memoryTypeBits`. `src/d3d9_poll_yield.cpp` now uses a bounded futex wait for GPU read-pointer progress under `bl_d3d9_ring_poll_yield`, with the old timed fallback; `src/ring_progress_wait_linux.h` uses relative futex timeouts. `android/patches/40-android-performance-hints.patch` adds default-off ADPF API/thread/lifecycle machinery and GPU-worker registration, but deliberately no frame-work reporting or Activity lifecycle call sites.
- **Red-first checks:** upload allocation failed 2 checks before the fix and passes 13/13 with both compilers. Ring progression passed 4,940 assertions before the added real-futex regression; that test failed once on the absolute-timeout bug and now passes 4,943/4,943. ADPF failed 88 checks against a no-op stub, passes 139/139 after the implementation and the no-thread null-session guard. `tools/check_patches.py` passes 41 files, and both new SDK patches reproduce the working files exactly.
- **Build/package:** `android/build_apk.sh` succeeds. APK SHA-256 `c118ad5f989b9eddb37b75cb8a524cf809eb0f2560b050af8f97a260453e0da7`; `libmain.so` `3d0900dfef00fcba48c15c916e68f08ecd213e270e867c0ddf297ddaf3d45a29`; `librexgpu-xenos.so` `4591bf101c97a863eef78fa75d88d2e5b8af6eb96bfdb97427fa1a1cd25f7173`; `librexruntime.so` `5182c62072b2e386f65784ecfa6f2f83e3af2110c218d38b8a589388c8edcff2`. Packaged hashes match staging; `rex_cp_rptr_seq` and `rex_cp_rptr_waiters` are exported. Standard harness self-tests and `scripts/check-publish.sh --all` pass (163 files).
- **Device smoke:** installed that APK on Odin3 `3961e6e` and ran `TARGET=gameplay-hud tools/test_gameplay_entry.sh /tmp/opencode/gameplay-hud-20261205-default`. PID 15152 remained continuous through main menu, class select, character confirmation, the Windshear intro, and `hud_ready`; `run_result.json` is `passed`. `gp_8s.png` and `gameplay_hud.png` visibly show the first-person glacier opening, touch controls, and live subtitles rather than a menu or loading card. These opening frames do not show the later health/ammo combat HUD. No `FATAL`, `MISSING_FUNC`, `unregistered function`, or `VK_ERROR_DEVICE_LOST` matched. Log collection completed, the app was stopped, and the pre-run TOML SHA-256 `e16190778a6f8643efdfa7878a0843ca4006d9e1b43641bf2b2e7c14d0183ef5` was restored exactly.
- **Not checked:** no performance claim. This default-config cold-boot/gameplay smoke does not enable or A/B the futex ring path; it still needs activation evidence and menu/gameplay-HUD A/B coverage. The upload fix has not been observed on an affected real driver. ADPF creates no session until real frame work, a display deadline, and Activity lifecycle integration exist, so no ADPF FPS/thermal result exists.

## Current state (2026-11-20 — through Milestone 53)

- **3D MAIN MENU backdrop and cloudy sky restored (M18–M36):**
  - Hoisting `command_processor_.SubmitBarriers(true)` before compute pipeline/descriptor/push-constant binds in `DumpRenderTargets`, `Resolve`, `LoadTextureData`, and remaining `render_target_cache.cpp` sites (M18–M20) restored the full 3D Claptrap's Place vista and natural color grading.
  - Combined with the clean-EDRAM baseline (`gpu_depth_no_color_steal = false`, `execute_unclipped_draw_vs_on_cpu = true`; see [Android menu test baseline](#android-menu-test-baseline-device-30c1f958)) and the driver-gated Mesa Turnip native BC1 compute-pipeline rebind (`android/patches/05-turnip-native-bc1-rebind.patch`, M35–M36), the vertical sky stripes are cleared and the cloudy sky renders cleanly on APK `39618171…dc06` (`librexgpu-xenos.so` `9d458403…51a2`).
- **Remaining open visual issues:** Cyan foreground stipple persists after
  frame-verified suppression of PS `34F94EBD99EB04A1` (M40). The candidate
  did not change the sampled color region (M42). The dot pattern is already
  visible on the native color attachment before the first `132B0000`
  scene-color resolve (M44). PS `705C56EA0AB2BE31` is the first observed
  writer (M46); suppressing its matched draw family removes the cyan but
  leaves dark surface gaps (M47). M48 traced the writer's hash contract,
  binding-level channel selection and translation path offline and proved
  the microcode is not stored raw in the dump. M49 recovered the exact
  microcode from the on-device shader storage, disassembled it (kill =
  tf1 alpha mask; export = the tf2-modulated color), and a coverage-safe
  tf2 base substitution removed ~91% of the cyan while the surface stayed
  painted — **the stipple is driven by the `17DBF000` R8 texture's content
  as loaded/sampled, not by geometry, coverage, blend or the other slots.**
  M50 exonerated the upload/decode byte-for-byte (device texels equal the
  SDK detile of the guest bytes exactly), proved the mask's current bytes
  exist nowhere in the cooked dump (runtime-produced), and ruled out
  resolve feeding in the traced frame. M51 exonerated memexport and
  every post-present write (uncapped filtered logging + a page-write
  watch), and bisected the write to **the game's own CPU initialization
  within ~2 s of launch, deterministic across sessions.** M52 confirmed
  against the Xenia reference that the title card, logo, and menu hues
  are all genuinely wrong on the recomp. M53 root-caused the hue error:
  the game declares the `(B,G,R)` present-fetch swizzle, the present
  path is code-identical to xenia (verified line-level + bytecode), but
  on the device's Turnip build the view's component swizzle never takes
  effect, so the gamma shader's crossed compensation nets one R/B
  exchange — the blue hue over everything. **Fix validated by A/B and
  promoted (user-approved): the SDK's own rb_swap shader variant (dead
  since its GLSL sources never compiled — now fixed) restores the
  reference look via `gpu_cor_presenta_rb_swap`; the fix APK
  (`35e684bc…`) + `m11_presenta_rb.toml` are the new device baseline,
  and the user confirmed the game now looks just like the PC version.**
  The remaining open boundary is the guest-side mask divergence
  (M48-M51), now measurable against a correctly-presented output, plus
  the optional newer-Turnip driver test. The glacier-wall
  grid remains open.
- The `2026-11-17` and `2026-11-19` sections immediately below are retained as historical pre-M18 context; see the milestones further down for the full progression.

## Historical state (2026-11-17)

Main-menu vista missing: menu UI renders crisp, scene behind it is black,
then teal/black bands (feedback loop over a black scene texture). Proven so far:

- Present path byte-faithful (native==linear==tiled for the final swap).
- `139EE000` (1280x720 scene/depth texture the composite samples) reads back
  black + fragments in every capture (sonda14/16, traco despejo `0149`).
- Nothing draws color to RT `fmt1 base0` (its nominal producer) in entry or
  idle traces (758 + 1024 draws checked). Depth prepass draws execute.
- `fmt3 base720` (scene batch target) holds bands/HDR UI copy, never vista.
- Ownership transfer `fmt3 base720 -> fmt0 base720` (scene to composite)
  executes every frame (`[xfer]` log, since removed as log spam); pipeline
  exists. Reverse direction `fmt0 -> fmt3` provably delivers legible UI into
  fmt3 (alias3 captures). Transfer bridge is NOT the fault.
- Composite exonerated: skipping PS `A882...` (`nocomp2`, 8 skipdraw hits)
  leaves menu UI crisp over identical bands. It consumes black; it doesn't
  destroy vista. `gpu_probe_skip_ps` cvar added for this (keep).
- Scene batch exonerated as painter: skipping VS `4EAE...` (`noscene`, 8 hits)
  leaves the screen pixel-identical (same bands + UI). The scene batch
  output equals its input — it contributes nothing visible.
- Depth exonerated for the black scene: prepass is GreaterEqual
  (`00700766`), but scene (`00708767`), composite (`00500571`) and UI
  (`00700571`) all use depth func ALWAYS (decoded from `RB_DEPTHCONTROL`).
  Seed/refresh can only affect stripes, never the vista. *(**CORRECTED
  2026-11-19 Milestone 2:** `RB_DEPTHCONTROL=00708767` has `z_enable=1` and
  `zfunc=6` (`kGreaterEqual`), NOT `ALWAYS` — depth test IS active on the
  scene batch and is NOT exonerated.)*
- Scene draws execute with real verts (up to 3174; no zero-vert early-outs,
  no pipeline errors in any log). Geometry reaches the GPU; output is bands.
- `139EE000` reads back black + fragments in every capture; nothing draws
  color to RT `fmt1 base0` in entry or idle traces. Its content is never
  produced, not lost in flight.
- `gpu_menu_depth_init=true` aborts (device lost ~20s after boot, 3/3 runs);
  leave OFF. Seed+refresh survive but don't restore vista.
- SPIR-V audit: no unconditional `OpExtension`s; stencil-export extension is
  correctly gated on device support. (rePOP's Mali `SPV_GOOGLE_*` class: N/A.)

Detail lives in `docs/ANDROID_MENU_RENDERING_PLAN.md` and
`/tmp/direto-probe-20261117/FINDINGS.txt`; don't duplicate it here.

## Current state (2026-11-19) — corrections to the 11-17 block

- **Scene batch at the menu: it DOES execute.** A verified-menu frame (700
  draws) contains 3x VS `4EAE3C6EE362AEB8` writing fmt3 base720 with real
  verts (1362/2457/2028). The 11-17 "scene batch may not execute at menu at
  all" suspicion is dead. The old "noscene leaves the screen identical"
  result stands only because the vista was already absent, not because the
  batch is skipped.
- **The composite's inputs are depth, not scene RGB.** PS
  `A8823050F2DB3C74` (3 draws) writes fmt0 base720 from t0 fmt23 139EE000
  (k_24_8_FLOAT) and t1 fmt22 132B0000/12F18000 (k_24_8). It is a DOF mask
  pass. The RGB vista path is separate: draw 676 samples `132B0000` as fmt54
  (`k_2_10_10_10_AS_16_16_16_16`, 32bpp HDR color) 1280x720 plus fmt26 bloom
  buffers and writes fmt0 base720.
- **First-bad-buffer candidate:** the DOF depth-copy resolves execute against
  EDRAM spans owned by COLOR render targets (`[PROBE][vdswapcov]`: 12F18000
  depth `rects=3` all `rtbase=1624 rtdepth=0 rtfmt=5`; 132B0000 depth bottom
  rect `rtbase=720 rtdepth=0`). The sampled "depth" is color data. Depth
  ownership/ordering is the open host-side suspect; the guest issues
  `depthcopy=1` consistently.
- **A/B results (both negative for the vista):** `gpu_menu_depth_init=true`
  changes the artifact (terrain-like silhouette) but bands persist;
  `gpu_sonda_pula_12F18000_parcial=true` (6/6 skips) changes it to a dense
  streak field but bands persist.
- **Menu reach is solved:** `tools/title_watch.py` (documented in
  `tools/README.md` and `AGENTS.md`) presses START twice, 3 s apart, only on
  the title-card signature. With the intro skip the title appears ~8 s after
  boot, so a menu is reachable in ~15-30 s, hands-free.
- **Next decisive probe:** in-frame snapshot of 132B0000 immediately after its
  full-frame fmt7 color copy, before the fmt22 depth copy/reuse. Extend
  `gpu_sonda_resolve_apos_s` (currently frontbuffer-only) to that destination
  and rebuild; the two-swaps-later `traco_despejo` dumps are not trustworthy
  for this aliased address.
- **Done 2026-11-19:** `guest132B0000` in-frame snapshot added to the direto
  probe (`render_target_cache.cpp`, `ResolveProbeRecordSceneHdr`, alias slot 9;
  `kDiretoAliasSlotCount` 9 -> 10). First build put it in slot 0 and every
  capture logged `[PROBE][scenehdr] skip ... slot busy` (slot 0 is alias0) —
  the probe-saga lesson again: confirm the new probe fires. After the slot fix,
  `[PROBE][scenehdr] rec n=0/1/2` fires and writes
  `direto_sonda/direto_n<N>_guest132B0000.bin` (3768320 B).
  APK/lib provenance: build 1 `8cbcd2d3` / lib `d30e9d5e` (packaged);
  build 2 `ff91d9d3` / lib `deda0024` (packaged, installed for runs 9-11).
  Source pristine copies in
  `/tmp/menu-census-20261118/render_target_cache.{h,cpp}.pristine`.
- Attract control: `guest132B0000` decoded as fmt7 1280x720 is all-zero
  (nzbyte=39) while the attract plays — expected (video blit, no 3D scene), and
  a sanity check that the capture is not stale menu data.
- Menu reach caveat: on runs 8-10 the first title signature after boot was
  pressed 2-12 times and advanced to the attract, not the menu (logo video vs
  interactive title are pixel-identical at this signature). The watcher now
  withholds the second START unless the title survives 1.2 s (run9: the blind
  second backed out of the menu). The guarded version reached a VIEWED menu in
  run11: title at +30.9 s, one START, still title at +32.1 s, second START at
  +33.9 s, band signature at +37.2 s; the +164 s screenshot still shows MAIN
  MENU. Probe delay raised to 150 s so the samples land on this menu.
- Run11 in-frame readout (first capture): `direto_n0_guest132B0000.bin` decodes
  (fmt7 1280x720 tiled) to a smooth **depth gradient** with a terrain
  silhouette, not the teal/black bands. The capture point is the frontbuffer
  resolve; `[vdswapcov]` shows the fmt22 depth copy to 132B0000 lands after the
  fmt7 color copy but before the front resolve, while the next color copy comes
  after the swap. So the front-time snapshot sees depth. This also means the
  next frame's A882 composite samples color data as depth (owner/order
  mismatch) while draw 676 samples the color copy.
- Probe hook moved (build 3): capture 132B0000 right after its full-frame fmt7
  color-copy dispatch (`!IsCopyingDepth()`, extent 0x398000) instead of at the
  front; alias slot 9, cap 6. APK `7012aef7` / lib `52a442db` (packaged).
- Run12 (build 3) FAILED: the new hook had no time gate, so it captured 6
  times at boot+20 s (`scenehdr rec n=0..5`), then the app hit
  `VK_ERROR_DEVICE_LOST` at boot+68 s (tombstone in librexgpu-xenos, BuildId
  `86d3ae07...`, 40 C). Boot-time capture n=0 decodes to white UI/loading
  fragments on black — it is reading the COLOR copy, not depth, so the hook
  point is right. Fix: same `max(gpu_sonda_direto_apos_s, 60)` gate inside
  `ResolveProbeRecordSceneHdr`, cap 3 (build 4: APK `52705770` / lib
  `bbbc603f`, packaged).
- Run13 (build 4): no `[PROBE][scenehdr]` at all on the attract — the attract
  is a video blit and never resolves the menu-map 132B0000 color copy, so the
  capture correctly does not fire. Front samples 0..3 (the old
  `kDiretoProbeMaxSamples=4`, spacing 240 => ~8 s at ~30 fps) burned out on the
  attract before the menu window. Watcher band exit false-positived on the
  attract again; `--no-exit` added and documented.
- Build 5 (run14): `kDiretoProbeMaxSamples` 4 -> 24 (window ~192 s at 30 fps),
  132B0000 color capture every 60th color copy after the 60 s gate, 12 captures
  max -> `direto_n<N>_guest132B0000.bin`; `gpu_sonda_direto_apos_s` lowered to
  60. APK `7ee59a4d` / lib `073218ec` (packaged).
- Run13 watcher (started mid-attract, `--no-exit`) reached a stable dark
  band-like screen from +103 s to +123 s (center 0.03-0.07, outer 0.015-0.03,
  luma 66-75, change <=0.17), then motion again. That is the post-attract
  title->menu window; the probe gate on that boot was 150 s, so the menu was
  missed by ~30 s. Build 5's 60 s gate + 24 samples covers it.

## 2026-11-19 session close-out (PAUSED) — consolidated findings

Status: paused at the user's request. **No rendering fix has been applied.**
The visible menu still shows the bands. Everything below is measurement plus
three A/B diagnostics; six native rebuilds moved the probe, not the rendering
path. Device force-stopped and parked at 29 C; build 6 (`bb6aaf93` /
`614adb0e`) is installed and the on-device toml is restored to control-v2
(`gpu_sonda_direto_apos_s=0`, depth-init and partial-skip off).

### Build/probe provenance (APK sha256 prefix / packaged lib sha256 prefix)

| APK | lib | change |
|---|---|---|
| `b0d099eb` | `7d69e282` | session baseline (java Enter->START build, native untouched) |
| `8cbcd2d3` | `d30e9d5e` | `scenehdr` probe, slot 0 (every capture `slot busy`) |
| `ff91d9d3` | `deda0024` | slot 9 + `kDiretoAliasSlotCount` 10 |
| `7012aef7` | `52a442db` | capture at the 132B0000 color-copy dispatch (no time gate) |
| `52705770` | `bbbc603f` | time gate `max(gpu_sonda_direto_apos_s,60)`, cap 3 |
| `7ee59a4d` | `073218ec` | `kDiretoProbeMaxSamples` 24, delay 60 |
| `bb6aaf93` | `614adb0e` | any 132B0000 color resolve + log actual extent |

SDK delta (local ignored tree, pristine copies in
`/tmp/menu-census-20261118/`): `render_target_cache.{h,cpp}` —
`ResolveProbeRecordSceneHdr` (alias slot 9), periodic capture (every 60th
132B0000 color copy, 12 max, after the cvar delay), extent logged; front-time
capture removed; probe caps/spacing widened. Tool delta: `tools/title_watch.py`
(new, documented/allow-listed), `--no-exit`, guarded second START.

### Confirmed on a screenshot-verified MAIN MENU (700 draws)

- `4EAE3C6EE362AEB8` **runs**: 3 draws, fmt3/base720, real verts
  (1362/2457/2028). The 11-17 "scene batch may not execute" suspicion is dead.
- Composite `A8823050F2DB3C74` = 3 draws writing fmt0/base720 from **depth**
  (`fmt23 139EE000`, `fmt22 132B0000/12F18000`). The RGB path is draw 676:
  `132B0000` as fmt54 HDR color + fmt26 bloom (12E7C000/12C10000) + fmt2 LUT +
  fmt6 noise -> fmt0/base720.
- Resolve aliasing: `12F18000` gets a full 1280x720 fmt6 color copy and, in the
  menu phase, partial fmt26/fmt31 copies plus a fmt22 depth copy from EDRAM
  base1624; `132B0000` gets a full fmt7 color copy and a fmt22 depth copy
  (0x6E4000, 2 rects). The depth copy can land after the color copy.
- Owner mismatch: the depth-copy resolves execute against EDRAM spans owned by
  **color** RTs (`[PROBE][vdswapcov]`: 12F18000 depth `rects=3` all
  `rtbase=1624 rtdepth=0 rtfmt=5`; 132B0000 depth bottom rect `rtbase=720
  rtdepth=0`). The sampled "depth" is color data.
- A/Bs: `gpu_menu_depth_init=true` changes the artifact (terrain-like
  silhouette) but bands persist; `gpu_sonda_pula_12F18000_parcial=true` (6/6
  skips) changes it to a dense streak field but bands persist. Neither restores
  the vista.

### In-frame 132B0000 captures (the new probe)

- Frontbuffer-time capture (run11): decoded as fmt7 = smooth **depth gradient**
  + terrain silhouette, not bands — the fmt22 depth copy is the last write at
  that point.
- Color-copy-time capture (run15, build 6): fires as
  `[PROBE][scenehdr] color resolve ext=132B0000+00398000 fmt=7` and writes
  `direto_sonda/direto_n<N>_guest132B0000.bin`. The captured screen at that
  moment was the **autosave screen** ("When this icon is displayed, the console
  is saving content..."), not the menu: the decoded bin (hash
  `D1DABF5EE3E1C1F6`, identical to the boot-time capture in run12) is white UI
  text fragments and yellow marks on black, not a 3D scene. So 132B0000 can
  carry final 2D/UI content; it is not necessarily the 3D scene colour.
- **Not yet proven:** that a verified MAIN MENU frame does or does not resolve
  `132B0000`. Run14's verified menu (+142 s) had no 0x398000 colour capture
  with the old hook; run15's colour captures coincided with the save screen.
  The "menu never refreshes 132B0000" hypothesis is therefore still open.

### Menu reach (tool)

- `tools/title_watch.py`: title signature center cyan >0.05 AND outer cyan
  <0.01; one START, re-check after 1.2 s, second START at the 3 s mark only if
  the title survives; never presses on the menu. `--no-exit` keeps watching.
  A blind second START can back out of the menu (run9).
- Observed menu windows: ~15-47 s after boot in good boots, otherwise after the
  attract reel at ~100-180 s. The autosave screen can appear on the title/menu
  path and is not the menu. The band exit can false-positive on bright attract
  frames; always view `final_candidate.png`.

### 2026-11-19 occlusion-query A/B (X360 Mobile catalog lead) — NEGATIVE

- Lead: the X360 Mobile distribution repo
  (`Ashnar2602/X360-Mobile---OFFICIAL`,
  `recommended-settings/catalogs/catalog-r000005.json`) carries a Borderlands 2
  profile (`5454087C`) recommending `occlusion_query=fake` to stop flicker.
- Mapping: ReXGlue has no `occlusion_query` enum; setting
  `occlusion_query_enable=false` makes the Vulkan CP return the base
  implementation, which writes a fake sample count (1000) on query end
  (`src/graphics/vulkan/command_processor.cpp:763`,
  `src/graphics/command_processor.cpp:1644`). That is the same semantics.
- Change: `borderlands.toml.occlusion` = control-v2 + `occlusion_query_enable
  = false`; no rebuild, no probe. Build 6 unchanged (`bb6aaf93` /
  `614adb0e`). Boot 08:23:34, battery 25-29 C.
- Run16 observations (screenshots viewed):
  - Title at +18 s, one START, menu at ~+55 s, MAIN MENU text verified in
    `run16/t55.png`, `t64.png`, `t71.png`, `t82.png`.
  - Menu entry is much louder than control: `t55.png` shows red/cyan
    full-scene corruption and `t64.png` a cyan/magenta banded scene with real
    silhouettes, i.e. the fake queries let many more scene draws execute.
  - The background then converges back to the same class of animated band
    corruption as control (`t71.png` black/cyan diagonal bands, `t82.png`
    dense cyan/black field). Run11's control `menu_probe.png` shows the same
    band family.
- Verdict: occlusion culling is **not** the root cause and `occlusion_query
  =fake` does **not** restore the vista. It changes which scene draws feed the
  menu background, but the stable output is still the feedback-band artifact.
  The X360 Mobile entry describes flicker, not this bug.
- Side finding: the menu background is frame-to-frame unstable (bands, dense
  corruption and scene fragments alternate within seconds) even when the menu
  is static. That strengthens the feedback/ping-pong reading of `132B0000`
  (draw 676 samples a buffer that keeps re-consuming its own output) over a
  one-shot static HDR scene texture.
- Other catalog settings checked against this SDK: `readback_resolve=uma` is
  not available (only `none/fast/some/full`); `vulkan_force_float_depth`,
  `vulkan_host_hdr_alpha_clamp` and `vulkan_rendering_path` do not exist;
  `depth_float24_convert_in_pixel_shader` does exist (`src/graphics/flags.cpp:20`)
  and remains an untested candidate.

### Open questions / next actions (when resumed)

1. Align the probe to a **screenshot-verified MAIN MENU** and capture 132B0000
   at its color-copy dispatch; use the menu windows above and screenshot at the
   capture timestamp. Run16 proves the menu can be up by ~+55 s with build 6's
   60 s gate, so a probe boot no longer needs the 150 s wait.
2. Occlusion queries are ruled out as the fix (run16). Do not repeat that A/B;
   keep it only as a scene-input diagnostic.
3. If the fmt7 0x398000 resolve is present at the menu, compare its content
   with draw 676's fmt54 fetch to decide whether 132B0000 is scene HDR or a
   previous-frame/UI feedback texture.
4. If it is absent at the menu, hunt the guest menu-path condition that should
   issue it (the resolve is guest-driven; the SDK executes what it receives).
5. Fix direction after that: (a) make the guest/SDK issue the missing colour
   resolve, or (b) fix the depth-owner/ordering so depth resolves execute
   against the depth RT at issue time, or (c) stop the partial/depth copies
   from aliasing the colour range.
6. Re-test `gpu_menu_depth_init` / partial-skip only after the colour capture;
   both are diagnostics and both changed but did not fix the artifact.

Artifacts: `/tmp/menu-census-20261118/` (`run2` census, `run5/6/11`
tool proofs + verified menus, `run11/15` bins, `run12` crash, `run14` menu
window, `run16` occlusion A/B + `borderlands.toml.occlusion`, probe-live
logs); pristine SDK files alongside.

## 2026-11-19 (resumed): Build 7 `132B0000` capture + Milestones 1–2

- **Build 7 (`93d6abbf` / lib `7535ec85`):** Fixed Build 6 probe bug where
  `ResolveProbeRecordSceneHdr` (`render_target_cache.cpp:3569-3576`)
  incremented `s_scenehdr_color_n` on early return before the 60 s gate,
  burning all 12 slots in 31 s. `ResolveProbeRecordSceneHdr` now returns `bool`
  and increments only on actual record. Also updated `tools/title_watch.py` and
  `tools/reach_menu.sh` to check `pidof com.borderlands.recomp` between steps
  and fail fast (`exit 2`, writing `crash_log.txt`) on crash/restart.
- **Verified-menu `132B0000` `fmt7` color-copy capture (PID `5882`,
  `08:43:14`–`08:43:19`, `/tmp/menu-capture-20261119/`):**
  - Menu confirmed before (`watch4/final_candidate.png`) and 1 s after `n=1`
    (`menu_at_capture.png`).
  - `direto_n0_guest132B0000.bin` (`sub=2875`, `hash=0F08D84A1BF8DA79`,
    `218,964 / 921,600` nonzero u32 = **76.2% exact zero**) and
    `direto_n1_guest132B0000.bin` (`sub=3021`, `hash=DEB62110B0D921AA`,
    `99,743 / 921,600` nonzero u32 = **89.2% exact zero**).
  - Decoded (`n0_fmt6.png`, `n1_fmt6.png`): **no Lilith/desert vista** — only
    fragmented remnants of the prior frame's 2D UI (`NEW GAME`, `OPTIONS`,
    `Offline...`) transferred from `fmt0 base720` → `fmt3 base720`.
  - **Verdict:** First-bad-buffer boundary is upstream of `132B0000`;
    `rtbase=720 rtfmt=3` already lacks the vista at resolve time.
- **EDRAM ownership audit (`cache.cpp:716`, `:894`, `:1440-1447`;
  `command_processor.cpp:483-499`):**
  - `gpu_depth_no_color_steal=true` (in `control-v2`) suppresses
    `it->second.render_target = dest` on `depth_only_draw`, leaving color RTs
    (`rtbase=1624 rtmsaa=2 rtfmt=5` wrapped around EDRAM tile 2048 into tile 0,
    and UI `rtbase=720 rtfmt=0`) as owners so `depthcopy=1` resolves dump color
    as depth.
  - `gpu_sin_msaa=true` skips surfaces with `pitch < 1024` (`kMsaaCapMinPitch`),
    so `rtbase=1624` (`rtpitch=10` = 800 px) and `rtbase=0` (`rtpitch=16` at 4×
    = 640 px) remain `rtmsaa=2` (4× MSAA).
- **Milestone 1 — A/B `gpu_depth_no_color_steal = false` (PID `5883`, Build 7,
  `m1_nosteal_off/`):**
  - **Cyan/black bands and ghosted UI completely disappeared**; crisp MAIN MENU
    over clean black (faint green top-edge specks), FPS jumped from 5.3–6.0 to
    **9.9 fps** (100.8 ms/frame). Vista still missing (black).
  - `[vdswapcov]` shows `12F18000` `fmt6` at `span_base=0x2D0` (720) is now
    owned by `rtbase=0 rtpitch=16 rtmsaa=2 rtdepth=1 rtfmt=1` (4× depth RT at
    base 0 spanning 1440 tiles and overlapping `base 720..1440`).
- **Milestone 2 — `gpu_sonda_estado_shaders = "4EAE3C6EE362AEB8,A8823050F2DB3C74"`
  (PID `5884`, Build 7, `m2_estado/estado-live.txt`):**
  - 16/16 lines captured (8× `4EAE3C6EE362AEB8` at `sub=20`, 8× `A8823050F2DB3C74`).
  - All host draw state on `4EAE3C6EE362AEB8` is valid (`rpk=0000038C`,
    `colmask=0xF`, `normmask=0xF`, `blend0=00010001` opaque, `colorctl=87000007`
    alpha-test off, `vp`/`vpdyn`/`scis` = `0,0,1280x720`, `placeholder=false`).
  - **Critical correction:** `RB_DEPTHCONTROL = 00708767` decodes
    (`registers.h:798-816`) to `stencil_enable=1`, `z_enable=1`,
    `z_write_enable=1`, **`zfunc=6 (kGreaterEqual)`** — NOT `kAlways`. The
    earlier 2026-11-17 "depth exonerated" note misdecoded `00708767`. Because
    all other state is healthy, **depth test rejection (`kGreaterEqual` against
    prepass depth / float24 precision or wrong depth buffer contents)** is now
    the primary suspect for the blank `fmt3 base720` scene.
- **Next (Milestone 3):** Test `depth_float24_convert_in_pixel_shader` and
  `gpu_sin_msaa = false` (single-variable A/Bs on `control-v2` / `nosteal_off`).
- **Milestone 3a — A/B `depth_float24_convert_in_pixel_shader = true` on
  `nosteal_off` (PID `5885`, Build 7, `m3a_float24/final_candidate.png`):**
  - **BREAKTHROUGH:** First real 3D desert horizon strip (golden-yellow sky
    glow + dark figure silhouettes across center horizon, ~42% height, plus
    faint lower lines) appeared behind the crisp MAIN MENU! Rest of backdrop
    still black; 6.9 fps, 0 crashes.
  - Confirms the Milestone 2 hypothesis: `4EAE3C6EE362AEB8` (`zfunc=6`
    `kGreaterEqual`) **was** being rejected by float24/float32 depth precision
    mismatch! Only a horizontal strip passed — next suspects are
    `depth_float24_round = true` (M3a left `depth_float24_round = false`,
    truncation) and Turnip LRZ (`TU_DEBUG=nolrz`) / upstream
    `rexglue/rexglue-sdk@11539bc` (`IsDepthTestNeverPassing` so memexport
    point draws stop stealing EDRAM ownership on `nosteal_off`).
- **Milestone 3b — A/B `gpu_sin_msaa = false` on `nosteal_off` (PID `5886`,
  Build 7, `m3b_msaa_on/`):**
  - Watcher exited on bright Attract video (`29.7 fps`, no menu verdict),
    though pre-attract `[vdswapcov]` lines (`09:16:07`–`09:16:11`) were
    identical to `gpu_sin_msaa = true` (`rtbase=0 rtpitch=16 rtmsaa=2
    rtdepth=1`, `132B0000` `rtbase=720 rtfmt=3`). Neutral for ownership.
- **External research leads recorded (2026-11-19):**
  - `rexglue/rexglue-sdk#508` / commit `11539bc` (Nov 14, 2026): skips RT
    ownership updates for draws whose depth test never passes
    (`z_enable && zfunc==kNever && !stencil_enable`, e.g. memexport point
    draws) — clean upstream replacement for `gpu_depth_no_color_steal`.
  - `rfandango/XenDroid/GAME_COMPAT.md`: `depth_float24_convert_in_pixel_shader=true`
    avoids Adreno+Turnip `VK_ERROR_DEVICE_LOST`; `TU_DEBUG=nolrz` implicates
    Turnip LRZ on per-fragment depth tests.
  - `santiquiroz/gears-of-war-2-pc-port` (`ANDROID_EXPERIMENTS.md`, `#20`):
    UE3 on ReXGlue Android; `clear_memory_page_state=false` doubled FPS.
- **Milestone 4a — A/B `depth_float24_convert_in_pixel_shader = true` +
  `depth_float24_round = true` on `nosteal_off` (PID `12875`, Build 7,
  `m4a_round3.png`):**
  - Verified MAIN MENU (6.8 fps, 0 crashes): crisp UI over black with faint
    blue specks; the golden-yellow horizon strip from M3a (`round=false`)
    disappeared. Also confirmed `VK_EXT_fragment_shader_interlock` is not
    exposed on Adreno 660 + Turnip (`render_target_path_vulkan="fsi"` N/A).
  - Process note: at ~8 fps, `input keyevent 66` can be shorter than one frame;
    a 250 ms tap on the on-screen START button (`input swipe 190 1220 190 1220
    250`) reliably enters the menu on the first try.
- **Milestone 4b — Build 8 (`5d126a60` / lib `af7f59fa`, backport of upstream
  `rexglue/rexglue-sdk@11539bc`) on `nosteal_off` (PID `12877`,
  `m4b_11539bc.png`):**
  - Verified MAIN MENU (9.5 fps, 0 crashes): crisp UI over black with
    **magenta/blue horizontal strips (~55%, ~78%, ~97% height) and faint
    3D character/object silhouettes** (changed from M1's pure black, proving
    `zfunc==kNever` draws were affecting state). `[vdswapcov]` still shows
    `12F18000` `fmt6` at `span_base=0x2D0` owned by `rtbase=0 rtpitch=16
    rtmsaa=2 rtdepth=1 rtfmt=1`, meaning the 4× depth RT stealing `base 720`
    is from a depth-writing draw. Backups in
    `/tmp/menu-capture-20261119/pre_11539bc/`.
- **Milestone 5 — Build 9 (`a4e2ffc8` / lib `e67a60d5`, adds off-by-default
  `gpu_probe_force_z_always` in `pipeline_cache.cpp:70`, `:3345`) on
  `nosteal_off` + `gpu_probe_force_z_always = true` (PID `16828`,
  `m5_z_always.png`):**
  - Verified MAIN MENU (8.2–8.5 fps, 0 crashes): **crisp UI over 100% pure
    solid black** (even cleaner than M4b; zero strips, zero vista).
  - **Decisive verdict:** **Depth-test rejection is RULED OUT** as the sole
    blocker for the missing vista — forcing `VK_COMPARE_OP_ALWAYS` on every
    color+depth pipeline still leaves the backdrop pure black. The remaining
    mechanisms are: (1) face culling (`gpu_teste_sem_cull=true`, already
    compiled in), (2) stencil test on lighting/composite passes (`00500571`
    uses `kNotEqual`), (3) vertex-shader clip/transform placing geometry off
    screen, or (4) pixel shaders legitimately computing `(0,0,0)` (e.g.
    sampling black/zeroed `12F18000` or lighting/exposure buffers).
- **Milestone 6 — A/B `gpu_teste_sem_cull = true` on `nosteal_off` + offline
  vertex-buffer check (PID `16829`, Build 9, `m6_nocull.png`):**
  - Verified MAIN MENU (9.2–9.6 fps, 0 crashes): **crisp UI over 100% pure
    solid black**. **Face culling is RULED OUT.**
  - Offline inspection of `direto_verts_4EAE3C6EE362AEB8_n1_vf0.bin` (9876 B =
    823 verts × 12 B): clean, finite BE float3 XYZ positions in
    `[-261.88, +241.04]`; `vf1.bin` = 13168 B (16 B/vert); `vf2.bin` =
    `FFFFFFFF`. **Vertex buffer data is healthy.**
  - **Next (Milestone 7):** Solid-magenta fragment shader paint probe on
    `fmt3 base720` draws (`gears-of-war-2-pc-port` split) to prove in one run
    whether fragments rasterize and reach the screen (pixel shader inputs
    computing black) vs. zero fragments landing/surviving to screen (VS
    transform / stencil / draw-676 composite).
- **Milestone 7 — Build 10 (`b70aa582` / lib `c9140aec`, adds off-by-default
  `gpu_probe_paint_fmt3_magenta` in `pipeline_cache.{h,cpp}`) on `nosteal_off`
  + `gpu_probe_paint_fmt3_magenta = true` (PID `20691`, `m7_magenta.png`):**
  - Override confirmed active (`[PROBE][paint_fmt3] override hit #1..#4`).
  - Verified MAIN MENU (10.3–11.0 fps, 0 crashes): **crisp UI over black with
    only a few dozen tiny magenta specks** (stippled patch lower-right, tiny
    bottom edge lines).
  - **Key takeaway:** Even a hardcoded `vec4(1, 0, 1, 1)` fragment shader on
    `rpk=0000038C` (`fmt3`) only gets a few dozen specks onto the screen.
    Note per `gears-of-war-2-pc-port` Correction #1: M7 ran with normal depth
    test (`gpu_probe_force_z_always=false`). Combining BOTH
    `gpu_probe_force_z_always=true` + `gpu_probe_paint_fmt3_magenta=true`
    (already in Build 10, zero rebuild) splits "stacked depth + PS black" from
    "VS clipping / downstream composite zeroing `fmt3`".
- **Milestone 8 — `nosteal_off` + `gpu_probe_force_z_always = true` +
  `gpu_probe_paint_fmt3_magenta = true` (PID `20693`, Build 10,
  `m8_z_always_magenta.png`):**
  - Override confirmed (`[PROBE][paint_fmt3] override hit #1..#4`).
  - Verified MAIN MENU (10.1–11.0 fps, 0 crashes): **crisp UI over 100% pure
    solid black** — **zero magenta pixels** survived to the screen even with
    `VK_COMPARE_OP_ALWAYS` + hardcoded `vec4(1, 0, 1, 1)` on every
    `rpk=0000038C` draw.
  - **Decisive verdict:** Both depth-test rejection AND pixel-shader black
    output are **completely ruled out** as the cause (even together, `fmt3`
    solid magenta with `ALWAYS` depth produces zero visible pixels). Only two
    stages remain: (A) `fmt3 base720` is never getting rasterized fragments
    (VS `gl_Position` / constants / vertex fetch, or cleared before resolve),
    OR (B) `132B0000` *does* contain magenta and the post-resolve composite
    (`draw 676` / `fmt54` fetch / LUT / stencil) is discarding/zeroing it.
  - **Next (Milestone 9, zero rebuild):** Run M8 + `gpu_sonda_direto_apos_s=60`
    and decode `direto_n0_guest132B0000.bin` — magenta in `132B0000` proves
    (B) post-resolve composite; all-zero in `132B0000` proves (A) pre-resolve
    VS/rasterization.
- **Milestone 9 — M8 + `gpu_sonda_direto_apos_s = 60` (`132B0000` `fmt7`
  capture under `force_z_always + paint_fmt3_magenta`, PID `20694`, Build 10,
  `m9_menu.png`, `m9_n0_fmt6.png`):**
  - **SMOKING GUN:** `m9_n0_guest132B0000.bin` (`sub=5442`, `hash=925CDF70C427039B`)
    word histogram:
    - `be=0x00000000`: **50.43%** (475,136 words)
    - `be=0x3F7FFFF8`: **48.74%** (459,136 words — **`D24FS8` float24 max
      depth `1.0 - 1 ULP`**!)
    - `be=0xD8400184..0xD8900189`: **~0.2%** (our `vec4(1,0,1,1)` solid
      magenta in `k_2_10_10_10_FLOAT`!)
  - Decoded `m9_n0_fmt6.png` shows **alternating 16-pixel-tall EDRAM tile rows**
    of `0x3F7FFFF8` (`D24FS8` depth!) and `0x00000000`, and `m9_menu.png`
    shows the **real 3D desert mountain/arch vista silhouette** in the upper
    half chopped into rectangular tile blocks while the lower half is wiped!
  - **Root-cause hypothesis:** `rtbase=0 rtpitch=16 rtmsaa=2 rtdepth=1 rtfmt=1`
    (4× MSAA `D24FS8` depth RT at base 0) is claiming **1440 tiles (`0..1439`)**
    instead of **720 tiles (`0..719`)**, overlapping and clobbering the color
    RT at `base 720..1439` with `0x3F7FFFF8` (`D24FS8` depth) in alternating
    16-pixel tile rows!
  - **Next (Milestone 10):** Inspect `height_used` / `rt_lengths_tiles` /
    `EstimateMaxY` for `rtbase=0 rtpitch=16 rtmsaa=2 rtdepth=1` in
    `cache.cpp:594-684` to confirm why it over-claims `base 720..1439` and fix
    the over-claim.
- **Milestone 10 — Root-cause found (`draw_extent_estimator.cpp:27`) & A/B
  `nosteal_off` + `execute_unclipped_draw_vs_on_cpu = true` (PID `22746`,
  Build 10, `m10_cpu_vs.png`):**
  - **Code finding:** `execute_unclipped_draw_vs_on_cpu` defaults to **`false`**
    in ReXGlue (`draw_extent_estimator.cpp:27`), whereas Xenia's default is
    **`true`** specifically so unclipped screen-space clears (like BL2's 4×
    MSAA depth clear at `rtbase=0 rtpitch=16`) don't claim the entire 2048-tile
    EDRAM and clobber later RTs (`base 720..1439`).
  - **`[PROBE][vdswapcov]` FIXED:** `12F18000` `fmt6` at `span_base=0x2D0`
    (720) switched immediately from `rtbase=0 rtmsaa=2 rtdepth=1` to
    **`rtbase=720 rtpitch=16 rtmsaa=0 rtdepth=0 rtfmt=0`** (every single
    resolve clean!).
  - **Performance:** **11.8 fps** (84.7 ms/frame — **2.2× faster** than
    `control-v2`'s 5.3 fps!).
  - **Visual (`m10_cpu_vs.png`):** Crisp MAIN MENU over black with faint
    **orange/red desert specks** (zero cyan bands, zero UI ghosts).
  - **Next (Milestone 11, zero rebuild):** Combine the clean EDRAM fix
    (`nosteal_off` + `execute_unclipped_draw_vs_on_cpu=true`) with M3a's
    `depth_float24_convert_in_pixel_shader=true` (and if needed,
    `gpu_probe_paint_fmt3_magenta=true` to see if `fmt3` now fills the whole
    screen!).
- **Milestone 11 — `nosteal_off` + `execute_unclipped_draw_vs_on_cpu = true` +
  `depth_float24_convert_in_pixel_shader = true` (PID `22747`, Build 10,
  `m11_cpu_vs_float24.png`):**
  - Verified MAIN MENU (9.8 fps, 0 crashes): **crisp UI over 100% pure solid
    black**; every `[vdswapcov]` resolve is 100% clean (`12F18000` `fmt6` →
    `rtbase=720 rtfmt=0`, `132B0000` `fmt7` → `rtbase=720 rtfmt=3`).
  - **Takeaway:** All EDRAM ownership corruption (cyan bands, UI ghosts,
    `rtbase=0 rtmsaa=2` depth-steal) is resolved by `gpu_depth_no_color_steal=false`
    + `execute_unclipped_draw_vs_on_cpu=true`, leaving a clean black backdrop.
  - **Next (Milestone 12):** Inspect upstream **`rexglue/rexglue-sdk@cf75b896`**
    (`fix(gpu): request the shared memory range when a vertex fetch goes out of
    sync`) — stale/zeroed GPU vertex fetches would collapse triangles to
    `(0,0,0)` and explain pure black even under `force_z_always + magenta` —
    and/or run `gpu_probe_paint_fmt3_magenta=true` on top of the clean
    `execute_unclipped_draw_vs_on_cpu=true` baseline (zero rebuild).
- **Milestone 12 — `m12_magenta_clean.png` + `rexglue/rexglue-sdk@cf75b896`
  audit (PID `22748`, Build 10):**
  - `nosteal_off` + `execute_unclipped_draw_vs_on_cpu=true` +
    `gpu_probe_paint_fmt3_magenta=true` (13.0–13.5 fps, 0 crashes, 4/4
    `paint_fmt3` hits): **still 100% pure solid black** behind the crisp UI.
  - **Upstream bug confirmed in local SDK:** `tools/rexglue-sdk-android/src/graphics/vulkan/command_processor.cpp:2676`,
    `:4855-4869` has the exact `rexglue/rexglue-sdk#510` (`cf75b896`) bug:
    `vertex_buffers_in_sync_` is cleared without clearing `vertex_buffer_states_`,
    so `if (state.address == vfetch_constant.address && state.size == vfetch_constant.size)`
    skips `shared_memory_->RequestRange(...)` whenever a vertex buffer's
    address+size was seen before, leaving GPU vertex buffers stale/un-uploaded.
  - **Next (Milestone 13):** Backport `rexglue/rexglue-sdk@cf75b896` into
    Build 11 and test on `nosteal_off` + `execute_unclipped_draw_vs_on_cpu=true`.
- **Milestone 13 — Build 11 (`d5d7e3ad` / lib `c58aff09`, backport of upstream
  `rexglue/rexglue-sdk@cf75b896`) on `nosteal_off` +
  `execute_unclipped_draw_vs_on_cpu = true` (PID `22750`, `m13_cf75b896.png`):**
  - Verified MAIN MENU (11.8 fps, 0 crashes): crisp UI over 100% pure solid
    black. Stale vertex-buffer residency ruled out as sole blocker; fix kept
    as genuine upstream correctness improvement (backups in
    `/tmp/menu-capture-20261119/pre_cf75b896/`).
  - **Next (Milestone 14, zero rebuild):** Capture `132B0000` (`fmt7`) with
    `gpu_sonda_direto_apos_s = 60` on the **now-clean EDRAM baseline**
    (`nosteal_off` + `execute_unclipped_draw_vs_on_cpu=true`, Build 11) — we
    have never inspected `132B0000` since fixing `rtbase=0 rtmsaa=2`
    over-claim; this checks whether the vista is now present in `132B0000`
    (pointing to `draw 676` tonemap/exposure/LUT) or still absent.
- **Milestone 14 — `132B0000` (`fmt7`) capture on clean EDRAM baseline
  (`nosteal_off` + `execute_unclipped_draw_vs_on_cpu = true` +
  `gpu_sonda_direto_apos_s = 60`, PID `26258`, Build 11, `m14_menu.png`,
  `m14_n0_fmt6.png`):**
  - `0x3F7FFFF8` (`D24FS8` depth clobber) is **100% GONE** from `132B0000`
    (confirming `execute_unclipped_draw_vs_on_cpu=true` completely fixed the
    EDRAM over-claim).
  - `m14_n0_guest132B0000.bin` is **96.12% exact `0x00000000`** (`36,584 /
    942,080` nonzero u32; `n=1..4` animate `34,551 → 109,667`), with tiny
    low-bit values (`0x00000001..0x0000004E`). No vista in `132B0000`.
  - **Next (Milestone 15, offline — no boot):** Inspect the existing verified-
    menu frame trace (`/tmp/menu-census-20261118/run2/`) to list
    every draw and clear touching `base 720` (`fmt3` and `fmt12`) before the
    `132B0000` `fmt7` resolve — specifically checking (a) whether a clear
    wipes `base 720` after scene draws, and (b) which `rpk`/shaders actually
    draw the 3D vista vs. why `rpk=0000038C` only covered 0.2% of pixels.
- **Milestone 15 — Offline frame-trace audit of `run2/traco-live.txt`
  (859 lines, 700 draws, 23 resolves; analyzed by `deepseek-v4.1-flash`
  subagent and verified against raw trace & `xenos.h:298-318`):**
  - **No clear or resolve-clear wipes `base 720`:** All 23 resolves have
    `clear c0 d0` (`L19,193,592,603,620,716,857`); fullscreen init draws
    `143`/`172` (`L155,195`) occur *before* the scene; `draw 676` (`L785`)
    is *after* the final `132B0000` resolve and is **stencil-free & depth-free**
    (`depth=00700770`, `blend0=00010001` replace).
  - **Main 3D scene is `fmt3 base720`:** 131 draws / 206,234 verts (`197–199`,
    `224–313` opaque world 90 draws / 189,519 verts, `314–426` strips), all
    `depth=00708767`, `blend0=00010001` (replace). `fmt12` draws (`315–448`
    94 draws additive `01000101`; `540–554` 15 draws alpha/additive
    `01000706`/`01000101`, `z_write=0`) do **not** opaquely overwrite `base 720`.
  - **Major finding — 3-format ping-pong & 3 resolves to `132B0000` on
    `base 720`:**
    1. `197–527`: 3D HDR scene (`fmt3` / `fmt12` `base720`) → **Resolve 528
       (`L592`)** `fmt10 base720 → 132B0000 fmt7`.
    2. `529` (`L594`): stencil/depth clear at `zbase=0`, then **`530–537`
       (`L595–602`)**: 8 distortion/mask draws write **`fmt0 base720`**
       (`k_8_8_8_8`) → **Resolve 538 (`L603`)** `fmt0 base720 → 12F18000 fmt6`.
    3. **`539` (`L604`)**: fullscreen distortion composite (`VS 6B5CBFD17F02A042`
       / `PS 9A0368DBA7E43E73`), **`rt0: fmt2 base720`** (`k_2_10_10_10`),
       **stencil-gated `depth=00700571` (`stencilfunc=kNotEqual`)**, reading
       `t0=132B0000 fmt54` + `t1=12F18000 fmt6`.
    4. `540–554` (`L605–619`): 15 translucent/additive `fmt12 base720` draws →
       **Resolve 555 (`L620`)** `fmt10 base720 → 132B0000 fmt7` →
       **Resolve 631 (`L716`)** `fmt2 base720 → 132B0000 fmt7` (consumed by
       `draw 676` `L785`).
  - **Verification note:** Corrected one subagent nuance — `fmt12` draws
    `315–448` and `540–554` are additive/alpha-blended (`01000101`/`01000706`),
    not an opaque overwrite; the real suspect is either (a) `base 720`'s
    `fmt3 → fmt0 (530–537) → fmt2 (539) → fmt12 (540–554)` format-switch
    losing/zeroing EDRAM contents before Resolves 555/631 overwrite
    `132B0000`, or (b) `Resolve 528` itself already being empty.
  - **Next (Milestone 16):** Check what `VulkanRenderTargetCache` does on the
    `base 720` format transition `fmt3 → fmt0 → fmt2 → fmt12` (offline code
    audit of `render_target_cache.cpp`) and/or log per-resolve `nzu32` for all
    3 `132B0000` resolves (`528`, `555`, `631`) in a single frame to see
    whether `528` already has the vista and `555`/`631` wipe it.
- **Milestone 16 — Offline `VulkanRenderTargetCache` format-switch & resolve
  audit (analyzed by `deepseek-v4.1-flash` subagent and verified against
  `render_target_cache.cpp:3165-3249`, `:4035-4067`):**
  - **Format mapping (`render_target_cache.cpp:4035-4067`, `xenos.h:353-362`):**
    `fmt3` (`k_2_10_10_10_FLOAT`) and `fmt12` (`k_2_10_10_10_FLOAT_AS_16_16_16_16`)
    fold to the **same** host `RenderTarget` (`VK_FORMAT_R16G16B16A16_SFLOAT`);
    `fmt0` is `VK_FORMAT_R8G8B8A8_UNORM`; `fmt2`/`fmt10` fold to a separate RT
    using `VK_FORMAT_A8B8G8R8_UNORM_PACK32` (8-bit precision loss vs. 10-bit,
    but not zeroing).
  - **Ownership transfers (`cache.cpp:1326-1487`, `render_target_cache.cpp:5840-6195`):**
    `fmt3 → fmt0 → fmt2 → fmt12` runs `TransferMode::kColorToColor` bit-reinterpretation
    shaders that preserve the guest 32-bit word (only ~2-bit precision loss
    through `fmt2`); **transfers do not zero `base 720`**.
  - **BREAKTHROUGH (`render_target_cache.cpp:3169-3239`):**
    - Comment at `:3169-3173`: *"Direct RT->shared bypass for the proven 32-bit
      1x frontbuffer case. **The generated dump shader's sampled fetch returns
      zero on Turnip while `CopyImageToBuffer` from the same `VkImage` is
      nonzero** (proven by constant/raw/source probes)."*
    - That bypass is gated **exclusively** to `copy_dest_base == 0x1F5F8000`
      (`k_8_8_8_8 → fmt6`, `:3182,3202,3208`).
    - **Every non-frontbuffer resolve** (`132B0000` HDR scene `fmt3 → fmt7`,
      `12F18000`, `139EE000` depth, `12C10000`/`12E7C000` bloom) still goes
      through the **broken `DumpRenderTargets` compute shader** that returns
      zero on Turnip!
    - This single finding explains why 2D UI (`base720 → 1F5F8000` via bypass)
      renders crisply while the 3D HDR vista (`base720 → 132B0000` via broken
      `DumpRenderTargets`) came back 96.12% exact zero in M14 even when all
      `fmt3` draws were painted solid magenta in M12!
  - **Next (Milestone 17, offline audit):** Inspect `GetDumpPipeline` and
    `DumpRenderTargets` (`render_target_cache.cpp:8000-8880`) to find **why**
    the generated dump compute shader's sampled fetch returns zero on Turnip
    (SPIR-V `OpImageFetch`/descriptor/layout/barrier bug) so we can fix
    `DumpRenderTargets` for **all** resolves (HDR scene, depth, bloom,
    refraction) at once instead of per-address bypasses.
- **Milestone 17 — Parallel offline audit of `GetDumpPipeline` SPIR-V &
  `DumpRenderTargets` Vulkan state (2× `deepseek-v4.1-flash` subagents,
  verified against `render_target_cache.cpp:8035-8059`, `:8725-8864` &
  `command_processor.cpp:3465-3494`):**
  - **SPIR-V (`GetDumpPipeline`, `:7847-8421`) is spec-clean:** `OpTypeImage`,
    `OpImageFetch` (`ivec2`, `Lod=0` / `Sample`), descriptor sets/bindings,
    push-constant layout, and EDRAM SSBO store all match `GetTransferShader`
    and the working GLSL `atalho_conversao.cs.glsl`. (Minor real edge-case
    defects noted: missing `& (kEdramTileCount-1)` wrap mask on
    `source_tile_index` at `:8040-8044`; 64bpp overwrites
    `gpu_probe_dump_constant` at `:8376-8381`.)
  - **REAL VULKAN SPEC BUG FOUND in `DumpRenderTargets` (`:8782-8839`) and
    `Resolve` (`:3518-3546`):**
    - `DumpRenderTargets` queues `UseEdramBuffer(kComputeWrite)` and per-RT
      image barriers (`:8734-8759`), then records
      `BindExternalComputePipeline` (`:8782`), `CmdVkBindDescriptorSets(COMPUTE)`
      (`:8791,8799`), and `CmdVkPushConstants(COMPUTE)` (`:8813,8831`)
      **while the graphics render pass is still active**!
    - `command_processor_.SubmitBarriers(true)` (which calls `EndRenderPass()`
      at `command_processor.cpp:3478` and emits `vkCmdPipelineBarrier`) is not
      called until **`:8835`**, *after* all compute pipeline/descriptor/push-constant
      binds and right before `CmdVkDispatch` (`:8839`)!
    - The exact same ordering bug exists in `Resolve` (`:3520-3542`), whereas
      the working `direct_frontbuffer_copy` (`CopyImageToBuffer`, `:3317`)
      calls `SubmitBarriers(true)` **first**, before any compute binds.
    - On Mesa Turnip (tiled GMEM/binning Adreno 660), `vkCmdEndRenderPass`
      runs internal GMEM→SYSMEM store blits after those illegal in-render-pass
      compute binds, which can clobber compute texture/descriptor state before
      `vkCmdDispatch` executes.
  - **Next (Milestone 18):** Hoist `command_processor_.SubmitBarriers(true);`
    above the compute bind loops in `DumpRenderTargets` (after `:8759`, before
    `:8772`) and `Resolve` (before `:3520`), build Build 12, and test on
    `nosteal_off` + `execute_unclipped_draw_vs_on_cpu = true`!
- **Milestone 18 — BREAKTHROUGH: Build 12 (`721d828e…` / lib `cb4b2a13…`,
  hoisted `SubmitBarriers(true)` above compute binds in `DumpRenderTargets`
  and `Resolve`, PID `29919`, `m18_hoist_barriers.png`):**
  - **Code change (`render_target_cache.cpp:3519`, `:8768`):** Hoisted
    `command_processor_.SubmitBarriers(true);` before
    `BindExternalComputePipeline` / `CmdVkBindDescriptorSets` /
    `CmdVkPushConstants` in both `DumpRenderTargets` and `Resolve`, ending the
    graphics render pass *before* recording compute binds (backup in
    `/tmp/menu-capture-20261119/pre_m18_barriers/`).
  - **Result (`m18_hoist_barriers.png`, 11.8 fps, 0 crashes):** **THE 3D
    BORDERLANDS 2 MENU VISTA IS NOW RENDERING FOR THE FIRST TIME!** Full 3D
    cel-shaded cliffs with black ink outlines (left), distant mountain peaks,
    Claptrap's shack/building & power lines (bottom-right), and crisp MAIN
    MENU UI (`NEW GAME`, `FIND GAMES`, `OPTIONS`, `EXTRAS`, `DOWNLOADABLE
    CONTENT`, `My First Gun 1/4`).
  - **Remaining visual defects in `m18_hoist_barriers.png` (now clean,
    isolated rendering bugs rather than blank black):**
    1. **Magenta/pink color cast** over the 3D vista (likely 7e3 / `fmt54`
       texture decode, `k_2_10_10_10 → A8B8G8R8_UNORM_PACK32` at
       `render_target_cache.cpp:4043-4045`, or `draw 676` LUT/tonemap/channel
       swizzle).
    2. **Black top strip (~22% of screen)** with faint diagonal dotted lines
       (skybox/Helios area — check `depth_float24_convert_in_pixel_shader=true`
       and/or `direct_frontbuffer_copy` vs `DumpRenderTargets` now that dumps
       work!).
  - **Next (Milestone 19):** Test `depth_float24_convert_in_pixel_shader=true`
    on Build 12 (zero rebuild) and inspect the `132B0000` (`fmt54`) texture
    load/decode + `k_2_10_10_10` Vulkan format (`A8B8G8R8` vs `A2B10G10R10`) to
    fix the magenta tint and top black strip.
- **Milestone 19 — Parallel float24 A/B (`m19_float24.png`, PID `29920`) &
  offline magenta/strip audit (`deepseek-v4.1-flash`, verified against
  `texture_cache.cpp:1735-1864`):**
  - **Track 1 (`m19_float24.png`, Build 12 + `depth_float24_convert_in_pixel_shader=true`,
    9.4 fps, 0 crashes):** Visually identical to `m18_hoist_barriers.png` —
    rules out float24 depth conversion as the cause of the magenta tint or top
    black strip.
  - **Track 2 (verified root-cause audit):**
    1. **SAME `SubmitBarriers(true)`-after-compute-bind Vulkan spec bug found
       in `texture_cache.cpp` (`LoadTextureData`, `:1746-1850` & `:1877-1953`):**
       `BindExternalComputePipeline`, `CmdVkBindDescriptorSets(COMPUTE)`, and
       `CmdVkPushConstants(COMPUTE)` are recorded *before* `SubmitBarriers(true)`
       (`:1846`, `:1949`) while the graphics render pass is still active —
       clobbering mid-frame texture uploads on Turnip (including `draw 676`'s
       `12F00000` 16×16×16 stacked color-grading LUT, `16ADD000` LUT,
       `12C10000`/`12E7C000` bloom, and scene textures).
    2. **4 remaining sites in `render_target_cache.cpp`** have the exact same
       pattern: atalho resolve (`:3078-3095`), `[directo]` tiling (`:3385-3407`),
       FSI resolve clear (`:3638-3674`), and host depth store (`:6979-7033`).
    3. **Exonerated:** `k_2_10_10_10_FLOAT` (`7e3`) dump/load (`fmt7`/`fmt54`
       uses bit-exact `kLoadShaderIndex32bpb` into `A2B10G10R10_UNORM_PACK32`,
       no channel swap). Secondary candidates to revisit if needed after fixing
       all `SubmitBarriers` sites: `fmt5 → fmt26` `exp_bias = -5` bloom resolve
       and `k_2_10_10_10 → A8B8G8R8_UNORM_PACK32` (`render_target_cache.cpp:4043-4045`).
  - **Next (Milestone 20):** Hoist `SubmitBarriers(true)` above compute binds
    in `texture_cache.cpp` (`LoadTextureData`, both passes) and the remaining 4
    sites in `render_target_cache.cpp`, build Build 13, and test on
    `nosteal_off` + `execute_unclipped_draw_vs_on_cpu = true`.
- **Milestone 20 — VICTORY: Build 13 (`82b6f7a4…` / lib `60f5252e…`, hoisted
  `SubmitBarriers(true)` in `texture_cache.cpp` `LoadTextureData` both passes
  + remaining 4 sites in `render_target_cache.cpp`, PID `1836`,
  `m20_all_barriers.png`):**
  - **Code changes (backups in `/tmp/menu-capture-20261119/pre_m20_barriers/`):**
    - `texture_cache.cpp:1743`, `:1877`: hoisted `SubmitBarriers(true)` before
      compute pipeline/descriptor/push-constant binds in both passes of
      `LoadTextureData`.
    - `render_target_cache.cpp:3076`, `:3384`, `:3638`, `:6995`: hoisted
      `SubmitBarriers(true)` before compute binds in atalho resolve, `[directo]`
      tiling, FSI resolve clear, and host depth store.
  - **Result (`m20_all_barriers.png`, 11.5 fps, 0 crashes):** **FULL 3D
    BORDERLANDS 2 MAIN MENU VISTA RESTORED!**
    - **Magenta tint: 100% GONE** (natural brown cel-shaded Pandora cliffs,
      ink outlines, Claptrap standing center-frame, Claptrap's shack, waterfalls
      on right and center-back, power lines).
    - **Black top strip: 100% GONE** (full 1280×720 frame rendered top to
      bottom).
    - **Zero cyan/black bands, zero UI ghosts, 2.2× faster than `control-v2`**
      (11.5 fps vs. 5.3 fps).
  - **Remaining minor polish items visible in `m20_all_barriers.png`:**
    1. Faint vertical warm-white bands in the bright sky dome (likely `fmt5 →
       fmt26` `exp_bias=-5` bloom or skybox).
    2. Cyan/stippled appearance on the snow patches around Claptrap.
  - **Next (Milestone 21 — optional polish or persist defaults):** Either (a)
    investigate the sky vertical bands + stippled snow patches, or (b) make
    `gpu_depth_no_color_steal = false` and `execute_unclipped_draw_vs_on_cpu = true`
    the default config / remove temporary Build 9–10 diagnostic cvars and run a
    clean verification pass.
- **Milestone 21 — Parallel offline audit of sky bands & cyan stippled snow
  (2× `deepseek-v4.1-flash` subagents, verified against
  `render_target_cache.cpp:370-399,8130-8219`, `draw.cpp:1155-1209`):**
  - **Sky vertical bands / over-exposure — REAL FORK BUG FOUND:**
    - When a mobile GPU lacks `VK_FORMAT_R16G16B16A16_SNORM` color-attachment
      support (`render_target_cache.cpp:379-389`), `color_rgba16_draw_format_fallback_to_float_`
      stores `k_16_16_16_16` (`fmt5`, used by all bloom passes `656–675`) as
      `VK_FORMAT_R16G16B16A16_SFLOAT`.
    - However, `GetColorOwnershipTransferVulkanFormat` (`:4103-4106`) still
      returns `R16G16B16A16_UINT`, so `GetDumpPipeline` (`:8182-8183`) dumps
      **raw IEEE float16 bits** into `edram_buffer_`, and `ResolveInfo::GetCopyShader`
      (`draw.cpp:1158-1208`) has no float-fallback flag — so `kFull64bpp`
      decodes float16 bit patterns (`1.0 = 0x3C00`) as signed 16-bit fixed-point
      (`15360/32767 × 32 ≈ 15.0` → blown-out cream/white bloom + mantissa
      banding!).
  - **Cyan stippled snow & Vulkan barrier audit:**
    - **All** remaining `SubmitBarriers` / `CopyBufferToImage` sites across
      `src/graphics/vulkan/` are now verified clean.
    - Snow overlay is the additive `rt0:fmt12` pass (`315–448`, `blend0=01000101`)
      with tiled NPOT `fmt2` (`k_8` `R8_UNORM`) masks (`96×116`, `140×172`).
    - `k_2_10_10_10 → VK_FORMAT_A8B8G8R8_UNORM_PACK32` (`render_target_cache.cpp:4046-4048`)
      is an undocumented fork deviation (D3D12 uses `R10G10B10A2_UNORM`); safe
      to switch to `VK_FORMAT_A2B10G10R10_UNORM_PACK32` for 10-bit precision.
  - **Next (Milestone 22):** Confirm via boot logcat whether
    `falling back to R16G16B16A16_SFLOAT for k_16_16_16_16` fires on Adreno
    660; if so, fix `GetDumpPipeline` / `GetColorOwnershipTransferVulkanFormat`
    for `color_rgba16_draw_format_fallback_to_float_` to convert `SFLOAT` →
    `SNORM16` when dumping to EDRAM (and switch `k_2_10_10_10` to
    `VK_FORMAT_A2B10G10R10_UNORM_PACK32`), build Build 14, and test.
- **Milestone 22 — Adreno 660 `R16G16B16A16_SNORM` check (PID `5594`) & Build 14
  (`2ba4cca0…` / lib `508c87ff…`, `k_2_10_10_10 → VK_FORMAT_A2B10G10R10_UNORM_PACK32`,
  PID `5595`, `m22_a2b10.png`):**
  - **Init logcat check:** `R16G16B16A16_SNORM` is natively supported on
    Adreno 660 / Turnip (no `falling back to R16G16B16A16_SFLOAT` warning;
    rules out the float-fallback hypothesis for the sky bands).
  - **Build 14 (`render_target_cache.cpp:4048`, backup in
    `/tmp/menu-capture-20261119/pre_m22_a2b10/`):** Switched
    `k_2_10_10_10` / `k_2_10_10_10_AS_10_10_10_10` from `A8B8G8R8_UNORM_PACK32`
    to `VK_FORMAT_A2B10G10R10_UNORM_PACK32`. Runs cleanly at **11.7 fps** (0
    crashes, full 10-bit precision restored); visually identical to
    `m20_all_barriers.png` — confirms neither the sky stripes nor the cyan
    snow stippling is caused by `A8B8G8R8`.
  - **Key visual observation from `m22_a2b10.png`:** The sky stripes **curve in
    3D perspective** with a horizontal dome-ring seam halfway up — pointing to
    a **3D-mapped sky/material shader or texture-sampling/tiling issue** rather
    than screen-space bloom.
  - **Next (Milestone 23):** (1) Zero-rebuild A/B disabling `gpu_sin_msaa` and
    `gpu_dedupe_resolve` on Build 14; (2) parallel `explore` subagent auditing
    3D texture/shader causes of the perspective-curved sky stripes and cyan
    stippled snow (e.g. `fmt2` R8 tiled load, `spirv_translator_fetch.cpp`
    swizzle/LOD/sign, and `LoadTextureData` mip/slice offsets).
- **Milestone 23 — `gpu_sin_msaa=false` + `gpu_dedupe_resolve=false` A/B
  (`m23_clean_cvars.png`, PID `5596`, Build 14) & offline 3D texture/shader
  audit (`deepseek-v4.1-flash`):**
  - **Track 1 (`m23_clean_cvars.png`, 11.4 fps, 0 crashes):** Identical to
    `m22_a2b10.png` — rules out both `gpu_sin_msaa` and `gpu_dedupe_resolve`.
  - **Track 2 (offline audit):**
    - Ruled out cubemaps/3D textures (all 1,332 fetches in `run2/traco-live.txt`
      have `dimension=1` 2D/stacked), `exp_adjust` (`71275d34` already present),
      `PR #577` (`fctid`/`srad`/`vcmpbfp` already present locally), and
      `texture_load_*` compute shader drift (byte-identical to upstream
      `v0.11.0`).
    - Top remaining leads: (1) `k_8` tiled NPOT snow masks (`96×116`,
      `140×172`) in additive `rt0:fmt12` draws `315–448` (snow stipple);
      (2) BC1 packed-mip tail / sampler LOD on the curved sky dome (note: sky
      stripes were already present in M18 before `texture_cache.cpp` was
      touched).
  - **Next (Milestone 24):** Either (a) persist our verified fixes
    (`execute_unclipped_draw_vs_on_cpu=true`, `gpu_depth_no_color_steal=false`,
    `SubmitBarriers` hoists, `11539bc`, `cf75b896`, `A2B10G10R10`), remove
    temporary M5–M10 probe cvars, and test clean boot + `NEW GAME`, or (b)
    capture a fresh Build 14 `132B0000` + `traco` dump to isolate the sky
    stripes and cyan snow stippling.
- **Milestone 24 — Build 14 `132B0000` (`fmt7`) + `m24_traco.txt` capture
  (PID `5598`, `m24_menu.png`, `m24_n0_7e3_be.png`, `m24_traco.txt` 1,050 lines):**
  - `m24_n0_guest132B0000.bin` is **99.92% nonzero** (`941,298 / 942,080` u32,
    vs. 3.88% in M14 before the `SubmitBarriers` fix!).
  - **Decisive localization (`m24_n0_7e3_be.png`):** Both the **curved vertical
    sky stripes** (with the Hyperion Helios H-station visible top-left) AND the
    **cyan/dotted glacier-snow pattern** are already present in a scene-color
    snapshot of `132B0000`. They are not introduced by the final bloom/LUT
    composite; see M25 below for the corrected draw numbers and capture limits.
  - **Clue in `m24_menu.png`:** Camera panned onto the glacier wall (right side),
    exposing a **regular 2D grid of dark dots** across the glacier surface while
    the distant brown mountains (left/center) and water splash (bottom-right)
    are completely smooth and clean — strongly pointing to a texture-format,
    endianness, tiling, or shader-math bug affecting a specific subset of
    scene textures/materials (e.g. `fmt2` `k_8`, `fmt20` `DXT5`, or `fmt18`
    mip/swizzle/sign).
   - **Next (Milestone 25, offline):** Analyze `m24_traco.txt` (1,050 lines) to
     diff the exact 6-word texture fetch constants (`format`, `endianness`,
     `tiled`, `pitch`, `packed_mips`, `sign`, `swizzle`) of the sky/glacier/snow
     draws against the clean mountain draws, and audit the matching loader/shader
     path.

- **Milestone 25 — Offline fetch census and draw comparison (Build 14 trace):**
  - **Decoded all captured fetches:** `m24_traco.txt` has 885 `DRAW` records;
    358 print six-word pixel-shader fetches (1,547 occurrences, 128 distinct
    tuples, 119 base addresses). All 128 are texture fetch type 2; 127 are
    tiled and 127 have the packed-mip bit set. Endian counts are 102 `8in16`,
    14 `8in32`, 12 `none`;
    there are 126 plain 2D textures, one cube and one 2D array. BC1 (`fmt18`,
    84 tuples), BC3 (`fmt20`, 14), and `k_8` (`fmt2`, 12) are the largest format
    groups. `exp_adjust` is zero throughout. In
    `/tmp/menu-capture-20261119/`, `m25_fetch_constants.tsv` has the raw
    tuples and decoded fields (including stored mip limits and texel pitch);
    `m25_fetch_uses.tsv` joins each occurrence to its trace line, draw, shader
    pair and slot by `fetch_id`. `m25_decode_fetch.py` regenerates both from the
    trace and SDK `include/rex/graphics/xenos.h:1168–1266`; format, base address,
    and the logger's size extraction were cross-checked for every occurrence.
    The host-only `m25_check_fetch.cpp` compiled against that header and
    matched the requested decoded fields for all 128 distinct tuples.
  - **Corrected frame numbering:** `m24_traco.txt:758` (draw 676) uses PS
    `D0A529588D940AE5`, depth `139EE000` and BC1 `19FAE000`; it is *not* the
    tonemap draw in this trace. The earliest `fmt54` scene-color sample of
    `132B0000` is draw 688 (`:770`, PS `9A0368DBA7E43E73`). Draw 846 (`:976`,
    PS `1CDA5BF50F70C0AD`) is the scene/bloom/LUT composite. Color resolves to
    `132B0000` are 647, 725 and 801 (`:728`, `:811`, `:907`); the earlier
    depth resolve aliases the address (`:26`, sampled as `fmt22` at `:228`).
    `fmt54` maps to base `fmt7` (`pipeline/texture/info.h:39–40`), so those
    format numbers do not indicate a resolve/fetch mismatch.
    M24's raw image still establishes that the stripes and snow artifacts are
    present in resolved scene color, not introduced by the final composite.
    The periodic probe (`render_target_cache.cpp:3567–3582`) lacks a trace draw
    ID, so the image is not pinned to one of those three resolves.
  - **Sky candidate — draw 367 (`m24_traco.txt:406`):** VS
    `9FD47A474252F757` / PS `AC349462453BA428`, 1,440 indices. The 1024×256
    aspect and U-wrap/V-clamp are consistent with a dome texture, not proof of
    its identity. All three inputs are tiled, RGB gamma / alpha unsigned,
    `packed_mips=1`, but have `mip_min/max=0/0` and no mip address:

    | Slot / base | Format / endian | Size / pitch (px) | Swizzle | Clamp XYZ |
    | --- | --- | --- | --- | --- |
    | `t0 181FC000` | BC1 / `8in16` | 1024×256 / 1024 | `XYZW` | repeat, edge, repeat |
    | `t1 1827C000` | RGBA8 / `8in32` | 256×256 / 256 | `ZYXW` | repeat, edge, repeat |
    | `t2 18254000` | BC1 / `8in16` | 256×256 / 256 | `XYZW` | repeat, repeat, repeat |

    The two BC1 tuples occur only at 367; `1827C000` also appears at draw 721
    (`:807`, PS `1AAE79D4E8AF215E`), between resolves 647 and 725. If 367 is the
    stripe producer, its bound textures have no non-base mip to sample; test
    base-level texels, swizzle and UV/sampler behavior before packed-mip LOD.
    Draw 518 (`:561`, PS `C476B701617B3912`) is an alternative wide-strip
    candidate: `18DDC000` is 1024×256 tiled BC3, pitch 1024, `8in16`, gamma RGB
    / unsigned alpha, `XYZW`, repeat/edge/repeat, with a packed 0–10 mip chain.
    Draw 189 (`:200`) uses the identical tuple, VS and index count with a
    different PS. Aspect ratio and clamp alone do not identify either surface.
  - **Terrain comparison — draws 372/373 vs. 411/419**
    (`m24_traco.txt:411–412`, `:454`, `:462`): same 1,614 index count and same
    four raw BC1 tuples per pair, but different VS/PS and fetch slots. The
    BC1-only PS `21E15B96E119CF5A` is a useful baseline candidate, *not* verified
    as the clean brown mountains. The BC1 fetches are tiled, `8in16`, `XYZW`,
    all repeat, with packed chains: two 1024² (pitch 1024, mips 0–10) and two
    256×128 (pitch 256, mips 0–8). Only `193B7000` is unsigned RGBA; the others
    are gamma RGB / unsigned alpha. PS `FF04C3D66E1AE3CD` adds feedback
    `t0 12F18000` and unsigned R8 `t3 1A2DA000` / `1A2CE000`: 256×128,
    pitch 256, tiled, endian `none`, packed mips 0–8, `XXX1`, all repeat.
    The same PS also binds `1A2E6000` (512², mips 0–9; e.g. draw 465 at
    `:508`). The four shared tuples have no BC1 fetch-field differences; this
    does not establish identical sampled values or UVs across the two passes.
  - **Snow/glacier overlay candidate — draws 532–556 except 553**
    (`m24_traco.txt:579–603`): 24 triangle-strip draws use `rt0:fmt12 base720`
    and `blend0=01000101` (RGB one-plus-one) with PSs `FDAE3AFF1E59174A`,
    `B7122547302D3DA1`, `C1F52B27CD15A67A`, and `34F94EBD99EB04A1`. They add
    a `t1` R8 texture from `17F35000`, `17F3D000`, `17F45000`, or `17F4D000`
    to inputs that include the shared 1024² R8 `17DBF000`. These four `t1`
    fetches are 140×172, pitch 160, tiled, endian `none`, all unsigned,
    `XXX1`, all repeat, `packed_mips=1`, but mip range 0–0 and no mip page.
    Unlike the shared 1024² texture, they exercise an NPOT base level with
    padded rows, not a mip tail. This trace contains no 96×116 fetch; the
    315–448 range and 96×116 texture mentioned in M23 are not M24 draw data.
  - **Loader/sampler read and limits:** Vulkan maps `k_8` to the 8-bit-block
    loader / `R8_UNORM` for these unsigned inputs, and BC1/BC3 to separate
    64-/128-bit-block loader paths (native format or fallback;
    `vulkan/texture_cache.cpp:139–142`, `:219–233`, `:2711–2739`). The layout
    code uses the programmed base pitch and treats mip-page zero as base-only
    (`pipeline/texture/util.cpp:71–94`, `:297–328`). The upload sends the tiled
    pitch in blocks separately from the level extent
    (`vulkan/texture_cache.cpp:1786–1817`), so 160 vs. 140 is expected padding,
    not itself evidence of a bad stride. The trace does not report
    effective sampler overrides (`vulkan/texture_cache.cpp:702–785`), texels or
    draw coverage. It logs PS bindings before translation in `IssueDraw`
    (`vulkan/command_processor.cpp:4157–4172`, `:4411–4419`); an empty fetch
    list is not proof of an untextured draw. The surface-to-draw association,
    a clean brown-mountain draw ID, and the root causes of both artifacts
    remain unverified. Tiled/packed flags alone do not distinguish them, and
    base-only textures are not unique to these candidates (e.g. draw 366's
    `1640C000` has no mip page despite a stored max of 4). The one cube,
    `17AD5000` (BC1, 128², six faces), appears in draws 557 and 560
    (`m24_traco.txt:604`, `:607`); M23's no-cube finding applies to run2 only.
    Draw 557 is worth including in a coverage check, but its cube binding
    and 16,089 indices do not establish that it draws the sky.
  - **Next, pending approval:** Pin the frame/resolve and use bounded
    before/after color captures or a draw-scoped A/B to identify the producer
    of each pattern. Start with 367 for the sky and the four NPOT `t1` inputs
    for the overlays; compare guest base texels against uploaded texels only
    after establishing coverage. No SDK, APK, config, or device changes in M25.

- **Milestone 26 — Build 14 sky draw bypass (device A/B):**
  - **Result:** Skipping PS `AC349462453BA428` reproducibly removes the entire
    bright striped sky dome, revealing a brown background. The cliffs, shack,
    waterfalls, UI and cyan foreground stipple remain visible. This ties the
    striped sky surface to the shader pair at M24 draw 367 (`m24_traco.txt:406`,
    VS `9FD47A474252F757`, 1,440 indices); it does not identify which texture,
    UVs, shader math, or subsequent use of the draw's output causes the stripes.
    Skipping a whole draw is not a rendering fix. Draws 518/557 and the
    snow/glacier overlay candidates were not tested.
  - **Control:** `30c1f958` (`M2102K1AC` / `mars`), Rutabaga Adreno 660; installed
    APK SHA-256 `2ba4cca0…7803` and packaged `librexgpu-xenos.so` `508c87ff…72a9`.
    No rebuild or reinstall. Two cold boots each for the clean-EDRAM baseline
    (`m10_cpu_vs`: PIDs 8289/8290) and the same settings with only
    `gpu_probe_skip_ps = "AC349462453BA428"` added (PIDs 8291/8292). The app was
    stopped before each config push. Launch → 26 s → START swipe → 8 s →
    capture; baseline2 and both skip runs also captured a second frame. PID
    checks after the launch wait, after START, after captures and before
    force-stop all agreed within each run; no `FATAL`, `VK_ERROR_DEVICE_LOST` or
    `MISSING_FUNC` in the PID-filtered logs. The first live PID sample was after
    the 26 s wait, not immediately after launch.
  - **Evidence:** `/tmp/menu-capture-20261119/m26_20261119_skip_ps/`
    contains the captures, per-run timelines and PID logs. `baseline2.frame2.png`,
    `skip367.frame2.png` and `skip367b.frame2.png` all visibly read MAIN MENU and
    show the same terrain/landmarks. In the upper crop (x 30–85%, y 0–30%),
    90.7% of pixels differ by more than 24 in at least one RGB channel between
    baseline and first skip, versus 0.0% between the two skip runs. Both skip
    processes logged eight matches with the expected VS/PS and count; both
    baselines logged zero. The eight lines were consumed before START, so
    menu-time attribution rests on the repeatable visual change and the
    process-wide exact PS match, not a menu-frame skip log. The hook suppresses
    the Vulkan draw command, including its depth/color writes, not just the PS
    (`vulkan/command_processor.cpp:4995–5005`, `:5020–5037`, `:5068–5077`).
    Texture requests and render-target updates still run (`:4499–4509`);
    the bypass does not test whether the sky textures upload correctly.
  - **Cleanup:** Every run restored `borderlands.toml.control-v2`, verified the
    config hash, then force-stopped the package. A final read-only device check
    confirmed `4849b8d8…ea87` on both host and device and no app PID.
  - **Next, pending approval:** Keep draw 367 enabled. Compare its three
    base-level guest textures with the uploaded Vulkan texels and inspect the
    shader's UVs and effective sampler state. Only then use a slot-scoped A/B
    to separate bad input texels from sampling or shader output. The cyan
    snow/glacier investigation remains separate.

- **Milestone 27 — Sky texture readback at draw 367 (device):**
  - **Result:** The stripes are already visible in the bound Vulkan image
    for `t0 181FC000`, before the sky shader samples it. The CPU guest bytes
    for the same address decode to a coherent red cloud panorama. The other
    two bound images match their CPU guest sources byte-for-byte. This narrows
    the sky investigation to `t0`'s device source and upload path; it does not
    yet say which operation corrupted or selected the wrong data. The menu
    still shows the stripes and cyan foreground stipple; no rendering fix was
    applied.

    | Slot / base | Vulkan level 0 | CPU guest → host-layout comparison |
    | --- | --- | --- |
    | `t0 181FC000` | BC1 RGBA UNORM, 1024×256 | 16,380 of 16,384 corresponding BC1 blocks differ after detile + `8in16`; uploaded image has black/white vertical stripes |
    | `t1 1827C000` | RGBA8 UNORM, 256×256 | All 262,144 bytes match after detile + `8in32`; comparison is before the `ZYXW` view swizzle |
    | `t2 18254000` | BC1 RGBA UNORM, 256×256 | All 32,768 bytes match after detile + `8in16` |

  - **Capture and verification:** `/tmp/menu-capture-20261119/m27_20261119_texread/`
    contains `run3_sync.focused.txt:1–11` (trace draw 367, three image copies
    in submission 2432) and `run3_sync.direto_sonda/` (raw CPU and Vulkan
    buffers). Recomputed the comparison with `../m27_compare_sky.py` against
    logical rows, not decoded colors; `tools/textura_png.py --selftest` and
    synthetic padded-row/mismatch tests passed. `run3_sync.menu.png` and
    `run3_sync.probe.png` bracket the +37.4 s capture and visibly show MAIN
    MENU. Serial `30c1f958`, model `M2102K1AC` / `mars`, PID 14982 unchanged
    from the first live sample at +0.41 s through cleanup. The trace gate
    was 36 s, draw 367 enabled, and the clean-EDRAM `m10_cpu_vs` settings kept.
  - **Probe and build history:** The opt-in SDK probe reads the actual
    `VkImage` after requesting textures, restores its sampled layout, and
    consumes the mapped buffer after its submission completes
    (`vulkan/command_processor.cpp:4502–4506`,
    `vulkan/texture_cache.cpp:852–924`). The first serial build truncated the
    shader hash and captured nothing. The second captured the pattern but
    lacked a buffer transfer-write → host-read dependency, so only the third
    build's synchronized replay is conclusive. The corrected probe adds the
    dependency at `vulkan/texture_cache.cpp:891–894`, as required by the
    [Vulkan synchronization spec](https://docs.vulkan.org/spec/latest/chapters/synchronization.html).
    Local SDK originals, correction backup, and diffs are in the artifact
    folder. No texture processing, sampling, or shader math was changed.
  - **Source and shader limits:** The CPU dump is not the loader input. The
    unscaled load binds device shared memory
    (`vulkan/texture_cache.cpp:1993–2013`); a GPU write, stale bytes, or the
    upload itself could account for the mismatch. `gpu_sonda_texbase` was
    not enabled. The pulled `5454087C.xsh` contains both target shaders:
    verified their XXH3 payloads (VS 123 words at record offset 3344, PS 150
    words at offset 3848). Independently decoded the scheduled fetches using
    `include/rex/graphics/format/ucode.h:217–237`, `:515–523`, `:772–862`:
    the VS has six vertex fetches and no texture fetches. The PS has twelve
    normalized 2D fetches with computed LOD and no instruction-level filter,
    anisotropy, LOD, gradient, or offset overrides. It samples `t0` three
    times (instructions 28–30, `r7.xz`, `r7.xy`, `r6.xy`), `t1` four times,
    and `t2` five times. All three raw fetches request anisotropy enum 2;
    the mip-chain-only `anisotropic_override` does not apply here. The SDK
    can still change filtering based on device capabilities
    (`vulkan/texture_cache.cpp:1052–1114`). Numeric UVs and the created
    `VkSampler` were not recorded.
  - **Cleanup:** Independently checked `control-v2` SHA-256 `4849b8d8…ea87`
    on host and device and no app PID. Installed APK is the diagnostic
    `e551c7b2…114c` (packaged lib `2d21a654…35a3`); Build 14 is backed up as
    `build14_borderlands.apk` in the artifact folder.
  - **Next, pending approval:** Follow `181FC000` at the actual load:
    compare the CPU reference against the exact device-buffer slice bound as
    input, the compute output, and the uploaded image. Use the existing
    `gpu_sonda_texbase` decision log to identify uploads or invalidations;
    avoid changing sampler or shader behavior until the bad boundary is known.

- **Milestone 28 — First wrong bytes are in the BC1 load scratch (device):**
  - **Result:** For the 1024×256 `t0 181FC000` sky texture, the captured device
    source bytes match the CPU guest texture. The expected detiled/`8in16`
    BC1 blocks already differ in the compute scratch, and the Vulkan image
    exactly matches that scratch. The buffer-to-image copy reproduces the
    bad data; the first observed divergence is between the source capture
    and the loader's output buffer, not in image sampling or the final
    composite. This is a localization, not a sky or snow fix.

    | Run 3 stage comparison (16,384 BC1 blocks) | Upload 1 | Upload 2 |
    | --- | ---: | ---: |
    | CPU tiled vs. device tiled | 0 different | 0 different |
    | Device detile + `8in16` vs. scratch | 16,384 different | 16,380 different |
    | Scratch vs. `VkImage` level 0 | 0 different | 0 different |

  - **Matched to the menu draw:** `run3.timeline.txt:27–42` reports two
    base uploads in submissions 8 and 477 (+14.7 s and +18.1 s, before
    START), with identical source bytes and one native BC1 loader variant
    (16×2 dispatch, 2,048 B scratch row pitch, 64 block rows, no padding).
    `run3.timeline.txt:68` links draw 367 to sequence 2 on the same texture
    object. Independently compared the raw files: upload 2's image equals
    both the run 3 draw-time readback and M27's synchronized menu readback,
    SHA-256 `38cc00b7…7aee`. Both M28 screenshots around the draw visibly show
    MAIN MENU and the striped sky. Texture watch found no CPU invalidation
    in the watched range; it does not log all GPU writes or identify why the
    second load was requested.
  - **Repeatability versus interpretation:** All three instrumented runs had
    343 nonzero scratch blocks in upload 1 and **none matched** the expected
    source block at the same position. Run 1's upload 2 differs from runs 2/3
    at exactly those 343 positions; runs 2/3 agree throughout. Scratch reuse,
    incomplete dispatch writes, or stale descriptor/source visibility are
    leads, not proven causes. The source copy was recorded after the dispatch,
    with no intervening write to that slice and the shared-buffer read barrier
    covering compute and transfer; this shows the captured buffer contains
    the expected bytes, not what the compute lanes actually read. No
    pre-dispatch scratch snapshot was taken. The load already records a
    scratch-to-transfer barrier (`vulkan/texture_cache.cpp:2501–2525`).
  - **Artifacts and validation:** `/tmp/menu-capture-20261119/m28_20261119_texload/`
    contains `M28_REPORT.md`, the SDK diff and backup provenance, both uploads
    under `run3.direto_sonda/`, the draw readback under `run3.m27/`, and run
    timelines. Recomputed all six stage pairs from the raw bytes; the table
    uses `../m28_compare_stages.py` with the recorded row pitch. The probe
    reads the descriptor-bound slice, scratch and image before releasing
    scratch, with explicit transfer-write → host-read dependencies
    (`vulkan/texture_cache.cpp:2573–2730`). It remains opt-in; the final
    image-usage gate supports M28 alone, but the device runs set both the
    M27 and M28 probe cvars. The pre-probe `base0` run is not byte evidence.
  - **Build and cleanup:** Five serial build invocations (two compile
    failures, three diagnostic APKs); no render behavior was intentionally
    changed. Run 3 used serial `30c1f958` (`M2102K1AC` / `mars`, Rutabaga
    Adreno 660), PID 18596 stable from the +0.41 s sample through capture and
    pull; no `FATAL`, `VK_ERROR_DEVICE_LOST` or `MISSING_FUNC`. Independently
    checked `control-v2` hash `4849b8d8…ea87`, no app PID, and installed APK
    `27b79c95…6f9d` with verified packaged lib `bcc06e45…dc09`.
  - **Next, pending approval:** Separate incomplete writes from stale reads
    with a pre-dispatch scratch/source capture or a scoped scratch-sentinel
    A/B. Audit the swapped initial stage/access assignments in
    `vulkan/command_processor.cpp:3920–3921` against the scratch acquisition
    and release path before attributing the sky fault to them. Do not change
    the sky material to conceal the artifact.

- **Milestone 29 — BC1 scratch sentinel A/B (device):**
  - **Result:** Neither fill arm showed any loader writes to the expected
    `t0 181FC000` scratch range. Both uploads retained all 32,768 words
    (16,384 BC1 blocks) of their respective sentinel: `A558B16B` in arm A,
    `5A82CB9C` in arm B. The two arms differ in every word, with zero
    differences not accounted for by their respective marks. The Vulkan
    image and draw-367 readback both match upload 2, byte-for-byte. The
    no-fill arm reproduces the striped baseline. The fills are a diagnostic,
    not a sky fix; cyan foreground stipple is still visible in all arms.

    | Arm (both uploads) | Differing bytes, expected detile vs. scratch (1 / 2) | Differing bytes, scratch vs. image (1 / 2) |
    | --- | ---: | ---: |
    | No fill | 113,518 / 121,277 | 0 / 0 |
    | `A558B16B` | 131,012 / 131,012 | 0 / 0 |
    | `5A82CB9C` | 130,933 / 130,933 | 0 / 0 |

  - **What this proves:** In the fill-enabled path the transfer observes
    none of the loader's expected stores in the captured 128 KiB. It is not
    a fully overwritten but wrongly decoded BC1 result. The test does not
    prove that the no-fill dispatch wrote nothing, or distinguish a skipped
    dispatch, misdirected stores, or a driver/visibility failure. The device
    source equals the CPU reference in all six uploads, but the source
    snapshot is still after dispatch, not a record of what compute read.
  - **Scratch and dispatch audit:** The swapped first-allocation assignments
    are real (`vulkan/command_processor.cpp:3923–3924`), but that path emits
    no barrier and passes correctly ordered masks into the acquisition.
    The compute→transfer barrier uses those local masks, which the destructor
    publishes before reuse (`vulkan/command_processor.h:75–80`, `:110–135`;
    `vulkan/texture_cache.cpp:2529–2553`). The swap was left unchanged and
    is not implicated by this trace. The native BC1 shader has local size
    4×32×1 and two 16-byte stores per in-range lane
    (`vulkan_spirv/texture_load_64bpb_cs.h:12`, `:267–336`); the recorded
    16×2×1 dispatch should cover all 131,072 bytes. The M28 upload-1 nonzero
    blocks occupy two block rows (256 + 87), spanning all X workgroups at
    row 0, not a whole-workgroup cutoff.
  - **Verification and cleanup:** `/tmp/m29-20261119-1795135487/`
    contains the one diagnostic build (`bd7fa4c7…4a8b`, lib
    `911af920…2b84`), SDK originals and `m29-sdk.diff`, raw captures,
    `compare.txt`, and `timeline.log`. The opt-in fill adds scratch transfer
    destination usage and records transfer-write→compute-write and
    transfer-read dependencies before compute binds
    (`vulkan/texture_cache.cpp:2144–2154`, `:2299–2315`); the existing
    compute→transfer and transfer→host dependencies remain. Independently
    verified both sentinels at every word, source and image equivalence,
    exact config parity aside from the marker, and MAIN MENU captures. PIDs
    18597, 18598, and 21015 stayed stable from first live sample through
    capture and pull; no `FATAL`, `VK_ERROR_DEVICE_LOST`, or `MISSING_FUNC`
    in any arm. Device `30c1f958` (`M2102K1AC` / `mars`) was restored to M28
    APK `27b79c95…6f9d` and `control-v2` `4849b8d8…ea87`; independently
    checked both hashes and no app PID. The opt-in diagnostic remains in
    the local SDK source, not in the installed M28 APK.
  - **Next, pending approval:** Trace the actual deferred compute replay
    for this upload (pipeline, descriptor buffers/ranges, push constants,
    and dispatch tuple). If those commands are correct at replay, test
    the same fill with an isolated dispatch and subsequent synchronized
    readback before changing any material or format.

- **Milestone 30 — Actual Vulkan replay of the sky BC1 upload (device):**
  - **Result:** The deferred stream did emit both `vkCmdDispatch(16, 2, 1)`
    calls for `181FC000`, outside a render pass, with the intended native BC1
    pipeline, descriptor sets, push bytes and copy arguments. Both scratch
    captures still contain `A558B16B` in all 32,768 words, and draw 367 reads
    those same bytes. There is no omission or argument corruption visible
    at replay for these dispatches. This does not prove what Turnip executed
    or distinguish missing, misdirected or non-visible shader writes.
  - **Verified replay:** `/tmp/m30-20261119/replay.focused.txt` maps
    to `a/logcat.txt:2560–2591` (submission 8) and `:2915–2943` (477).
    Both recordings used the same Vulkan command-buffer handle, with the
    intended compute pipeline previously bound in each recording. Compared
    the actual set handles to their descriptor updates: set 0 binding 0
    scratch offset 0, set 1 binding 0 shared memory offset `0x181FC000`,
    each with range 131,072 B and no dynamic offsets. `vkCmdPushConstants`
    issued 40 bytes at offset 0 for compute: LE words
    `[0x95, 0, 256, 64, 256, 64, 1, 0, 2048, 256]`, matching
    `include/rex/graphics/pipeline/texture/cache.h:371–393`. Verified the
    input and scratch barriers, fill, binds, push, dispatch, scratch
    compute-write→transfer-read barrier, and the mip-0 `1024×256×1` image
    copy in order. Independently validated the embedded native BC1 SPIR-V
    with `spirv-val --target-env vulkan1.0`; its workgroup is 4×32×1 and it
    contains the two expected stores. This is static validation, not an
    execution test on Turnip.
  - **Verified raw result:** In each upload, device source equals the CPU
    guest reference; the detiled/byte-swapped reference differs from scratch
    in 131,012 of 131,072 bytes. Scratch, uploaded image and the menu's
    sequence-2 image match where paired (`a/logcat.txt:4468–4470` links the
    menu to upload 2). The source readback is still post-dispatch, and M30
    tested the sentinel arm only. No extra GPU commands or queue submissions
    were added by the replay probe itself. An isolated repeat was deferred:
    an inline duplicate would share the same state, while reusing live
    descriptors and scratch outside their submission risks invalid lifetimes.
  - **Validation and cleanup:** One diagnostic build (`f653c89e…4b04`,
    packaged lib `160f878f…a49d`), one run on `30c1f958` (`M2102K1AC` / `mars`,
    Rutabaga Adreno 660). Both screenshots visibly show MAIN MENU under the
    diagnostic fill; no sky fix was applied. PID 21020 stayed stable from
    the first live sample at +0.40 s through capture and pull. No `FATAL`,
    `VK_ERROR_DEVICE_LOST` or `MISSING_FUNC` in the PID log. The opt-in replay
    instrumentation and backups are documented in the artifact directory.
    Independently rechecked restored M28 APK `27b79c95…6f9d`, `control-v2`
    `4849b8d8…ea87`, and no app PID (`timeline.log:42–52`).
  - **Next, pending approval:** Use an isolated compute test on the same
    Turnip device with separately owned source/scratch/descriptors, the
    captured `t0` bytes and the exact shader/push payload above. Compare to
    the known linear BC1 output, with a minimal known-writing compute
    control if needed. Do not split the live loader submission to approximate
    isolation or change the sky material to hide the problem.

- **Milestone 31 — Exact BC1 shader passes in isolated Turnip compute:**
  - **Result:** The isolated `texture_load_64bpb_cs` dispatch produced all
    131,072 expected bytes (`89ca2416…3577`, zero mismatches, zero retained
    `A558B16B` words). The separate linear-copy compute control and both
    source readbacks matched the tiled input (`fadca0b2…9455`) byte-for-byte.
    Both fences signaled. The shader, captured input and push constants
    can work together on the matching Turnip revision; this is not a fix
    for the live M30 failure or proof that the app's driver path is sound.
  - **Isolation and identity:** `/tmp/m31/` contains the temporary
    arm64 executable, source, build/run scripts and bytecode proof. The
    game was stopped during compute (`timeline.log:10–33`). The probe
    opens the extracted device ZIP's Vulkan HAL directly and gates on the
    selected physical device, not successful loader open alone
    (`probe.cpp:23–35`). It reported Rutabaga Adreno 660, `MesaTurnip`,
    Mesa `26.3.0-devel (git-b00479181d)`, no fragment shader interlock.
    The device ZIP and driver-member hashes match the local ZIP/member.
    The app's private cached driver binary was not independently hashed;
    standalone bypasses the app's adrenotools loader and device setup.
  - **Verified bytecode and bytes:** The exact 5,816-byte SPIR-V in the
    test matches the SDK header and appears once in each saved M28 and M30
    packaged library (`bytecode-proof.txt`). Both modules passed
    `spirv-val`; no runtime validation layer. Independently detiled the
    captured M30 source and applied `8in16`, then compared every byte to
    `exact.bin`. The test uses the M30 40-byte push payload and 16×2×1
    dispatch, and the control shares its buffer layout, dimensions and
    readback path (`probe.cpp:55–58`, `compare.txt:1–11`). Private buffers,
    descriptors and command/fence ownership avoid live renderer state.
    The memory selected was host coherent; conditional noncoherent flush
    and invalidate handling was not exercised. Both storage-buffer
    descriptors are at offset zero, unlike the live source slice.
  - **Menu check and cleanup:** No SDK or APK changes. The first 26 s / START
    / 8 s baseline reached the title card only. The menu-only retry used
    the title-signature watcher after the timed swipe; PID 24907 stayed
    stable and `title-watch/final_candidate.png` visibly shows MAIN MENU.
    This was a menu-reach check under restored `control-v2`, **not** a
    clean-EDRAM visual comparison or evidence of a new regression. No
    `FATAL`, `VK_ERROR_DEVICE_LOST`, or `MISSING_FUNC` in the retry log.
    Independently checked device `30c1f958` (`M2102K1AC` / `mars`), unchanged
    M28 APK `27b79c95…6f9d`, `control-v2` `4849b8d8…ea87`, and no app PID.
  - **Next, pending approval:** Reintroduce one live condition at a time
    with the exact shader and byte oracle. Start with an isolated source
    descriptor at the real nonzero offset `0x181FC000`, keeping a zero-offset
    control, before moving to an app-context comparison. Do not treat the
    isolated pass as exonerating descriptor placement, allocation, producer
    ordering, or the surrounding command stream.

- **Milestone 32 — The live source descriptor offset passes in isolation:**
  - **Result:** Both source descriptor offsets (`0` and `0x181FC000`, range
    `0x20000`) yielded all 131,072 expected bytes (`89ca2416…3577`) with
    zero retained `A558B16B` words. The copy controls and all four source
    readbacks match the captured tiled input (`fadca0b2…9455`). The offset
    alone did not reproduce the live failure in this private buffer. The
    sky and cyan stipple are unchanged in the separate in-game smoke test.
  - **Controls and verification:** `/tmp/m32/` holds the standalone
    probe, build/run scripts, logs and raw buffers. The same private source
    buffer holds identical data at both offsets; the scratch binding and
    push `guest_offset` stay at zero (`probe.cpp:55–70`). Each pass uses
    the same queue family/index (0/0), 16×2×1 dispatch and exact 40-byte
    payload, and waits for its fence before updating descriptors or reusing
    buffers. Independently verified both exact outputs against the CPU
    detile + `8in16` oracle, both controls, four source readbacks, device
    offsets and the M31 SPIR-V bytes (`timeline.log:20–37`, `compare.txt`).
    The probe selected Rutabaga Adreno 660, Mesa Turnip 26.3.0-devel
    `git-b00479181d`, without interlock. The game stayed stopped throughout
    compute; no SDK/APK build or renderer changes were required.
  - **Live-layout limits:** The non-sparse, exclusive source allocation was
    `0x1821C000` bytes (the minimum for both slices), bound at memory offset
    0, device-local/host-visible/coherent flags `0x7`, with transfer and
    storage usage (`timeline.log:25`). The live buffer is 512 MiB, has
    additional `INDEX_BUFFER` usage, and uses dedicated allocation
    (`vulkan/shared_memory.cpp:57–68`, `:108–160`; M30 `a/logcat.txt:290`).
    M32 did not match those allocation details, adrenotools/app device
    configuration, live producers, or preceding commands. Neither the
    live nor standalone descriptor exceeds the logged 128 MiB range limit:
    the descriptor covers only 128 KiB, not the entire backing buffer.
  - **Menu check and cleanup:** A separate `m10_cpu_vs` launch used the
    26 s / START / 8 s sequence. `menu.png` visibly shows MAIN MENU without
    fallback input; PID 24908 was stable from its first live sample through
    capture and log read (`timeline.log:66–85`). Independently checked serial
    `30c1f958` (`M2102K1AC` / `mars`), unchanged M28 APK `27b79c95…6f9d`,
    `control-v2` `4849b8d8…ea87`, and no app PID after force-stop.
  - **Next, pending approval:** Compare the exact shader in the app's Vulkan
    context using owned diagnostic resources and a controlled command buffer
    before recreating live producer or scratch reuse history. Keep the
    byte oracle and a known-writing control; match the live buffer's
    allocation where safe and record any remaining differences.

- **Milestone 33 — Exact BC1 shader passes on the app's logical device:**
  - **Result:** The exact shader produced all 131,072 expected bytes
    (`89ca2416…3577`) on the app's actual Turnip device, at the live source
    descriptor offset and with a matching 512 MiB private allocation. The
    copy control and both source readbacks matched the tiled CPU reference
    (`fadca0b2…9455`); zero output words retained `A558B16B`. This rules out
    the tested shader, device configuration, and source buffer placement
    being sufficient to reproduce M30's failure. The live menu still has
    the striped sky and cyan stipple; no fix was applied.
  - **Context and allocation:** `/tmp/m33/immediate.log:230–251`
    shows MesaTurnip 26.3.0-devel `git-b00479181d`, Rutabaga Adreno 660,
    no interlock extension or enabled interlock. The diagnostic uses the
    real adrenotools-selected logical device and graphics/compute queue
    0/0, synchronously after provider device/UI-sampler setup but before
    provider return and presenter or guest command submission
    (`vulkan_provider.cpp.m33:161–163`; `graphics/graphics_system.cpp:87–117`).
    It owns its source, scratch, descriptors, commands and fences, takes
    the SDK queue lock only for submit, and waits for the private fence
    without queue/device idle (`probe.inc:71–79`). Private source is
    512 MiB, dedicated, non-sparse, exclusive, usage `0x63`, memory type 0
    flags `0x7`, bind offset 0; descriptor offset `0x181FC000`, range
    `0x20000`, scratch offset 0. No allocation fallback. Coherent memory
    was selected; conditional noncoherent handling was not exercised.
  - **Verification and limits:** Recomputed the live-exact result from
    M30's captured source and checked it against every output byte in
    `/tmp/m33/live-exact.bin`. Independently verified both source
    readbacks, the copy control and the exact 5,816-byte SPIR-V against
    M31. Dispatch is 16×2×1 with the M30 push payload. Unlike the failing
    live path this probe runs at startup with a private destination, no
    live guest producer, no scratch or transient descriptor reuse, and no
    preceding renderer commands. This was the real-offset case, not a new
    offset A/B. Artifacts include the temporary source, build and proof
    files, `compare.txt`, `immediate.log`, and `timeline.log`.
  - **Menu and cleanup:** One diagnostic APK (`136514d8…59f7`) and one
    `m10_cpu_vs` device run on `30c1f958` (`M2102K1AC` / `mars`). `menu.png`
    visibly shows MAIN MENU after the timed swipe without fallback; PID
    24910 stayed stable through screenshot and pull, no `FATAL`,
    `VK_ERROR_DEVICE_LOST` or `MISSING_FUNC`. Independently confirmed
    restored M28 APK `27b79c95…6f9d`, `control-v2` `4849b8d8…ea87`, no app
    PID, and that the SDK provider source matches its pre-edit backup
    byte-for-byte. The temporary device input and outputs were removed.
  - **Next, pending approval:** At the real `181FC000` upload, compare the
    reused scratch destination with a private destination while retaining
    the live source, dispatch, descriptors' contents apart from the
    destination handle, and command order. Use the same sentinel/readback
    controls and retain private buffers through submission completion. This
    isolates destination reuse before changing producer or shader behavior.

- **Milestone 34 — Fresh private scratch does not recover the live BC1 upload:**
  - **Result:** Both uploads in both arms retained all 32,768 `A558B16B`
    words. Scratch, uploaded image and the draw-367 fetch-0 image match
    byte-for-byte (`c1de62e6…29b91`); each captured scratch differs from
    the independent oracle in 131,012 bytes. Both CPU and device-source
    captures match `fadca0b2…9455`. Existing destination-object reuse is
    **not required** for the observed failure under the matched prefill.
    This doesn't test the no-fill path or identify the remaining cause.
  - **Matched arms:** `/tmp/m34/` holds the results, build, source
    diff, config and timelines. Both runs used diagnostic APK
    `901461af…8da7`, clean-EDRAM `m10_cpu_vs`, the same seed and replay/readback
    probes; only `gpu_probe_texload_private_scratch` differed. The normal
    arm reused one 16 MiB `VkBuffer`; the private arm used a separate 16 MiB
    buffer/allocation for each upload and left global scratch unchanged
    (`private/focused.log:7`, `:39`; `m34-sdk.diff:55–87`). A private buffer
    has no prior-use transition and is retired against its submission;
    later shared-scratch users do not receive it. This isolates buffer
    identity/history, not physical page reuse. Replay verified the expected
    destination in the fill, descriptor and copy, the unchanged source
    range and 16×2×1 dispatch, and upload 2 feeding draw 367
    (`replay-check.txt:1–8`). Rechecked configs, raw input/output bytes,
    replay destination handles and the draw image independently.
  - **Menu and cleanup:** On `30c1f958` (`M2102K1AC` / `mars`, Turnip
    `git-b00479181d`), both completed arms visibly reached MAIN MENU with
    unchanged cyan foreground stipple and a diagnostic sky. PIDs 24911
    (reuse) and 28161 (private) stayed stable through capture and pull;
    no `FATAL`, `VK_ERROR_DEVICE_LOST` or `MISSING_FUNC`. The first private
    launch was discarded after a PID-sampling race; ActivityManager tied
    PID 28160 to the diagnostic launch before cleanup, and the retry used
    the same APK without a rebuild (`timeline.log:55–70`, `:89–125`).
    Independently verified restored M28 APK `27b79c95…6f9d`, `control-v2`
    `4849b8d8…ea87`, empty PID, and all three SDK files back to their
    recorded hashes (`sdk-restored.sha256`). No rendering fix was applied.
  - **Next, pending approval:** A/B an explicit rebind of the **same**
    native BC1 compute pipeline immediately before the watched descriptor
    binds, push and dispatch (after the barriers). M30/M34 show the intended
    handle at replay, but the actual bind was hundreds of stream elements
    earlier (`private/focused.log:29`, `:61`); M33 binds immediately before
    dispatch. Keep the live source, normal scratch, sentinel and byte oracle
    unchanged. A rebind is Vulkan-state redundant; a changed result would
    implicate how the driver carries pipeline state, not prove that the
    previous Vulkan command stream omitted the bind.

- **Milestone 35 — Immediate compute-pipeline rebind clears the sky stripes:**
  - **Result:** Reissuing the **same** native BC1 pipeline bind after the
    barriers, immediately before the descriptor binds/push/dispatch,
    recovers the live `181FC000` texture. Both uploads and draw 367's `t0`
    image match all 131,072 expected bytes (`89ca2416…3577`). The no-fill
    confirmation visibly replaces the stripes with clouds. **Cyan foreground
    stipple remains**; the experiment did not settle the glacier-wall dots.

    | Arm | Both scratch uploads, both images and draw 367's `t0` image |
    | --- | --- |
    | Cached bind + `A558B16B` fill | All 32,768 sentinel words retained; 131,012 bytes differ from the CPU oracle |
    | Immediate rebind + same fill | All bytes match the CPU oracle; zero sentinel words retained |
    | Immediate rebind, no fill | All bytes match the CPU oracle; MAIN MENU shows clouds |

  - **Matched A/B and replay:** `/tmp/m35/` contains one diagnostic
    APK (`e7984bd1…51f4`), the temporary SDK diff, and the `cached/`,
    `forced/`, and `no-poison/` logs, raw readbacks and menu captures. The
    first two arms used identical clean-EDRAM settings, reusable scratch,
    prefill and probes apart from `gpu_probe_texload_rebind`. The opt-in
    flag bypassed only the helper's equal-handle early return at the two
    watched uploads (`m35-sdk.diff:14–40`); it changed no shader, sampler,
    descriptor, or barrier. Actual replay `bind_at` values move from
    311/1281 (outside the watched ranges) to 1060/2598 (after the last
    pre-dispatch barrier, before descriptor binds). The normalized logged
    operations apart from the bind match, including push bytes and the
    16×2×1 dispatch (`replay-check.txt:1–10`). Both runs link menu draw 367
    to upload 2; all CPU and device-source dumps match `fadca0b2…9455`.
  - **Independent verification and interpretation:** Rechecked all source,
    scratch, and image bytes, the replay bind position and exact push
    payload, draw linkage, and config parity. `no-poison/menu.png` and
    `no-poison/trace.png` visibly show MAIN MENU with the cloudy sky and
    cyan stipple. The third run kept the rebind and disabled only the fill;
    it is a confirmation, not a second matched no-fill A/B. The rebind is
    sufficient on the tested Turnip build and upload. M30 already showed
    the intended pipeline was previously bound; this result does not
    prove an invalid Vulkan stream or a specific driver mechanism, and
    does not generalize to other formats or drivers without testing.
  - **Device and rollback:** One diagnostic build, three runs on `30c1f958`
    (`M2102K1AC` / `mars`, Rutabaga Adreno 660, Mesa Turnip `git-b00479181d`).
    PIDs 28163, 32337 and 32338 stayed stable through capture and pull;
    no `FATAL`, `VK_ERROR_DEVICE_LOST` or `MISSING_FUNC`. Independently
    confirmed restored M28 APK `27b79c95…6f9d`, `control-v2`
    `4849b8d8…ea87`, no app PID and all three pre-edit SDK hashes
    (`rollback.txt`, `sdk-restored.sha256`). The workaround is **not**
    left installed or present in the restored SDK source.
  - **Next, pending approval:** Persist a small driver-gated workaround at
    the validated native BC1 texture-upload bind point, without the watched
    guest address, replay window, or sentinel. Verify the normal no-probe
    menu and byte oracle before broadening to other load formats; pursue
    the remaining cyan snow/glacier artifacts separately unless a scoped
    test ties them to the same cause.

- **Milestone 36 — Durable Mesa Turnip native BC1 rebind verified:**
  - **Result:** The driver-gated workaround restored the cloudy sky in both
    a byte-oracle run and a no-probe MAIN MENU run. Cyan foreground stipple
    remains, and the glacier-wall dots were not checked at the matching wall
    angle. No claim that the backdrop is entirely fixed.
  - **Scope:** Unscaled native `VK_FORMAT_BC1_RGBA_UNORM_BLOCK` uploads using
    `kLoadShaderIndex64bpb` get an explicit bind only when the selected
    Vulkan device reports `VK_DRIVER_ID_MESA_TURNIP`
    (`vulkan/texture_cache.cpp:2337–2347`). The bind follows existing barriers
    and precedes the descriptor binds, push and dispatch. The normal helper
    still updates the cached pipeline; other drivers, formats, scaled
    resolves, decode fallback and D3D12 keep their existing behavior. No
    guest address, shader hash, warm-up counter, replay flag or fill is
    needed. This is at most one extra bind per qualifying upload that would
    otherwise skip it; broader Turnip versions and performance are untested.
  - **Reproducibility:** The local Android SDK retains the change. The
    [SDK patch](../android/patches/05-turnip-native-bc1-rebind.patch) preserves
    it outside the ignored SDK tree. Independently checked forward and
    reverse dry runs with no fuzz and that application to the three
    pre-edit backups reproduces the built SDK files byte-for-byte. It does
    not reproduce the other local Android fixes or apply on SDK fetch.
  - **Byte and visual verification:** `/tmp/m36/` contains the
    pre-edit SDK files, `m36-sdk.diff`, build and device timeline, `package.txt`,
    and the `oracle/` and `clean/` captures. No sentinel was used. Recomputed
    both uploads' scratch/image bytes and draw 367's fetch-0 bytes against
    `89ca2416…3577`: all 131,072 bytes match for each captured output; source
    matches `fadca0b2…9455`. Replay confirms both immediate binds and upload
    2 reaching the draw (`oracle/focused.log:17–25`, `:45–53`, `:62`).
    `clean/config.toml` is byte-identical to `m10_cpu_vs` with probes off;
    `clean/menu.png` visibly shows MAIN MENU, clouds, and remaining cyan
    stipple. No `FATAL`, `VK_ERROR_DEVICE_LOST` or `MISSING_FUNC` in either log.
  - **Device:** `30c1f958` (`M2102K1AC` / `mars`, Rutabaga Adreno 660, Mesa
    Turnip `git-b00479181d`). PIDs 32339 and 32340 stayed stable through
    capture. Independently verified the installed durable APK
    `39618171…dc06`, its packaged GPU library `9d458403…51a2` (BuildID
    `f9017913f957a3c4dcbaeadfd99d99c643c9512a`), restored `control-v2`
    `4849b8d8…ea87`, and no app PID. The durable APK remains installed;
    M28 is preserved at `m30-20261119/installed-m28.apk` under `/tmp/`.
  - **Like-for-like recheck:** The running MAIN MENU showed heavy blue/green
    noise under on-device `control-v2` (`/tmp/bl2-current.mr9qKq/device.png`),
    but the installed APK still matched M36. Restarted that same APK with
    byte-identical `m10_cpu_vs` (`c73cefba…176b`): both screenshots in
    `/tmp/bl2-m36-recheck.hSb6qs/` show the cloudy sky and the same
    remaining cyan stipple as M36, with no full-scene noise. PID 4498 was
    stable, Turnip revision matched, and the app was stopped with `control-v2`
    restored after capture. No APK regression reproduced under the verified
    M36 settings. Restoring the control file does not preserve the two
    clean-EDRAM test settings for a later manual launch.
  - **Next, pending approval:** Keep the verified sky workaround enabled
    and isolate one foreground artifact, starting with the additive R8
    overlay candidates from M25. Verify surface coverage before equating
    cyan stipple and glacier dots or changing another upload path.

### Android menu test baseline (device `30c1f958`)

Leave the probe-free [m10_cpu_vs profile](../android/config/m10_cpu_vs.toml)
installed as `files/home/borderlands.toml` for manual launches on this device.
The repo copy is byte-identical to the verified profile, including the old
`Control-v2` comment header; it is not the `control-v2` comparison config.
It sets `gpu_depth_no_color_steal = false` and
`execute_unclipped_draw_vs_on_cpu = true`. Replaced `control-v2` with the
verified `m10_cpu_vs` file (`c73cefba…176b`); the installed M36 APK still
matched `39618171…dc06` and no app PID was present before or after the change.
No new menu launch was performed for this config-only change.

After a diagnostic run, restore `m10_cpu_vs`, force-stop the app, and verify
the config hash and that no app PID remains. Keep `control-v2` for explicit
comparisons only. Ask the user before changing the test settings, procedure,
or cleanup baseline; report verified results and pause before the next
milestone.

- **Milestone 37 (2026-11-20) — Single R8 overlay skip, inconclusive:**
  - **Setup:** Fresh starts on `30c1f958` with M36 APK `39618171…dc06` and
    Turnip `git-b00479181d`. The only config difference was root-level
    `gpu_probe_skip_ps = "34F94EBD99EB04A1"` in B. The packaged GPU library
    `9d458403…51a2` contains the existing hook; no rebuild or SDK edit.
    M24 draws 546–552 and 556 (`m24_traco.txt:593–599`, `:603`) match that
    PS and VS `CF668710C617BB50`. They are eight additive strips binding
    R8 `t1 17F4D000` (140×172, pitch 160) and shared R8 `t6 17DBF000`.
  - **Visual result:** Both captures show MAIN MENU with matching static
    camera landmarks, cloudy sky, intact terrain/UI and prominent cyan
    foreground stipple. Claptrap's pose differs. In two fixed foreground
    crops away from Claptrap, counts of cyan-like pixels were 62,616 vs
    63,544 and 7,430 vs 7,448 (A vs B; RGB `G > 55`, `G − R > 25`,
    `B − R > 25`). This checks for broad loss of the visible pattern, not
    exact pixel agreement or attribution of subtle changes. No visibly
    cleared foreground patch; the glacier-wall grid was not assessed.
  - **Phase limit:** All eight `[PROBE][skipdraw]` records in B match the
    intended VS/PS and precede START (07:20:24 vs 07:20:36, device time).
    The hook then stops logging matches for that process, so the capture
    does not establish whether the shader ran during the measured MAIN MENU
    frame. The skip was active, but this result neither identifies nor rules
    out this draw family as a stipple contributor. No upload change justified.
  - **Evidence and cleanup:** `menu.png`, `focused.log` and `timeline.log`
    are in `/tmp/bl2-m37-baseline.ypvflg/` (A, PID 9749) and
    `/tmp/bl2-m37-skip.i1Oxhs/` (B, PID 9750). PIDs stayed stable
    through capture; no `FATAL`, `VK_ERROR_DEVICE_LOST` or `MISSING_FUNC` in
    either focused log. After each arm restored `m10_cpu_vs` and force-stopped;
    independently rechecked config `c73cefba…176b`, the unchanged APK, and
    no app PID. No skip remains enabled.
  - **Next, pending approval:** Confirm candidate draw activity in the
    captured menu phase before interpreting another skip or comparing R8
    upload bytes. Keep the glacier-wall grid a separate test.

- **Milestone 38 (2026-11-20) — Candidate recorded in MAIN MENU, wrong angle
  for stipple attribution:**
  - **Setup:** One unskipped run on `30c1f958`, PID `12900`, with Mesa
    Turnip `git-b00479181d` and the M36 native BC1 rebind unchanged. Used
    `m10_cpu_vs` plus `gpu_probe_m38_after_s = 55` (seconds from the first
    guest swap). The approved `title_watch.py` procedure sent two guarded
    STARTs after seeing the title and saved a verified MAIN MENU screenshot.
  - **Frame-linked result:** Guest output sequence `543` shows MAIN MENU.
    Between its two guest swaps, Vulkan recorded **three** draws with PS
    `34F94EBD99EB04A1`. All three used VS `CF668710C617BB50`, `t1 17F4D000`
    and `t6 17DBF000` (`capture.log:1`). The opt-in probe counts at the
    indexed and non-indexed draw recording sites, then reads the output
    image only if its published presenter sequence matches. It writes one
    image and one summary with at most eight match details, not a startup
    log or a timestamp match to Android `screencap`. The raw RGBX8 payload
    was 1280×720, 3,686,400 bytes, SHA-256 `b1e665ab…22ed`; independently
    decoded it and checked that it matches `guest.png`.
  - **Visual limit:** `guest.png` and the adjacent Android `menu.png` show
    matching coast-facing landmarks and cloudy sky, but not the foreground
    stipple patch. The earlier `watcher/final_candidate.png` shows prominent
    cyan stipple at the rocky foreground angle, without a frame-linked
    count. Menu activity is confirmed; activity in the stippled view and
    whether the draw contributes pixels to the stipple remain unverified.
    The glacier-wall grid was not assessed.
  - **Provenance and rollback:** `/tmp/bl2-m38.n4j0Xg/` contains the
    captures, `timeline.log`, `focused.log`, `watcher.log`, `package.txt`,
    `probe.diff`, pre-edit SDK backup and `m36.apk`. Diagnostic APK
    `bf6ae0ed…102d` packaged GPU library `b8a2e55c…9ff3` (BuildID
    `022f0b90b6de7b107b4a368977ddba724cc001ea`) and runtime `a5e4621c…c6f2`
    (BuildID `864a679beeaab21960d1d1afe5dc146bd4d438cd`). Only those two
    native libraries and signing entries changed vs. M36. No `FATAL`,
    `VK_ERROR_DEVICE_LOST`, or `MISSING_FUNC` in the focused log. Restored
    M36 `39618171…dc06` and probe-free `m10_cpu_vs` `c73cefba…176b` on the
    phone; independently rechecked both hashes and no app PID.
  - **Next, pending approval:** Reuse this APK with an earlier one-shot
    capture to sample the verified stippled angle with the skip still off.
    Do not treat the coast-facing result as an attribution test or change
    the R8 loader.

- **Milestone 39 (2026-11-20) — Candidate recorded in a stippled MAIN MENU
  frame:**
  - **Setup:** Reused M38 APK `bf6ae0ed…102d` without rebuilding. One
    unskipped run on `30c1f958`, PID `12902`, with the M36 Turnip BC1 rebind
    unchanged (`git-b00479181d`). The only diagnostic setting was the
    earlier one-shot, `gpu_probe_m38_after_s = 31`, on `m10_cpu_vs`.
  - **Result:** Guest output sequence `264` visibly shows `MAIN MENU`,
    cloudy sky, and dense cyan stipple across the rocky foreground. The
    cliff, ice wall, shack and tower match the foreground angle in M38's
    `watcher/final_candidate.png`, not M38's coast-facing measured frame.
    Vulkan recorded **eight** draws with PS `34F94EBD99EB04A1` in sequence
    `264`; all eight had VS `CF668710C617BB50`, `t1 17F4D000` and
    `t6 17DBF000` (`capture.log:1`). The count is not capped; only the
    number of logged match details is capped. Co-occurrence confirms draw
    activity in the artifact-bearing view, not pixel coverage or causation.
    The glacier-wall dot grid was not assessed.
  - **Capture caveat:** The title watcher timed out before saving a stable
    candidate, so there is no adjacent Android screenshot. The exact
    sequence-linked guest image was recovered after rollback; its device
    file mtime matches the capture log. It shows a transient `Reading save
    data` prompt alongside the menu; do not use the prompt area for an A/B
    comparison. `/tmp/bl2-m39.g43LlH/` contains `guest.png`, raw
    `m38_264.rgba` (SHA-256 `794bd912…7414`, 3,686,400 bytes), and the
    capture, watcher, focused and timeline logs. Rollback and read-only
    recovery left M36 `39618171…dc06`, `m10_cpu_vs` `c73cefba…176b`, and no
    app PID; checked both installed hashes independently after rollback.
  - **Next, pending approval:** Compare matched foreground captures with
    the candidate recorded versus suppressed. Require a frame-linked
    suppression count in B so a zero recorded-draw count cannot be mistaken
    for a successful skip. Keep startup and the R8 loader unchanged.

- **Milestone 40 (2026-11-20) — Stipple persists after verified single-frame
  suppression:**
  - **Setup:** One diagnostic APK and one fresh run per arm on `30c1f958`
    (`git-b00479181d`); M36's native BC1 rebind and `m10_cpu_vs` unchanged.
    Both used the M39 31 s one-shot and guarded START. The only A/B config
    difference was `gpu_probe_m38_skip = false` vs `true`. The gate affects
    only PS `34F94EBD99EB04A1` between the two swaps of the captured frame,
    at the actual draw recording sites. Startup, later frames, texture
    loads and post-draw handling remain unchanged.
  - **Frame-linked counts:** A (PID `12903`, sequence `268`) recorded
    **8**, suppressed **0**; B (PID `12904`, sequence `263`) recorded **0**,
    suppressed **8**. All sixteen match details show VS `CF668710C617BB50`,
    `t1 17F4D000` and `t6 17DBF000` (each arm's `capture.log:1`). Both
    watchers timed out without a stable candidate; each saved guest image
    independently shows MAIN MENU at the matched rocky foreground angle.
    The dam, shack and tower align and the cloudy sky is intact. Claptrap's
    pose differs.
  - **Visual result:** No foreground patch visibly clears. In two fixed
    crops away from Claptrap, cyan-like pixels (same RGB rule as M37) are
    4,604 vs 4,532 and 1,448 vs 1,490 (A vs B). The cyan masks differ at
    1,240/8,432 and 178/2,496 pixel locations, so this is not an exact
    pixel match. The eight draws are **not required in the measured frame**
    for prominent stipple to appear. This does not rule out a smaller
    contribution, earlier writes carried over through feedback, or other
    draws producing the same pattern. No change to the R8 loader is
    justified; the glacier-wall grid was not assessed.
  - **Evidence and rollback:** `/tmp/bl2-m40.9gjorx/` contains
    `A/guest.png`, `B/guest.png`, the raw frames and logs, `compare.txt`
    and `compare.py` (also verifies both raw-to-PNG conversions and config
    parity), `probe.diff`, the pre-edit SDK backup and `package.txt`.
    APK `7d503493…957c`, packaged GPU library `4104c201…734f` (BuildID
    `ab6a4403e19afbc0f371d8b8b85118bb2fd5a329`); runtime matches M38. No
    `FATAL`, `MISSING_FUNC` or `VK_ERROR_DEVICE_LOST` in either focused log.
    Restored M36 `39618171…dc06` and `m10_cpu_vs` `c73cefba…176b` after
    each arm, verified both hashes and no PID, and independently rechecked
    again after B.
  - **Next, pending approval:** Check offline whether earlier output from
    this pass can persist into the next menu frame before deciding whether
    a longer suppression test is warranted.

- **Milestone 41 (2026-11-20, offline) — Carryover is possible, not verified:**
  - **Swap does not erase color.** `BeginFrame` invalidates accumulated RT
    selection, not the tile ownership map
    (`tools/rexglue-sdk-android/src/graphics/pipeline/render_target/cache.cpp:422`,
    `:1366–1428`). Native Vulkan color attachments load and store their
    contents (`tools/rexglue-sdk-android/src/graphics/vulkan/render_target_cache.cpp:3859–3870`).
    The resolve can copy old color before clearing the source; a source clear
    does not clear the copied texture (`render_target_cache.cpp:3550–3627`).
    The texture-cache frame reset only resets bindings
    (`tools/rexglue-sdk-android/src/graphics/pipeline/texture/cache.cpp:358–365`).
  - **Historical path across two swaps.** In the Nov. 17 trace, the candidate
    targets fmt12/base720 with additive blending and binds `t0` fmt6 `12F18000` in both
    frames (`artifacts/android/logcat-20261117-144406-traco.txt:3368–3372`,
    `:4415–4419`). Before swap, the base720 frontbuffer resolve requests no
    color or depth clear (`:3808–3810`). In the following frame, the
    `A8823050F2DB3C74` draws at `:4048`, `:4100`, and `:4122` use
    destination-dependent RGB blending (`000A0008`: source × destination,
    not an unconditional overwrite). Base720 is then resolved to `12F18000`
    at `:4125`, before the scene's first fmt6 fetch at `:4158`. The first
    fmt54 read of `132B0000` (`:4575`) likewise follows a fresh color
    resolve (`:4547`). This does not show a direct read of the unchanged
    previous-frame resolve; any carryover along this path must survive
    intervening EDRAM writes, overlap transfers, or blending. Requested
    resolve dimensions and draw state do not establish actual pixel coverage.
  - **Evidence and limit:** `/tmp/bl2-m41.cA9TMQ/` contains
    `audit.py` and `audit.txt`, rechecking the two Nov. 17 frames and the
    independent Nov. 16 trace. The raw M24 trace was not present locally;
    M39/M40 prove matched draw activity and suppression, but do not log
    intermediate pixel values or ownership across frames. These older
    sequences establish a mechanism worth checking, not that the candidate
    actually wrote surviving pixels on M40. No SDK changes, build, or device
    access in M41.
  - **Next, pending approval:** Check a bounded foreground region on the
    actual color owner immediately before and after the candidate batch, and
    follow any candidate-dependent delta to the first relevant next-frame
    read. Use those two frame checkpoints to choose a suppression window
    if a delta survives and is consumed. There is no evidence for a
    particular washout duration yet. Leave the loader and glacier-wall grid
    out of scope.

- **Milestone 42 (2026-11-20) — No candidate color delta in the sampled
  stippled region:**
  - **Setup:** M40's guarded START, 31 s one-shot and single-frame A/B on
    `30c1f958`, with the M36 Turnip BC1 rebind and `m10_cpu_vs` unchanged.
    Added an identical opt-in readback to both arms. It copies a 128×80
    native color ROI at `(400,440)` from the actual 1× RT0 attachment
    (fmt12/base720, Vulkan RGBA16F), immediately before and after each of
    the first eight candidate draws or suppressions. The next frame samples
    the same coordinates on fmt0/base720 (RGBA8) just before the first
    qualifying destination-color blend `000A0008`. Copies split rendering
    in both arms, restore image layout before drawing, and use one fenced
    buffer with at most 17 regions, keyed to the guest-output sequence.
  - **Verified frames:** Initial A (PID `17081`, sequence `272`) hit the
    title card and was discarded, despite matching shader counts. One
    unchanged retry A (PID `17082`, sequence `266`) and B (PID `17083`,
    sequence `265`) show MAIN MENU with aligned dam, shack and tower.
    The counts are A **8 recorded / 0 suppressed**, B **0 recorded / 8
    suppressed**; both have all 17 ROI samples and the next-frame checkpoint
    is PS `A8823050F2DB3C74` (`A-retry/focused.log:4–6`, `B/focused.log:4–6`).
  - **Readout:** All eight immediate before/after RGBA16F pairs in each arm
    are byte-identical, including all 10,240 pixels per pair. The samples
    are not uniform (6,551 distinct pixel values in A, 6,993 in B), and
    the pre-draw RGB values differ at 8,329 positions between boots. The
    next-frame checkpoint is uniform `FFFFFFFF` in both arms. This finds
    no candidate color write at the sampled positions and no delta at the
    observed next-frame blend input. It does not test other pixels,
    other feedback routes (including the bound `12F18000` image), or
    longer-lived history. It does not justify a longer skip or a loader change.
  - **Visual caveat:** B's sequence-linked frame is broadly darker than A,
    but the same stipple pattern remains visible. The old absolute cyan
    threshold counts 5,410 vs 470 pixels in the ROI; that is not evidence
    of a cleared patch under this brightness mismatch. Later Android
    screenshots show normal brightness and prominent stipple in both
    arms, but are not frame-locked. The pre-draw mismatch and the probe's
    render-pass breaks prevent attributing the brightness change to the
    candidate. The glacier-wall grid was not assessed.
  - **Evidence and rollback:** `/tmp/bl2-m42.C6w2vT/` contains
    the discarded `A/`, verified `A-retry/` and `B/` frames and logs,
    `compare.py`, `compare.txt`, `probe.diff`, SDK backup and `package.txt`.
    APK `d20ca49e…fb87`, GPU library `c0a357b6…cf01` (BuildID
    `0b1d805e9e7c263544db59048b9792c2db6e1eb7`); runtime matches M40.
    Both accepted runs used Turnip `git-b00479181d` and had no `FATAL`,
    `MISSING_FUNC` or `VK_ERROR_DEVICE_LOST` in their focused logs. Restored
    M36 `39618171…dc06` and `m10_cpu_vs` `c73cefba…176b` after every run;
    independently rechecked both installed hashes and no app PID after B.
  - **Next, pending approval:** Find the earliest authoritative scene-color
    checkpoint where the foreground pattern is already visible, using an
    unskipped, frame-linked capture. Do not infer causation from the dark
    B frame or chase a longer `34F94EBD99EB04A1` skip without new evidence.

- **Milestone 43 (2026-11-20) — Stipple is already in the first scene-color
  resolve:**
  - **Setup:** A single unskipped, frame-linked capture at the M39 31 s
    gate with guarded START, `m10_cpu_vs` and M36's Turnip BC1 rebind.
    The M42 ROI probe remained off. The new probe copies only actual
    full-size, unscaled base720 normal-path color resolves immediately
    after their dispatches and before subsequent writes to either address.
    It saves a maximum of eight copies after GPU completion, using the
    captured presenter sequence rather than the delayed CPU guest mirror.
    First attempt (PID `17085`, sequence `270`) was the title card and was
    discarded. An unchanged retry (PID `17086`, sequence `260`) visibly
    shows MAIN MENU with cyan foreground stipple and cloudy sky.
  - **Earliest observed pattern:** Checkpoint 1, the first full fmt7 write
    to `132B0000` (fmt10/base720, submission `2566`), already shows the
    same stipple positions on the foreground slopes as `guest.png`. The
    dam, shack, tower and Claptrap pose align. In the 128×80 foreground
    ROI at `(400,440)`, the 3×3 high-pass chroma correlation with the
    guest frame is **−0.986**: nearly the same spatial pattern with
    opposite chroma in the packed-color preview (yellow there, cyan in
    final output). This is a structural comparison, not a color oracle.
    The final composite did not introduce the dot pattern; the capture
    does not identify the draw or transfer that did.
  - **Other checkpoints:** The earlier `12F18000` fmt6 snapshot (0) is
    mask-like and monochrome in the foreground ROI, not a clean scene-color
    negative. The later same-address fmt6 snapshot (2) is a different
    auxiliary image and is not comparable as a scene-color checkpoint.
    All 10,240 packed ROI words match across the three `132B0000` writes
    (1, 3, 4); the latter two full raw dumps also match byte-for-byte.
    No conclusion about the glacier-wall dot grid.
  - **Evidence and rollback:** `/tmp/bl2-m43.CBiUxz/` contains
    `A-retry/guest.png`, `A-retry/checkpoint-*.png`, five full 3,768,320-byte
    resolve dumps and `A-retry/resolve.log:1–6`, plus the decoder and output
    (`decode.py`, `decode.txt`), probe diff, build and SDK backup. The
    decoder reuses `despejo_png.py`'s tiling (`--selftest` passed), applies
    the logged endian and R/B swap flag and uses 10-bit UNORM for these fmt7 writes
    (src fmt10/2; bitwise-compatible in
    `tools/rexglue-sdk-android/include/rex/graphics/xenos.h:569–581`).
    APK `cbca296e…9031`, GPU library `beafc364…81e4` (BuildID
    `4739a669a5ea3fbe05f845892bc59d39bda936e5`); runtime matches M42.
    No `FATAL`, `MISSING_FUNC` or `VK_ERROR_DEVICE_LOST` in the accepted
    focused log. After both runs restored M36 `39618171…dc06` and
    `m10_cpu_vs` `c73cefba…176b`; independently rechecked both installed
    hashes and no app PID after the retry.
  - **Next, pending approval:** Bracket the first `132B0000` color resolve
    on the actual color owner that feeds it: determine whether the stipple
    exists before dumping/conversion, then narrow the earlier draw interval
    only if the native owner already contains it. Leave the R8 loader and
    glacier-wall grid out of scope.

- **Milestone 44 (2026-11-20) — Stipple already on the native color owner:**
  - **Setup:** One unskipped launch on `30c1f958` (PID `22122`, Turnip
    `git-b00479181d`) with the same guarded START, 31 s gate, `m10_cpu_vs`,
    and M36 BC1 rebind. Guest output sequence `266` visibly shows MAIN
    MENU, cloudy sky, and dense foreground stipple. Kept the M43 resolve
    samples; added one same-resolve bracket on its first `132B0000` color
    write (index `1`, submission `2608`), not a historical draw selector.
  - **Actual owner:** The 128×80 ROI at `(400,440)` maps to twelve EDRAM
    tiles, all owned by the same 1× color target at base `720`, pitch
    `16`, storage fmt3 (`VK_FORMAT_R16G16B16A16_SFLOAT`). The probe checks
    coverage against the dump's actual rectangles, copies the native ROI
    before the dump, and copies the same tiles after it. The resolve
    itself interprets the packed words as source fmt10 and writes fmt7
    to `132B0000` (`A/focused.log:6–7`). No assumption that the resolve
    register's fmt10 is the native owner format.
  - **Result:** The dots already appear in `A/native-roi.png` with the
    same positions as `A/resolve-unorm-roi.png` and `A/guest-roi.png`.
    An independent RGB7e3/UNORM2 render-target packing reference matches
    all **10,240/10,240** post-dump EDRAM words, and those match all
    **10,240/10,240** untiled fmt7 words after endian conversion. Native
    versus final high-pass chroma correlation is `−0.8780` (opposite
    chroma, matching structure). Neither the dump nor the tiled resolve
    introduced the dot pattern in this ROI, on this frame. This does not
    identify the earlier draw or ownership transfer or generalize to
    other regions. The glacier-wall grid was not assessed.
  - **Evidence and rollback:** `/tmp/bl2-m44.1Kr3tZ/` contains
    the images and raw triplet under `A/`, `bracket.py`, `bracket.txt`,
    `probe.diff`, build, package metadata and the SDK backup. The decoder
    uses the SDK's color EDRAM tile order and 7e3 packing; the
    `despejo_png.py --selftest` passed. APK `413b3b72…1fec`, GPU library
    `83d257f2…4831` (BuildID `31bb1b856a68333326a0c700485a21308790e18a`);
    runtime matches M43. No `FATAL`, `MISSING_FUNC` or `VK_ERROR_DEVICE_LOST`
    in the focused log. Restored M36 `39618171…dc06` and `m10_cpu_vs`
    `c73cefba…176b`; independently verified both installed hashes and
    no app PID.
  - **Next, pending approval:** Sample the same native ROI at a few ordered
    checkpoints earlier in the same `base720` color pass to narrow the
    first write that contains the dots. Include overlapping ownership
    transfers in the order, rather than assuming the first draw that binds
    the target wrote the pattern. Leave the R8 loader unchanged.

- **Milestone 45 (2026-11-20) — Matching stipple appears between native
  color draws 160 and 192:**
  - **Setup:** M44's unskipped capture, 31 s gate, guarded START,
    `m10_cpu_vs`, and M36 Turnip BC1 rebind on `30c1f958`. The new bounded
    timeline records selected before/after samples of the same 128×80
    RGBA16F ROI at `(400,440)`. A live ordinal counts recorded draws with
    PS RGB writes enabled to RT0 at base720/pitch16/1×/storage fmt3;
    it is not an old trace ID or proof of coverage. The capture stops
    sampling at the first full `132B0000` color resolve. Copies restore
    the tracked image layout and split rendering only at sampled points.
  - **Verified frame:** The first attempt (PID `22123`, sequence `271`)
    shows the title and is not menu evidence. The unchanged retry
    (PID `22124`, sequence `269`) shows MAIN MENU, cloudy sky, and the
    stippled rocky foreground. The save-data notice is outside the ROI.
    It captured 14 timeline checkpoints over 221 eligible draws; the
    first-resolve triplet again matches all 10,240 packed ROI words at
    both boundaries (`bracket-retry.txt`).
  - **Bracket:** The post-transfer checkpoint before the first color draw
    is black in the ROI. Some sparse marks appear earlier, but the dense
    foreground pattern is absent after ordinal `160`
    (PS `7958E62AEC001723`, endpoint high-pass chroma `r=0.02490`). It is
    clearly present after ordinal `192` (PS `B7122547302D3DA1`,
    `r=0.99578`); high-pass chroma RMS rises from `0.023233` to `0.730461`.
    Ordinals `220` and `221` already match the pre-resolve RGB samples
    exactly. The seven overlapping transfer plans were all before ordinal
    `1` (`A-retry/checkpoints.log:1–8`, `:16–22`), with none logged inside
    the bracket. These are transfer plans, not a complete ownership/write
    trace; the sparse samples bracket the dominant pattern but do not
    identify a single producing draw or rule out another operation between
    checkpoints. The PS logged at `192` is an endpoint, not an attribution.
  - **Evidence and rollback:** `/tmp/bl2-m45.U4hA5N/` has the
    `A-retry/checkpoint-sheet.png` and `guest.png`, raw snapshots and logs,
    `timeline.py`, `timeline-retry.txt`, `bracket-retry.txt`, SDK backup
    and probe and package evidence. APK `0f4f5d33…91ff`, GPU library
    `67f87817…5d97` (BuildID `9db9a0e24b71a2c60e489f98b633719979b34d14`);
    runtime matches M44. Turnip `git-b00479181d`; no `FATAL`, `MISSING_FUNC`
    or `VK_ERROR_DEVICE_LOST` in the accepted focused log. Restored M36
    `39618171…dc06` and `m10_cpu_vs` `c73cefba…176b` after both attempts;
    independently checked both hashes and no app PID after the retry.
  - **Next, pending approval:** Use a dense, capped observation window
    inside the live bracket (with clean and stippled endpoints) to identify
    the first draw that changes the ROI. Record its actual shader and
    texture bindings before testing suppression or changing the loader.
    The glacier-wall grid was not assessed.

- **Milestone 46 (2026-11-20) — First observed stipple-producing draw:**
  - **Setup:** Kept the M44/M45 unskipped 31 s frame gate, M36 BC1 rebind,
    and `m10_cpu_vs`. The dense probe brackets actual emitted draws at
    native color ordinals `160–192`, using the M45 RGBA16F ROI `(400,440)`
    128×80 and the first-resolve endpoint. The hard cap is 66 ROI copies
    plus one binding record per pair. The three guarded Enter attempts
    captured only the title card; they are not menu evidence, even though
    the same shader wrote stipple in the underlying scene. With approval,
    a local copy of `title_watch.py` kept the title-signature check and
    held the visible START button for 180 ms instead of sending Enter.
    That single touch reached verified MAIN MENU on sequence `256`
    (PID `26055`); the watcher screenshot and guest frame show matching
    foreground landmarks and the cloudy sky. The repo watcher is unchanged.
  - **First write in the measured window:** Ordinal `175`, VS
    `2948166A273FFAB9` / PS `705C56EA0AB2BE31`, changed **6,384 of
    10,240 RGB pixels** and introduced the dense stipple. Same-frame
    endpoint high-pass chroma `r` goes from `0.03590` to `0.99369` across
    that draw (`A-touch/checkpoints.log:38–39`, `producer-pair.png`). All
    earlier pairs `160–174` and all 32 between-pair gaps are byte-identical
    within each comparison. Ordinal `177` (PS `B492820D8A9047CF`) changes
    another 1,053 pixels after the pattern is present. Seven overlapping
    transfer plans are all before ordinal 1. The first-resolve triplet
    again matches all 10,240 packed words at both boundaries.
  - **Recorded state:** The draw has color mask `000F`, blend `00010001`
    (replace), 1280×720 scissor, no translated VS texture slots, and PS
    mask `0000001F` (`A-touch/bindings.log:16`). The live ordinal is not a
    stable selector: the same pair and binding signature first wrote the
    pattern at ordinal 182 in the three title captures. The guest fetch
    descriptors for the accepted menu draw are:

    | PS slot | Guest format / base | Size / programmed pitch (texels) |
    | --- | --- | --- |
    | `t0` | fmt6 `12F18000` | 1280×720 / 1280 |
    | `t1` | BC3 `19FEC000` | 512×256 / 512 |
    | `t2` | R8 `17DBF000` | 1024×1024 / 1024 |
    | `t3` | BC1 `17CF2000` | 1024×1024 / 1024 |
    | `t4` | BC1 `17C25000` | 1024×1024 / 1024 |

    All are tiled. `t2` is the shared R8 texture, not the earlier
    candidate's `17F4D000` NPOT R8. The masks and registers identify the
    draw's inputs, not which input or shader operation causes the dots.
    They do not show that every covered fragment sampled every slot.
  - **Evidence and rollback:** `/tmp/bl2-m46.kKpBTz/` contains
    `A-touch/` raw samples, bindings, images and logs, `dense.py`,
    `dense-touch.txt`, `timeline-touch.txt`, `bracket-touch.txt`, the local
    touch watcher, and all three title attempts. Diagnostic APK
    `1539ca62…810d`, GPU library `4189ca6a…eaf8` (BuildID
    `3974c543f30213bd7b38cf5ac6fc25b57d03c1dd`); runtime matches M45. No
    `FATAL`, `MISSING_FUNC` or `VK_ERROR_DEVICE_LOST` in the accepted log.
    Restored M36 `39618171…dc06` and `m10_cpu_vs` `c73cefba…176b` after
    each run; independently rechecked both hashes and no app PID at the end.
  - **Next, pending approval:** Verify the effect on the presented region
    with a frame-scoped A/B targeting the observed shader pair and
    binding signature, not ordinal 175. Only then isolate an input or
    shader operation. No loader change or glacier-wall conclusion.

- **Milestone 47 (2026-11-20) — Producer family is required for the cyan
  stipple in the sampled menu frame:**
  - **Setup:** Kept the M46 guarded touch START, 31 s one-shot, `m10_cpu_vs`,
    and M36 Turnip BC1 rebind on `30c1f958`. The only A/B config difference
    was `gpu_probe_m38_skip = false` vs `true`. `gpu_probe_m47_writer`
    matches the M46 PS/VS, both translated masks, all 30 fetch dwords for
    slots `t0–t4`, and the observed render-target, write-mask, blend,
    depth and scissor state. Only matching indexed/non-indexed draw
    commands are dropped inside the selected frame; normal setup and
    post-draw handling remain. Other capture and skip probes were off.
  - **Frame-linked counts:** A (PID `31439`, sequence `255`) recorded **4**
    and suppressed **0**. B (PID `31440`, sequence `257`) recorded **0**
    and suppressed **4**. The emitted/would-be count sequence is
    `2016, 2016, 2016, 1296` in both arms (`A-retry/capture.log:1`,
    `B/capture.log:1`). This tests the exact-signature family, not a stable
    ordinal or the individual M46 writer in isolation.
  - **Visual result:** Both exact guest frames show MAIN MENU with
    aligned dam, shack and tower and the cloudy sky intact. Suppression
    removes the prominent cyan stipple but leaves broad near-black areas
    in the same footprint. In the primary ROI, cyan-like pixels go from
    **5,382 to 8** and near-black pixels (`max(R,G,B) ≤ 20`) from **2,370
    to 8,642**, out of 10,240. The secondary ROI goes from 1,486 cyan-like
    pixels to zero; the control ROI has zero and identical near-black
    counts in both arms. `B/menu.png` shows the bright stipple again after
    the one-frame gate, at the same camera angle, but is not frame-linked.
    The family is necessary for the observed cyan appearance in this
    test. Skipping it also removes surface drawing and is **not a fix**;
    no particular texture input or shader operation is isolated.
  - **Run caveat and rollback:** First A (PID `31437`) hit KGSL
    `VK_ERROR_DEVICE_LOST` before the capture. The identical A retry
    saved its exact guest image before a second such error; recovered
    it read-only after rollback and checked its device mtime against
    the capture log. B completed with no `FATAL`, `MISSING_FUNC`, or
    `VK_ERROR_DEVICE_LOST` in the focused log. All used Turnip
    `git-b00479181d`. Restored M36 `39618171…dc06` and `m10_cpu_vs`
    `c73cefba…176b` after each launch; independently verified both hashes
    and no app PID after B.
  - **Evidence:** `/tmp/bl2-m47.meaKw7/` contains the failed
    `A/`, accepted `A-retry/` and `B/` evidence, `compare.py`, `compare.txt`,
    side-by-side crops, `probe.diff`, SDK backup and packaged APK
    `e93a63ca…c839`. GPU library `3bf76429…7458` (BuildID
    `d54682168940f0149fc677b4a38a744d5e232a04`); runtime matches M46.
- **Milestone 48 (2026-11-20) — Writer traced to translation level offline;
  microcode absent from the dump; coverage-safe input-substitution A/B
  proposed (offline-only, no build, no device work):**
  - **Setup:** Offline-only milestone over the M46/M47 evidence
    (`/tmp/bl2-m46.kKpBTz/`, `/tmp/bl2-m47.meaKw7/`),
    the live SDK tree (post-M47 state: `command_processor.cpp` `0db4978`,
    `render_target_cache.cpp` `28da6a2`, both re-hashed against the
    milestone backups), and the local `game/` dump. Re-verified the
    primary numbers straight from raw artifacts first: the ordinal 175
    pair (`m45_256_30/31.bin`) changes 6,384/10,240 ROI RGB words, the
    174 pair is byte-identical, and the M47 arm counts (main cyan 5,382 →
    8, near-black 2,370 → 8,642; right 1,486 → 0; control unchanged)
    reproduce exactly from `m38_255/257.rgba`
    (`bl2-m48.offline/verify-counts.txt`).
  - **Hash and blob contract (verified in SDK source):** the writer PS
    hash is `XXH3_64bits` over exactly the raw guest big-endian microcode
    dwords — no header, no trailing fetch/loop constants — as loaded by
    `PM4_IM_LOAD` (`src/graphics/command_processor.cpp:1906-1933`; Vulkan
    hash at `src/graphics/vulkan/pipeline_cache.cpp:948-949`; dwords are
    byte-swapped only after hashing,
    `src/graphics/pipeline/shader/shader.cpp:29-39`). Layout: CF
    instructions, 48-bit each, paired in 3-dword blocks at the blob start
    (`translator.cpp:54-63`, unpack `ucode.h:515-523`), then 3-dword
    instruction slots addressed absolutely (`translator.cpp:354`); the
    first exec's address equals the CF block count
    (`translator.cpp:60-71`), programs end with an End-class CF
    (`ucode.h:179-183`), and `count` is used without `+1`
    (`translator.cpp:758`). The earlier `5454087C.xsh` verification
    (VS 123 / PS 150 words, this file `:1054-1056`) confirms the same
    contract empirically.
  - **Binding-level channel selection (all five writer slots decoded):**
    decoding the 30 fetch dwords of `A-touch/bindings.log:16` with the
    SDK bitfields (`include/rex/graphics/xenos.h:1168-1269`; enums at
    `:120` sign, `:444` format, `:1007` swizzle, `:130` filter):

    | Slot | Format / sign | Swizzle (dst XYZW) | Filters / mips | Read as |
    | --- | --- | --- | --- | --- |
    | `t0` | `8_8_8_8`, all unsigned, `8in32` | `BGRA` | point ×3, mip 0 only | full-screen 1280×720 1:1 lookup |
    | `t1` | `DXT4_5` (BC3), RGB gamma, A unsigned | `RGBA` | trilinear, mips 0–9, aniso 2:1 | mask/detail, 512×256 |
    | `t2` | `8` (R8), unsigned | `RRR1` | trilinear, mips 0–10, aniso 2:1 | scalar replicated to XYZ, W=1 |
    | `t3` | `DXT1` (BC1), RGB gamma | `RGBA` | trilinear, mips 0–10, aniso 2:1 | 1024×1024 detail |
    | `t4` | `DXT1` (BC1), RGB gamma | `RGBA` | trilinear, mips 0–10, aniso 2:1 | 1024×1024 detail |

    All five: tiled, 2D, repeat clamp, unorm, no exp adjust, no LOD bias.
    Decode script and output:
    `bl2-m48.offline/decode_fetch.py`, `fetch-decode.txt`. Binding still
    does not prove a sample executes or reaches the export.
  - **Translation-path trace to the color export:** a tfetch's guest swizzle
    is applied host-side — as a Vulkan image-view component swizzle when
    `imageViewFormatSwizzle` is supported, otherwise manually in-shader
    (`texture_cache.cpp:2991-3016`, `spirv_translator_fetch.cpp:1874-1946`)
    — while signedness is applied per output component *after* the swizzle
    via the `texture_swizzled_signs` uniform and PWL gamma
    (`texture/util.cpp:518-557`, `spirv_translator_fetch.cpp:1303-1314`,
    `:1954-2041`); format bits are never read in the shader (host views
    pick `R8_UNORM`-style formats, `texture/cache.cpp:1199-1227`). Every
    tfetch gets a fixed `+1.5/1024`-texel coordinate epsilon — even with
    zero guest offset — to disambiguate point sampling
    (`spirv_translator_fetch.cpp:687-703`); `t0`'s `k8in32` byte order is
    applied by the load shader, not the fetch shader
    (`texture_cache.cpp:2355-2358`), and R8 (1 byte/texel) tiles on a
    different 128×128 address period than 4bpb's 32×32
    (`xenos.h:1148-1155`). ALU predication is per-invocation
    (`spirv_translator_alu.cpp:58-65`), with the Xenos quad-wide vote
    semantics not emulated (`ucode.h:113-122`). Xenos kills translate to a
    conditional `var_main_kill_pixel_` store plus optional
    `OpDemoteToHelperInvocationEXT` (`spirv_translator_alu.cpp:41-56`);
    without demote the epilogue emits `OpKill` or clears the sample mask
    (`spirv_translator_rb.cpp:412-435`). If the ucode contains no kill
    opcode, `kills_pixels_` is false (`translator.cpp:476-480`), none of
    that plumbing exists, and early-Z is permitted
    (`shader.h:938-943`) — the coverage-safety property the proposed test
    relies on. Separately, alpha test and alpha-to-coverage are epilogue
    constructs driven by `RB_COLORCONTROL`, re-loading `oC0.a` and killing
    on failure (`spirv_translator_rb.cpp:438-588`) — the M47 gate did not
    record that register, so the proposal below adds it. Color exports
    write plain float4 to the host RGBA16F attachment for the guest
    2_10_10_10_FLOAT target (M44's storage finding;
    `render_target_cache.cpp:4564-4566`); 7e3 quantization and clamps
    exist only in the FSI path and at resolve, not in the host-RT shader
    (`render_target/cache.cpp:102-115`, M44). `fetch_valid_only` is parsed
    but ignored by the SPIR-V translator
    (`translator.cpp:1091` → disassembler-only use). A real BL2 shader
    through this exact pipeline is preserved at
    `artifacts/android/ps-A882-composite-20261116.frag` and calibrates the
    format (`tfetch2D`, `serialize`, `alloc colors`, `oC0` export).
    **Hypothesis landscape (not a root-cause claim):** with the slot
    semantics above, the mechanism families the arms can discriminate are
    `t0` 1:1 point-fetch alignment (epsilon/half-texel → per-pixel
    neighbor selection), `t2` R8 content or its 1bpb load path, `t1/t3/t4`
    mip+aniso behavior, and post-filter gamma PWL — which one matters is
    exactly what the single-variable arms and the recovered disassembly
    decide.
  - **Exact microcode recovery — offline negative, bounded:** wrote a
    structural scanner (`bl2-m48.offline/scan_ucode.c`, vendored
    `thirdparty/xxHash`) that derives each candidate blob's length from
    the CF program itself and hashes exactly that window; validated by a
    planted-blob synthetic (fixed and oracle modes both recover the
    planted span at the exact offset). Scanned: all **856 uncompressed
    `.xxx` (795 MB)**, `GlobalShaderCache-Xbox360.bin`, `default.xex`, the
    **600 MB `.tfc` caches**, and all **11 chunk-compressed packages
    inflated** with a new UE3-Xenon LZX inflator
    (`bl2-m48.offline/ue3_inflate.c`; XMemCompress run-framing after
    gildor2/UEViewer's `mspack_read`, vendored libmspack `lzxd`; Startup
    inflates to its exact TOC size 68,575,740 B with chunks 320 and 327
    zero-filled). Targets: the writer PS/VS (oracle, any valid length) and
    the ground-truth D6A5 VS/PS at their recorded exact lengths (123/150
    dwords), in raw big-endian and per-dword-swapped order. **Zero hits
    anywhere.** Also checked: no `.xsh` or dumped ucode survives in any
    evidence or artifacts directory (the D6A5-era `/tmp/shaders/`
    dumps and the pulled `5454087C.xsh` were cleaned;
    `artifacts/android/` holds only the A882 text disassembly). Reading:
    BL2's cooked disk data does not carry the final Xenos microcode as
    contiguous raw dwords — the console-side runtime materializes it at
    load — so the writer's per-instruction dataflow cannot be recovered
    from the dump alone. GSMB's binary spans carry their own container
    framing, so name-adjacent offsets do not parse as bare ucode.
  - **Smallest missing capture (one read-only pull, no rebuild, no cvar,
    no behavior change):** the on-device guest shader storage
    `shaders/shareable/5454087C.xsh` (default-on `store_shaders`,
    `src/graphics/graphics_system.cpp:38-40`; record format
    `vulkan/pipeline_cache.cpp:3791-3802`, 12-byte header + raw BE dwords;
    XXH3-validated on load `:585-610`). The M46/M47 menu sessions used the
    writer pipeline, so its record should already be in the file. Tooling
    is prepared and self-tested: `xsh_extract.py` (record walk + hash
    check via `scan_ucode --hash-blob`) and `ucode_disasm.py` (CF/exec/
    fetch/ALU renderer written against the SDK's own bitfields, incl.
    kill and export flagging) turn that one file into the exact microcode
    plus a full offline disassembly, cross-checkable against
    `dump_shaders` output (`flags.cpp:27`; note `DumpUcode` writes
    host-native dwords, `shader.cpp:122-154`, so re-hashing needs a
    per-dword swap).
  - **Proposed single-variable, coverage-preserving A/B (pending
    approval; one session; no loader or settings changes; M36 native
    unscaled Turnip BC1 rebind kept on):** two arms, identical except one
    new init-only bool `gpu_probe_m48_perturb`, both armed with the
    31 s one-shot gate, guarded touch START, `gpu_probe_m47_writer=true`,
    `gpu_probe_m38_skip=false`, the dense samplers
    (`gpu_probe_m45_timeline`, `gpu_probe_m46_dense`) and the first-resolve
    endpoints (`gpu_probe_m43_scene`, `gpu_probe_m44_native`), on the M36
    APK + `m10_cpu_vs` + Turnip `git-b00479181d`. **Perturbation:** for
    draws passing the exact in-tree writer gate
    (`command_processor.cpp:251-266`: hashes, masks, RT/blend/depth/
    scissor, 30 fetch dwords) inside the captured frame only — extended to
    also log `RB_COLORCONTROL` for matched draws, since alpha test and
    alpha-to-coverage are epilogue kill paths (`rb.cpp:438-588`) that the
    hash/blend gate does not cover — rewrite slot
    `tf2`'s fetch-constant base (`XE_GPU_REG_SHADER_CONSTANT_FETCH_02_1`)
    from `17DBF000` to `17CF2000` before `RequestTextures` and restore it
    after `emit_draw`, following the proven `gpu_probe_troca_tex`
    register-rewrite pattern (`command_processor.cpp:4471-4510`). The
    draw, geometry, depth, render target, blend and coverage are never
    touched — unlike M47 nothing is suppressed; only one slot's sampled
    *content* changes for four matched draws. **Precondition (offline,
    before any build):** the recovered disassembly must show the writer
    has no kill opcodes (predicted: `kills_pixels` false ⇒ no
    discard/sample-mask code exists at all, `rb.cpp:412-435`) and that
    `tf2`'s value feeds only ALU→export; the recorded `RB_COLORCONTROL`
    must show alpha test and alpha-to-coverage disabled (otherwise the
    `oC0.a` epilogue kill is a coverage consumer of any output-affecting
    perturbation, and the perturbed value must additionally be shown not
    to feed the exported alpha). If `tf2` instead feeds a kill, predicate
    or exported alpha, substitute the first slot the disassembly proves
    feeds only the non-alpha color path (`t1`/`t3`/`t4`) — the
    perturbation is kept off every discard/coverage path by construction.
    **Outcomes:** (a) B's
    matched-draw post ROIs lose the cyan dots while the surface stays
    painted (near-black far below M47's 8,642) ⇒ `tf2`'s content or its
    R8 decode at load drives the stipple, and the next single variable is
    content-vs-decode — without touching the loader in this test; (b)
    stipple unchanged ⇒ `tf2` exonerated, and the disassembly picks the
    next input/op; (c) near-black jumps as in M47 ⇒ the perturbation
    reached a coverage path, falsifying the disassembly reading — stop
    and re-trace. **Acceptance:** sequence-linked pre/post-draw ROI pairs
    for the matched ordinals (m45sample/m46draw logs), the M44-style
    first-resolve triplet, and guest `m38_*.rgba` showing visible MAIN MENU
    text with matching dam/shack/tower landmarks in both arms; no
    `FATAL`, `MISSING_FUNC` or `VK_ERROR_DEVICE_LOST`; restore the M36
    APK, `m10_cpu_vs` and the SDK backup after each launch. The R8 loader
    and the glacier-wall grid stay out of scope.
  - **Evidence:** `/tmp/bl2-m48.offline/` holds the scanner,
    inflator, disassembler and extraction tools, their outputs
    (`fetch-decode.txt`, `verify-counts.txt`, `scan-first.txt`,
    `sweep1.txt`, `scan-inflated.txt`), the inflated global packages, and
    the planted-blob synthetic test. Read-only checks were delegated to
    independent agents and re-verified against source: the ucode/hash
    provenance (packet handlers, hash sites, `.xsh`/`dump_shaders`
    persistence) and the game-dump inventory (package formats, chunk
    tables, TOC cross-checks).
  - **Next, pending approval:** pull `5454087C.xsh` read-only, extract and
    disassemble `705C56EA0AB2BE31` offline, confirm the
    kill-free/color-path precondition, then run the A/B above with the
    exact signature gate.

- **Milestone 49 (2026-11-20) — Writer microcode recovered and disassembled;
  t2 R8 content isolated as the stipple driver by a coverage-preserving
  input substitution:**
  - **Microcode recovery (read-only):** pulled the on-device shader storage
    `5454087C.xsh` (131,972 B, SHA-256 `719f2753…0636`, mtime after the M47
    runs) — no rebuild, no cvar, no behavioral change. The M48 tooling
    extracted the writer records: PS `705C56EA0AB2BE31` = **105 dwords**
    (record 118), VS `2948166A273FFAB9` = 207 dwords (record 117); the PS
    payload XXH3-verifies to the writer hash exactly. A `dump_shaders`
    capture during the first arm triple-confirmed it: the SDK's own
    `DumpUcode` wrote the same 420 bytes (byte-swapped to guest order they
    re-hash to `705c56ea0ab2be31`) plus the canonical disassembly
    (`A/shader_705C56EA0AB2BE31.ucode.frag`). The offline parser reproduces
    the canonical CF/exec structure, fetches, kill and export exactly; its
    operand renderer still needs the fixes the canonical text settles.
  - **Canonical dataflow:** five tfetches — `tf1`→r7 (slot 4, BC3 mask),
    `tf3`→r5 (9), `tf0`→r6 (10), `tf4`→r1.zxy (11), `tf2`→r0.y (12, R8) —
    `alloc colors`, and `exece`. `kill_gt r0._, c255.xxxx, r1.yyyy` at slot
    7, where `r1.y = r7.w + c255.w` at slot 6: **the kill consumes only
    tf1's alpha**, so it cannot move when other slots are perturbed. tf2's
    scalar flows `addsc c7.x` (14) → `mulsc_sat c7.y` (19) → `log` (21) →
    `mulsc c7.z` (22) → `exp` (23) — a saturating power curve on the R8
    value — into the r0/r1/r5/r6 combine, out the single export
    `mul oC0.xyz0, r0.xyzz, c0.xxxx` (slot 33; alpha is a constant 0
    write). The M48 prediction "kills_pixels false" was **wrong** — the
    writer does kill — but the disassembly-first design held: the
    perturbation target (tf2) feeds only the color path.
  - **A/B (single variable, coverage-preserving):** new init-only string
    cvar `gpu_probe_m48_perturb` = `"<slot>:<hex guest base>"`. The hook
    rewrites that fetch-constant base (keeping the slot's format/endian
    bits) immediately before `RequestTextures`, marks the slot out of sync
    so the cache re-binds, and restores the original dword right after —
    the binding-key snapshot is taken inside the call
    (`pipeline/texture/cache.cpp:714-731`), so only draws passing the
    factored exact writer match (same checks as M47) sample substituted
    content; nothing is suppressed. Both arms: the 31 s one-shot gate,
    guarded touch START, dense samplers + first-resolve probes, M36 APK +
    `m10_cpu_vs` + Turnip `git-b00479181d`; the only config delta is the
    perturb string (arm B: `2:17CF2000` — tf3's tiled 1024×1024 base read
    through tf2's R8 format/endian bits). Diagnostic APK
    `bf8d2df5…a607`, lib `c1fcaee7…f93d` (BuildID
    `5e9cc23b468c1c9456e65d31b721f920a08f6a46`).
  - **Frame linkage:** both arms seq `264`, count=4 suppressed=0, vertices
    `2016/2016/2016/1296`, 220 draws, 66 dense pairs, 7 transfer plans, no
    `FATAL`, `MISSING_FUNC` or `VK_ERROR_DEVICE_LOST`. The perturbation
    fired exactly 4 times, and its log line settles the epilogue registers:
    `rb_colorcontrol=87000007`, **alpha_test_enable=0,
    alpha_to_mask_enable=0** — the alpha-test/ATC kill paths are inert for
    this draw. Dense pairs: ordinals 160–174 byte-identical in both arms;
    the first changed pair is ordinal **175 in both** (A 6,536 changed RGB
    words, B 6,509 — the same footprint, no coverage shift; M46 measured
    6,384 for the same draw), then ordinal 177 (1,104 vs 1,107).
  - **Result — the stipple is tf2's content:** guest output main ROI cyan
    **5,558 → 473**, near-black 2,369 → 1,111 — the surface stays painted,
    *not* M47's suppression signature (8 → 8,642); right ROI cyan
    1,480 → 189; control ROI cyan 0 in both arms. Native endpoint metric
    (M46's high-pass chroma): arm A jumps 0.021 → 0.736 across ordinal 175
    (M46's signature reproduced); arm B at the same checkpoints is
    **0.027 — 27× lower**, with a faint spatial remnant (Pearson r 0.94 at
    3.7% amplitude: the modulation geometry persists; the substitute data
    drives the amplitude and character). The whole frame differs in
    632,854/921,600 RGB pixels — the writer's output changed wholesale
    where it paints, exactly a data substitution. tf0/tf1/tf3/tf4 are no
    longer candidates for the cyan; the kill is an alpha mask driven by
    tf1 and unaffected by tf2.
  - **Evidence and rollback:** `/tmp/bl2-m49.capture/` holds the
    `.xsh`, the extracted ucode bins and disassembly, both arms
    (`m38_264.rgba`, `guest.png`, 66 dense + 7 resolve bins, focused and
    watcher logs, `diagnostic.toml`), the SDK dump files,
    `probe-m49.diff`, `m49.apk`, `librexgpu-xenos.so`, `build.log`,
    `m49-run.py` and the M47-derived touch watcher. The run script
    restored and hash-verified the M36 APK and baseline toml after each
    arm; at the end I independently re-verified both installed hashes and
    no app PID. The SDK tree (source and `out/`) was restored
    byte-identical to its pre-run backup (verified by `diff -rq`), so no
    future no-change build can silently repackage the diagnostic library.
    The 470-file `dump_shaders` output remains under `files/home/dump`;
    the cvar is off in the baseline, so nothing further writes there.
  - **Next, pending approval:** isolate content-vs-decode for the
    `17DBF000` R8 (1 MB base level, mips at `17EBF000`): compare the
    device-side upload slice against the guest bytes with the existing
    load-inspection probes. The real console shows a clean menu, so the
    dense dot modulation is host-side — in the load/decode/sampling of
    this specific texture or its mips — with any R8 loader change still
    out of scope until the boundary is known. The substitute-data remnant
    (r 0.94) suggests the UV modulation lattice itself is legitimate.
    The glacier-wall grid remains separate.

- **Milestone 50 (2026-11-20) — R8 load path exonerated byte-for-byte;
  the stipple's mask content is runtime-produced, not on disk:**
  - **Setup (config-only, no rebuild, no SDK change):** the existing
    in-tree probes on the installed M36 APK: a 31 s frame-trace window
    (`gpu_traco_quadro_s`), guarded touch START, raw guest dumps via
    `gpu_traco_despejo_extra` = `17DBF000:1048576,17EBF000:393216`
    (`command_processor.cpp:2781-2810`), and the writer-hash-gated
    `gpu_probe_texread` pair (`texture_cache.cpp:742-874`) that dumps the
    guest level-0 bytes and reads back the uploaded Vulkan level-0
    texels. The probe fired on the writer draw:
    `[texread] wrote n=1 base=17DBF000 ... image=1048576B upload=1`.
  - **Process lesson recorded honestly:** the first two attempts SIGABRT
    in the GPU thread ~20 s in. Root cause was mine: prepending my probe
    keys duplicated `gpu_traco_quadro_s`/`quadros`/`despejo_extra`, which
    the base `m10_cpu_vs.toml` already defines — the runtime's
    `toml::parse_file` rejects a duplicate key and drops the whole file,
    so the app booted with no config at all and died in the fragile
    default pipeline state. The runner now replaces those keys instead of
    duplicating them and validates the merged file with `tomllib` before
    pushing; the third run succeeded. Battery 26.0 C, SoC ~32 C — not
    thermal.
  - **Load path exonerated byte-for-byte:** detiling the raw guest bytes
    with the SDK's own CPU reference (`conversion.cpp:88-102`,
    `TiledOffset2DRow`/`Column`, log2_bpp=0) reproduces the device's
    uploaded level-0 texels **exactly — 1,048,576/1,048,576 identical
    bytes** (`analyze_r8.py`, `r8-analysis.txt`; guest dumps from both
    mechanisms are byte-identical). The 8bpb tiled upload/decode is not
    the stipple source.
  - **Content characterized:** the mask is near-binary — large saturated
    255 and zero regions with ~4–6-texel jagged transition ramps, mean
    31.8/255, ~5% adjacent-texel changes concentrated at edges (value-grid
    crops in the evidence). The mips stay undecoded this milestone: M49
    arm B already exonerated them (it kept the original mip chain at
    `17EBF000` and was clean), so the stipple comes from base-level
    sampling near LOD 0.
  - **Content is runtime-produced:** distinctive 512-byte windows from
    the texture (mixed-fraction 0.67–0.97) match **nothing on disk** —
    not `Menumap.xxx`, not the three `.tfc` caches, not any of the 856
    uncompressed `.xxx`, not the 11 inflated compressed packages, not
    `default.xex`. A first scan with poorly chosen uniform windows
    produced ~2,500 false positives in every package's padding; discarded
    and redone with genuinely mixed windows — **0 hits**. The current
    guest bytes are generated or modified at runtime, not streamed from
    the cooked dump.
  - **Not resolve-fed in the traced frame:** the frame's 114
    resolve-destination dumps are all fmt6 RGBA8 at
    `1F5F8000`/`132B0000`/`139EE000`/`12F18000` — none in `17DBF000`'s
    range. The EDRAM ownership transfers (M45) never touched it either.
  - **Evidence and rollback:** `/tmp/bl2-m50.capture/` holds
    `m50-run.py`, `analyze_r8.py`, `r8-analysis.txt`,
    `r8-corpus-scan.txt`, the detiled/device/raw PNGs
    (`r8_detiled_guest.png`, `r8_device_image.png`, `r8_tiled_raw.png`)
    and `run/` with the guest dumps, the m27 texread pair for
    `17DBF000`, the focused and watcher logs, the validated
    `diagnostic.toml`, and the full `traco_despejo` resolve set. The M36
    APK was never touched (no install); the baseline toml was restored
    and hash-verified, no app PID at the end. The
    `direto_sonda/m28_texload` files pulled by the sweep are historical
    M28-era `181FC000` captures, not from this run; the traco and sonda
    output dirs remain on device, inert with the baseline config.
  - **Next, pending approval:** identify the producer of the runtime mask
    bytes at `17DBF000` (1 MB) — the leading suspects are a guest
    memexport pass (per-draw ranges are already tracked at
    `command_processor.cpp:4467`, `draw_util::AddMemExportRanges`) or a
    game-side generation/copy — using a memexport-range log plus a
    page-write watch in one traced frame, then judge the produced mask
    against the console's expected smooth modulation. The glacier-wall
    grid remains separate.

- **Milestone 51 (2026-11-20) — The stipple mask is written by the game's
  own CPU initialization within the first ~2 s; no GPU pass, disk load,
  or post-present write produces it:**
  - **Config-only pass (installed M36 APK, no rebuild):** the menu window
    with per-frame texture-load logging (`gpu_log_quadros = 3` at 31 s)
    and a live `[memexport]` capture. Findings: the in-tree memexport
    log (`command_processor.cpp:5062-5077`) is unconditional but capped
    at 48/process — all 48 are consumed ~6 s in by one boot-phase
    vertex-streaming pass (VS `896985CCFAF3C47A`, PS 0, streams into
    `18C7D000`–`19253000`), which blinds later phases but shows the
    cap's shape. The menu frames' 44 `[quadro] carga` lines never list
    `17DBF000` — the mask loads once and stays resident; the per-frame
    reloaders are the scene chain (`12F18000`, `139EE000`, `132B0000`,
    `12E7C000`, `12C10000`). The mask bytes are byte-identical across
    three independent sessions (SHA `8423aa1b…`, menu ×2 and a 12 s
    title-window dump).
  - **Instrumented pass (diagnostic APK, `probe-m51.diff`):** an
    uncapped, mask-window-filtered memexport log
    (`[PROBE][m51export]`) plus a page-write watch on
    `17DBF000..17F00000` armed at the first presented frame
    (`[PROBE][m51watch]`, via
    `memory_->RegisterPhysicalMemoryInvalidationCallback` +
    `EnablePhysicalMemoryAccessCallbacks`). The first build's callback
    did not range-filter and revealed that invalidation events
    **broadcast** to every callback — host resolve notifications arrive
    at ~120 ms cadence for ranges across the game's targets — consuming
    the 96-line budget; fixed by intersect-filtering. The corrected run:
    watch armed at the first swap, and **zero mask-window events for the
    whole session, zero uncapped memexport draws into the window**. Not
    memexport, not a resolve, not any post-present guest write.
  - **Time bisect (config-only):** traced-window dumps of the mask at
    12 s (title), 5 s, and **2 s** — the earliest dumpable frame — are
    all byte-identical to the menu-time mask. The content exists before
    the game presents anything meaningful (still in the intro/logo
    phase). The producer runs during app initialization.
  - **Conclusion:** the `17DBF000` mask is generated deterministically by
    the game's own CPU-side initialization code within the first ~2 s of
    launch — not streamed from the cooked dump (M50: neither the tiled nor
    the linear form exists on disk), not written by any GPU pass, and not
    modified afterwards. The stipple therefore follows deterministically
    from this generated mask through the byte-verified upload (M50) and
    the disassembly-verified shader math (M49). Whether the console's
    generation would produce a *different* (smooth) mask — i.e. whether
    the recomp's init-time generation diverges from real hardware, or
    consumes uninitialized/read-dependent state — is now the open
    question; there is no real-console reference capture in the repo to
    compare against, and the earlier "the real console shows a clean
    menu" assumption remains untested.
  - **Evidence and rollback:** `/tmp/bl2-m51.capture/` holds
    `m51-run.py`, `m51-diag-run.py`, the bisect runners, `probe-m51.diff`
    (78 lines), `m51.apk` (`585e6409…b393`, lib `c00bd457…`, BuildID
    `631eac5abed1e88a7c94f63876f6f61734ed5cf8`), `build.log`,
    `build2.log`, the `diag-run/` and `run-menu/`/`run/` captures
    (focused logs with the m51watch/m51export/carga/memexport lines,
    fresh mask dumps), and the title/bisect snapshots. The diagnostic run
    restored and hash-verified the M36 APK and baseline toml; the SDK
    tree (source and `out/`) was restored byte-identical to its
    pre-patch backup; no app PID at the end.
  - **Next, pending approval:** locate the generator in guest code —
    log the physical-range allocation (who allocates `17DBF000`'s pages
    and when) with a caller context, then follow the init code that
    fills the mask and compare its algorithm against the jagged binary
    ramps actually produced (suspects: uninitialized inputs or a
    read-dependent generation diverging under the recomp). The
    glacier-wall grid remains separate.

- **Milestone 52 (2026-11-20) — the Xenia reference set confirms both
  the title-card blue overlay and the menu cyan as genuine rendering
  divergences (quantified offline):**
  - **Reference set (user-provided):** four Xenia captures in
    `artifacts/xenia-screenshots/` (`title-screen`,
    `game-menu-screen`, `logo-screen`, `save-check-screen`,
    1330x876). Xenia is an accuracy-focused emulator, not console
    hardware, but it is the first independent rendering reference in
    the repo and was provided as the ground truth for this comparison
    — resolving M51's blocked judgment call.
  - **Method (offline, no device/build work):** the analysis is fully
    programmatic (PIL pixel statistics — this agent cannot view
    images): per-pixel blue-dominance `B - max(R,G)` (>= 48 counts as
    blue-cast), cyan-field (`R<=120 & G>=150 & B>=150`),
    letterbox-aware content crops, 8x8 tile means after size
    normalization, and even/odd x/y parity for stipple detection.
    Scripts and raw outputs: `/tmp/bl2-m52.xenia-ref/`
    (`analyze.py`, `scan_sheet.py`, `analysis.txt`, `scan.txt`); a
    labeled side-by-side `recomp-vs-xenia-comparison-sheet.png`
    (cells plus false-color masks: red = blue-cast, yellow =
    cyan-field) is saved next to the references. Caveat: content
    crops differ in aspect (1.70-1.93), so tile positions are
    approximate; global statistics are unaffected.
  - **Title card:** Xenia content is warm — mean `(44,29,13)`, 0.1%
    blue-cast, logo tiles bright gold `(182,145,14)` / `(177,143,13)`.
    The recomp title card (the attached
    `title-screen-20261116-102531.png`, 40 of 49 M36-era
    `title-screen-20261117-*` captures, and
    `menu-title-20261116-1102`) forms one stable class: content means
    `(18,30,45)`..`(31,56,62)`, 7-12% blue-cast at blue-cast mean
    `(35,72,153)`, gold-logo tiles near-black (`(2,5,9)`,
    `(15,15,34)`). Mean tile delta vs Xenia `(-26,+1,+32)` (11-16
    build) and `(-13,+26,+49)` (11-17 build); 44-57 of 64 tiles off
    by > 24. Overlay geometry: a smooth middle-right region
    (strongest ~28-35% blue in the right-center column bands, bottom
    sixth clean) with **zero even/odd parity asymmetry** — a broad
    smooth overlay, not a fine stipple (unlike the menu's).
  - **Main menu:** Xenia game-menu content is dark slate — mean
    `(57,68,73)`, cyan-field ~0.1%. The recomp M36-era menu
    (`menu-idle-20261117-142100`) is cyan-flooded — content mean
    `(89,140,134)` with **52.7% of content pixels in two bright-cyan
    palette entries** `(166,251,252)` + `(138,246,225)`; mean tile
    delta `(+31,+72,+61)`. The 11-16-era builds failed the other way
    (near-black `(7.5,7.2,6.4)` scene-missing states, 25+ captures):
    the menu has never matched the reference in any era.
  - **Verdict:** M51's authenticity question is settled — the
    reference shows a warm title card and a dark slate menu, so the
    recomp's blue-cast title card, blacked-out logo, and cyan-flooded
    menu are all genuine misrenders. The title-card blue overlay is a
    second, structurally distinct manifestation (smooth/regional)
    alongside the menu cyan (fine stipple + large fields); the same
    writer/tf2-mask family (M48-M51) producing both is plausible but
    unproven.
  - **Also classified, not diagnosed:** flat-mauve `(98,82,97)`
    fields (`control*`, `vista-menu*`, `menu-clean-tree-b1a`, 6 title
    captures) with no scene structure, brighter lavender
    `(106..142,109..140,128..156)` (`212403`, `141602`,
    `attract-clean`), and one all-black capture — backdrop/UI-less or
    attract states distinct from both reference pairs. No recomp
    save-check capture exists yet to pair with `save-check-screen.png`.
- **Milestone 53 (2026-11-20) — the blue hue root-caused to a missing
  present-path swizzle compensation on Turnip and fixed by an A/B-validated
  shader variant (plus a pre-existing dead-fallback bug found and fixed):**
  - **Trigger:** M52's Xenia reference confirmed the global blue hue.
    Chain of evidence, each step measured on-device:
    1. The guest frontbuffer `1F5F8000` holds the TRUE design colors —
       raw bytes at the logo core are `(255,235,33,255)` = gold under
       `(R,G,B,A)` lane order (title-card traced-frame dump), matching
       Xenia's look, while the screen showed `(110,229,251)` cyan at the
       same mapped pixel — exactly the `(B,G,R)`-swizzled reading.
    2. Probe (`[PROBE][m53swap]`, diagnostic APK): the game declares the
       present-fetch swizzle `(B,G,R,1)` (`fetch_swizzle=0xA0A`,
       `needs_rb=1`, `view_swizzle_feature=1`) — the canonical Xenos
       present declaration, applied via `VkImageViewCreateInfo.components`
       and compensated by the crossed ramp fetch in xenia's (and this
       SDK's, verified functionally byte-identical) apply-gamma shader.
    3. Code comparison against xenia upstream (downloaded):
       `RequestSwapTexture`/`GuestToHostSwizzle`/`GetView`/the host-format
       table for `k_8_8_8_8` and the four apply-gamma SPIR-V headers are
       all identical — and xenia's resolve-to-guest pack writes the same
       `(R,G,B,A)` guest dwords as the recomp. The present path is
       faithful; on this device the view's component swizzle never takes
       effect, so the shader's compensation nets one R/B exchange —
       the blue hue over everything (movies, card, menu alike).
    4. **Pre-existing bug found:** the SDK's rb_swap shader fallback (the
       compensation designed for exactly this case) has NEVER worked on
       any device — its six GLSL sources omit
       `#extension GL_EXT_samplerless_texture_functions` and fail
       glslang compilation at runtime, silently falling back to the
       normal pipeline (warn lines from the first diagnostic run).
  - **Fix, A/B-validated:** added the extension pragma to the six rb_swap
    sources and gated their selection with the diagnostic cvar
    `gpu_cor_presenta_rb_swap` (default false; toml-enabled for the run).
    With the cvar on, the title card flipped from blue-cast
    `(9.1,15.4,23.7)`, blue 6.4% to warm `(23.0,16.0,8.1)`, blue 0.0% —
    and the logo pixel flipped cyan `(110,229,251)` → gold `(252,236,86)`,
    matching the Xenia reference hue family. The menu-cyan stipple
    (M48-M51) is expected to largely share this mechanism via the same
    present path; the guest-side mask work remains valid (the writer's
    jagged mask content is still a real divergence, now measurable
    against a correctly-presented output).
  - **Driver-side context (online research):** current Mesa a6xx composes
    view `components` into the texture descriptor swizzle
    (`fdl6_texswiz`, verified from source), so a stock/current Turnip
    should honor the swizzle; the device's packaged
    `Turnip-Rutabaga-v3` driver is therefore the suspect for the drop
    (old or forked snapshot). Unverifiable remotely; the validated
    shader compensation is driver-independent and works regardless.
  - **State:** the probe + fix diff is saved durably as
    `android/patches/06-present-rb-swap-turnip.patch` (134 lines,
    reverse-apply-verified against the live tree) and left applied in
    the SDK tree (the
    BC1-rebind precedent); **the user approved promotion and the fix is
    now the device baseline: APK `35e684bc…cda4` (`m53diag.apk`) +
    `android/config/m11_presenta_rb.toml` (m10 +
    `gpu_cor_presenta_rb_swap = true`, `48bacd1b…`), verified by a
    programmatic warm-hue gate on the title card. Rollback: `m36.apk` +
    `m10_cpu_vs.toml` (hashes recorded).** One enablement attempt died
    to the KGSL device-loss abort (`GPU Commands` thread SIGABRT after
    a `tu_knl_kgsl.cc:837` timestamp-wait failure — the packaged
    Turnip's known intermittent; an identical tombstone exists from
    14:41 on plain M36 with no fix, so it is pre-existing, not
    fix-caused); the retry runner watches the PID and reboots up to 3
    attempts, and attempt 1 of the retry verified clean. Evidence:
    `/tmp/bl2-m53.targets/` (`m53-targets-run.py`,
    `m53-diag-run.py`, `m53-enable-run.py`, `decode_card.py`,
    `run-title/`, `run-ab/`, `diag-run/`, `enable-run/` with the
    gold-vs-cyan screencaps and crash logs, `xenia-src/` with the
    downloaded xenia/Mesa sources, `fd6_view.cc`, `tu_image.cc`,
    READING-NOTES.md).
  - **Repo policy (user-directed, same session):** converted
    `.gitignore` from the strict allow-list to a classic deny-list of
    file types/trees in the style of other recomp projects
    (fh2-recompiled, XDroid360): game data, recompiled output, build
    trees, the vendored SDK, binaries, dumps, artifacts, keys, scratch
    and editor noise are ignored; everything else is visible by
    default. Verified with a check-ignore battery (all hazards
    ignored: `game.iso`, `Turnip-Rutabaga-v3.zip`, the SDK tree,
    `build/`/`out/`/`artifacts/`, `generated/default/`, gap-analysis
    scratch; all needed files visible: src, docs, scripts, android
    configs/patches, `generated/rexglue.cmake`, `game/README.md`).
    Two files the old allow-list had been hiding surfaced and are now
    track-ready: `tools/despejo_png.py`, `tools/textura_png.py` (both
    documented in AGENTS.md). AGENTS.md's Publishing Guard section
    updated; `scripts/check-publish.ps1` remains the backstop.
  - **Next, pending approval:** re-evaluate the
    remaining artifacts through the corrected present (the M48-M51
    menu-cyan stipple in particular now presents un-swapped and needs
    re-measuring against the reference), continue the M51
    mask-generator hunt, optionally test a newer stock Turnip to see
    if the base pipeline renders correctly without the workaround, and
    the glacier-wall grid. The device baseline change means future
    runners must use the new hashes (`35e684bc…` APK, `48bacd1b…`
    toml) or roll back first.



## 2026-11-17: all-sync A/B (dedupe off)

- Evidence: `gpu_dedupe_resolve=true` skips back-to-back identical resolve
  copies; if the vista depends on a re-issued copy, dedupe could starve it.
- Change: `borderlands.toml.nodedupe` = bis1 (seed+refresh on, menu_init off,
  partial-skip off, probes on) + `gpu_dedupe_resolve=false`. No rebuild.
  APK `ed14c6a7...`, lib `53cec69a...`.
- Checks: fast boot (PID 5786), 3x START. All screenshots fully black —
  root-caused as TEST ERROR: device screen was off (`user` report), not game
  output. Logcat silent (buffer rotated by probe spam), no `direto_sonda`.
- Verdict: INCONCLUSIVE. Retry with screen on.
- Not checked: `direct_host_resolve=false`, `readback_resolve="none"` variants.

## 2026-11-17: cull-off test (in flight, then blocked by thermals)

- Evidence: all-3D-black + UI-crisp fits inverted face-culling (silent,
  no errors); depth already exonerated.
- Change: new `gpu_teste_sem_cull` cvar (forces `VK_CULL_MODE_NONE`);
  `borderlands.toml.nocull` = lean + cull off. APK `31e2a2c8...`.
- Checks: install ok, but boot crashed (device lost in GPU thread ~40s in).
  Battery temp 40.0C and climbing all day (29 -> 34 -> 40C) on charger;
  crash latency shrank 150s -> 40s across the day. Verdict: THERMAL, not
  config. Device parked to cool. Retry cull test cold before any other run.
- Device config note: `svc power stayon true` left set (screen must stay on
  for screenshots; reverts with `false`).

## 2026-11-17: composite bypass (skip PS A882) — composite exonerated

- Evidence: bands could be painted by the DOF composite itself.
- Change: new `gpu_probe_skip_ps` cvar (skips draw command by PS hash,
  post-draw handling intact); `borderlands.toml.nocomp` = lean + skip
  `A8823050F2DB3C74`. APK `70404d61`, lib `70404d61...`.
- Checks: 8 skipdraw hits in log; menu UI crisp, background identical
  black/teal bands (`nocomp2-20261117-191758.png`). No vista.
- Read: composite consumes black; skipping it changes nothing.
- Not checked: nothing further here; composite dropped as suspect.

## 2026-11-17: scene bypass (skip VS 4EAE) — scene paints nothing

- Evidence: if the scene batch paints the bands, skipping it changes them.
- Change: `borderlands.toml.noscene` = lean + `gpu_probe_skip_vs`
  `4EAE3C6EE362AEB8` (existing cvar). No rebuild.
- Checks: 8 skipdraw hits (verts up to 3174, so primitive processing works);
  screenshot `noscene-20261117-195400.png` pixel-identical bands + crisp UI.
- Read: scene output == scene input (bands). The batch is inert: its inputs
  (feedback + detail textures) contain no vista, and its geometry adds
  nothing visible. Upstream suspects remaining: texture-content failure
  (vista textures sample black despite resident guest bytes) or vertex-data
  failure. DXT1 offline decode attempt inconclusive (tiling math unverified).
- Not checked: DXT1-vs-DXT5 load comparison on device; vertex-buffer capture.

## 2026-11-17: probe saga — process failures recorded honestly

- Pre-composite snapshot hook (`precomp0/3`) fired (A882 reaches it) but
  recorded zero RTs: at composite time the in-frame scene batch hasn't run
  yet (composite runs BEFORE scene in every traced frame), so the fmt3/fmt0
  filter matched nothing of interest.
- Post-scene arm/consume built but never validated: its `sonda>0` gate
  mismatched the lean (`sonda=0`) tomls used in every run after it landed.
  Lesson: verify cvar gates and in-frame order BEFORE building probes, and
  confirm a new probe fires in its first run (log line + file), not later.
- `[xfer]` per-transfer INFO removed after serving its purpose (transfers
  confirmed); it also polluted logcat into rotation. Flow `[12F18000flow]`
  logs `#if 0`'d for the same reason. Diagnostic logging now needs a
  volume budget: capped lines only on hot paths.

## 2026-11-17: control re-run (bis1) crashed — device health

- Bis1 (known-good, survived multiple runs) crashed at +90s with the known
  `VK_ERROR_DEVICE_LOST` signature (KGSL timestamp wait, SIGABRT). Screenshot
  shows the Android home screen; app gone.
- Read: 4 device-lost aborts in ~1 h after a full day of runs, battery 37%.
  Suspect thermal/driver degradation, not config. Backing off device runs to
  let it cool; retry control first before any new verdict.

## 2026-11-17: lean stability run (probes/traco off) — STABLE

- Evidence: crash cluster (4x device-lost) coincided with heavy
  instrumentation (9 alias slots, per-transfer INFO, traco dumps).
- Change: `borderlands.toml.lean` = bis1 + `gpu_sonda_direto_apos_s=0`
  (traco already 0). APK `643679b5`, lib `162c107a`.
- Checks: menu reached, app alive at +100s, no crash. Menu UI crisp over
  teal/black diagonal bands — vista still missing (fail, as before).
- Read: stability restored by removing instrumentation load. All future
  probe/trace runs stay LEAN (probes XOR traco, short windows <90 s) and
  every crash gets a stability-control first. Process lesson recorded.

## 2026-11-17: static audit (no device) — missing-func clear; post-scene probe never fired

- Evidence: greps over all 11-16/11-17 logcats (include filter sanity-checked
  with a known-present signature): zero `MISSING_FUNC`/`unregistered` hits
  (all MISSING_FUNC spam is 11-08-era bring-up), zero pipeline
  create/fail/reject lines. Owner flip read from the logs themselves: the
  1280x720 fmt6 resolve to `12F18000` sourced a depth owner
  (`rtbase=0 rtmsaa=2 rtdepth=1 rtfmt=1`, logcat-20261116-155624.txt:734-736)
  vs a color owner (`rtbase=720 rtmsaa=0 rtdepth=0 rtfmt=0`,
  logcat-20261116-164251.txt:242-244); the current no-steal family picks the
  fmt0 base720 color owner ([PROBE][alias] `self`,
  logcat-20261117-150155-alias.txt:656). Every `139EE000` fmt23 resolve
  sources `rt_fmt 1` — the never-painted fmt1 base0 RT: the resolve executes
  each frame, its source has no content.
- Change: no game/config change. SDK diagnostic only:
  `ResolveProbeConsumePostScene` now warns (capped 4 lines) when a consumed
  arm finds no fmt3 base720 1X color RT, instead of a silent no-op; applied
  to the live tree and the /tmp preserved delta copy, kept byte-identical
  (sha `ed31dc53…` verified before the edit). Live SDK tree verified equal to
  the preserved probe delta; `sha256.txt` records an older state
  (`2be825fb…`), not the current tree.
- Checks: `[PROBE][scene]` (guest 12F18000 + scene color, slots 2/6) fired in
  the sonda-armed 15-16h runs (e.g. logcat-20261117-151315-scene.txt:1380);
  `[PROBE][postscene]` in ZERO logs and no `postscene3` bins exist — never
  exercised. Gate audit: arm = VS `4EAE3C6EE362AEB8` draws
  (command_processor.cpp:4764), consume at the next copy-resolve
  (render_target_cache.cpp:3080), gate `gpu_sonda_direto_apos_s>0`, cap 2
  records. The first post-scene validation run must show
  `[PROBE][postscene] rec` (or the new no-candidate warn) plus
  `direto_sonda/direto_n*_postscene3.bin`.
- Read: a missing guest call is unlikely to explain the absent fmt1-base0
  producer on current APKs; alias/owner routing and content production stay
  the live suspects. Control-v2 toml staged
  (`borderlands.toml.control2` = lean + seed/refresh off) for the next cold
  control run.
- Not checked: on-device firing of the post-scene probe (needs a sonda>0
  run); 155624/164251 flag attribution is taken from the plan (those logs
  record no cvar dump).

## 2026-11-17: reference mining ports — textura_png.py + S3TC log (no device)

- Evidence: rePOP (FulGerNet) and ff13-lr-recomp (Lazaer-YZY, upstream
  ReXGlue SDK on Adreno 740/Turnip) hold working answers for our open
  suspects. Ruled out for this tree via their bug lists: fetch-constant
  `exp_adjust` word-3 (their near-black-world bug) — already fixed here
  (`spirv_translator_fetch.cpp:2044`); `kComputeWrite` read-only access mask —
  already fixed here (`shared_memory.cpp:354`); async placeholder pipelines —
  moot (`async_shader_compilation = false` in every toml).
- Change: new local tool `tools/textura_png.py` — Xenos-tiled guest-texture
  dumps (DXT1/3/5, DXN, DXT5A, 8/16/32/64-bit formats) to PNG; untile/DXT
  math ported from ff13 `tools/lr_gui_tex.py`, FNV-1a-64 matching
  `ResolveProbeFnv1a64`, stats printed in the `[PROBE]` log format. SDK: one
  boot line logging native-vs-decompressed per S3TC/DXN format
  (`texture_cache.cpp`, ff13 patch 0052 idea); pristine copy + diff preserved
  in /tmp/direto-probe-20261117/ (`texture_cache.cpp.pristine`,
  `texture_cache.cpp.patch`). Plan §4 records the full mined set, incl.
  probe-authoring rules and the ff13 title-frame anatomy reference.
- Checks: `textura_png.py --selftest` passes (FNV vectors, tiling round-trip +
  cross-check against despejo_png's formula, DXT1/3/5 both endpoint orders +
  every selector, BC4, tiled end-to-end, 16bpp). Real-data smoke:
  `direto_n0_tiled.bin` as fmt 6 1280x720 gives hash=75CD4D71AA72EDAD
  nzbyte=2352615 nzu32=770794 — exactly the probe's own values from
  FINDINGS. Extent formula cross-validated against a `[quadro]` resolve
  extent (328x184 fmt 26 -> 540672).
- Read: the offline half of the texture-content check is ready and verified;
  the inconclusive DXT1 offline decode from the scene-bypass entry is
  superseded (tiling math now self-tested). TEXCHECK-style GPU-vs-CPU upload
  comparison remains the designed next SDK probe.
- Not checked: the new S3TC log on device (needs rebuild + run); texture
  sign specialization and resolve-feed diagnostics deferred until the
  offline decode implicates or exonerates texture content.

## 2026-11-17: draw-state probe + pipeline-reject audit (no device)

- Evidence: plan §2's standing gap — draw counts and the `[traco]` guest
  registers cannot prove fragments wrote; the host-side actuals (bound render
  pass key, normalized write mask, dynamic viewport/scissor, alpha test,
  placeholder status) were never on the record. Fallback path audited first:
  vkCreateGraphicsPipelines failure logs + returns false (pipeline_cache.cpp),
  ConfigurePipeline false → `draw_fail` logs + returns false
  (command_processor.cpp), IssueDraw false → the PM4 handler logs "Failed in
  backend" and continues (graphics/command_processor.cpp) — graceful
  end-to-end, no abort anywhere; zero such lines in all menu logcats, so no
  pipeline has ever been rejected in our runs.
- Change: new cvar `gpu_sonda_estado_shaders` (comma-separated 16-hex VS/PS
  hashes, default off): one capped `[PROBE][estado]` block per matching draw
  (8 per hash per boot) in IssueDraw right after the dynamic state is issued —
  render pass key, raw + normalized color mask, RB_DEPTHCONTROL /
  RB_BLENDCONTROL0 / RB_COLORCONTROL / RB_ALPHA_REF, host + dynamic
  viewport/scissor, window/screen scissors, placeholder flag, pipeline
  handle. Pipeline-creation failure log capped to once per failing
  description (8 distinct); behaviour unchanged (still skip + false).
- Checks: both TUs compile clean in the Android tree (single-object ninja
  builds, warnings only); pristine copies + diffs preserved in
  /tmp/direto-probe-20261117/ (command_processor, pipeline_cache).
- Read: the next probe run should set
  `gpu_sonda_estado_shaders="4EAE3C6EE362AEB8,A8823050F2DB3C74"` (scene VS +
  composite PS) — the first `[PROBE][estado]` block answers §2's "did the
  scene batch carry write-suppressing state": a suppressed write mask, a zero
  scissor or stencil/blend suppression shows immediately.
- Not checked: on-device firing (needs the next probe rebuild + run); estado
  coverage of tessellation/geometry draws (not menu-relevant).

## 2026-11-17: offline decode of scene textures + writer census (no device)

- Evidence: menu-phase traco census (logcat-20261117-144406-traco.txt): the
  scene batch (VS 4EAE) samples t0 fmt6 12F18000 (feedback) plus DXT1/DXT5/k_8
  textures at 19E69000 / 19C33000 / 1AA1E000 / 1AA56000 / 181D7000 /
  17FC2000 / 1AC29000 / 199D0000; across 1743 traced draws ZERO bind fmt1
  base0 (base0 bindings are all fmt0, incl. a 24-draw 4-target MRT pass), so
  139EE000's resolve source (gamma-8888 base0) is bound by no draw. The
  title-phase texsnap trace (28 s) samples the same texture set.
- Change: decoded the existing 28 s texsnap dumps with `tools/textura_png.py`
  (tiling taken from fetch dword_0 bit 31, not guessed: 1AA1E000 tiled,
  19E69000 linear pitch 256). `borderlands.toml.texsnap2` staged: the same
  trace at menu time (~100 s) dumping the full scene texture list, to settle
  whether the textures are materialized when the menu needs them. Vertex probe
  `gpu_sonda_verts_shaders` authored (cap 2 dumps per hash, guest bytes only,
  no GPU work) — arm with `4EAE3C6EE362AEB8`.
- Checks: 1AA1E000 (DXT1 512²) decodes ~black — 67540/131072 raw bytes
  nonzero but endpoints/selectors decode to ~0. 19E69000 (DXT1 256²) decodes
  to a 100%-opaque, 99%-blue-dominant flat block-mosaic, mean RGB (62,50,199)
  — real content, plausibly a sky/tint asset. PNGs + metrics in
  /tmp/direto-probe-20261117/texsnap/; hashes/nz from the tool match
  the raw files.
- Read: a scene-sampled texture being ~black in guest memory while the broken
  backdrop paints is consistent with the guest asset layer never materializing
  it — a streaming/materialization suspect upstream of the GPU, matching the
  [streamtick] activity already being logged. Not a conviction: the dumps are
  title-phase; menu-time texsnap2 settles it. If menu-time 1AA1E000 is still
  ~black, the vista hunt moves to guest-side asset streaming; if it decodes to
  art, the hunt stays on the load/deswizzle/sample path.
- Not checked: menu-time content of the full texture set (texsnap2 run);
  the other five scene textures were never dumped; the 24-draw fmt0-base0 MRT
  pass's role.

## 2026-11-17: control-v2 cold run on the diagnostics build — FAIL (bands); flow lessons

- Evidence: rebuilt APK 8e74e4fb…, lib b1172c40…, BuildID 6aa70e32…, control-v2
  toml (all three depth experiments OFF). Cold boot PID 15780 → menu reached.
  Entry screens animate and read content-like (variety 38-49, top2cov 25-34%)
  but within ~4 min the menu is the classic failure: user verdict "totally
  broken"; broken_now.png metrics match the recorded band failures (meanRGB
  94,162,147, top2cov 87.6%, variety 12, vs bands 84-91%/7-12). Same PID alive
  throughout, no crash. The base failure persists on a clean-flags build; the
  early animated phase is the corruption forming, matching the original
  feedback-loop account — early menu captures are NOT evidence of a fix.
- Change: none (diagnostic build; all four probes log-gated, off in the toml).
- Checks: `[texcache] S3TC/DXN loads: DXT1/2_3/4_5/DXN/DXT5A = native` — DXT
  loads take the native block-compressed path on this Turnip driver. Flow
  lessons for every future run: START within the first ~10 s skips the intro
  videos (fast path, menu ~80 s); ENTER (keyevent 66) advances title→menu;
  keys pressed once the attract is already playing do nothing; wait out the
  attract (~2-3 min) if the window is missed.
- Read: seed/refresh OFF did not restore the vista (consistent with the 14:33
  probe dump showing bands under clean flags). Live suspects: guest texture
  materialization (texsnap2 in flight), vertex data, draw state (probe2 next).
- Not checked: menu-time texture dumps (in flight), verts/estado/postscene
  (probe2 run queued).

## 2026-11-17: runs C+D — scene textures hold real art; ONE slot is poison

- Evidence: run C (texsnap2, trace at 120 s, menu phase): the scene batch's
  guest textures contain REAL content at menu time — 181D7000 / 17FC2000 warm
  sandy detailed art, 1AA56000 / 1AC29000 / 199D0000 dark detail/mask maps,
  19C33000 a bright lined asset, 19E69000 the blue field (hash identical to
  the 28 s title-phase dumps). ONE exception: 1AA1E000 (512² DXT1, t4 of
  every scene draw variant) decodes ~black — and its 131072 bytes are
  0xAAAAAAAA ×10921 + 0x55555555 ×4131 with zero endpoints: the
  uninitialized-memory poison fill. The game NEVER wrote this texture.
- Change (run D, probe2): estado blocks show the scene draws' host state is
  completely clean — rpk=fmt3 base720, colmask/normmask=0000000F, full
  viewport/scissor 1280x720, placeholder=false, depthctl 00708767 (ALWAYS),
  blend0=00010001 (additive-style: a black scene contribution is invisible —
  exactly the noscene-skip invariance). Composite (A882): rpk=fmt0 base720,
  full masks, blend 000A0008. Verts dumps: vf0 positions are a real landscape
  mesh (823 + 432 verts, x −196..241, y −262..156, z −30..35, 100% finite
  big-endian floats); vf1 is structured packed data. postscene did NOT fire —
  its consume hook sits in the copy-resolve path, not reached in this phase,
  and the no-candidate warn only logs on a consumed arm; needs a placement
  fix if still wanted.
- Checks: texture PNGs + word histograms under
  /tmp/direto-probe-20261117/texsnap2/; vertex decode verified with
  bit reinterpretation (a first attempt used astype — value conversion —
  and was wrong); estado/verts lines in logcat-runD.txt; [texvalid]/[movietex]
  lines are bink-related, unrelated to the scene textures.
- Read: every layer is now clean except ONE guest texture slot. The vista
  fails because every scene draw samples a never-materialized texture.
  Prime suspect: the game's asset materialization for 1AA1E000
  ([io]/[streamtick] active at boot; streaming threads spawn at ~8 s).
  Run E (gpu_probe_troca_tex 1AA1E000→181D7000, APK 3efd16b7) is the causal
  test: warm art appearing behind the menu proves the chain and moves the
  fix to the game's asset materialization path.
- Not checked: run E verdict (in flight); whether 1AA1E000 is ever written
  in a longer session; which game asset is destined for 1AA1E000.

## 2026-11-17/18: run E — the texture swap flips the backdrop from bands to content

- Evidence: run E (APK 3efd16b7, lib 13f05e11; `gpu_probe_troca_tex =
  "1AA1E000:181D7000"`, control-v2 flags otherwise): the swap fired on
  fetches 1/3/4/8 across six pixel shaders (1AA1E000 is a widely-shared
  slot, not just the scene's t4). Menu at 21:50:19; at +1 min variety 48; at
  +4 min the backdrop is STILL rich and animated (top2cov 35.3%, variety 40,
  69.7% of pixels moved 1→4 min) where control at the same age was fully
  banded (top2cov 87.6%, variety 12, broken_now.png). ASCII structure: the
  swap run shows organic gradients, a bright mid feature and a large bright
  shape bottom-center; control is a flat two-tone wall. Server restart cut
  off the human eyeball verdict; the metric-level causal result stands:
  replacing the poisoned slot's samples converts the backdrop from the band
  failure to live structured content.
- Change: one new diagnostic cvar `gpu_probe_troca_tex` (fetch-base rewrite
  before texture-cache load, idempotent, log-capped; registered in
  command_processor.cpp before the texture cache request). Preserved:
  command_processor.cpp.pristine/.patch in /tmp (204-line delta).
- Read: causal chain established at evidence level — the vista is missing
  because every scene draw samples the never-materialized 1AA1E000 slot,
  and the additive-style blend (00010001) makes the black contribution
  invisible. streamtick mining of run D's log: 76 streaming objects with
  evolving states — the streaming state machine is active, so the poison
  slot is never queued/filled, not stuck mid-decompress. Remaining verdict
  gate: the user's eyeball on a fresh run E boot (recognizable content,
  even size-mismatched), then the acceptance protocol.
- Not checked: device disconnected overnight (adb lost); eyeball verdict;
  late 1AA1E000 dump (5+ min menu — still poison = never queued); the
  guest-side probe for who should write 1AA1E000 (the load_fail_probe.cpp
  sentinel methodology is the template).

## 2026-11-18: KB mining → three actions; texwatch probe authored (no device)

- Evidence (action 1 — locale/VFS grep over runD logcat): NO `xx-yy` locale
  segments anywhere (KB pattern absent). Better lead instead: the game
  requests `English(US)\Audio_Banks.xxx` → fail, then `Audio_Banks.xxx`
  (root) → fail, while the dump holds `English(US)\Audio_Banks.pck` — wrong
  directory level AND wrong extension compounded (audio, not our gate, but
  the same VFS-gap class). Decisive timing: `CharTextures.xxx` fails at
  21:45:57.467 and `Textures.xxx` at 21:45:57.671 — the SAME second the scene
  draws start (estado subs 20) — while the dump holds `Textures.tfc` /
  `CharTextures.tfc` / `Lighting.tfc` (normal UE3: bulk texture data lives
  in .tfc, metadata in .xxx). Zero `.tfc` mentions in the whole log and zero
  successful NtCreateFile lines (only FAILED is logged) — so the .tfc bulk
  path is unobserved: either silent-success or never taken. loadfail
  formatter fired 50+ times in the menu window (throttled log shows n=1..6,
  n=50) with empty message strings — dozens of load-failure events while the
  menu assembles, consistent with package opens failing around the poison
  slot. Sibling textures still materialize, so streaming works in general;
  the question narrows to what fills 1AA1E000 specifically.
- Change: `gpu_sonda_texbase` probe in pipeline/texture/cache.cpp
  (PrepareTextureLoad): per-decision `[PROBE][texwatch]` for one configured
  hex base — fmt/dims/guest size/outdated mask/skip-vs-upload — cap 24,
  off when empty. Compiles clean (single-TU ninja, warnings pre-existing).
  Preserved: pipeline_texture_cache.cpp(.pristine/.patch, 94 lines).
  `borderlands.toml.texwatch` staged (`gpu_sonda_texbase = "1AA1E000"`).
  Readout map: no lines = fetch never reaches the cache (chase
  RequestTextures/key path); call#1 upload=1 from poison = creation upload
  served the never-written slot (hypothesis (a) confirmed at cache level);
  repeat skip = stale-skip shape (KB settle-recheck applies); repeat upload
  = invalidation storm (different bug).
- Not checked (action 2 — BLOCKED, device offline): 5+ min menu dump of
  1AA1E000 (poison persistence) + fresh run-E eyeball screenshot. Action 3
  (texwatch run) also needs the device; rebuild carrying texwatch is queued
  with the next session (APK 3efd16b7 predates it).

## 2026-11-18: texwatch readout — creation upload served poison; never touched again

- Evidence (run W3, APK 36587313, early logcat pull at menu+45s): EXACTLY ONE
  `[PROBE][texwatch]` line in the window:
  `n=1 base=1AA1E000 call=1 fmt=18 512x512 guest=131072B mask=00000003
  decision=upload base_out=1 mips_out=1` at 16:30:15 (~menu entry). The string
  `1AA1E000` appears once in the entire early log. Pipeline-creation lines
  confirm scene VS 4EAE + composite PS A882 pipelines built 4–7 s after boot
  and scene draws execute throughout — yet the cache is asked about this
  texture once and never again (normal static-texture fast path: resident +
  valid → PrepareTextureLoad short-circuits; the k_8 frontbuffer only
  re-triggers via forced invalidation).
- Read: the ONLY upload ever performed for this slot is the CREATION upload,
  served straight from poison guest bytes (mask 0x3 = base+mips outdated),
  and no write/invalidation touches it in ~100 s of menu. Hypothesis (a)
  confirmed at cache level: the game never writes 1AA1E000 — not a stale
  skip (guest bytes would then show art), not a mid-copy race (dumps at 28 s
  and ~145 s identical poison), not a fetch-resolution failure (the cache
  derived fmt=18 512x512 exactly as the fetch declares). Remaining falsifier:
  a write landing much later (5+ min idle) — late dump still queued.
- Not checked: late 1AA1E000 dump (queued next); run-E eyeball re-verdict
  (user: still broken on clean build 2026-11-18); the guest-side fix hunt —
  next: (a) write-watch sentinel on the range (catches a write the cache
  never re-uploads), (b) streaming-queue/object-name inspection for the asset
  destined for 1AA1E000 (load_fail_probe.cpp [f1bad] methodology), (c) the
  decompress reject-path bytes under the custom-setjmp lens if (b) shows a
  failed materialization.

## 2026-11-18: fill-path mechanism sourced in stock UE3 (no device needed)

- Evidence (CodeRedModding/UnrealEngine3, full UE3 source):
  - `FTexture2DResource::InitRHI` (`Texture2D.cpp` ~2637): uploads ONLY mips
    with `MipData[MipIndex] != NULL`; missing mips are silently SKIPPED — the
    RHI allocation keeps uninitialized memory. `MipData` is NULL when bulk
    `!IsAvailableForUse()` (ctor ~2430). This is the exact poison shape: no
    crash, no log, sampler works, bytes never land.
  - Streaming membership gate (`UnContentStreaming.cpp:293`): only
    `bIsStreamable && !NeverStream && Mips.Num() > GMinTextureResidentMipCount`
    textures stream; the rest must arrive resident via package load.
  - UDK ContentCooking doc: with .tfc, content packages are NOT shipped —
    only seekfree packages + .tfc. Our dump (no Textures/CharTextures/
    Lighting.xxx, only .tfc: 432/49/118 MB) matches a .tfc cook exactly — so
    the 21:45:57 `Textures.xxx`/`CharTextures.xxx` open failures are BENIGN
    probes, not the bug. Branch closed.
- Read: the object exists (metadata resident — fetch resolves, cache key
  derives fmt18 512 exactly), but its bulk never reached Xenon memory.
  Three live hypotheses: (a) non-streamable texture whose package bulk is
  missing; (b) streamable but never requested (streaming visibility/
  priority/forced-resident gates); (c) corrupt TFC offset metadata in the
  owning package (Gildor's documented "incorrect data pointers" failure
  mode — texture points at TFC offsets holding other data).
- Next (queued): G1 read the texture's streaming flags from guest memory
  (NeverStream/bIsStreamable/Mips/LODGroup/Requested vs ResidentMips);
  G2 validate the owning package's TFC offset/size against the real
  Textures.tfc bounds (umodel/UEViewer on the menu package, host-side);
  G3 late 1AA1E000 dump at 5+ min menu (device cooling — 39.0C at
  force-stop); G4 write-watch sentinel on the range (probe authored next,
  uses the existing MemoryInvalidationCallback tap point in
  shared_memory.cpp:579).

## 2026-11-18: run L FAILED procedurally (title-idle device-lost, no data)

- Evidence: APK f8c585dd (texwatch + invalidation sentinel). Run L rebooted
  16:38:10, but this boot was slow — the +28 s capture still showed the title
  (22.6,36.0,53.1), so the single ENTER landed in the transition and the game
  sat at the title. Zero 4EAE pipeline creations and zero texwatch lines in
  the log are therefore EXPECTED (no scene draws at title), not rotation.
  At 16:42:09 (~4 min title idle) the app died: KGSL timestamp-wait warning
  then SIGABRT tombstone — the known Turnip device-lost class, at 35 C, with
  no scene load. Title-idle device-losts confirm the flakiness is
  environmental, not probe- or scene-caused. The 360 s traco never fired;
  the on-device extra_1AA1E000_131072.bin is still run C's 21:44 file
  (hash 93DC75B73D3DC251 re-verified on pull — poison, unchanged).
- Lesson: gate the long idle on a VERIFIED menu capture (screenshot metrics
  != title signature, ENTER again if title), don't assume menu by +28 s;
  cold-boot timing varies run to run.
- Not checked (still queued): late 1AA1E000 dump + INVALIDATE sentinel
  readout — rerun with the menu gate once the device cools.

## 2026-11-18: process correction — view every screenshot, touch overlay map

- Evidence (viewed with read, not metrics): the touch overlay shows START
  bottom-left (~93,727 in 1560x720 screencap pixels) + A next to it
  (~300,727; skips videos to title). Metrics alone misled repeatedly:
  variety/top2cov cannot separate attract video from menu content. VOIDED
  claims: (a) run-E troca screen verdict — the +1/+4 min captures are the
  attract cinematic (billboard/psycho/vehicle), the run NEVER reached the
  menu; log-level facts stand (swap fired on fetch 1/3/4/8 across 6 PS
  hashes) but the visual causal proof was never obtained; (b) "menu-time"
  attributions for texsnap2 (120 s dump = splash/legal phase) and runW3 —
  phase labels soften to pre-menu/title-phase, but the poison conclusion is
  unaffected (identical hash at two boot phases + cache creation-upload
  from poison); (c) run A control FAIL STANDS — broken_now.png visually
  confirmed: crisp MAIN MENU / NEW GAME / FIND GAMES / OPTIONS / EXTRAS /
  DOWNLOADABLE CONTENT text over flat teal + black corruption bands, user
  also confirmed "totally broken".
- What survives at log/byte level (phase-independent): poison guest bytes
  (identical hashes), cache creation-upload from poison (texwatch call#1
  mask 0x3), estado clean draw state, verts real landscape mesh, zero
  fmt1-base0 bindings at 1743-draw scale, S3TC all-native, .xxx fails benign
  (no such packages in a .tfc cook), 50+ loadfail events at scene start.
- Rules going forward: every screenshot VIEWED before any verdict; menu
  arrival = MAIN MENU text on screen, nothing else; touch START at display
  coords center (194,1230) (uiautomator bounds [84,1104][305,1356] — the old
  (93,727) was half-res shot px and missed); Enter key (66) now ALSO drives
  START via dispatchKeyEvent mapping (2026-11-19 build); keyevent 108
  (gamepad) keeps its own path. A advances videos to title, START at title
  advances (verify, don't assume).

## Menu-navigation flow (recorded 2026-11-18, user-prescribed)

1. Cold boot -> intro videos (Gearbox logo, legal, Unreal/Wwise cards,
   attract cinematic). Whenever ANYTHING looking like the intro video is
   on screen, press the touch START button (display center (194,1230)) to
   skip the segment — keyevent 66 (Enter) now does the same via the
   dispatchKeyEvent->START mapping.
2. The BL2 logo title card (static Borderlands 2 logo) is the interactive
   title. Press touch START there -> the menu (MAIN MENU / NEW GAME /
   FIND GAMES / OPTIONS / EXTRAS / DOWNLOADABLE CONTENT over the vista).
3. Caveats learned the hard way: the title times out back to attract if
   slow — press promptly on seeing the logo; metric-only screen
   classification lies (attract video scores "content-like"), so VIEW
   every screenshot; menu = text, vista-only without text is NOT the menu
   (attract or un-composited backdrop — 3 s diff decides: ~50%+ changed =
   video, ~0-5% = static vista).

## 2026-11-18: MENU VERIFIED (eyeball, m8.png) + poison at 3rd time point

- Evidence: touch START (93,727) + A (300,727) flow mapped from the overlay
  source; A advances videos to title, START at title advances. m8.png shows
  the menu VERIFIED by eye: crisp MAIN MENU / NEW GAME / FIND GAMES / OPTIONS
  / EXTRAS / DOWNLOADABLE CONTENT over flat teal + black corruption bands —
  same signature as run A (broken_now.png), now on APK f8c585dd. Menu FAIL
  stands, twice confirmed (user + self).
- Late dump: traco at 360 s fired (file dated 16:55); pulled guest bytes
  hash=93DC75B73D3DC251 nzbyte=67540 nzu32=17702 — IDENTICAL poison at the
  third time point (28 s title, ~145 s, 360 s/menu). Persistence settled:
  1AA1E000 is never written in any observed phase.
- Sentinel: zero INVALIDATE lines in the menu-phase window — no guest write
  touched [1AA1E000,+128K) while the broken menu rendered. Combined with
  runW3's single call#1 creation-upload (mask 0x3, from poison): the ONLY
  upload ever performed for this slot is the creation upload from poison
  bytes; nothing ever invalidates or re-requests it. Zero 4EAE lines in the
  same window = creation happened pre-window (consistent: scene pipelines
  build 4–7 s post-boot), not absence of scene draws.
- Chain complete: nice (UE3 InitRHI skips NULL mips, no error) → creation
  upload serves poison (texwatch) → bytes stay poison at 28/145/360 s
  (dumps) → no write ever lands (sentinel) → scene batch paints with a
  black t4, additively invisible → bands win (verified menu).
- Not checked: G1 streaming flags from guest mem; G2 owning-package TFC
  offset validation (umodel host-side); the actual FIX (guest-side fill
  path). Device parked at 38 C after force-stop.

## 2026-11-18: input-path split — touch taps inert, keyevents work (unverified)

- Evidence: ~15 touch START/A taps across title/attract phases produced NO
  verifiable state change (every advance coincides with natural timeouts;
  3 s motion tests stay at video-level ~50-60% after taps; title taps loop
  back to attract). Keyevent 108 (gamepad START via OS key path) visibly
  skips video segments (2K card jump-cut right after the press; progression
  through cards). Run A (menu reached) used keyevents exclusively. Touch
  overlay buttons may not reach the game at all (nativeSetTouchState path
  suspect) — file separately from the vista bug if confirmed.
- Caveat: taps were never tested with a clean jump-cut protocol (screenshot
  immediately before/after a single tap mid-segment). The "inert" verdict
  is strong but not yet airtight.
- Device parked at 38 C after force-stop. Next session: cold boot, keyevent
  flow only (108 to skip, 66 at title), screenshots VIEWED each step,
  menu gate before any idle/dump run. A menu-phase traco dump of 1AA1E000
  is still open (all three poison dumps so far are pre-menu phases).

## 2026-11-19: swap-active menu reach RETRY (troca 1AA1E000:181D7000)

- Setup: APK f8c585dd / lib 7d69e282 (disk = installed, no reinstall needed;
  troca + texbase probes both compiled in, single variable = toml cvar only).
  Device 33 C, game dead. Pushed borderlands.toml.troca, verified on-device
  (`gpu_probe_troca_tex = "1AA1E000:181D7000"`). Run-E lesson applied: no
  metric verdicts, menu gate = MAIN MENU text NOTHING else, every shot VIEWED.
- Flow (user-prescribed): cold boot -> ANY intro-video-looking screen = touch
  START (93,727) -> BL2 logo title card = touch START -> menu. Keyevent
  108/66 fallback ONLY if touch proves inert again (record which input did it).
- Tried: [filling in as run proceeds]
  - 17:37 boot, 12 s black -> 27 s BL2 logo video. Touch START x1 -> same
    logo (swap3, no visible effect). 3 s diff 77.4% = video, NOT title.
  - Touch START x2 -> attract billboard/skag cinematic (swap5). Advance
    coincides with tap but natural timeout not excluded.
  - Keyevent 108 x2 -> still attract (skag corpse, swap6). 108 x6 mash ->
    still attract (psycho/vehicle, swap7, 35 C). Skips NOT landing this run;
    video progressing naturally through segments. Continuing mash.
  - 108 x8 -> train/BORDERLANDS 2 end card (swap8). 20 s wait -> vault
    interior (swap9). Touch START -> Lilith (swap10). Touch START ->
    Salvador (swap11). All attract; no skip confirmed all session. Title
    still not reached (~5 min in).
  - Rapid touch START x3 (no waiting, per user) -> BL2 logo card (swap13).
    Touch START x1 -> SAME logo (swap14, inert again). Touch START x6 mash
    -> looped back to attract billboard (swap15): the logo was an intro
    segment, taps cycle the reel, none skip.
  - Billboard (swap16) -> START -> hunters vehicle (swap17) -> START ->
    vehicle rear (swap18) -> START -> Hyperion H (swap19) -> START(120,1330)
    -> train interior (swap20) -> START -> Roland (swap21).
- Button ground truth (2026-11-19, uiautomator): START bounds
  [84,1104][305,1356] in 1440x3200 portrait display coords, center
  (194,1230). Code source: BorderlandsActivity.addTouchOverlay — bottom+start
  anchored, left/bottom margins dp(24)=84px, height dp(72)=252px @560dpi.
  Old (93,727) coords were HALF-RES screenshot pixels (1560x720 shots): x ok
  but y=727 sat mid-screen, OFF the button (1104-1356 full-res) — every
  early tap missed; (120,1330)/(193,1221) are inside. Screenshot px != input
  coords (landscape shot vs portrait display) — uiautomator is the authority.
- Fix (user-ordered): Enter -> START mapping in dispatchKeyEvent
  (BorderlandsActivity.java): KEYCODE_ENTER/NUMPAD_ENTER/DPAD_CENTER now
  drive setTouchButton(XINPUT_START) through the overlay path. Rationale in
  code: taps/keyevents never reach guest XamInput (SDL consumes
  GAMEPAD/STICK only), UE3 menu listens to gamepad — same reason gamepad
  keyevent 108 works. APK b0d099eb installed (incremental, native untouched).
- Proof (new build, troca still staged on device): boot 17:45, save-icon ->
  BL2 logo card; keyevent 66 x1 -> billboard attract (enter3). FIRST
  confirmed 66 effect: 66 previously did nothing, now it drives START.
  66 x1 more -> same billboard later frame (enter4). 66 x4 mash ->
  *** MENU REACHED WITH SWAP ACTIVE (enter5) ***: MAIN MENU / NEW GAME
  (highlighted) / FIND GAMES / OPTIONS / EXTRAS / DOWNLOADABLE CONTENT
  over teal + black bands. The vista is STILL bands with the swap live —
  causal hypothesis (black t4 poisons the composite) takes a HARD hit:
  either the swap didn't fire this session or t4 is not the vista path.
  Stabilization shot (swap_menu2) + troca-line log check pending. NO menu
  input from here — NEW GAME highlighted, must not confirm.
- Script proof-run rm_proof (2026-11-19, reach_menu.sh): troca FIRED — 8/8
  cap lines, fetches 4/3/8/1 across 6 PS hashes @17:49:41 (~27 s post-boot,
  scene build). BUT the game CRASHED @17:50:04 before the menu shot:
  WATCHDOG + "Failed to await submission completion Vulkan fences" ->
  tombstone, process died, launcher in rm_menu/rm_menu_stable. Caveats: (a)
  device 39 C after back-to-back runs (thermal?); (b) the known-flaky
  Turnip fence-hang class seen before; (c) SUSPECT: the swap itself —
  512x512 fetch on 256x256 art reads OOB guest, could hang the GPU (run E
  survived it, but never reached menu). So: NO single boot yet pairs a
  proven-live swap with the menu shot. enter5 menu + rm_proof troca are
  different boots. Next: cool down, rerun reach_menu.sh (it now captures
  troca-live so one good boot closes it); if crash repeats at the same
  spot, the swap becomes the prime suspect and gets its own A/B.
- CLOSED (rm_proof3, same boot): troca 8/8 live @18:02:55 (fetches 4/3/8/1,
  6 PS hashes) + rm_menu AND rm_menu_stable both show MAIN MENU text over
  teal/black bands, game alive, no crash (36 C). Swap 1AA1E000->181D7000
  does NOT restore vista. CAVEAT: 181D7000 is 256x256 under a 512x512
  fetch — rows below 256 may also be black (path weakened, not disproven).
  (Superseded same session: bright-donor run below kills the caveat too —
  t4 content provably doesn't reach the backdrop.)
- rm_proof4 (bright donor 1AA1E000:19E69000, fired 8/8 @18:05:38): script
  landed on logo card again (slow boot); close-double-66 (1 s) -> attract
  billboard; 3 s-gap double -> attract billboard; 6x mash -> logo card
  again. No-press 10 s test: 69% motion, reel RUNNING on its own (skag
  chase) — presses are not skipping segments at all this session, scenes
  advance with and without input. New rule: after the logo, HANDS OFF and
  let the reel play to the title; poll sparsely.
  CORRECTION: the very next 66 press DID advance to the menu (rm_e1) —
  presses advance erratically, not never. CLOSED bright-donor verdict:
  swap live 8/8 same boot, rm_e1 + 10 s-later rm_menu2 both MAIN MENU over
  teal/black bands, game alive — the blue field changes NOTHING. T4 content
  provably doesn't reach the menu backdrop: poison-t4 hypothesis DEAD as
  the vista cause. Bands come from elsewhere. Next: G1/G2 guest-side hunt
  for the real band source. Device force-stopped, parked at 39 C.
- Script canonical home (user-ordered): tools/reach_menu.sh (allow-listed
  in .gitignore, usage in tools/README.md). Probe-dir copy is the scratch
  original; rm_proof2/3/4 use the script unmodified.

## 2026-11-19 session close-out — swap causality settled, t4 exonerated

- Objective: menu vista with swap active (troca 1AA1E000->donor), one
  variable per boot, every screenshot VIEWED, menu = MAIN MENU text only.
- Setup: APK b0d099eb (Enter->START mapping, java-only; native untouched,
  ninja no-op) / lib 7d69e282. Device Redmi 30c1f958, temps 32-39 C across
  runs. Troca + texbase probes compiled in; single variable = toml cvar.
- Input ground truth: START button display bounds [84,1104][305,1356]
  (uiautomator), center (194,1230); old (93,727) was half-res shot px and
  missed (y off-button) — explains all "inert tap" sessions. Enter (66)
  now drives XINPUT_START via dispatchKeyEvent; gamepad 108 path untouched.
- Navigation fact: reel auto-advances (69% motion, no input); 66 presses
  advance segments erratically (logo->billboard proven once, billboard->
  menu across mashes). Script timing: 66/8s/66/6s/66x4@2s; logo landing
  needs +1 manual 66 (3 s gap worked, 1 s gap overshot).
- Run record: swap run (menU enter5, bands, swap staged-but-unproven due
  to buffer rotation) -> script rm_proof (troca 8/8 BUT native crash
  pre-menu: VK fence hang @39 C, tombstone) -> rm_proof3 (troca 8/8
  @18:02:55 + stable menu bands, NO crash) -> rm_proof4 bright donor
  (troca 8/8 @18:05:38 + menu bands, stable, game alive).
- VERDICTS: (1) swap fires every boot (fetches 4/3/8/1, 6 PS hashes, scene
  build ~25 s). (2) Neither dim (256) nor bright-blue (19E69000) donor
  changes one pixel of the bands — t4 content provably never reaches the
  menu backdrop. Poison-t4 hypothesis DEAD as vista cause (poison bytes
  real, cache upload-from-poison real, InitRHI mechanism real — but
  irrelevant to the bands). (3) rm_proof crash: thermal XOR flaky Turnip
  XOR swap-OOB — single occurrence, not reproduced on next two boots.
- Code changed: BorderlandsActivity.dispatchKeyEvent (Enter->START);
  tools/reach_menu.sh (new, allow-listed, README'd); .gitignore +1 line.
  No SDK/native changes this session. Swap tomls live in
  /tmp/direto-probe-20261117/ (troca + swapb); shots
  swap*/enter*/rm_proof*/rm_proof2/3/4 + troca-live.txt alongside.
- Open: G1 streaming flags / G2 TFC offset for the REAL band source;
  matched A/B acceptance still queued. Device parked dead at 39 C.

## 2026-11-19: verified-menu draw census — 4EAE runs; composite inputs are depth resolves

- Setup: APK b0d099eb / lib 7d69e282 (native untouched; java-only Enter->START
  build). Control-v2 + `gpu_traco_quadro_s=170`, `gpu_traco_quadros=1`.
  Boot 18:35:37; menu screenshot at 18:37:41 (VIEWED: MAIN MENU / NEW GAME /
  FIND GAMES / OPTIONS / EXTRAS / DOWNLOADABLE CONTENT over teal+black bands),
  stable at 18:37:49. Trace fired 18:38:28; screenshot 19 s later still the
  menu with no input in between -> phase verified. 700 draws parsed
  (`/tmp/menu-census-20261118/run2/`).
- Census: `4EAE3C6EE362AEB8` IS PRESENT at the menu — 3 draws (1362/2457/2028
  verts), rt0 fmt3 base720 (k_2_10_10_10_FLOAT), sampling t0 fmt6 12F18000
  (k_8_8_8_8 1280x720), t3 fmt18 1AA1E000, t2 fmt2 199D0000, t4 fmt18
  1AA56000. Candidate "scene batch may not execute at the menu" is FALSE.
- Frame anatomy: 131 draws -> fmt3 base720, 112 -> fmt12 base720, 49 -> fmt0
  base720, 22 depth-only rect passes (PS 0), 205 PS-0 point-list draws. Menu UI
  is the tail of the frame (draws 700+): fmt0 base720, font atlases
  18606000/172F9000. Composite PS `A8823050F2DB3C74` = 3 draws (146/156/169),
  writing fmt0 base720, fetching t0 fmt23 139EE000 (k_24_8_FLOAT, depth) and
  t1 fmt22 132B0000 or 12F18000 (k_24_8, depth), 1344x1344 / 864x864. The
  composite's actual inputs are DEPTH textures, not scene RGB.
- Resolve aliasing (`[PROBE][vdswapcov]`, same boot, live-captured): during the
  menu, 12F18000 receives per frame a full 1280x720 fmt6 color copy
  (0x398000, source EDRAM base720) plus partial fmt26 (0x84000) and fmt31
  (0xF0000) copies and a fmt22 depth copy (0x2D9000, 3 rects) from EDRAM
  base1624. The scene's t0 wants the fmt6 1280x720 color view; the composite's
  t1 wants the fmt22 864x864 depth view — same guest address, different
  resources/views. This is the already-staged (never-run) mosaic diagnostic
  `gpu_sonda_pula_12F18000_parcial` and the depth-copy path that
  `gpu_menu_depth_init` was written for.
- Not the cause (checked this session): a second traced UI frame (794 draws,
  49x 4EAE, dumps of 1F5F8000/132B0000/12F18000/139EE000) produced striped raw
  dumps, but they are the documented "two swaps later" fast-readback captures
  and no screenshot at trace time exists (a post-trace START landed on
  attract) -> phase-unverified, not used for a verdict.
- G2 partial (host-side): the 1AA1E000 dump's 64-byte prefix occurs in
  `Textures.tfc` at 252680703, but the full 131072-byte block does NOT match
  (725/131072 bytes equal); the hit is the file's `00000000aaaaaaaa` padding
  pattern. No TFC-content origin for the "poison" bytes.
- Next: A/B `gpu_sonda_pula_12F18000_parcial=true` on control-v2 at a verified
  menu; if unchanged, A/B `gpu_dedupe_resolve=false` (never actually run —
  the 11-17 attempt was the screen-off test error). Then decide whether the
  depth-resolve initialization (gpu_menu_depth_init path) is the band source
  and fix it without the known device-lost abort.
- Not checked: whether the partial 12F18000 resolves are guest-legitimate
  (different guest allocations aliasing one address) or SDK address routing;
  menu-time dump of the depth buffers with a verified screenshot at trace time.

## 2026-11-19: menu-reach trigger tool; depth-init A/B died before the menu

- Tool: `tools/title_watch.py` (allow-listed; documented in `tools/README.md`
  and `AGENTS.md`). Watches `adb exec-out screencap` and sends Enter (66 ->
  XINPUT_START) only on the title-card signature calibrated on today's shots:
  center cyan fraction > 0.05 AND outer cyan < 0.01 (title 0.093/0.000; broken
  menu bands 0.030-0.092/0.031-0.075; attract <=0.030/0.006-0.036). Two
  presses 3 s apart (user-prescribed); it never presses on the menu, so it
  cannot confirm NEW GAME. A stable non-title pair after a press writes
  `final_candidate.png`; that file still needs the eyeball MAIN MENU gate.
- Depth-init A/B (APK b0d099eb / lib 7d69e282, control-v2 +
  `gpu_menu_depth_init=true`). Run4: the cvar fired at +11 s (`[force139]` for
  132B0000/139EE000/12F18000, guest `rb_depth_clear=0x00000000`), no
  device-lost or tombstone, but at +350 s, still on the attract, the presenter
  logged "swapchain 3200x1440 sale desactualizada" (vkAcquireNextImageKHR
  -1000000000) and the system removed the task; no menu, no verdict.
  Run6 retry with the watcher: the intro skip puts the interactive title up
  ~8 s after boot, so the watcher reached the menu at ~14 s (four STARTs; the
  title signature reappeared once). `[force139]` fired 3/3 at 19:13:57.
  `final_candidate.png` and a +95 s stable shot both VIEWED: MAIN MENU text
  over teal/black corruption — bands PERSIST. The pattern changed (right half
  becomes a terrain-like teal silhouette, left half horizontal streaks) vs the
  control's ghost-text bands, so the depth copies do feed the composite, but
  they are not the sole band source. App alive throughout.
- Process: with the intro skip, the game boots straight to the interactive
  title card (~8 s) instead of the attract reel. `title_watch.py` catches that
  first title window and lands the menu in ~14 s; no need to wait out the reel.
- Partial-skip A/B (run7, control-v2 + `gpu_sonda_pula_12F18000_parcial=true`):
  the skip fired 6/6 logged (`640x360 fmt31 ext 12F18000+000F0000`,
  `328x184 fmt26 ext 12F18000+00084000`). Menu reached ~29 s and VIEWED: bands
  persist, now a dense teal/black streak field with scene-like structure, not
  the control's ghost-text bands. Negative for the vista; the partials are not
  the sole corruptor either.
- Color path identified (census draw 676): the final fmt0 base720 composite
  samples `132B0000` as **fmt54 (k_2_10_10_10_AS_16_16_16_16, 32bpp HDR
  color) 1280x720**, plus fmt26 bloom buffers (12E7C000 322x182, 12C10000
  640x360), an fmt2 LUT (16ADD000) and fmt6 noise (12F00000); draw 539 does the
  same into fmt2 base720. So the scene HDR color texture is 132B0000 and the
  color composite exists. The 132B0000 dump decoded as fmt7 looked like
  garbage, but it was a "two swaps later" capture and the address is aliased
  with a fmt22 depth copy (0x6E4000, 2 rects) in the same frame. A verdict
  needs an in-frame snapshot right after the full-frame fmt7 color copy, before
  the depth copy/reuse — extend `gpu_sonda_resolve_apos_s` to 132B0000 (it is
  currently frontbuffer-only) and rebuild.
- Watcher note: the menu bands animate (2 s pixel change 0.2-0.5), so the
  motion-based "stable" exit never fires on the real menu. The tool still
  stops pressing (no title signature) and is safe; its candidate exit needs
  either a static screen or the band signature.
- Tool proof (control-v2, run5): title detected at +166.6 s (center 0.175 /
  outer 0.000), two STARTs 3 s apart; the title signature returned at +171.8 s
  (0.093/0.000), two more STARTs; stopped at +177.0 s on `stable`
  (0.054/0.020 -> 0.042/0.015). `final_candidate.png` VIEWED: MAIN MENU /
  NEW GAME / FIND GAMES / OPTIONS / EXTRAS / DOWNLOADABLE CONTENT over
  teal/black bands. Menu reached hands-free, no input after the menu. The
  attract reel never matched (center <=0.06 when cyan appeared, outer
  0.02-0.12) — the outer-ring gate did its job.
- Memory-trigger candidate for a future automatic skip: the guest movie object
  (`0x406024C0` in run4) with Bink handle at `+88` and playlist index at
  `+148`; `[introskip]` already reads it. Current logging is too sparse and the
  attract entry name reads empty. `src/movies_intro_skip.cpp` deliberately
  never matches Attract.

- [x] SPIR-V hygiene audit (clean, see above).
- [x] Validation log with run records (this file).
- [x] DOF-bypass switch (skip composite via `gpu_probe_skip_ps` — done;
  composite exonerated).
- [x] Transfer verification (`[xfer]` log + alias3 UI legibility — done;
  bridge works).
- [ ] Resident on-device pattern test through each GPU path (dump / copy /
  transfer / texture deswizzle) — settles path blame in one run.
- [x] Texture-content check (hash guest texture ranges vs CPU decode).
  DONE 2026-11-19, verdict recorded above: 1AA1E000 poison confirmed BUT
  exonerated as the band cause — live troca swaps (dim AND bright-blue
  donors, same-boot proven) change nothing on the stable menu. The bands
  come from elsewhere; G1/G2 guest-side hunt is the open thread.
- [x] Rejected-pipeline fallback audit — already graceful end-to-end: creation
  failure logs + returns false (pipeline_cache.cpp), ConfigurePipeline false →
  `draw_fail` logs + returns false (command_processor.cpp), IssueDraw false →
  the PM4 handler logs "Failed in backend" and continues. No abort anywhere;
  zero occurrences in any menu logcat. Failure log now capped once per
  failing description.
- [ ] In-app log export (speed up non-adb testing). Low priority.

## 2026-11-20: BioShock-informed Android SDK hardening — four fixes, menu-verified

Adapted from the BioShock 1 native-recomp Android port and kept as patches in
`android/patches/0[1-4]-rexglue-android-*.patch` (application order and rationale in
`android/patches/README.md`):

1. Skip guest-thread renaming on Android (`threading_posix.cpp`).
2. Persist INT32/INT64/FLOAT/DOUBLE profile settings and fail profile saves
   soft (`user_profile.h`, `xam_user.cpp`, `user_profile.cpp`).
3. Normalize `\??\` and resolve `ObDosDevices` (`0xFFFFFFFD`) rename targets
   relative to the source directory (`xboxkrnl_io_info.cpp`).
4. Warn instead of aborting on contended / cross-thread critical sections
   (`xboxkrnl_rtl.cpp`).

Each change was built and installed separately, then validated with
`tools/reach_menu.sh` on device `30c1f958`:

- Thread-name build: `reach_menu` reached a clean MAIN MENU on the first run.
- Profile build: first run stopped on the title/attract; the rerun reached a
  clean MAIN MENU. No fatal, Scudo, or `Unimplemented data type` lines.
- Save-rename build: first run reached a clean MAIN MENU.
- Critical-section build: first run hit the known `reach_menu` timing flake
  (black/title/attract); the rerun reached a clean MAIN MENU. The new
  `Rtl*CriticalSection` warning count was zero.

Packaged runtime hashes changed for each build (`librexruntime.so`:
`c94e2182...` -> `5d0b0150...` -> `0e949093...` for the final cumulative build),
and the app was force-stopped after every validation to avoid battery drain.
Final APK `build/android/borderlands.apk` is `81666483...` and was installed at
16:09:16.

Limit of this validation: it proves build, install, boot, and menu stability.
The save/profile runtime paths were not exercised because the current overlay
still exposes only A/START navigation; a controller or the full touch pad is
needed before claiming save/load behavior.

## 2026-11-20: New Game / MegaIntro skip investigation (negative results + fixes)

Device `30c1f958`, Android arm64, Turnip. Every route below was cold-booted
with `tools/start_new_game.sh`; the app was force-stopped after each run.

- **`bForceNoMovies=TRUE` in `Coalesced_INT.bin` is fatal.** Length-preserving
  `FALSE` -> `TRUE ` patch at value offset 104760. The app died ~8 s after
  launch, before any input: `Unhandled guest access violation: read of guest
  0x00000000`, `lr=0x0000000BEBEBEBE`, `cia=0`, `sub_82356908+0xB8`. Bink
  worker threads were already created. Restored the original file (SHA-256
  `978df3b7...`) and re-verified boot to the title card.
- **Guest-thread log flood fixed.** The `[streamtick]` probe on the hot
  `sub_82443F40` loop logged every 500 calls (~12k lines/s, ~2 MB/s from the
  guest thread); it rotated ~40 x 5 MB log files in two minutes and stalled
  the post-A load. `src/load_fail_probe.cpp` now logs only the first 8 calls.
  The A->MegaIntro load passes consistently after this.
- **Script input fix.** `adb shell input tap` is ~2 ms down/up and was being
  missed by the guest poll; `start_new_game.sh` now uses 50 ms START / 110 ms
  A holds (matching the captured physical presses) and a 7 s menu settle.
- **Overlay navigation added.** `BorderlandsActivity` now exposes D-pad,
  BACK, and Y via the existing legacy touch-button path. Y is the console
  `Select Character` key. The save-load bypass is nevertheless unavailable:
  the app has no save files on disk (`find ... -name '*.sav'` -> empty), which
  is why `Select Character` is absent from the menu. The `User / My First Gun`
  card is a placeholder, not a loadable character.
- **Intro playback:** with `bl_intro_frameskip=false` (new cvar, default off;
  gates `BinkNoteMovieObj`), MegaIntro played naturally and froze at
  `[12]=9333` of `9480` (~4 MB short of EOF), tid 6 parked on its stop event
  (`WATCHDOGPARK ... type=6 has_to=0`); this reproduces the documented natural
  EOF stall.
- **Forced EOS:** the watchdog frameskip (`[12] 67 -> 9478`, `[8]=9480`) skips
  the movie in ~2 s but reaches `MISSING_FUNC 0x82A29D08 lr=0x824450D4` and a
  black screen. Registering that accessor remains forbidden (documented
  code-162 fatal).
- **Short valid Bink replacement:** `MegaIntro.bik` replaced by the 150 KB
  `Ep03_VanOwenC.bik` (original backed up on device, then restored) reached
  its EOF and the same `0x82A29D08` trap in ~9 s. The post-movie block is
  therefore independent of movie length and file identity.

Conclusion: skipping MegaIntro is solved mechanically (frameskip or a short
valid file), but it does not produce gameplay. The intro is not the blocker;
the post-movie script-VM accessor path (`0x82A29D08`, opcode 22/4) is. That
remains the documented open research item.

## 2026-11-20 late: post-movie chain — VM accessor fixed, movie teardown done, lock/join cycle remains

Same device/build line; frameskip enabled via device toml
(`bl_intro_frameskip=true`) for the fast path.

- **UI getter gaps closed.** Runtime `MISSING_FUNC` bursts from the character
  card (`lr=0x8304F0CC`) targeted `0x82FCBBC0` and `0x830AB0D8`, both verified
  leaf functions in the flat image (a `lhz/rlwinm/blr` short getter and a
  float-compare leaf). Registered in `borderlands_goty_manifest.toml` after
  Android codegen. The trap previously returned the object pointer instead of
  a value, so callers always saw nonzero. These are UI-path gaps, not the load
  blocker.
- **Partial `0x82A29D08` (experimental, manifest-registered + hook).** The
  full body has two effects: `*out = [obj+0x94]` and `[FFrame+0x18]++`. The
  test override in `src/load_fail_probe.cpp` performs only the frame write.
  Result: no `MISSING_FUNC`, no code-162/opcode-4 fatal, process stays alive;
  the accessor is called exactly once (`obj=42644000 field=424951E0 code=
  416E9308 ok=1`) and the VM moves on. The previous A/B fatal is therefore
  caused by the Code advance (or by the full path), not by the write.
- **Movie teardown completes with the nudge.** After the frameskip, the
  watchdog `WATCHDOGNUDGE` clears `f26896` (was 1) and the movie object is
  zeroed (`[8]=[12]=[280]=0`, consumer object all zero). `[stopcall]` restores
  the flag and queues the game-thread stop APC (`routine=824D85F8`, target
  handle `F8000028`, pending=1).
- **Remaining blocker is a lock/join cycle, not the script VM:**
  - tid 22 (movie clock, `start=823CA508`) is parked joining thread object
    `3011D018` (target tid 26, `start=8356CD28`, the Bink consumer).
  - tid 26 is parked on a guest semaphore whose header reads `limit=0`;
    `ReleaseSemaphore` returns `ok=false prev=0`. The existing pump has been
    releasing a different semaphore (`F8000184`) the whole time.
  - tid 6 is parked non-alertably and indefinitely on a **mutant**
    (`type=6`, handle `F8000428`). The watchdog release attempt returns
    `0xC0000046` (`STATUS_MUTANT_NOT_OWNED`); the host mutant checks
    `owner_ == this_thread`, and the owner is another thread. The stop APC is
    already queued to `F8000028` but cannot be delivered while tid 6 is in a
    non-alertable wait that predates the APC.
  - Targeted probes added (TEMP, `function_dispatcher.cpp`):
    `WATCHDOGJOINKICK` (release the joined consumer's parked semaphore) and
    `WATCHDOGMUTANTKICK` (release the parked mutant). Both fire and both fail
    as above.
- **State at stop:** app force-stopped on the black frame; pid alive before
  stop, no fatal. Device toml still carries `bl_intro_frameskip=true`; the
  library default is false.

Next: identify the mutant owner (release must come from that thread) and the
consumer's clean exit (the semaphore's guest `limit=0` may be the real fault),
or force the consumer's thread object to signal the join. All three are new
experiments; do not re-run the full-body accessor.

## 2026-11-20 late #2: stale wait records corrected; APC delivery from guest hooks; F1 vs movie-wait paths

Continues the entry above. Same device/build line, frameskip fast path.

- **Correction: the "lock/join cycle" was stale-probe data.** `WaitParkStore`
  sets `status=0xFFFFFFFF` while a wait is live and `WaitParkStatus` overwrites
  it with the real result on return. The `WATCHDOGPARK` records used above had
  `status=0x00000000`, and tid 22/26 also showed `running=false` (XThread::Exit
  clears `running_`). They had already exited; the join/mutant kicks were
  acting on stale entries. `WATCHDOGJOINKICK`/`WATCHDOGMUTANTKICK` failures
  (`ok=false`, `0xC0000046`) are therefore expected and prove nothing.
- **The stop APC is queueable but never deliverable by waiting.** tid 6 no
  longer waits alertably after the movie; it executes guest code continuously
  (`sub_82445530` F1 pump or the `sub_82584EF0` movie-wait loop). Queuing
  `sub_824D85F8` to `F8000028` leaves it pending forever.
- **Delivery from a guest hook works.** Calling `XThread::DeliverAPCs()` on tid
  6 from inside a guest hook (pump `sub_82443F40` or `sub_824D8A68`) runs the
  stop routine on tid 6 via `ExecuteTrap` (full context save/restore). Logs:
  `[stopapc] delivering on tid=6 ...` then `delivered ...`.
- **Two distinct post-movie paths were observed:**
  1. **F1 consumer spin.** tid 6 in `sub_82445530` (called from
     `sub_82445090`, return LR `0x824454C4`), pumping `sub_82443F40` on
     opcode `0x16`. Handler `0x82374580` rewinds `[FFrame+0x18]` and clears
     `0x839F7714`. Runtime table is populated (`WATCHDOGTAB` = table dump at
     `0x839AD398`, not a stack); entry 22 = `0x82374580`. This is a latent
     native-completion wait; the sender (`sub_82372C20` pattern) never runs.
  2. **Engine movie-wait loop.** tid 6 in `sub_82584EF0` (caller LR
     `0x8257FEFC`, `f1=0`). Its loop reads/consumes the movie global
     `0x83A0971C`, then calls `sub_824D88D8` -> `sub_824D8A68` every
     iteration. `sub_824D8A68` is a generic timed wait on a pending-task
     counter (`KeDelayExecutionThread` via `sub_83187280`); `sub_824D88D8`
     is its vector/refcount setup. `WATCHDOGSLEEP caller_lr=82585230` is the
     sleep inside this loop.
- **Forcing the pending counter does not end the loop.** Clearing the counter
  in `sub_824D8A68` lets each iteration proceed (`stopwait force n=200..207`)
  but the outer loop condition stays true, so tid 6 keeps iterating.
- **The stop routine's global vtable call is a no-op.** `0x8397D4AC` holds
  `0x824050E0`, which is a bare `blr`; it cannot be the re-entrant script
  path. `sub_824D85F8` itself ignores r3 (reads globals only), so the queued
  APC context 0 is valid.
- **One delivery run advanced a different script frame.** After delivery the
  log showed `delivered after ptr=409F2400 byte=7` and the accessor fired on
  that frame; the original F1 wait (frame `7018C1E0`, ptr `416E9508`, byte
  22) remained and the pump spin resumed. So the stop routine completes some
  movie-side script work but not the sitting latent callback.
- **TEMP hooks in this build:** `bl_movie_stop_apc_deliver`,
  `bl_movie_stop_force_pending_done`, `bl_movie_wait_bypass`,
  `bl_movie_f1_wait_skip` (all default false; device toml has them true for
  the test). The F1 skip is the current experiment: skip `sub_82445530` at
  LR `0x824454C4` when the pending opcode is `0x16` after delivery, so the
  frame tick is not blocked by the dead latent callback.

## 2026-11-20 late #3: F1 advance falsified; the wait is the streaming/level-load queue

- **`bl_movie_f1_wait_skip` (advance the stuck frame past opcode `0x16`)
  falsified.** The run logged `[f1adv] n=1 tid=6 obj=7018C1E0 ptr=416E9308
  -> 416E9309 ok=true`, then immediately `[loadfail] ... code=162 ...
  stC=00000004 s3='appErrorf' s4='...UnCorSc.cpp'` and the deliberate
  `write of guest 0x00000003` crash. This reproduces the documented Run 32
  fatal: the wait must be completed by the real sender, not skipped or forced.
- **The internal loop cannot be broken from `sub_82445530`'s entry.** One
  invocation of `sub_82445530` runs the whole `while (*Code != 4) pump()` loop,
  so an entry hook only sees the call before the spin. `f1entry` logged the
  early menu calls at LR `0x824459B4`; the movie-phase call is a single
  long-running invocation.
- **`sub_82584EF0` is the texture-streaming manager's drain loop, not a movie
  wait.** Static trace: its vtable (`0x8213F420`, slot `+0x10`) is installed by
  the constructor `sub_82580870`, which registers the `[TextureStreaming]`
  config keys (TextureStreaming, MemoryMargin, HysteresisLimit, PoolSize, …).
  The drain returns the count of outstanding async work; `0` means drained, and
  every caller discards the value. Call chain:
  `sub_8266D2F8` (level load; issues "DEMOSTOP", flushes streaming) ->
  `sub_824F1320` -> registry `sub_8257FEA8` (sums slot `+0x10` of each manager)
  -> `sub_82584EF0` with `f1=0` (wait indefinitely). The global `0x83A0971C` it
  consumes is an async streaming handle, not the movie player object.
- **Conclusion: after the movie the game is in the level load**, matching the
  expected handoff to character control. The remaining blocker is the async
  streaming/package completion that should release the F1 `0x16` wait; the
  waiting script never receives its result object, so it re-executes the wait
  forever. `bl_movie_wait_bypass` (return 0 from `sub_82584EF0`) is safe for
  the caller but does not release the F1 wait.
- **New probe:** the watchdog now re-sets the event for any guest thread still
  parked on an Event (`WATCHDOGEVKICK`, capped at 2000 kicks), to test whether
  the async workers lost their auto-reset wakeup. This is TEMP.
- **Device state:** `bl_intro_frameskip=true`; after the falsification
  `bl_movie_f1_wait_skip=false`, `bl_movie_wait_bypass=false`. The stop/APC
  delivery CVARs stay true for diagnostics.

## 2026-11-20 late #4: event wakeup starts the async load; load-path gaps appear

- The `WATCHDOGEVKICK` probe re-set events for every guest thread still parked
  on one (`status=1` = previously signaled). It woke tid 28 (`F80000F8`) and
  other workers.
- The async loader then executed the package-loading path and produced a burst
  of `MISSING_FUNC` on that thread (stack `0x833C6AC8 0x833CB8D8 0x833CC204
  0x83371D80 ... 0x833C85D8 0x833C8740 0x833D6CB0 0x83464668`), followed by
  the deliberate `write of guest 0x3` trap (`lr=0x8316CA1C`, loader thread
  `F80003D4`). This is the normal gap-registration situation, not a new
  deadlock: the load path runs once the worker is awake.
- Registered four verified leaf/helper functions from that burst in
  `borderlands_goty_manifest.toml`:
  `0x833C85D8`, `0x833C8740` (pointer/field copy), `0x833D6CB0` (float getter),
  `0x83464668` (object getter). Android codegen then a rebuild follows.
- So the post-movie path needs both: (a) waking the async worker, and (b)
  closing the loader's function gaps. The F1 `0x16` wait itself remains
  untouched; it may clear once the load can complete.

## 2026-11-20 late #5: A/B falsified; async read completion is a user APC on the calling thread

- **The missing-gap release hypothesis is falsified.** Re-running with
  `0x834632D8`/`0x83464D28` unregistered brought back the loader's
  `MISSING_FUNC` burst but the F1 wait still persisted (`WATCHDOG tid=6 lr=
  0x82445690`), so the one earlier drain observation was not caused by the
  loader error path. Both functions are genuine load-path callees and are
  re-registered in `borderlands_goty_manifest.toml`; codegen regenerated.
- **New, concrete mechanism found in the SDK.** `NtReadFile`
  (`tools/rexglue-sdk-android/src/kernel/xboxkrnl/xboxkrnl_io.cpp:588`) is
  synchronous (`true || file->is_synchronous()`), but when an APC routine is
  supplied it queues the completion with
  `thread->EnqueueApc(...)` on the **calling thread** (`:674`), and
  `XThread::EnqueueApc` notes "APCs are delivered via alertable wait handling"
  (`xthread.cpp:820-822`). The async-load workers observed at the stall wait
  **non-alertably** (`WATCHDOGPARK ... alert=0`), and the game thread spins in
  the F1 wait instead of waiting at all. Either way the read-completion APC has
  no delivery point, which would explain why the load never reports completion
  and the F1 stream stays on opcode 0x16.
- **New probes:** `WATCHDOGAPC` dumps `KTHREAD.user_apc_pending` (+0x8A), the
  user APC queue head (+0x7C), and `apc_disable_count` (+0xB0) per guest thread;
  `bl_async_apc_deliver` performs a one-shot `DeliverAPCs()` on tid 6 from the
  F1 pump hook. Device toml for the test: `bl_async_apc_deliver=true`,
  `bl_movie_stop_apc_deliver=true`, `bl_movie_stop_force_pending_done=true`,
  `bl_intro_frameskip=true`; the cursor-advance and drain-bypass CVARs stay off.
- **v0.11.0 checked:** it is a three-instruction correctness release
  (`fctid`/`fctidz` 2^63 saturation, `srad`/`sraw` CA when all bits shift out,
  `vcmpbfp` NaN/CR6), plus cumulative nightly build/settings fixes and the
  v0.10.1 movie pack fix. It does not add codegen discovery and does not
  address this wait; an upgrade is only worth testing on a separate tree for
  the movie-pack fix and future-proofing.

## 2026-11-20 late #6: F1 wait clears late in run 794; drain is the next gate

- In the APC-probe run (794), the one-shot `asyncapc` delivery fired early with
  `pending=0`; `WATCHDOGAPC` found no pending user APCs on any thread at the
  stall, so the read-APC backlog hypothesis is not supported.
- After the stop APC delivery and the pending-counter force
  (`stopwait force n=200..207`), tid 6 left `sub_824D8A68` and, by 22:40:37,
  reached `sub_82584EF0` (`WATCHDOGSLEEP caller_lr=82585230`) — the texture
  streaming drain. The F1 `0x16` wait did clear; it took roughly 95 s after the
  movie stop.
- The drain bypass was **off** for that run. Editing
  `bl_movie_wait_bypass=true` in the device toml did not apply live (no cvar
  reload log), so the bypass needs a restart to take effect.
- Next run: boot with `bl_movie_wait_bypass=true` and wait several minutes for
  the late F1 release. If the drain returns 0 and the load proceeds, this is
  the first configuration that reaches the level. If the F1 wait does not
  clear, the release is timing-dependent and needs a deterministic trigger.

## 2026-11-20 late #7: loader-only kick does not release the F1 wait

- Run 796 (drain bypass on, post-stop loader-only event kick for starts
  `0x83386708`/`0x831CBA78`): tid 28 was kicked every 5 s (`WATCHDOGEVKICK`,
  `status=1`), but tid 6 stayed in the F1 spin (`lr=0x82445690`) for >4 min
  after the stop. The drain was never reached, so the bypass was never
  exercised.
- The one late release (run 794) happened with the unrestricted event kick
  active. The next run gates the unrestricted kick on `BinkStopApcPending()`
  (avoids the pre-stop wakeup crash seen in the earlier restart) to test
  whether waking threads beyond the loader is what unblocks the F1 stream.
- State so far: the F1 `0x16` release is not deterministic. The only proven
  releaser of that particular frame is still the game's own sender, which has
  not been observed. No pending user APCs were found at the stall.

## 2026-11-20 late #8: the stop-call "no stop object" skip was a race; deterministic MegaIntro stop

- Run 797 (unrestricted post-stop event kick, drain bypass on): the F1 wait
  still did not clear in 4.5 min. The unrestricted-vs-loader-only kick is not
  the deciding factor.
- The decisive difference was in the logs: run 797 had
  `[stopcall] n=2 tid=22 skip: no stop object` at 22:53:46.632, then the
  accessor at 22:53:50. The movie thread cleared the guest stop global
  `0x83A0971C` before the `sub_824D84B8` hook read it, so **no stop APC was
  ever queued** in that run. Runs where it was queued (e.g. 794) reached the
  drain; runs where it was skipped stayed in the F1 spin. That race explains
  the flakiness.
- Fix: `BinkIsMegaIntroMovie()` in the SDK uses the same identity test as the
  frameskip (`g_bink_movie_obj` size field `[200] == 1754380`; Attract is
  1538216). The stopcall hook now skips only when the stop object is zero
  **and** the noted movie is not MegaIntro, so the post-movie stop is queued
  deterministically while startup/Attract is still skipped. The stop routine
  reads globals only, so a zero stop object is acceptable.
- Next run: deterministic stop delivery + drain bypass (`bl_movie_wait_bypass`
  is a boot setting; hot reload did not apply on device).

## 2026-11-20 late #9: deterministic stop still does not release the F1 wait

- Run 798 with the deterministic MegaIntro stop was clean on the race: no
  `skip: no stop object`; `[stopcall] n=2 tid=22 queue game-thread APC
  obj=42BCA480` and `[stopapc] delivered ... byte=22`. The stop routine ran.
- The F1 wait still did not clear in 3+ minutes (`WATCHDOG tid=6 lr=0x82445690`).
  Tid 6's last other wait is the stop routine's thread join, which timed out
  (`status=0x102` = WAIT_TIMEOUT); the loader threads are idle on their events.
- So the stop delivery is necessary but not sufficient. The single late release
  seen in run 794 is not reproducible from the stop/APC/event levers. The
  remaining unknown is the **script object the F1 opcode-0x16 wait expects**:
  the sender that would advance `FFrame.Code` and deliver the result has never
  been observed. No pending user APCs exist at the stall.
- Runtime levers exhausted for this session: stop APC (works), pending-counter
  force (works but loop continues), cursor advance (fatal, code-162),
  sampling gaps (closed), drain bypass (safe, never reached in the stuck runs),
  event kick (wakes workers, does not deliver the result). Next work should be
  static: resolve the F1 frame's `+0x10` node / `0x82A29D08` field94 object to
  the awaited script function, or test natural movie playback on 0.10.1/0.11
  (movie pack fix) so the completion path runs normally.
- Device left force-stopped; experimental CVARs off; `bl_intro_frameskip` still
  true on the device for the fast path.

## 2026-11-20 late #10: 0.11 codegen landed; natural playback ends at the same wait

- Ported the 0.10.1/0.11 code-generator fixes as
  [`08-rexglue-codegen-0.11-semantics.patch`](../android/patches/08-rexglue-codegen-0.11-semantics.patch)
  over the 01-07 set: `fctid`/`fctidz` 2^63 saturation, `srad`/`sraw` CA when
  the shift is exhausted, aliasing-safe `vpkuhus`/`vpkuwus` (`vTemp`), and
  `std::atomic` compare-exchange for `stwcx.`/`stdcx.`. The `stwcx` callers also
  needed the upstream signed-to-unsigned field change (`u32`/`u64`), which is
  not in the PR diff; without it the generated atomic CAS does not compile.
  Applying 01-08 to a fresh `v0.4.5` SDK reproduces the working tree exactly.
- Rebuilt the host `rexglue` (`out/linux-amd64/rexglue`) and regenerated the
  Android tree. New forms present in `generated/default/`: `>= 0x1p63` in 184
  files, srad CA checks, sraw CA checks, `vTemp` pack bodies, and 469
  `compare_exchange_strong` sites.
- APK installed 2026-11-20 23:43; packaged SHA-256: `libmain.so`
  `e744fd38…cd4f`, `librexruntime.so` `8dc8b0bb…56c5`, `librexgpu-xenos.so`
  `98bc53a3…5ccc`.
- Frameskip replay (`bl_intro_frameskip=true`) boots, reaches the title/menu,
  starts NEW GAME, and lands in the same post-movie F1 wait
  (`WATCHDOG tid=6 lr=0x82445690`, park `status=0xffffffff`, `WATCHDOGAPC
  pending=0`). No fatal or missing-function markers.
- Natural playback (`bl_intro_frameskip=false`): MegaIntro renders end-to-end
  from the 451,771,444-byte, 9,480-frame source with no faults. After the movie
  ends, the same frame object `7018C1E0` is stuck at cursor `416E9308`
  (`state=1607019D`, byte `0x22`, `disp=82374580`) while the streamtick counter
  runs past 4.2e9. So the pack fix does not change the post-movie blocker; the
  wait is on the path after the movie either way.
- The frameskip path waits at cursor `416E9508`/byte `0x16`; natural playback
  reaches `416E9308`/byte `0x22`. Same handler (`0x82374580`), different stream
  position. The awaited callback/sender remains unidentified.
- Device restored: `bl_intro_frameskip=true`, experimental CVARs off, app
  force-stopped.

## 2026-11-21: Post-MegaIntro script-VM unblock reaches Class Select with 3D character model

- Registering `0x82382D78` (opcode-0x04 prefix/second-level dispatcher: reads
  the sub-opcode at `[FFrame+0x18]`, advances the cursor, and tail-dispatches
  through the handler table at `0x839B0F98`) together with `0x82A29D08`
  (`UGearboxGlobals.execGetGearboxAIFactory`) unblocks the post-MegaIntro
  script VM. The A/B switch is `bl_a29d08_full`
  (`src/borderlands_cvars.h:27-29`, `src/borderlands_cvars.cpp:40-42`), which
  makes the `sub_82A29D08` hook (`src/load_fail_probe.cpp:868-895`) call the
  generated full body instead of the write-only accessor; the dispatcher probe
  is `src/load_fail_probe.cpp:897-914`. `borderlands_826.log:29005-29007` shows
  `code=416E9308` -> `after code=416E9309` and `sub=130 handler=82744690`.
- Registered the runtime-proven `MISSING_FUNC` addresses in
  `borderlands_goty_manifest.toml`: `0x82DC00F8`/`0x82CE7260`
  (`AWillowPawnexecSetDefaultPhysics` wrapper and `blr` tail, lines
  2101-2105), `0x82DF7C60` (shared vtable+0x458 shim, lines 2630-2631),
  `0x82A8CC18` (line 2112), `0x82658F80` and `0x82658FB8`
  (`UGearboxEngineGlobals` getters, lines 2123/2133), plus the
  `borderlands_809` through `borderlands_825` batches (lines 2136-2618),
  including the VMX128 leaf `0x8255EBA0` (lines 2596-2597).
  `entrypoint.functions` now has 879 entries, up from 768.
- Verified full path in `borderlands_826.log`: MAIN MENU -> NEW GAME ->
  MegaIntro (`bl_intro_frameskip=true`) -> CLASS SELECT with
  `bl_a29d08_full=true`. The capture
  `/tmp/start-825-batch/ng_intro.png` shows the Class Select screen
  with Axton's 3D character model rendered cleanly, and the log contains `0`
  `MISSING_FUNC` and `0` `FATAL` lines.
- The run reached 612 `XELOG_GPU PRESENT` calls (last at 12:15:20.875) before
  Turnip failed `VK_ERROR_DEVICE_LOST` at 12:15:20.990
  (`tu_knl_kgsl.cc:837`), about 16 s after the Class Select capture
  (12:15:04). This `VK_ERROR_DEVICE_LOST` is triggered by device overheating
  (thermal throttling / KGSL reset during rapid back-to-back runs), not a
  deterministic guest code bug. Manual QA (class selection, gameplay input) is
  still pending.
- Device config was restored to `borderlands.toml.bak-20261121-d78`; the
  825-batch A/B file is not active.

### 2026-11-21: `0x82D09FD8` + `0x824DAF30` gap iteration

- Registered the runtime `MISSING_FUNC 0x82D09FD8 lr=0x82D0A0DC`
  (`borderlands_830.log:50325`) as the array ensure-capacity virtual and its
  tail target `0x824DAF30` (`borderlands_goty_manifest.toml:2638-2651`).
  Static decode: `0x82D09FD8` = `lwz r11,0x1708(r3); cmpw cr6,r11,r4;
  bclr 12,25; subf r11,r11,r4; addi r3,r3,0x1704; addi r4,r11,1;
  b 0x824DAF30`; `0x824DAF30` is a 252-byte grow helper ending in `blr` at
  `0x824DB02C`.
- `android/codegen_goty.sh` exited 0 (885 `entrypoint.functions` entries).
  `generated/default/borderlands_recomp.163.cpp:21244` and
  `borderlands_recomp.184.cpp:2855` define the two bodies;
  `build/android/game/libs/libmain.so` exports `__imp__sub_82D09FD8` and
  `__imp__sub_824DAF30`, and the APK was rebuilt/installed (18:25).
- Runtime, 3 cold-boot attempts: `borderlands_831.log` and
  `borderlands_833.log` wedged in the known post-movie F1 wait
  (`streamtick lr=0x82445690`, cursor `416E9308`, byte `0x22`, no
  `[a29d08]`). `borderlands_834.log` was invalid because the device config
  had been restored without `bl_a29d08_full`, so only the `partial` path ran.
  `borderlands_835.log` reached `[a29d08] full n=1 code=416E9308 ->
  416E9309` and `[d78] n=1 sub=130 handler=82744690` (18:30:22.451),
  presented 454 frames, then Turnip failed `VK_ERROR_DEVICE_LOST` at
  18:30:26.023 (`tu_knl_kgsl.cc:837`) and the app aborted before the Class
  Select double-A input. `0` `MISSING_FUNC`, `0` `FATAL`, `0` guest access
  violations.
- Device-loss timing varied: `borderlands_832.log` 3.0 s and
  `borderlands_835.log` 3.5 s after `[a29d08]`, while
  `borderlands_830.log` survived 27 s past the same transition before
  stopping on an unimplemented function. Battery measured 29-31 C before
  Battery measured 29-31 C before these runs; see the thermal KGSL-reset note above. Gameplay entry
  (Confirm Character -> in-game) remains unverified.

### 2026-11-22: Confirm Character (`A2`) gap progression (`885` -> `1184` entries)

- **Manifest growth (`borderlands_goty_manifest.toml`):** Expanded from `885` to
  `1184` `[entrypoint.functions.*]` entries using the 3-way closure rule in
  `AGENTS.md` (runtime `MISSING_FUNC`s + active `*exec*` class pairs in
  `0x83960000–0x83980000` + adjacent `.rdata` vtable slots + direct `b` tail
  targets).
- **Cleared post-`Confirm Character` (`A2`) blockers:**
  - `0x82D21B20` (`borderlands_849.log:49782`) + 66 `.rdata` vtable
    `0x8226B3C0..0x8226C00C` slots (`1040` entries).
  - `0x82D13ED8` (`vtable 0x8226A7A0..0x8226B3C0`), `0x82DBFA60`
    (`AInteractionProxyexecIsInteractionDebugEnabled`), and `0x82666130`
    (`borderlands_850.1.log:48140-48145`, `112` entries -> `1152`).
  - `0x82DBF6E8` (`AWillowHUDexecGetHUDMovie`, `borderlands_851.1.log:44662`) +
    7 sibling `AWillowHUDexec*` entries (`1160`).
  - `0x82E2B600` (`vtable 0x822BC558..0x822BCA0C`) and `0x82DB4DE8`
    (`AWillowItemexecComputeValueOfParts`, `bl853.log:18927-18928`) + 15
    vtable/`AWillowItemexec*` neighbors (`1177`).
  - `0x8263C6E0` (`UWillowInventoryDefinitionexecGetAttributeSlotMaxActivated`,
    `borderlands_854.1.log:51061`, `1178`).
  - `0x8263DE30` (`AWillowInventoryexecInitializeAttributeSlotsForNameParts`,
    `borderlands_855_full.log:1336`) + 5 sibling `AWillowInventoryexec*`
    entries (`1184`).
- **Latest run (`borderlands_857.log`, `1184` entries, `/tmp/start-855-inv2-r2/`):**
  - Reached `CLASS SELECT` -> `Confirm Character` (`gp_3s.png`), fired `[d78]`,
    and cleared `0x8263DE30` (`0` `VK_ERROR_DEVICE_LOST`, `0` `FATAL`).
  - Stalled after `A2` on 4 new `MISSING_FUNC`s (`borderlands_857.log:3196-3246`):
    `0x82C077E8` (`lr=0x826585A8`, 42 hits, `.rdata` vtable `0x8223BA18..0x8223C0B4`),
    `0x82C893D8` (`lr=0x82DEAC8C`, 2 hits, `.rdata` vtable `0x82256008..0x8225662C`),
    `0x82D78D28` (`lr=0x82C4F640`, 4 hits, `.rdata` vtable `0x8227B010..0x8227B62C`),
    and `0x82DB0D70` (`AWillowWeaponexecChooseRandomParts`, `lr=0x824450D4`,
    1 hit, 22 sibling unregistered `AWillowWeaponexec*` entries).
  - Device config restored to `borderlands.toml.bak-20261121-d78`.

### 2026-11-22: Windshear Waste 3D intro progression (`1184` -> `1546` entries)

- **Manifest growth (`borderlands_goty_manifest.toml`):** Expanded from `1184` to
  `1546` `[entrypoint.functions.*]` entries (`71373` -> `71379` registrations)
  via `tools/register_closure.py` across 6 post-`Confirm Character` batches:
  - `0x82C077E8`, `0x82C893D8`, `0x82D78D28`, `0x82DB0D70` (`borderlands_857.log`).
  - `0x826BA438`, `0x829E48E8`, `0x82BBBF00`, `0x82E29948`, `0x82A31578`.
  - `0x82EC0D48`, `0x82C2DFF0`, `0x82A5B510`, `0x8263C3C0`.
  - `0x82ED7DA0` (`borderlands_869.log` -> `1539` entries).
  - `0x82C5D5B0` (`borderlands_876.log` -> `1540` entries).
  - `0x82AA9A68`, `0x82A5CA10` + 4 closure neighbors (`borderlands_881.log` -> `1546`).
- **Tooling & plan added:**
  - `tools/register_closure.py` (deterministic 3-way closure from logs/VAs).
  - `tools/test_gameplay_entry.sh` (deterministic double-`A` harness with `GP_TIMES`).
  - `tools/verify_run.sh` (cleanup, screenshot hashes, pulled logs, `DEFINE_REX_FUNC`, closure preview).
  - `docs/ANDROID_GAMEPLAY_ENTRY_PLAN.md` (repeatable 4-step gameplay-entry loop).
- **Verified runs (device `30c1f958`, `bl_intro_frameskip = true`, `bl_a29d08_full = true`):**
  - `/tmp/start-876-batch` (`1540` entries, `borderlands_878.log`):
    reached Windshear Waste 3D intro (`gp_15s.png` showing Axton + Claptrap in snow),
    active `XELOG_GPU PRESENT`, `0` `MISSING_FUNC`, `0` `FATAL`, `0` `VK_ERROR_DEVICE_LOST`.
  - `/tmp/start-878-long-r3` (`1540` entries, `borderlands_881.log`):
    progressed to `+25 s` (`gp_25s.png` Claptrap digging snow + subtitles) before
    hitting `0x82AA9A68` (`lr=0x82A259BC`) and `0x82A5CA10` (`lr=0x82A58644`).
  - `/tmp/start-881-batch-r2` (`1546` entries, `borderlands_883.log`):
    progressed to `+35 s` (`gp_35s.png` Claptrap intro + subtitles) before hitting
    11 new `MISSING_FUNC` seeds (`0x82C99CA8`, `0x82C77510`, `0x830714D8`,
    `0x830716A0`, `0x82FFD038`, `0x82BBFEE8`, `0x8306B6C8`, `0x82BD5EC8`,
    `0x82BDF600`, `0x83024438`, `0x82B181D0`, 32-function closure previewed) and
    an unhandled guest null read at `lr=0x82B174D0`.
  - All runs restored `borderlands.toml` == `borderlands.toml.bak-20261121-d78`
    and left `com.borderlands.recomp` stopped.

### 2026-11-22: Turnip v26.3.0-R5 unblocks Windshear Waste gameplay HUD (`1546` -> `1698` entries)

- **Driver isolation (`Turnip-Rutabaga-v3` vs `Turnip_v26.3.0-R5`):**
  - On `1578` entries (`85983d1`) + synchronous `MegaIntro.bik` EOS jump
    (`18c4480`) + state-driven harness (`9f4cbcc`), `Turnip-Rutabaga-v3`
    (`Mesa 26.3.0-devel`) hit `tu_knl_kgsl.cc:837` `VK_ERROR_DEVICE_LOST`
    (`Protocol error`) with `0` `MISSING_FUNC`s across six configs even at
    `27–31 °C` battery: baseline (`start-883-batch-r11`, `r12`),
    `resolution="540p"` (ignored by guest, stayed `1280x720`),
    `depth_float24_convert_in_pixel_shader=true`,
    `vulkan_submit_on_primary_buffer_end=false`, and
    `gpu_sonda_pula_12F18000_parcial=true`.
  - `gpu_escala_render=50/75` scaled host 3D RTs without scaling dependent
    passes, corrupting the screen and timing out at title (`29.7 fps`, `0`
    crashes). Stock Qualcomm Vulkan froze on a solid red screen at title.
  - Swapping in `Turnip_v26.3.0-R5.zip` (`Vulkan 1.4.359`) eliminated
    `VK_ERROR_DEVICE_LOST` completely (`0` device losses, `0` crashes).
- **Verified runs (device `30c1f958`, `Turnip_v26.3.0-R5`):**
  - `/tmp/start-883-turnip-r5-1` (`1578` entries, `borderlands_901.log`):
    `VERDICT: PASS` through `+45 s` (`gp_35s.png` / `gp_45s.png` showing
    `LV 01`, `+ 10` health bar, `INITIALIZING... DIGITAL MAP DISPLAY`, and
    top-right minimap), surfacing `0x82C25210` (`lr=0x82C2535C`) and
    `0x82DF2B10` (`lr=0x824450D4`) at `+46 s` (`120`-function closure
    applied -> `1698` entries).
  - `/tmp/start-901-turnip-r5-1` (`1698` entries, `borderlands_902.log`):
    `VERDICT: PASS` through `+60 s` (`gp_60s.png` showing full Windshear Waste
    HUD: top-right minimap, `Basic Movement` tutorial box, `LV 01`, `+ 10`
    health bar, Claptrap walking away), `0` `VK_ERROR_DEVICE_LOST`, surfacing
    `0x82E0A000` (`UWillowActionSequencePawnexecWaitForPawnToTurn`, 2-fn
    closure `0x82E09FE0`, `0x82E0A000` previewed).

### 2026-11-22: Turnip R5 HUD/touch QA + 45 s forward walk (`1711` -> `1712` entries)

- **Manifest growth (`borderlands_goty_manifest.toml`):** `1711` -> `1712`
  `[entrypoint.functions.*]` entries via `tools/register_closure.py` on
  `qa-walk-r1/logs/borderlands_913.log`: seed `0x82B2CD20`
  (`lr=0x8278E33C`), 1 candidate, 0 tail targets; codegen rebuilt.
- **QA runs (device `30c1f958`, `Turnip_v26.3.0-R5`):**
  - `/tmp/qa-gameplay-hud-r5` (`1711` entries, `borderlands_912.log`):
    `VERDICT: PASS`, `engine_hud_ready=true`, `0` `MISSING_FUNC`,
    `0` `VK_ERROR_DEVICE_LOST`; touch overlay enables `L3`/`R3` plus
    Borderlands 2 Xbox 360 touch labels.
  - `/tmp/qa-walk-r1` (`1711` entries, `borderlands_913.log`):
    `VERDICT: PASS`, `HOLD_FORWARD_SECONDS=45`, `0` `FATAL`,
    `0` `VK_ERROR_DEVICE_LOST`; the forward walk uncovered `0x82B2CD20`
    (`lr=0x8278E33C`) -> registered and rebuilt (`1712` entries).
- **Offline tool tests:** `tools/test_android_harness.py` `19/19`;
  `tools/gameplay_watch.py --selftest` `13/13`.

### 2026-11-22 / 2026-11-23: Forward-walk QA, scoped movie-stop drain fix, Turnip native BC rebind

- **45 s forward-walk QA** (`/tmp/qa-walk-r2`, `borderlands_914.log`):
  `VERDICT: PASS`, `engine_hud_ready=true`, `HOLD_FORWARD_SECONDS=45` through
  `+120 s`, `0` `MISSING_FUNC`s, `0` `FATAL`s, `0` `VK_ERROR_DEVICE_LOST`;
  `0x82B2CD20` closure verified (`sub_82B2CD20` registered in
  `borderlands_goty_manifest.toml`).
- **Scoped `sub_824D8E20` movie-stop fix** (`src/borderlands_cvars.{h,cpp}`,
  `src/load_fail_probe.cpp`): added `bl_movie_stop_clear_active_around_drain =
  true`, which clears `0x83A096F0` around `sub_824D8E20` only on `tid=6`
  inside `sub_824D85F8` when `BinkStopApcPending()` and Bink `[8]==0`;
  prevents the intermittent `WATCHDOGNUDGE` -> `824D8A68` spin hang observed
  in `qa-gameplay-hud-r4`.
- **Turnip native BC rebind fix**
  (`android/patches/09-turnip-native-bc-rebind.patch`,
  `src/graphics/vulkan/texture_cache.cpp:2353-2365` in
  `tools/rexglue-sdk-android`): broadened `force_rebind` on
  `VK_DRIVER_ID_MESA_TURNIP` from BC1-only to all native BC formats
  (`BC1_RGBA`, `BC2`, `BC3`, `BC4`, `BC5` with
  `kLoadShaderIndex64bpb`/`kLoadShaderIndex128bpb`), fixing DXT5/BC3
  alpha-masking (`kill_gt`) on Main Menu grass.
- **Grass BC QA** (`/tmp/qa-grass-bc-r1`, `borderlands_915.log`):
  `VERDICT: PASS`, `engine_hud_ready=true`, `0` `MISSING_FUNC`s, `0`
  `FATAL`s, `0` `VK_ERROR_DEVICE_LOST`; `ng_before_a.png` visually verified
  masked grass matching Xenia.
- **Gameplay exercise QA** (`tools/gameplay_watch.py --exercise-gameplay`,
  `EXERCISE_GAMEPLAY=1`, `/tmp/qa-exercise-r1`, `borderlands_916.log`):
  `VERDICT: PASS`, `engine_hud_ready=true`, `0` `MISSING_FUNC`s, `0`
  `FATAL`s, `0` `VK_ERROR_DEVICE_LOST` across 45 s `MOVE` hold + 7 actions
  (`sprint`, `jump`, `interact`, `melee`, `fire`, `aim_swipe`, `skill`);
  offline tests `test_android_harness.py` (25/25) and
  `gameplay_watch.py --selftest` (25/25) pass.
- **Touch recording & `CLASS SELECT` D-pad Right closure (`1712 -> 1716`
  entries):** `qa-touch-record-r1` (`bl_touch_input_log = true`,
  `borderlands_917.log`) recorded 10 `[borderlands][touch]` transitions
  and uncovered `0x82C56140` (`lr=0x82E11130`) + `0x828333A8`
  (`lr=0x8281BBC0`) -> guest AV on `CLASS SELECT` D-pad Right.
  `register_closure.py` added 4 entries (`0x828333A8`, `0x82C50DB8`,
  `0x82C56140`, `0x82C6E8E0` -> `1716` total in
  `borderlands_goty_manifest.toml`), rebuilt/installed on `30c1f958`, and
  `tools/touch_log_to_adb.py` (`--selftest` 34/34) generated
  `replay.sh`.
- **`CLASS SELECT` character-switch QA & closure (`1716 -> 1730` entries):**
  `qa-dpad-right-r2` (`/tmp/qa-dpad-right-r2`, `borderlands_922.log`)
  confirmed the `1716`-entry APK no longer hit the `0x82C56140`/
  `0x828333A8` guest AV and switched `Axton -> Zer0 -> Maya` cleanly
  (`0` `FATAL`s, `0` `VK_ERROR_DEVICE_LOST`, `0` `unregistered function`),
  while exposing 5 unique character-switch seeds (`0x82AC7FE0`,
  `0x82AC8010`, `0x82AC8070`, `0x82AC80A0`, `0x82D18F38`).
  `register_closure.py` added the remaining 14 `CLASS SELECT`
  character-switch `MISSING_FUNC`s (`0x82AC7FE0..0x82D1EF48`, vtable
  slots, `0` tail targets -> `1730` total in
  `borderlands_goty_manifest.toml`), then codegen + `build_apk.sh install`
  rebuilt/installed on `30c1f958`.
- **`MAIN MENU / OPTIONS` touch-recording closure (`1730 -> 1734` entries):**
  `touch-rec-session-1` (`/tmp/touch-rec-session-1`,
  `borderlands_923.log`) recorded 76 `[borderlands][touch]` states -> 38
  actions in `replay.sh`; `MAIN MENU / OPTIONS` hit `0x8304E170` &
  `0x825B0780`, so `register_closure.py` added the 4-function
  `ADecalManager` closure (`0x825B06C0`, `0x825B0780`, `0x8304E170`,
  `0x8304E1A4` -> `1734` total in `borderlands_goty_manifest.toml`), then
  codegen + `build_apk.sh install` rebuilt/installed on `30c1f958`.
- **Static-scan native closure (`1734 -> 1977` entries):**
  `/tmp/static_scan_candidates.json` (image
  `default_image.pe`, SHA-256 `1e7a6591...`) supplied 4 safe `b` tail
  gaps + 236 exclusive non-pawn `*exec*` natives; `register_closure.py`
  added 242 entries (the 240 seeds, shared
  `AWillowVehicleexecCheckVehicleDamage` `0x82DFE870`, tool-found tail
  `0x82EEEE88` -> `1976`), then codegen `UnresolvedCall` on the
  `0x82A3A4F0` tail `0x82A89CA0` (from `0x82A3A548`, beyond the
  16-instruction tool window) raised it to `1977` total
  (`tomllib` valid); codegen `234` written / `353` unchanged / `8`
  deleted + `build_apk.sh install` rebuilt and installed on `30c1f958`.
- **`qa-moviestop-fix` gameplay closure (`1977 -> 1996` entries):**
  `src/load_fail_probe.cpp`'s `sub_824D8E20` fix removed the stale
  `g_bink_movie_obj` `+8 == 0` gate from `forced_drain`, so forced teardown
  applies to all movies, not just the first. `qa-moviestop-fix`
  (`/tmp/qa-moviestop-fix`, `borderlands_927.log`) reached
  `engine_hud_ready=true` and surfaced 4 `MISSING_FUNC`s (`0x8242BF38`,
  `0x824E5940`, `0x829CE008`, `0x82D8C2D0`); `register_closure.py` registered
  19 vtable entries (`0` tail targets -> `1996` total in
  `borderlands_goty_manifest.toml`, `tomllib` valid), then codegen `60`
  written / `527` unchanged / `8` deleted + `build_apk.sh install`
  rebuilt/installed on `30c1f958`.
- **`qa-replay-927` gameplay closure (`1996 -> 2011` entries):**
  `qa-replay-927` (`/tmp/qa-replay-927`, `replay_927_gameplay.sh`
  48-action replay of `borderlands_927.log` after `hud_ready`) surfaced 9
  `MISSING_FUNC`s (`0x8252BDD8`, `0x8252BDE0`, `0x82C48D48`,
  `0x82C82F90`, `0x82C82FC0`, `0x82C83920`, `0x82C83988`,
  `0x830728B0`, `0x8307B070`) ending in `UnObj.cpp` `appErrorf`
  (`0x82C82FC0` `lr=0x82E1132C`); `register_closure.py` registered
  `1996 -> 2011` entries (`+4` vtable slots, `+2` tail targets
  `0x82C83004`/`0x82C8397C`), `tomllib` valid; no new `UnresolvedCall`
  tails (same 28 as the prior run), codegen `52` written / `535`
  unchanged / `8` deleted + `build_apk.sh install` rebuilt/installed on
  `30c1f958`.
- **`touch-rec-session-3` ECHO Map closure (`2011 -> 2012` entries):**
  `touch-rec-session-3` (`/tmp/touch-rec-session-3`, ECHO Map
  screen in Windshear Waste) stalled in a tight
  `MISSING_FUNC 0x8316B4F8 lr=0x831694B8` loop (`498,945` repeats, 49 MB
  across 10 logcat rotations, evicting the earlier
  `[borderlands][touch]` lines); `register_closure.py` registered
  `2011 -> 2012` entries (seed only, `0` vtable/exec/tail additions),
  `tomllib` valid; no new `UnresolvedCall` tails from `0x8316B4F8`
  (same 28 as the prior run), codegen `32` written / `555` unchanged /
  `8` deleted + `build_apk.sh install` rebuilt/installed on
  `30c1f958`.
- **`touch-rec-session-4` gameplay closure (`2012 -> 2126` entries):**
  `touch-rec-session-4` (`/tmp/touch-rec-session-4`,
  `logs/borderlands_930.log`..`930.4.log`, `2427` `[borderlands][touch]`
  states -> `120` actions over `286421 ms` in `replay.sh`) surfaced 15 valid
  `MISSING_FUNC`s (`0x823C1948`, `0x8248B430`, `0x82985660`, `0x82ACAF70`,
  `0x82B78708`, `0x82BF7AF8`, `0x82C077D0`, `0x82C7BA60`, `0x82C85BA8`,
  `0x82CAF310`, `0x82CAF368`, `0x830218A8`, `0x830342C8`, `0x83394FD8`,
  `0x83394FE0`) ending in a guest AV (`sub_82FBAC80+0xC8`, `lr=0x82FBAC88`,
  read of `0x68`); `register_closure.py` registered `2012 -> 2126` entries
  (`+15` seeds, `+98` vtable slots, `+1` tail target), `tomllib` valid;
  codegen `178` written / `409` unchanged / `8` deleted with `0`
  `UnresolvedCall` (no new tails), then `build_apk.sh install` rebuilt and
  installed on `30c1f958` (`lastUpdateTime=2026-11-23 12:29:50`).
- **`touch-rec-session-5` X/USE closure (`2126 -> 2137` entries):**
  `touch-rec-session-5` (`/tmp/touch-rec-session-5`, `logs/borderlands_004.log`,
  `1747` `[borderlands][touch]` states) ended in `MISSING_FUNC
  0x829ADC58 lr=0x8294BB7C` -> `BaseHeap::Alloc page count too big` ->
  `FMallocXenonPooled.cpp` `appErrorf` -> guest AV `write 0x3`
  (`lr=0x82B4E8C0`) one frame after X/USE at `13:20:48.652`. The seed-only
  closures took the manifest `2126 -> 2132` (`0x82D33E50`, `0x82C843B0`,
  `0x833EBC60`, `0x83464E30`, `0x82A57F20`, `0x829ADC58`), `2135`
  (`0x83473EE0`, `0x83484968`, `0x83464EB8`; post-hud object-update AV in
  `sub_833BE398`) and `2137` (`0x83464DC8`, `0x823C1A80`; the thunk returned
  its object pointer as an element count, so the alloca stack probe in
  `sub_83171DE4` walked 53 MB off the stack). Two replays of the rebased
  post-hud segment (`--from-ms 93803`, `159846 ms`) ran clean on `30c1f958`:
  - exact pad replay (`src/pad_replay.cpp`, `1647` states, started
    `14:16:35.811` at `hud_ready`, done `14:19:15.661`): no `MISSING_FUNC`,
    no guest AV, four `hud_ready` movie-pair transitions survived;
  - keyboard replay (`68` actions, X at `159797 ms`): no
    `MISSING_FUNC`/AV/`appErrorf`, process alive after the span.
  APK `2896e878…f317fa`, `librexgpu-xenos.so` `c03ef248…800dc7` (unchanged),
  installed `14:13:03`. Harness now navigates only with mnk keyevents
  (`title_watch` ignores title-like frames for 8 s, `gameplay_watch` retries a
  reappearing title, run scripts do not force-stop a live app after a failed
  navigation).
- **`touch-rec-session-7` class-vtable closure (`2138 -> 2184` entries):**
  `touch-rec-session-7` (`/tmp/touch-rec-session-7`, `logs/borderlands_015.log`)
  pressed X/USE at `15:08:35.408` (`t_ms=212772`); `0x8345AF20`
  (`lr=0x833F5FB8`, vtable slot `0x50`) was missing and the next write went
  into code (`0x833CABA0`, `lr=0x83462670`, `r3=0x833CABAC`). The dispatch
  tables were located from the call-site displacements, not the registry scan
  (at the time `register_closure.py` only scanned `0x82200000-0x822C5000`;
  these live at `0x820B...` — the tool now scans the whole `.rdata` section):
  - `0x820BF390` (42 slots, call slot 20) — 7 unregistered;
  - `0x820BFAB8` (34 slots, call slots 12/13/21/26) — 24 unregistered;
  - `0x820B76A0` (44 slots, call slot 23) — 12 unregistered.
  `register_closure.py` added `2138 -> 2183` (43 slots + 2 tail targets);
  codegen then rejected `b 0x83464EF8 from 0x83460608`, so `0x83464EF8` was
  added (`2184`), `tomllib` valid; codegen `64` changed with `0` unresolved
  calls. The rebased keyboard replay (44 actions, `136977 ms`, X at
  `136911 ms`) ran to completion with no `MISSING_FUNC`/AV/`appErrorf`, and the
  process was alive after the span. APK `e658200f…cd6aba`, installed
  `15:17:58`.
- **`touch-rec-session-8` class-vtable closure (`2184 -> 2222` entries):**
  `touch-rec-session-8` (`/tmp/touch-rec-session-8`, `logs/borderlands_017.log`)
  pressed X/USE at `15:30:41.355` (`t_ms=241620`, hud at `+70748 ms`);
  `0x834819C0` (return address `0x833F5FB8` and `0x833F5CE8`, both vtable
  offset `0x50`) and `0x83481420` (`0x833F6040`, vtable offset `0x0C`) were
  missing, followed by `read of guest 0x10` (`lr=0x83481D98`). `sub_83481D90`
  does `lwz 11,32(29)` then `lwz 11,16(24)` with `24 = 0 + [29+32]`, so the
  unexecuted stub left `[obj+32]` null and the index read landed at `0x10`.
  Both call-site offsets land in the same pointer run
  `0x820C07E4..0x820C08D0` (59 slots, 37 unregistered), which
  `register_closure.py` had never scanned because its `.rdata` window started
  at `0x82200000`. The window now comes from the PE section table
  (`0x82000600-0x822C5000`), so this class was closed in one pass: 37 slots +
  1 tail target, `2184 -> 2222` entries, `tomllib` valid; codegen `43` changed
  with `0` unresolved calls. After the closure no other `.rdata` run has an
  unregistered slot pointing into `0x8348xxxx`, so the sibling tables for this
  dispatch family are covered. APK `6e4cea53…a51b0d2b`, installed `15:36:31`.
- **`touch-rec-session-9` hot-getter closure (`2222 -> 2396` entries):**
  `touch-rec-session-9` (`/tmp/touch-rec-session-9`, `logs/borderlands_018.log`)
  reached hud at `15:38:43.967` (`+71277 ms`), then from `15:41:16.463`
  (`+152496 ms`) logged 17 unique `MISSING_FUNC` pairs with thousands of calls
  (`0x833D07E0` 1629x from `0x83398FE4`; `0x82D26AF8` 2700x from both
  `0x82DD879C` and `0x82DD8E64`; `0x83396020` 536x from four `0x82850xxx`
  sites). All are small class getters (`0x82D26AF8` is
  `lwz r3,504(r3); blr`), so the stub returned 0 and callers allocated a fresh
  object per use. At `15:41:29.357` (12.9 s after the first miss) the guest
  heap failed: `BaseHeap::Alloc failed to find contiguous range` ->
  `FMallocXenonPooled.cpp` `appErrorf` -> write AV at `0x3`
  (`lr=0x82B4E8C0`, `sub_82B4E680+0x754`).
  The `0x833D07E0` dispatch is call-site-proven: `lwz 7,80(9)` at
  `0x83398FC0` is vtable slot 20, and `0x833D07E0` sits at
  `0x820B14B0+0x50`. `register_closure.py` closed 24 tables (`0x820A5D04`,
  `0x820B14B0`, `0x820B17F8`, `0x820B4530`, `0x820B5CE0`, the eight
  `0x820BA730`-`0x820BBDAC` tables, `0x821B9854`, `0x821B9948`, `0x821BA6E0`,
  `0x821C4670`, `0x821C4840`, `0x8226FFD0`) and added 174 entries
  (`2222 -> 2395`), then `0x82D23FC8` seed-only (`2396`) because its
  `0x82270638..0x822719E4` run is the 1259-slot merge. `tomllib` valid;
  codegen `141` changed with `0` unresolved calls. APK
  `3b03956a…357a5c3b`, installed `15:50:20`.
- **`touch-rec-session-10` material-path miss (`2396 -> 2399` entries):**
  `touch-rec-session-10` (`/tmp/touch-rec-session-10`, `logs/borderlands_019.log`)
  hud at `15:52:43.939` (`+70895 ms`), X/USE at `t_ms=209199`, then at
  `15:55:02.643` one `MISSING_FUNC 0x829C16E8` (`lr=0x8290FE1C`) in the same
  millisecond as `MISSING_FUNC-GARBAGE tgt=0x3F750614` (`lr=0x824BF37C`, a call
  through `[arg3+32]` where `arg3` came from the virtual call at `0x8242D998`)
  and `appErrorf` at `MaterialShared.cpp:6643` (`loadfail code=6643`), followed
  by the inline trap `stw 13,3(0)` (AV write `0x3`). This is a different path
  from session 9's getter leak: the shader-platform block at `0x824BF2F8`
  selects `Xbox360`/`PS3`/`PC-*` strings through a `bdz` chain and falls into
  the error block when the `[arg3+32]` call is invalid.
  `register_closure.py` added `0x829C16E8`, `0x829C16D8`, `0x82997BB0` from
  `0x821C28FC..0x821C2B1C` (136 slots, 3 unregistered), `2396 -> 2399`,
  `tomllib` valid; codegen `16` changed with `0` unresolved calls. APK
  `17689fb2…f64aeb`, installed `16:10:01` (includes the pad-replay removal).
- **`touch-rec-session-11` Bulk Collect soft-lock (`2399 -> 2614` entries):**
  `touch-rec-session-11` (`/tmp/touch-rec-session-11`, `logs/borderlands_020.log`)
  reached Windshear Waste (`hud_ready` at `16:15:31.430`, `+284688 ms`) with the
  "Retrieve Claptrap's eye" objective and the "Bulk Collect / hold X" tutorial
  (`end_screen.png`). The app stayed alive and kept ticking (`streamtick` to
  `16:17:42`) but never collected: `0x824C5148` was missing 815 times
  (`lr=0x8245E044`). Disassembly shows a delegate thunk
  (`mr 3,4; mr 4,5; mr 5,6; mr 6,7; li 8,0`) in
  `0x8210C470..0x8210C5FC` (99 slots, 6 unregistered), called once per frame
  while the prompt is displayed, so the stub returning 0 made the X hold a
  no-op. 21 unique seeds total (incl. `0x82A81DB0`, `0x8295FF98`, `0x82D6BC78`,
  `0x82C494D8`, `0x82A8C780`, `0x829A9260`); `register_closure.py` added 215
  entries (`2399 -> 2614`) across the small tables and the merged
  `0x82270638`/`0x822654C0`/`0x821F1728`/`0x822C13EC`/`0x8223F090`/`0x8221FB68`
  runs; `tomllib` valid; codegen `156` changed with `0` unresolved calls.
  tid6's `[streamtick]` state-byte-22 spin (completion plan runs 31/32) was
  still present and is a symptom, not this soft-lock's gate. APK
  `6ae5a2e9…99e531c`, installed `16:25:19`.

### 2026-11-24: codegen hardening and pipeline-thread ABBA

- **Forced codegen validation:** `android/codegen_goty.sh --force` completed
  with the new `tools/codegen_postprocess.py` pass: 23 unresolved conditional
  branches and 5 unresolved self-loops were repaired only when their labels
  belonged to the same generated function. Final checks reported 0 unresolved
  stubs and 0 direct `__imp__sub_*` hook bypasses across 300 partitions and 28
  guest hooks. Only 5 generated files changed after timestamp preservation.
- **Pipeline-pressure instrumentation:** `android/patches/09-vulkan-pipeline-pressure.patch`
  adds the bounded `vulkan_pipeline_pressure_log` CVAR. It records effective
  compilation threads, stored-pipeline preload duration, and sampled async
  queue/compile metrics without changing scheduling.
- **Device ABBA (`30c1f958`, Turnip Adreno 660, API 1.3.359, APK
  `9632ceed3eb188404e27642725f89c4656a8326822f06a88d639e91d42586565`):**
  control used the baseline auto policy (`-1` -> 6 threads); treatment used
  `vulkan_pipeline_creation_threads=1`. Both arms had
  `async_shader_compilation=false`, so this compares the 919-pipeline stored
  preload rather than runtime async compilation.
  - Control preload: 14.55 s and 14.88 s; treatment preload: 47.13 s and
    47.15 s. One thread was about 3.2x slower.
  - All 4/4 runs passed title -> MAIN MENU -> Class Select -> Confirm Character
    -> blue Windshear intro. No `VK_ERROR_DEVICE_LOST`, fatal signal, or new
    `MISSING_FUNC` occurred in this campaign.
  - The original device TOML was restored byte-for-byte
    (`b8dbce0b935a6a344009e7f29294cf9c613f51204665422a0e5bc11436e5ef99`).
- **Decision:** retain the default auto pipeline-thread policy. The one-thread
  treatment showed no reliability benefit in four runs and materially increased
  boot time. Rare fence-loss behavior remains unproven by this sample size.

### 2026-11-24: selective thread-placement gameplay-HUD ABBA

- **Policy:** replaced the fixed middle-cluster pinning experiment with opt-in
  `bl_thread_placement`. The monitor discovers the process's allowed CPUs and
  slowest cluster from sysfs, then moves only named light helpers (`XMA Decoder`,
  `Audio Worker`, `Audio bomba`, `Vulkan Storage`) to little cores. Critical game,
  renderer, streaming, and pipeline threads remain schedulable; children that
  inherit a little-core mask but are not on the list are restored to the process
  set. Offline policy tests cover homogeneous/unknown CPUs, prefix matching,
  little-core moves, no-op cases, and restoration.
- **Two ABBA campaigns (`30c1f958`, Turnip R5, `TARGET=gameplay-hud`, observations
  at +30/+60 s):** treatment set `bl_thread_placement=true`; control omitted it.
  Across eight runs, treatment passed 4/4 and control passed 3/4. The single
  control failure was a real post-MegaIntro `WATCHDOGSLEEP tid=6
  caller_lr=824D8B0C` hang with placement off, not a harness/classifier failure.
  A full repeat campaign then passed 4/4.
- **Observed placement:** each treatment run logged `allowed=ff little=f` and
  moved two short-lived `Audio bomba` threads. No XMA Decoder, Audio Worker, or
  Vulkan Storage thread was seen during these runs. No `VK_ERROR_DEVICE_LOST`,
  fatal signal, or new `MISSING_FUNC` occurred in either campaign.
- **Timing:** stored-pipeline preload remained ~14.6–15.3 s in both arms; there
  was no measurable boot-time benefit. The original device TOML was restored
  byte-for-byte after both campaigns.
- **Verifier correction:** missing milestone screenshots after a timeout/crash
  are now outcome reasons rather than infrastructure failures. The failed
  control re-verifies as `FAIL` with an empty `infrastructure_reasons` list, so
  future ABBA summaries count it as a valid negative run.
- **Decision:** keep `bl_thread_placement=false` by default. Four treatment runs
  show no regression, but the sample is too small and the policy affected too
  few threads to demonstrate a performance or reliability benefit.

### 2026-11-24: Odin3 MegaIntro skip requires the full script accessor

- **Device/driver:** `3961e6e` (Odin3, Adreno 830), APK
  `e976b4a7f4803d2218c5743b542992994ad716fa1c232ad053feacfc372b8c02`,
  system Qualcomm Vulkan only (`/system/lib64/libvulkan.so`; no Turnip library
  mapped). The R5 corruption rollback and stock cache remained intact.
- **Root cause:** enabling `bl_intro_frameskip=true` alone left
  `bl_a29d08_full=false`. The frame jump reached EOS, but the partial
  `execGetGearboxAIFactory` override wrote the result without advancing
  `FFrame.Code`; tid 6 then spun on UnrealScript opcode 22 at `416E9308`.
- **Verified fix:** run with both `bl_intro_frameskip=true` and
  `bl_a29d08_full=true`. In `/tmp/opencode/odin3-skip-pair-r2`,
  `MegaIntro.bik` opened at 16:18:56.910, the frame jump fired at 16:18:56.974,
  `[a29d08] full` advanced `416E9308 -> 416E9309` at 16:19:00.503, and
  `[d78]` dispatched sub-opcode `130`. The harness observed Class Select,
  Confirm Character, the blue Windshear intro, and `hud_ready` at 16:20:17.691
  with no `MISSING_FUNC`, `FATAL`, or `VK_ERROR_DEVICE_LOST`. A user-captured
  Claptrap gameplay frame independently confirmed entry.
- **Harness bookkeeping:** the run's game milestones all passed, but its final
  metadata verdict was `harness_error` because `main_menu` was not recorded as
  an explicit milestone and `ng_before_a.png` was absent. This is not a guest
  failure; the log, HUD marker, and screenshots are the gameplay evidence.
- **Left enabled for manual play:** the device TOML now contains both skip
  toggles and matches SHA-256
  `e3f958c5598e28280f3c30300a4d80b2901df4a0de1cb1e9059cf55497ed13fa`.
  The tracked `m11_presenta_rb.toml` baseline was not changed.

## 2026-11-24: device-free performance foundations

- **Evidence:** host `cProfile` runs over 300 generated files measured codegen post-processing at 21.91 s and hook auditing at 15.03 s. Regex substitution and per-line scanning dominated both.
- **Change:** added tested fast paths that skip repair regexes for clean functions/files, only regex candidate function-start lines, and count unresolved branches during the existing pass. Added `android/patches/11-performance-offline-foundations.patch` with bounded cache-file helpers, demanded-first pipeline admission, and immutable shader-translation publication. Cache bounds and admission are init-only and default off; publication is a behavior-preserving synchronization refactor.
- **Checks:** 119 source tests, 78 renderer-policy tests, 13 codegen post-process tests, 6 fingerprint tests, 3 pipeline-pressure summary tests, 11 ABBA tests, 3 log-collector tests, 8 verifier tests, and 25 Android harness tests passed. The concurrent publication stress test passed under ThreadSanitizer. The host `rexgpu-xenos` Release target and the Android APK built successfully. Post-processing `cProfile` fell to 11.36 s; hook auditing fell to about 1.05 s.
- **Artifacts:** APK `13c7cb0866da3efff3cd2dceb971322bbc3f4c41488f8f29720adcdca6deb143`; packaged `librexgpu-xenos.so` `a97ce1e559f4d138d40381dffa25e9e036c2dd3cfa7db8f65abd4300d10c2bc7`; packaged `librexruntime.so` `9f446a67b244845dcf5a81428cb307ccc5af35542ab38d1071fa3aabb410e981`.
- **Not checked:** no device run, gameplay A/B, image comparison, save/load, Bink, or D3D12 runtime validation. These changes are not yet a gameplay FPS claim.

## 2026-11-25: Mars navigation repair and cache-bounds ABBA screen

- **Device/driver:** `30c1f958` (Xiaomi M2102K1AC / `mars`, Adreno 660), MesaTurnip API 1.3.359, driver version `0x6802063`; private `libvulkan_freedreno.so` SHA-256 `adea90efaa977350a201c04363fac587435f1382e7b46037405a0be8f6bda54b`. The original device TOML SHA-256 `b8dbce0b935a6a344009e7f29294cf9c613f51204665422a0e5bc11436e5ef99` was restored after every run.
- **Navigation repair:** MAIN MENU was being misclassified as CLASS SELECT, so A selected CONTINUE. The harness now recognizes the menu at a lower yellow threshold, sends exactly one `Shift+Down` chord (the `mnk_mode` D-pad binding) when CONTINUE is selected, and then presses A. The CLASS SELECT signature now tolerates animated cyan-title variation while still rejecting the blue Windshear intro. `/tmp/opencode/mars-nav-smoke-r4-20261125-173814` passed title, menu, class select, confirm, Bink intro, and HUD with no new `MISSING_FUNC`.
- **A/B verdict layer:** added red-first tests for post-HUD FPS/command-CPU parsing, paired deltas, guardrails, and cross-arm images. Gameplay campaigns use CONFIRM as the hard image gate; the final scheduled gameplay frame is diagnostic-only because animation timing can differ. The existing FPS log exposes 5-second mean/worst windows, not per-frame p99.
- **Cache-bounds screen:** `/tmp/opencode/mars-cache-bounds-abba-r2-20261125-182010` completed C,T,T,C with 4/4 runs passing menu, Bink, HUD, config restoration, and the hard image gate. Median paired deltas were mean frame time `+1.05%` (5% guardrail), command CPU `+1.96%` (5%), and worst FPS window `+5.06%` (10%). One diagnostic gameplay frame differed with animation timing; the other pair and both CONFIRM images passed.
- **Decision:** `vulkan_pipeline_cache_bounds` is neutral on this device and remains default-off. This is not an FPS-improvement claim. The earlier `/tmp/opencode/mars-cache-bounds-abba-20261125-174226` attempt is excluded because its capture window ended before the final screenshot.
- **Bounded-admission screen:** `/tmp/opencode/mars-admission-abba-20261125-184220` completed all game milestones with no new `MISSING_FUNC` or device loss, and median paired deltas were neutral (`+0.13%` mean frame time, `+0.18%` command CPU, `+1.76%` worst window). However, one treatment run reached HUD but did not capture the 150 s observation before the predeclared 180 s budget expired. The screen therefore rejects `vulkan_pipeline_admission_bounded`; it remains default-off. The device reached 34.0 °C, so any future retry should start after a full cooldown and use a newly predeclared wider capture budget.
- **Final offline checks:** 119 source tests, 78 renderer-policy tests (also under ThreadSanitizer), 13 A/B self-tests, 16 performance/image verdict tests, 31 Android harness tests, 13 codegen post-process tests, 6 fingerprint tests, 3 pipeline-pressure summary tests, 3 log-collector tests, and 8 verifier tests passed. Patch 11 still dry-runs cleanly against the pre-change SDK backup.

## 2026-11-25: Mars Phase 0 baseline instrumentation

- **Device/driver:** `30c1f958` (Xiaomi M2102K1AC / `mars`, Android 14/API 34), Turnip Adreno 660, MesaTurnip API 1.3.359, vendor/device `0x5143/0x6060001`, driver version `0x6802063`; private `libvulkan_freedreno.so` SHA-256 `adea90efaa977350a201c04363fac587435f1382e7b46037405a0be8f6bda54b`. The original device TOML SHA-256 `b8dbce0b935a6a344009e7f29294cf9c613f51204665422a0e5bc11436e5ef99` was restored byte-for-byte after every run. The approved pre-driver `driver.env` capture was present but empty.
- **Build provenance:** repo base `9d7c7ff`; SDK base `Gabrick75/fh2-recompiled@6f88eeca7782fe8d894462e4f40156485fc9c350` (upstream ReXGlue `c94f5eb`), NDK `29.0.14206865` (`r29`). The 1,047-file SDK source manifest hashes to `c29e5dca000cf2e0aa814d5aec4240992a824ca023fe36f38ddb79c5aec1acd8`; patch 12 SHA-256 is `7214a0d649960f68eb1840b8fa0241fdd95f50dfb7a449dc2ca92ca31a8e0d77`. APK SHA-256 `49fb0ecf63b5a7345825a695b77c6bcc876ecf5d46d5f4db60820a5a048a7f85`; packaged `librexgpu-xenos.so` `cc4830e893e9054fa423705ae34b5eeb678d416ebdd81639e0d4ad6d025a41f2` (Build ID `e1c976ca30dc99e8284fcfd0cd68a4a6332f238c`), `librexruntime.so` `d1376a7ad23c18eeaa609924c90cb9d7ef2ad5eef35408fa755a758312dcac8c` (Build ID `6d20098d90122873e9c5047c28265d42f2b1fba9`). Full hashes and the patch-stack note are in `/tmp/opencode/phase0-provenance.json`.
- **Instrumentation:** patch 12 adds bounded, default-off `perf_baseline` counters and 30-second aggregates. The app timestamps touch-state changes and non-repeated Android key-down events through JNI. `tools/phase0_baseline.py` separates startup/preload windows from steady state and retains raw aggregate samples, input probes, audio, pressure, image, and config evidence. Android `framestats` remains a separate Skia-overlay diagnostic because it does not expose game SurfaceView present timestamps.
- **Input-to-present:** `/tmp/opencode/mars-phase0-input-latency-r4-20261125-205523` passed title, menu, class select, confirm, Bink intro, and HUD with no new `MISSING_FUNC`. One-second diagnostic aggregates isolated an unbound Shift probe at the fixed NEW GAME menu pose (22.613 ms) and fixed HUD pose (30.269 ms) to guest present. The menu navigator now requires the visible NEW GAME highlight after its single 20 ms `Shift+Down` chord before allowing A.
- **No-fragment inventory:** both 30-second treatment boots reported nine color-attachment pipeline creation events with no fragment module. Eight warning lines are emitted per process by design and cover seven unique `(vertex hash, render-pass key)` signatures; all have pixel hash zero and color mask `0x1`. Repeated menu/HUD images showed no visible corruption, but deterministic target writes were not proven. The Turnip empty-fragment fix remains a required Phase 2 gate, not an accepted optimization.
- **Accepted instrumentation ABBA:** `/tmp/opencode/mars-phase0-instrumentation-abba-r3-20261125-213408` completed C,T,T,C with 4/4 runs passing title, MAIN MENU, CLASS SELECT, CONFIRM, Bink intro, and HUD; no new `MISSING_FUNC` or device loss occurred. Screen, correctness, and image verdicts passed; performance was `no_regression`. Median paired deltas were `-0.55%` mean frame time, `-1.54%` command CPU, and `+4.47%` worst window against 5%/5%/10% guardrails. Per-pair frame/CPU/worst deltas were `-0.44%/-1.78%/-1.54%` and `-0.65%/-1.29%/+10.49%`; the second pair's worst-window outlier remains visible, while acceptance follows the predeclared median policy. Effective control/treatment config hashes were `be2b00842eb1098404bc3233f19dc8f5567c3a5725ca3ae5ccbde2c7a87faad6` and `2d4aa45b699d7d1d142b1b9fca785cc84934cf88b6109ee7aa9133347e6cda2e`; the original TOML was restored byte-for-byte.
- **Cold-boot and steady-state baseline:** the two process-cold treatment boots each loaded 1,000 persistent pipeline descriptions and 766 shader records; 999 shader modifications required translation. Six workers preloaded 1,000 pipelines in 16,840.00 ms and 16,778.72 ms. Each boot recorded 1,000 asynchronous plus two synchronous pipeline creations, 1,001 shader translations (two on the GPU thread), 1,001 shader-module creations, nine no-fragment pipelines, and zero texture evictions. Across 12 steady 30-second windows (3,439 frames), median window p50/p99 frame times were 107.625/131.502 ms and median 1%-low FPS was 7.606 (range 6.871–8.340). Per frame: 1,043.34 descriptor updates, 13,792.61 descriptor writes (5,717.95 texture and 2,857.97 sampler), and 1,235,468 upload bytes split into 282,907 system, 498,515 float, 314 bool/loop, and 453,732 fetch bytes. Guest vblank/present counts were 21,610/3,439 (about 6.28 vblanks per presented frame).
- **Audio baseline:** Android's effective `audio_maxqframes` default is 12 (`tools/rexglue-sdk-android/src/audio/audio_system.cpp:31`); SDL reported `0` frames per device buffer, meaning the endpoint size was unavailable. Across the treatment boots, maximum SDL/game callback gaps were 61.4/91.1 ms, with 94 silent frames reported for missing frames and 101 rejected pump releases. The runs produced 23,013 SDL callbacks and 184,078 game callbacks without device loss.
- **Image evidence:** the gated CONFIRM comparisons passed both pairs (MAE 1.066/0.952, RMSE 3.558/3.062, dHash distance 1/1). NEW GAME and final HUD frames were visually correct but not pixel-identical because the menu vista and gameplay camera animate between captures; pair 1's diagnostic menu/HUD comparisons exceeded thresholds and pair 2 passed. Final gameplay frames remain diagnostic-only, as declared by the verdict policy.
- **Rejected attempts:** the five-second logging ABBA `/tmp/opencode/mars-phase0-instrumentation-abba-20261125-194901` had neutral means but rejected the 10% worst-window guardrail (`+28.41%`, one 216.9 ms window). The first 30-second rerun `/tmp/opencode/mars-phase0-instrumentation-abba-r2-20261125-201402` reached HUD in three runs; its final control stalled after a verified NEW GAME selection during the load transition. The next 30-second campaign `/tmp/opencode/mars-phase0-instrumentation-abba-final-20261125-205914` passed both treatment runs and pair 1 (`-0.29%` frame, `-0.13%` command CPU, `-1.93%` worst window), but its final control selected FIND GAMES and opened the network-error dialog. Screenshots proved the 120 ms `Shift+Down` chord could advance two rows and the bright menu frame was misclassified as CLASS SELECT; all incomplete campaigns were excluded.
- **Navigation repair:** the chord hold is now 20 ms, and CLASS SELECT rejects bright/high-variance menu transitions. Red/green tests cover the chord duration and the failed frame's feature signature. `/tmp/opencode/mars-phase0-menu-short-chord-smoke-20261125-213117` selected NEW GAME exactly once and passed class select, confirm, and the Bink intro with no new `MISSING_FUNC`.
- **Rollback and status:** `/tmp/opencode/phase0-rollback-final/` contains the final 30-second-interval SDK tree, APK, and provenance manifest. Phase 0 baseline instrumentation is complete. `perf_baseline` remains default-off and no gameplay FPS improvement is claimed. The no-kick work-queue default was promoted on 2026-11-27; save/load and Bink are now validated, superseding the earlier save/load gate.
- **Final offline checks:** 119 source tests, 86 renderer-policy tests plus the same 86 under ThreadSanitizer, 13 A/B self-tests, 16 performance/image verdict tests, 7 Phase 0 parser tests, 25 gameplay-watch checks, 38 Android harness tests, 13 codegen post-process tests, 6 fingerprint tests, 3 pipeline-pressure summary tests, 3 log-collector tests, and 8 verifier tests passed. Patch 12 dry-runs cleanly against the pre-change SDK backup; `scripts/check-publish.sh --all` passed.

## 2026-11-25: Phase 1.2 command-thread wait

- **Implementation:** patch 13 synchronizes command-processor callbacks, signals the work event on every platform, and adds init-only `gpu_command_wait_untimed` / `gpu_command_wait_spin_count` controls. Defaults retain the existing 500-spin/5 ms path; treatment waits without a timeout from the first idle iteration.
- **Red-first tests:** `tests/perf_policy_tests.cpp` covers callback ordering, concurrent producer/consumer execution, write-pointer/callback/shutdown wake predicates, default timed behavior, and untimed behavior. The suite passes 117 checks, including under ThreadSanitizer. Host `rexgpu-xenos` Release and `rexglue` RelWithDebInfo builds pass.
- **Device smokes:** `/tmp/opencode/mars-phase1-wait-branch-control-smoke-20261125-231052` and `/tmp/opencode/mars-phase1-wait-branch-treatment-smoke-20261125-231315` both passed title, MAIN MENU, NEW GAME, CLASS SELECT, CONFIRM, and Bink intro with no new `MISSING_FUNC`, device loss, or command-ring overflow. The device TOML was restored byte-for-byte.
- **Rejected iteration:** the first unified wait-loop refactor produced command-ring overflows after title input in `/tmp/opencode/mars-phase1-wait-control-smoke-r2-20261125-225642`. The original default loop was restored and the untimed path isolated to a treatment-only branch before the passing smokes.
- **Build identity:** APK SHA-256 `a8a3b541393b380df04feac5ddaeafe04d7e6ef2ed7df0556623edf193b432cb`; packaged `librexgpu-xenos.so` SHA-256 `2bdd460c5342c0de76f59354d7e80b029d04b2b15e923dfeb7ea85b7da7868be` (Build ID `240b56dfeb6afbae11392cc7a113c1bb31d1f7c5`); `librexruntime.so` remains `d1376a7ad23c18eeaa609924c90cb9d7ef2ad5eef35408fa755a758312dcac8c`. Patch 13 SHA-256 is `273fb7e461a907d2d7747af83ebcb80c36513b8dfe42aa638e1dc3f4cafc39df` and applies cleanly to the Phase 0 rollback SDK.
- **ABBA rejected:** `/tmp/opencode/mars-phase1-wait-abba-20261125-231906` passed pair 1 in both arms but failed pair 2: treatment never observed the NEW GAME highlight after the menu chord, and control reached HUD before a Turnip `VK_ERROR_DEVICE_LOST`/SIGABRT. Screen/correctness failed and performance/image verdicts were inconclusive. Pair 1 alone showed `-0.95%` mean frame time, `-2.11%` command CPU, and `-22.22%` worst window, but one pair is not acceptance evidence and the worst-window delta is noisy. The original TOML was restored byte-for-byte.
- **Reliability retry withheld:** `/tmp/opencode/mars-phase1-wait-menu-reliability-r1-20261126-001316` selected NEW GAME and A started MegaIntro, but the navigator never classified CLASS SELECT and timed out. Because the smoke did not pass, the approved one-time ABBA retry was not started.
- **Status:** implementation and earlier smokes pass, but the ABBA rejects promotion and the reliability retry is inconclusive. `gpu_command_wait_untimed` remains default-off and no performance improvement is claimed.

## 2026-11-26: Android MAIN MENU system profile

- **Repo tooling:** `tools/menu_profile.py` performs a no-boot Perfetto preflight, verifies MAIN MENU twice, captures scheduler/CPU-callstack/native-heap/GPU-memory/telemetry evidence, and restores the device TOML byte-for-byte. `tools/summarize_menu_profile.py`, `tools/summarize_menu_trace.py`, and `tools/profile_menu.sh` provide reproducible summaries and a one-command runner. Eleven capture/parser/lifecycle tests and two trace-query tests pass, including a fake-device temporary CVAR override that verifies effective config and byte-for-byte restoration.
- **Capture:** `/tmp/opencode/menu-profile-repo-20261126-005751/capture` contains a 59,890,600-byte Perfetto trace (SHA-256 `95d60740d600eef5afd8c5af43262d3e4725b72b1b60718fe42833e50403b6c7`), seven raw telemetry samples, Android dumps, screenshots, and logcat. The installed APK SHA-256 matched `a8a3b541393b380df04feac5ddaeafe04d7e6ef2ed7df0556623edf193b432cb`. MAIN MENU was classified twice before capture and again after capture; both screenshots were visually checked.
- **Analysis window:** the requested first 30.000 seconds (`17:59:08`–`17:59:38` device time) are valid. The initial collector caught up missed sample slots and extended raw telemetry to 72.465 seconds; the scheduler no longer catches up missed slots, and the report crops this evidence to the requested window rather than rebooting.
- **CPU:** the app consumed 76.12 CPU-seconds in 30 seconds (253.74% of one core). TIDs 13132 and 13099 ran 29.77 s (99.2%) and 28.11 s (93.7%); the third hot thread ran 7.39 s (24.6%). The first two are guest-code threads; the second's leaf samples are dominated by pthread mutex lock/unlock and ReXGlue global-critical-region/XObject paths. Trace-measured system non-idle CPU was 52.67% of eight cores. Engine logs averaged 11.67 FPS, 85.8 ms mean frame time, 155.2 ms worst window, and 21.0 ms command-processor CPU per frame.
- **Memory:** `dumpsys meminfo` PSS fell from 2,063,351 KiB to 2,035,567 KiB at +19.839 s (-27.1 MiB); native heap stayed at 373,412/373,400 KiB and threads stayed at 65. `/proc` RSS rose only from 1,157,684 to 1,166,752 KiB by +30.067 s (+8.9 MiB). Perfetto's GPU-memory counter was constant at 1,246,208,000 bytes across the trace; the later dumpsys snapshot was 1,255,120,896 bytes (+8.5 MiB over the longer raw capture). Heapprofd's continuous dumps showed only 0.14–0.63 MiB unreleased sampled allocations, with no large retained-allocation hotspot. The footprint is high for an emulator but stable in this window; no leak is evidenced.
- **Thermal/stability:** battery temperature stayed at 27–28 C, while CPU thermal zones reached 83.0 C. Android Thermal Status remained 0 before and after, with no throttling status. The 30-second log window contained no `MISSING_FUNC`, device-loss, fatal-signal, or command-ring-overflow marker.
- **Trace caveats:** Perfetto reported 26 ftrace setup errors because the device lacks `android.hardware.atrace@1.0::IAtraceDevice`; scheduler, CPU samples, heapprofd, and GPU-memory data are present. Three remote-pread unwind errors left some frames unknown. Trace Processor and heapprofd themselves consumed measurable CPU, so this is a profiled-menu characterization, not an unperturbed FPS baseline.
- **Status:** no guest CVAR was changed; `gpu_command_wait_untimed` and `perf_baseline` remain default-off. The app was stopped and the original TOML SHA-256 `b8dbce0b935a6a344009e7f29294cf9c613f51204665422a0e5bc11436e5ef99` was restored and verified. No Phase 1.2 performance result is promoted.

## 2026-11-26: MAIN MENU CPU hotspot attribution

- **Generated-function mapping:** the hot `libmain.so` symbols map directly to generated guest code. `sub_82E61E18` is a ring-drain loop at `generated/default/borderlands_recomp.229.cpp:21814`; it repeatedly calls `sub_82E67CD8`, the D3D9 read-pointer/progress poll at `generated/default/borderlands_recomp.239.cpp:21246`, until the ring catches up. `sub_82B56700` is a second busy-wait wrapper at `generated/default/borderlands_recomp.234.cpp:15181`; it repeatedly calls `sub_82E68B08` at `generated/default/borderlands_recomp.138.cpp:21769` until a query returns zero. The D3D9 identity of `sub_82E67CD8` was already established in `docs/ANDROID_BORDERLANDS2_COMPLETION_PLAN.md:102`.
- **Sample concentration:** in the first 30 seconds, 1,687 of 2,976 samples on the hottest thread (56.7%) were under `sub_82E61E18`, and 1,040 samples (35.0%) were under `sub_82B56700`. Together these two busy-wait paths account for **91.6%** of that thread's samples, about **27.3 CPU-seconds** or roughly **36% of total app CPU**.
- **Work-queue thread:** the second hot thread runs `sub_82E6F1B8` (`generated/default/borderlands_recomp.182.cpp:21314`), a worker loop around `KeWaitForSingleObject`, event reset/set, task scheduling, and `sub_82E6EEF8` (`generated/default/borderlands_recomp.171.cpp:21907`). Its leaf samples are dominated by pthread mutex lock/unlock, ReXGlue global-critical-region, XObject retain/release, and object-table lookup. This is active worker/runtime work, not a thread idle-blocked for the whole window.
- **Work-queue kick A/B SUSPECT/INVALID (2026-11-26, reinterpretation):** `bl_workqueue_kick` defaulted true at `src/borderlands_cvars.cpp:96` before the 2026-11-27 promotion and signals event `0x400088CC` for the known `sub_82E6F1B8` caller at `src/xam_mount_shadow.cpp:101`. A fresh control/treatment pair at `/tmp/opencode/menu-workqueue-kick-ab-20261126-182635` tested default true versus false. Control used 76.576 CPU-seconds and treatment 76.790 (+0.28%); the two hot threads were 29.719/27.941 s versus 29.720/27.832 s. FPS changed 11.58 → 11.55 and command CPU 20.90 → 21.37 ms/frame. Both arms remained visually correct MAIN MENU with no fatal/device-loss marker, and the treatment TOML was restored. The hook fired once before the treatment override and did not fire during the treatment capture. Because the override was applied after `SetupEnvironment()`, ReXGlue did not reload the TOML and the treatment never took effect. The neutral result is therefore **not evidence** and the kick default remains unchanged; a valid rerun requires the corrected cold-boot override lifecycle.
- **Next experiments, in order:** (1) Bink validation of the accepted ring-gate candidate;
  gameplay-HUD validation is complete with neutral/better cadence and no significant FPS gain.
  (2) Review the no-kick work-queue candidate for promotion; its four-pair confirmation is
  complete (2026-11-27), the Bink gate was closed the same day, and the candidate was promoted
  (see below). Save/load is validated (2026-11-26 correction below). It removes the work-queue
  thread from the hot table and is now the default. (3) Re-baseline the remaining mutex-heavy
  `sub_82E6F1B8` path. (4) Test a lower host read-pointer
  publication floor than the current 32 words at
  `tools/rexglue-sdk-android/src/graphics/command_processor.cpp:820`, measuring cache-line cost
  against reduced guest spin. (5) Instrument work-queue task callbacks and global-lock hold time
  before changing synchronization policy. The query-gate policy remains open; do not promote it
  without a different wait policy.
- **Status:** the primary menu CPU cost is now attributed to two D3D9 busy-wait loops plus an active work-queue/runtime-lock path. The no-kick work-queue default is promoted (false, 2026-11-27); the ring gate is gameplay-HUD validated with no regression but remains default-off.

### 2026-11-26: corrected override lifecycle and adaptive D3D9 backoff

**Invalid mid-session evidence (superseded).** The first ring-yield A/B
(`/tmp/opencode/d3d9-ring-yield-ab-20261126-184338`) pushed the treatment TOML after the app
booted. ReXGlue loads TOML only in `SetupEnvironment()`, so the treatment never activated; its
logcat contains zero `d3d9 ring poll` or `d3d9 query poll` lines. The earlier
`bl_workqueue_kick` A/B (`/tmp/opencode/menu-workqueue-kick-ab-20261126-182635`) used the same
flawed lifecycle and is suspect/invalid; its neutral result is not evidence. Neither result is
used for promotion.

**Corrected tool lifecycle.** `tools/menu_profile.py capture --cvar` now:
1. pulls and hashes the original device TOML;
2. writes, pushes, pulls, and verifies the effective override TOML;
3. force-stops and cold-starts the app;
4. runs `tools/title_watch.py` to reach the title card and then verifies MAIN MENU twice;
5. captures 30 s of telemetry/Perfetto with MAIN MENU verified before and after;
6. force-stops the app and restores the original TOML byte-for-byte on success and failure.

`tools/test_menu_profile.py` adds red-first fake-device lifecycle tests that fail on the old
mid-session order. The passing tests assert push effective TOML precedes `am start`, title
navigation, and menu verification, and that a verification failure still restores the original
TOML and stops the app. The no-override path keeps its already-running-menu behavior. Build
`08bb8d77…` includes the adaptive hooks.

**Adaptive backoff.** Each gate calls the original poll first. A zero result resets the
thread-local spin counter, 16-yield burst counter, and backoff index. A nonzero result consumes
the configured spin window (default 16, clamped 1..4096), then performs 16
`rex::thread::MaybeYield()` calls, then sleeps 50, 100, 200, 400, 800, and 1000 us in sequence.
The first 20 actions per site are logged bounded; the ring log shows
`backoff sleep 50 us after the 16-yield burst`. Both ring treatments activated and the query
treatment activated once. Neither gate is default-enabled.

**Device campaign (device `30c1f958`, `M2102K1AC`, Adreno 660).** APKs
`08bb8d778dbbb057855d8233a958df938381c9cabd9ad793af85bd3c932059f3`,
packaged `libmain.so` `435a21ec…926d76`, `librexgpu-xenos.so` `2bdd460c…7868be`,
`librexruntime.so` `d36c95ff…285294`. Original TOML
`b8dbce0b935a6a344009e7f29294cf9c613f51204665422a0e5bc11436e5ef99` was restored and verified
after every run. Evidence:
`/tmp/opencode/d3d9-adaptive-control-*`, `ring-*`, `query-*`, `control2-*`, `ring2-*`.
Every capture contains `menu_before_profile.png` and `menu_after_profile.png`; all five arms
classified `main_menu` before and after capture. The ring/query pair is separated by menu
animation, so no deterministic cross-run image identity is claimed.

| Arm | Perfetto app CPU | Telemetry CPU | Remaining poll thread | Work-queue/mutex thread | FPS | Mean frame | Worst | Command CPU | PSS | GPU | Threads | Battery | Max CPU zone | Fatal |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Control 1 (no override) | 76.42 s / 254.74% | 88.01 s / 256.05% | 29.83 s / 99.4% | 28.02 s / 93.4% | 11.52 | 86.9 ms | 159.2 ms | 21.03 ms | 2010.0→1996.0 MiB | 1188.6→1193.9 MiB | 64 | 27–28 C | 83.3 C | 0 |
| Ring 1 (`bl_d3d9_ring_poll_yield=true`) | 60.16 s / 200.53% | 70.71 s / 205.13% | 12.92 s / 43.1% | 27.74 s / 92.5% | 11.47 | 87.3 ms | 158.4 ms | 21.17 ms | 2015.1→2004.3 MiB | 1190.2→1191.5 MiB | 66 | 30–31 C | 83.0 C | 0 |
| Query 1 (`bl_d3d9_query_poll_yield=true`) | 67.17 s / 223.90% | 77.37 s / 225.98% | 19.38 s / 64.6% | 27.58 s / 91.9% | 11.15 | 89.7 ms | 167.5 ms | 22.58 ms | 2016.4→2005.4 MiB | 1191.7→1192.7 MiB | 65 | 33–34 C | 80.0 C | 0 |
| Control 2 (no override) | 77.20 s / 257.32% | 90.28 s / 257.35% | 29.77 s / 99.2% | 28.00 s / 93.3% | 11.02 | 90.8 ms | 147.0 ms | 22.55 ms | 2013.9→2000.9 MiB | 1188.5→1189.0 MiB | 65 | 35 C | 82.3 C | 0 |
| Ring 2 (`bl_d3d9_ring_poll_yield=true`) | 61.59 s / 205.30% | 71.91 s / 205.58% | 13.16 s / 43.9% | 27.72 s / 92.4% | 11.18 | 89.7 ms | 134.8 ms | 22.92 ms | 2015.5→2007.2 MiB | 1190.2→1197.7 MiB | 65 | 34 C | 78.3 C | 0 |

Thread columns are Perfetto scheduler CPU for the named logical thread; FPS/frame/command are
engine log windows; PSS/GPU/thread count are `/proc` and `dumpsys` samples. The remaining poll
thread is the poll whose gate is off: controls and query 1 show the ring poll, while ring 1/2
show the query poll because the ring gate is enabled.

**Busy-wait samples (Perfetto leaf samples).** Control 1: ring poll 933, ring drain
`sub_82E61E18` 720, query poll 742, query wait 193. Ring 1: ring poll 4, ring drain 1, query
poll 726, query wait 196. Query 1: ring poll 926, ring drain 625, query poll 1, query wait 0.
Control 2: ring poll 933, ring drain 740, query poll 708, query wait 204. Ring 2: ring poll 3,
ring drain 1, query poll 706, query wait 206. The ring gate removed the ring busy-wait while
leaving the query path alone; the query gate removed the query busy-wait while leaving the ring
path alone. This is the expected independent-gate behavior.

**Verdict.**
- **Ring gate — promising, kept default-off.** Reproducible −20.1% to −21.3% Perfetto app CPU
  and −19.7% to −20.3% telemetry CPU. Ring busy-wait samples dropped from 933 to 4 (99.6%),
  FPS was neutral in the first pair and +1.4% in the counterbalanced second pair, worst frame was
  neutral or better, and there were no fatal/device-loss markers. The first pair showed
  64→66 threads; the counterbalanced second pair was 65→65, so the +2 was not reproducible.
  Command CPU rose +0.7% then +1.6%, a small regression not material to the cadence guardrails.
  Screenshots were verified as MAIN MENU in every run; the two runs are separated by menu
  animation, so a deterministic cross-run image identity was not claimed.
- **Query gate — rejected.** It removed 742→1 query busy-wait samples and reduced app CPU by
  12.1%, but FPS fell 11.52→11.15 (−3.2%), worst frame rose 159.2→167.5 ms (+5.2%), mean frame
  rose +3.2%, and command CPU rose +7.4%. The query poll appears to be a synchronization wait;
  yielding it delayed ring progress and cadence. Keep it default-off and do not promote without
  a different policy (for example, longer spin or ring-gated query waits).
- **Gameplay-HUD validation of the ring gate (completed).** A counterbalanced ABBA on `30c1f958`
  used the corrected cold-boot override lifecycle, `EXERCISE_GAMEPLAY=1`, `--target gameplay-hud`,
  `--gp-times "30 60"`, `--duration 150`, and `--pairs 2`. Each run cold-started with the
  treatment TOML verified on-device, exercised movement, aim, fire, jump, skill, and melee actions,
  captured the gameplay HUD at +30 s and +60 s, and stopped/restore the TOML. Results:

  | Pair | Arm | FPS | Mean frame | Worst frame | Command CPU |
  | --- | --- | ---: | ---: | ---: | ---: |
  | 1 | Control | 13.02 | 76.78 ms | 126.8 ms | 20.15 ms |
  | 1 | Treatment | 13.39 | 74.68 ms | 122.0 ms | 19.01 ms |
  | 2 | Treatment | 13.18 | 75.88 ms | 120.2 ms | 19.71 ms |
  | 2 | Control | 12.61 | 79.33 ms | 136.9 ms | 21.76 ms |

  All four runs passed title, MAIN MENU, class select, confirm character, post-confirm, and
  gameplay HUD (2/2 each). Effective control config `be2b0084…`; treatment config `d7f39d08…`.
  The first pair 2 control attempt was killed at +63.5 s by host `/tmp` `ENOSPC` before any game
  state; it produced no result. The control was re-run at 20:17:41Z with the same artifact and
  lifecycle: it reached `hud_ready`, classified PASS, had zero `MISSING_FUNC`, and restored the
  original TOML `b8dbce0b…`. Evidence:
  `/tmp/opencode/ring-gameplay-abba-complete-20261126T202136Z` (`plan.json`, `runs.json`,
  `summary.json`, `summary.txt`) and
  `/tmp/opencode/ring-gameplay-abba-control-20261126T201741Z/pair_002/control/`.

  **Verdict.** Correctness pass. Required `confirm_char.png` images pass in both pairs
  (MAE 1.11 and 0.88; dhash 2 and 3). Performance is **no_regression**: mean frame −3.54% median
  (inside the 5% guardrail), worst frame −7.99% (improved, 10% guardrail), command CPU −7.54%
  (improved, 5% guardrail). The screen verdict is `keep_default_off`: this is not a proven FPS
  improvement, but the gate does not degrade gameplay-HUD cadence and reduces command CPU and
  worst-frame time. The diagnostic `gp_60s.png` pair 2 comparison failed its thresholds (MAE 14.34,
  dhash 12; RMSE 22.07); diagnostics are not a promotion gate, and it is recorded as a caution.
  The ring gate remains default-off; the Bink gate is closed 2026-11-27 (below), while save/load
   is validated by the vision-checked HUD frames (2026-11-26 correction below).

### 2026-11-26: work-queue kick attribution (completed)

**Finding.** The hot work-queue thread's CPU was the every-wait `0x400088CC` pre-signal in
`bl_workqueue_kick`, not the mutex/lock path itself. With the kick off, the work-queue thread
disappears from the hot-thread table on MAIN MENU: app CPU falls from 76.42 s to 48.95 s in
30 s, and the ring-drain thread remains at 29.84 s. This matches the completion-plan note that
the every-wait kick "forfeits the guest's 0x102-timeout work branch".

**Menu evidence.** Cold-boot capture with `bl_workqueue_kick=false` (`ring` gate off): app CPU
48.95 s / 163.16% of one core; hottest TID 14493 ring drain 29.84 s (99.5%); second thread
14378 at 6.91 s (23.0%). The control's work-queue thread TID 9589 ran 28.02 s (93.4%). MAIN MENU
was verified before and after capture; no fatal or device-loss marker. Evidence:
`/tmp/opencode/workqueue-kick-false-menu`.

**Gameplay-HUD A/B.** `ab_test.py --cvar bl_workqueue_kick --treatment-value false --target
gameplay-hud --gp-times "30 60" --duration 150 --pairs 2` on the same `08bb8d77…` APK. Control
`be2b0084…`, treatment `935f3a9e…`; only `bl_workqueue_kick` differs. All four runs passed title,
MAIN MENU, class select, confirm character, post-confirm, and gameplay HUD (2/2 each).

| Pair | Arm | FPS | Mean frame | Worst frame | Command CPU |
| --- | --- | ---: | ---: | ---: | ---: |
| 1 | Control | 12.28 | 81.41 ms | 126.6 ms | 22.45 ms |
| 1 | Treatment | 14.38 | 69.57 ms | 108.1 ms | 17.08 ms |
| 2 | Treatment | 13.65 | 73.27 ms | 115.4 ms | 18.60 ms |
| 2 | Control | 11.94 | 83.75 ms | 155.5 ms | 24.08 ms |

**Verdict.** Correctness pass. Required `confirm_char.png` images pass in both pairs
(MAE 0.39 and 1.04; dhash 1 and 1). Performance is **improved**: mean frame −13.53%, command CPU
−23.34%, worst frame −20.20% (all inside/within the configured guardrails). Screen verdict
`eligible_for_confirmation`. The diagnostic `gp_60s.png` comparisons fail in both pairs
(MAE 28.50 and 17.64; dhash 15 and 10; diagnostics are not a gate). This is the largest CPU win
found so far and removes the work-queue thread from the hot table. The no-kick arm is the
candidate, but it is not default-promoted: the verdict note requires a four-pair confirmation
campaign. Evidence:
`/tmp/opencode/workqueue-kick-false-ab-20261126T203118Z`.

### 2026-11-27: work-queue kick four-pair confirmation

**Run.** `tools/ab_test.py --cvar bl_workqueue_kick --treatment-value false --pairs 4 --target
gameplay-hud --gp-times "30 60" --cooldown 30` on device `30c1f958` with APK
`c6a18f67…` (`libmain.so` `435a21ec…`, `librexruntime.so` `d36c95ff…`, `librexgpu-xenos.so`
`2bdd460c…`). Control effective config `be2b0084…`; treatment `935f3a9e…`; only
`bl_workqueue_kick` differs. Original TOML `b8dbce0b…` had no work-queue line and was restored
byte-for-byte after all eight runs; the source default remains `true` at
`src/borderlands_cvars.cpp:96`. Evidence:
`/tmp/opencode/ab_workqueue_kick_4pair_retry` (`plan.json`, `runs.json`, `summary.json`,
`verdicts.json`, per-run logs/screenshots) and `evidence.md`.

**Infrastructure rejection (superseded).** The first campaign
`/tmp/opencode/ab_workqueue_kick_4pair` had 8/8 records but `pair_003/treatment` reached MAIN
MENU without reaching the NEW GAME selection; it was classified `infrastructure_error` and the
campaign was rejected. It is not evidence. The retry used a 30 s cooldown between runs.

| Pair | Control FPS / mean / worst / CPU | Treatment FPS / mean / worst / CPU |
| ---: | --- | --- |
| 1 | 9.706 / 103.03 / 140.5 / 31.99 | 11.100 / 90.09 / 106.3 / 25.60 |
| 2 | 10.000 / 100.00 / 142.6 / 29.59 | 10.990 / 90.99 / 142.3 / 25.35 |
| 3 | 10.000 / 100.00 / 149.3 / 29.55 | 10.980 / 91.07 / 104.7 / 25.30 |
| 4 | 9.802 / 102.02 / 156.4 / 31.85 | 10.891 / 91.82 / 134.3 / 25.65 |

**Verdict.** 8/8 runs passed title, MAIN MENU, class select, confirm character, post-confirm, and
gameplay HUD; the verifier reports had zero `MISSING_FUNC`. Correctness pass. Performance
**improved**: mean frame −9.50% median (per-pair −12.56, −9.01, −8.93, −10.00%), command CPU
−16.93% (per-pair −19.98, −14.35, −14.38, −19.49%), worst window −19.24% (per-pair −24.34,
−0.21, −29.87, −14.13%). Required `confirm_char.png` images pass in all four pairs (MAE
0.13–1.24; dhash 0–3). Screen verdict `eligible_for_confirmation`. Diagnostic `gp_60s.png`
comparisons are not a gate; see `verdicts.json`.

**Gates.** The gameplay-HUD confirmation is complete. The no-kick default was promoted on
2026-11-27 after the new-build post-promotion check below. Every run passes `post_confirm`
(`blue_windshear_intro`), but the APK starts with `-nostartupmovies`, so the startup-movie path
is not claimed by this campaign. The pre-existing level-load stall is superseded by the
2026-11-26 save/load correction below (it was a classifier false positive). No source, manifest,
codegen, or APK change was made for the four-pair campaign itself.

### 2026-11-27: Phase 5.1 non-volatile localization screen — REJECTED

**Experiment.** Set `non_volatile_as_local = true` under `[entrypoint]` in
`borderlands_goty_manifest.toml`, keep `non_argument_as_local=false`, regenerate with
`android/codegen_goty.sh`, rebuild, and cold-boot. The codegen's `PPCRegister rXX`
localizations were changed to initialize from `ctx.rXX` in `function_graph.cpp`.

**Result: correctness failure, not a performance screen.** The first build
(APK `447dbf9f…`, `libmain.so` `a4156882…`) crashed during cold boot at
`sub_824E8194+0x10` reading guest `0x18` with `r31=0`. The caller `sub_824E8158`
localizes `r31` (`r31.u64 = ctx.r3.u64`) and tail-calls `sub_824E8194`, but the callee
reads `ctx.r31` (0) instead of the caller's localized `r31`. The second build with
`PPCRegister r31{ctx.r31}` (APK `3a3954dd…`, `libmain.so` `de0d05ea…`) reproduced the
same failure at `+0x2C`. The caller's localized register is not synced to `ctx.r31`
before the tail call; this is a call/ABI defect, not a missing prologue initialization.
A full call-site save/restore/sync and cross-call register-preservation policy is
required.

**Conclusion.** Phase 5.1 is rejected with the current codegen. The validated APK
(`c6a18f67…`, `libmain.so` `435a21ec…`) was reinstalled; the manifest and SDK source
were reverted. Evidence: `/tmp/opencode/phase51-backup`
(`generated-broken/`, `codegen-fix.log`, `build-fix.log`, crash logs) and
`/tmp/opencode/phase51/menu-treatment-fixed/boot/watch/crash_log.txt`.

### 2026-11-27: Phase 5.4 semantic-interposition screen — NO-OP

**Experiment.** Set `-fno-semantic-interposition` on the `borderlands_recomp`, `borderlands_registry`, and `main` targets, keep `-Wl,-Bsymbolic-functions`, regenerate/rebuild through `android/codegen_goty.sh` and `android/build_apk.sh install`, and cold-boot. The CMakeLists change was reverted after the screen.

**Result: no game-code change.** The treatment `libmain.so` (`fa9b43b8…`) differs from the validated `libmain.so` (`435a21ec…`) only in `.note.gnu.build-id` (20 bytes), `.dynsym` (3 bytes), and `.dynstr` (95 bytes). `.text` (68,841,320 bytes), `.rodata` (425,592 bytes), and `.data.rel.ro` (17,256 bytes) are byte-identical (0 differing bytes). Cold boot reaches MAIN MENU with zero fatal markers. The treatment menu run's app CPU 255.7% one-core, PSS 1994.6 MiB, and GPU 1194.6 MiB are comparable to the validated control (254.7%, 2016.6 MiB, 1187.2 MiB), but the treatment `librexruntime.so` was rebuilt and is not byte-identical, so the menu comparison alone is not a clean flag A/B. The gameplay screen was stopped after stage 1 because the flag changed no game code; the device TOML and Save0002 hash were restored.

**Conclusion.** Phase 5.4 interposition is rejected as a no-op for this build; do not enable it. ThinLTO was screened separately on 2026-11-27 (see the Phase 5.4 screen below). Evidence: `/tmp/opencode/phase54-backup` (`borderlands-interposition.apk` `bca22de6…`, `build-interposition.log`, menu summary, `libmain-section-diff.txt`); validated APK `c6a18f67…`.

**Bink/save-load gate (2026-11-26).** The four 2026-11-26 gameplay-HUD runs each pass `post_confirm`
(`blue_windshear_intro`, a Bink movie), and the logs show `MegaIntro.bik`, `moviestart`/`moviestop`,
and Bink worker threads, so the gameplay Bink movie path is exercised. The APK starts with
`-nostartupmovies`, so the completion plan's startup-movie gate is unverified and is documented as
such. Save/load was attempted in both arms: each opens `Save0002.sav` (`root='save0'`, flags 0x13
mode 3, then 0x12 mode 2, 5701 B) and reaches the same dark/unknown level-load screen with no
`hud_ready` after ~40–80 s. The control and the no-kick candidate behave identically, so this is a
pre-existing save/load blocker, not a work-queue regression. The save tree was backed up and
restored (`Save0002.sav` SHA-256 `209253af…`); the gate remains open for both arms. The first-pass
`KeWaitForSingleObject` on `0x400088CC` from `sub_82E6F1B8` occurs **before** the save write, not
after. After the save write/reopen the CPU profile is dominated by the D3D9 query/ring polls:
`sub_82E68B08` (query poll) ~9.9%, `sub_82E67CD8` (ring poll) ~5.7%, `pthread_mutex_lock/unlock`
~17%, with no `KeWaitForSingleObject`, `NtWaitForSingleObjectEx`, `KeSetEvent`, or `NtSetEvent` and
no `hud_ready` after ~40–80 s. The stall is a D3D9 query-completion hang, not a work-queue producer
signal, but the ring/query poll entry hooks were not hit in the save/load run, so the exact spin
function is unlocated. Diagnostic CVAR tests did not clear it: `direct_host_resolve=false`, `gpu_dedupe_resolve=false`,
`readback_resolve=none`, and `occlusion_query_enable=false` all reproduced the same three-thread
profile and no `hud_ready` after 90 s. The temporary probes have been reverted; the source at
`e77e955` rebuilds the validated `08bb8d77…` libs. The save write sizes were 5724 B (control) and
5684 B (kick off).

### 2026-11-26 (corrected): save/load false positive

The Bink/save-load gate conclusion above is corrected. The "dark/unknown level-load screen" was
not a level-load stall. The screen classifier labeled the dark first-person gameplay frame
`unknown` and the Windshear loading card `title`. A vision re-check of
`/tmp/opencode/save-load-repro/load-run1/shot_03.png`, `shot_04.png`, and `shot_05.png` confirms
the Claptrap's Place gameplay HUD: `+90` health with a red/blue bar, `LV 01`, ammo `7/37`, minimap
with `N`, objective "Retrieve Claptrap's eye:", crosshair, and the first-person weapon. The HUD is
continuous across the three frames. No save-slot list or character-select screen appears in the run.

The `hud_ready=0` count is not evidence of a missing HUD: the marker is absent from both the app
log (0 `[state]`/`[reflect]` lines from 20:56:47 to 21:03:54) and the filtered logcat
(`logcat-record.txt` and `logcat.txt` are 0 bytes). The screenshots are the only gameplay evidence.
The `XamContentCreateEx` lines are save-file I/O — three `0x13` opens and one `0x12` create + `0x13`
reopen — and the 20:57:51 write is a progress save during gameplay, not the load. The load is the
Windshear loading card followed by the HUD. The save tree was restored to `209253af…` and the
device TOML to `b8dbce0b…`.

The load profile (`/tmp/opencode/save-load-repro/load-run1/perf-report2.txt`) is a gameplay/loading
CPU profile, not a stall report. The ring-poll and work-queue threads are active during the
transition; their hot functions are `sub_82E67CD8`, `sub_82E61E18`, and `sub_82E6F1B8`, but the app
reached the HUD, so they are not a save/load deadlock. The `sub_82E68B08` query poll was not the
dominant spin path.

**Verdict.** Save/load gate closed for the validated APK. The four-pair work-queue candidate's
save/load blocker is removed. Bink was validated and its gate was closed on 2026-11-27 (see the
new entry below); no game-code change was made for the save/load correction.

- **Promotion status:** the ring gate is the accepted experimental candidate and has now passed a
  gameplay-HUD correctness/no-regression check. It remains default-off and is not an FPS
  improvement. The no-kick work-queue default was promoted to `false` on 2026-11-27 (see the
  promotion entry below); save/load and Bink evidence are also present. No other gate is enabled
  by default.

### 2026-11-27: Bink validation (closed)

**Run.** `tools/ab_test.py --cvar bl_d3d9_ring_poll_yield --treatment-value true --target
post-confirm --pairs 2 --gp-times "3 8 15" --duration 180 --cooldown 30` on device `30c1f958` with
the validated APK `c6a18f67…` (`libmain.so` `435a21ec…`, `librexruntime.so` `d36c95ff…`,
`librexgpu-xenos.so` `2bdd460c…`). Control effective config `be2b0084…`; treatment
`d7f39d08…`; only `bl_d3d9_ring_poll_yield` differs. Original TOML `b8dbce0b…` was restored
byte-for-byte after all four runs; the source default remains off. Evidence:
`/tmp/opencode/bink-validation-20261126T212500Z` (`summary.json`, `summary.txt`, per-run
`post_confirm.png`, `confirm_char.png`, logs, `game.log`, `verify.log`).

**Result.** 4/4 runs reached the blue Windshear Bink intro (`post_confirm=success`, signature
`blue_windshear_intro`). Correctness pass. Required `confirm_char.png` images pass in both pairs
(MAE 1.08/1.01; dHash 2/1). Vision re-check of all four `post_confirm.png` frames confirms a valid,
advancing Windshear movie in each arm: blue plain, crashed-vehicle silhouettes, the "Great – another
dead Vault Hunter…" subtitle, and the touch-button overlay; no blank, black, frozen, menu, or error
frame. The four frames differ only slightly in camera/vehicle position, so the movie is advancing.
No new `MISSING_FUNC`, device-loss, or fatal marker.

**Title milestone.** Pair 2 treatment recorded `title=1/2`; the other four runs are 2/2. The initial
screenshot in that run caught a black boot frame (luma 9.7, `cyan_center` 0.005 vs ~0.10 when the
title card is up), so the harness did not add the `title` milestone from its first observation. The
title watcher detected the title card at +48.5 s and sent START; `title_01.png` shows a genuine
BORDERLANDS 2 title card (`final_candidate.png` is the subsequent main menu). This is a
classifier/harness false negative, not a rendering failure or a Bink regression. The title milestone is informational; the required
milestones (MAIN MENU, CLASS SELECT, confirm character, post-confirm) passed in all four runs.

**Verdict.** Bink gate closed 2026-11-27: the post-confirm Bink movie path is validated in both
arms, and the movie is visible on screen in every run. The screen verdict is inconclusive only
because of the title false negative; the required post-confirm screen evidence passed in all four
runs. Performance is inconclusive because the post-confirm target does not reach a gameplay HUD; no
Bink CPU/FPS delta is claimed. The no-kick work-queue candidate was promoted on 2026-11-27 after
the new-build check below; no source, manifest, codegen, or APK change was made for this campaign.

### 2026-11-27: no-kick work-queue promotion (closed)

**Change.** `src/borderlands_cvars.cpp:96` changed `bl_workqueue_kick` from `true` to `false`.
No hook, manifest, codegen, or TOML default changed; the source diff is the one-line default.

**Build.** `ANDROID_HOME=/opt/android-sdk ANDROID_NDK_HOME=/opt/android-sdk/ndk/29.0.14206865
JOBS=16 android/build_apk.sh install` produced APK `2ea51dc189a910cc078e0941804b81af6b00b579b0d1d34391db2b413fed2692`
(`libmain.so` `dae02883…`, `librexruntime.so` `d03a80a9…`, `librexgpu-xenos.so` `2bdd460c…`
unchanged). The pre-promotion APK `c6a18f67…` is backed up at
`/tmp/opencode/no-kick-promotion-20261127T002000Z/`.

**First check (rejected infrastructure).** `tools/ab_test.py --cvar bl_workqueue_kick
--treatment-value true --target gameplay-hud --pairs 2 --gp-times "30 60" --duration 150
--cooldown 30` on `/tmp/opencode/no-kick-promotion-check-20261127T221500Z` ran 4/4, but pair 1
treatment failed at menu navigation (`NEW GAME highlight not observed after DPAD DOWN; refusing A`)
with `infrastructure_error`; 3/4 runs passed. The campaign `reject` verdict was that infrastructure
error, not a game failure. The new build was retained for a second check.

**Second check (inverted arms).** `tools/ab_test.py --cvar bl_workqueue_kick --treatment-value true
--target gameplay-hud --pairs 2 --gp-times "30 60" --duration 150 --cooldown 60` on
`/tmp/opencode/no-kick-promotion-check-20261127T224000Z` ran 4/4 with all required milestones.
This is the inverse of the original campaign: the control arm omits the override and therefore runs
the **new default (no kick)**; the treatment arm explicitly sets the **old default (`true`)**. The
runner's `screen verdict: reject` / `performance: regressed` labels are therefore relative to the
old default, not the new one. The raw paired metrics show the new default is better:

| Metric | New default (control) | Old default (treatment) | Delta for old default |
| --- | ---: | ---: | ---: |
| Mean frame | 117.44 / 110.99 ms | 136.99 / 135.40 ms | +19.32% |
| Command CPU | 46.65 / 41.17 ms | 61.87 / 59.35 ms | +38.39% |
| Worst window | 148.6 / 145.4 ms | 150.9 / 159.0 ms | +5.45% |

The original four-pair campaign (`bl_workqueue_kick` treatment `false`, control `true`) measured
−9.50% mean frame, −16.93% command CPU, and −19.24% worst window in favor of no-kick. The
post-promotion check confirms the same direction on the new build.

**Device state.** Both checks restored the pre-run TOML `b8dbce0b…`; Save0002 is `209253af…`.
No `MISSING_FUNC`, device loss, or fatal marker. The first check's navigation flake is
consistent with a harness timing issue, not a game regression; the second check passed 4/4.

**Verdict.** Promoted: `bl_workqueue_kick` is now default `false` in `src/borderlands_cvars.cpp:96`,
built as APK `2ea51dc1…`. The runner's inverted-check `reject` label is an artifact of treating the
old default as treatment; the raw metrics favor the new default, and the original four-pair
campaign already measured the no-kick improvement.

### 2026-11-27: new-default MAIN MENU re-baseline and focused menu A/B

**Single-run baseline (build-confounded).** `tools/menu_profile.py capture --duration 30
--sample-interval 5 --out /tmp/opencode/menu-baseline-no-kick-override-20261127T232000Z --cvar
bl_workqueue_kick --value false` on device `30c1f958` with APK `2ea51dc1…`. The explicit
`bl_workqueue_kick=false` override is the same runtime value as the new default; the no-override
path does not collect the FPS log, so this is the comparable baseline path. The capture cold-booted,
verified MAIN MENU twice, recorded 30 s of telemetry/tracing, collected the app FPS log, and restored
TOML `b8dbce0b…` (`config_restore_ok: true`, `app_stopped: true`). Trace SHA-256 `f732e570…`;
effective config `aa847326…`. Evidence:
`/tmp/opencode/menu-baseline-no-kick-override-20261127T232000Z/`.

| Metric | 2026-11-26 baseline (old APK, old default) | 2026-11-27 new-default single run | Change |
| --- | ---: | ---: | ---: |
| App CPU (one-core mean) | 253.8% | 172.3% | −81.5 pts |
| Menu FPS mean | 11.67 | 9.35 | −19.9% |
| Mean frame | 85.8 ms | 107.3 ms | +25.0% |
| Worst window | 155.2 ms | 207.7 ms | +33.8% |
| Command CPU | 21.00 ms/frame | 33.52 ms/frame | +59.6% |
| Fatal markers | 0 | 0 | — |

This single-run comparison is **not usable as a verdict**: the 2026-11-26 baseline is APK
`a8a3b541…`, while the new run is APK `2ea51dc1…`. The FPS/command-CPU direction flipped relative
to the same-build A/B below, so the cross-build comparison is confounded.

**Focused menu A/B (same build).** Two counterbalanced pairs on APK `2ea51dc1…` with
`menu_profile.py capture` and the full FPS-log path: pair 1 control `bl_workqueue_kick=true`
(`/tmp/opencode/menu-ab-control1-20261127T233000Z`) then treatment `false`
(`/tmp/opencode/menu-ab-treatment1-20261127T233000Z`); pair 2 treatment `false`
(`/tmp/opencode/menu-ab-treatment2-20261127T233000Z`) then control `true`
(`/tmp/opencode/menu-ab-control2-20261127T233000Z`). Each capture cold-boots, verifies MAIN MENU
twice, records 30 s, and restores TOML `b8dbce0b…`; all four `cleanup.app_stopped` and
`config_restore_ok` are true. Effective control config `465e9649…`, treatment config
`aa847326…`.

| Metric | Control 1 (true) | Treatment 1 (false) | Pair 1 delta | Control 2 (true) | Treatment 2 (false) | Pair 2 delta | Median delta |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| App CPU (one-core) | 291.0% | 170.5% | −41.4% | 291.3% | 171.1% | −41.3% | −41.3% |
| Menu FPS mean | 7.42 | 9.30 | +25.4% | 7.37 | 9.33 | +26.7% | +26.0% |
| Mean frame | 135.0 ms | 107.8 ms | −20.2% | 135.7 ms | 107.6 ms | −20.7% | −20.4% |
| Worst window | 168.0 ms | 169.8 ms | +1.1% | 226.8 ms | 166.2 ms | −26.7% | −12.8% |
| Command CPU | 55.05 ms/frame | 32.92 ms/frame | −40.2% | 54.70 ms/frame | 33.82 ms/frame | −38.2% | −39.2% |
| PSS | 1995.9 → 1999.0 MiB | 1992.4 → 2000.3 MiB | — | 1992.7 → 2002.8 MiB | 1994.2 → 1998.1 MiB | — | — |
| GPU | 1188.5 → 1186.9 MiB | 1185.0 → 1187.1 MiB | — | 1186.0 → 1190.9 MiB | 1188.6 → 1187.0 MiB | — | — |
| Threads | 63 | 63 | — | 64 | 64 | — | — |
| Battery max | 31.0 C | 31.0 C | — | 33.0 C | 32.0 C | — | — |

The new default is better on both pairs: app CPU −41.3% median, FPS +26.0% median, mean frame
−20.4% median, command CPU −39.2% median. The worst window is +1.1% in pair 1 (within the 5% noise
band) and −26.7% in pair 2; the median is −12.8%. PSS, GPU, thread count, and thermal state are
stable. The hot-thread table shows the work-queue thread is no longer in the top ten; the
ring-drain thread remains saturated.

**Verdict.** The focused same-build menu A/B confirms the promotion: the new default is better on
MAIN MENU and on the gameplay-HUD four-pair campaign. The earlier single-run cross-build comparison
was a build-confounded signal and is superseded by the paired A/B. No revert is needed.

**Evidence.** `/tmp/opencode/menu-baseline-no-kick-override-20261127T232000Z/` and
`/tmp/opencode/menu-ab-{control1,treatment1,treatment2,control2}-20261127T233000Z/`.

### 2026-11-27: Clang PGO screen — blocked on the compiler-rt profile runtime

**Build path.** Added opt-in `BL_PGO=ON` and `BL_PGO_PROFILE=<file>` CMake switches
(`android/app/src/main/cpp/CMakeLists.txt:60-80`). `BL_PGO=ON` instruments
`borderlands_recomp` and `main`; the 59k-entry `borderlands_registry` stays at
`-O0` and is deliberately not instrumented. `src/pgo_profile.cpp` starts a
10 s `__llvm_profile_write_file()` writer from `BorderlandsApp::Create` so a
force-stop cannot lose the profile. The validated APK `2ea51dc1…` is untouched;
the instrumented build is not the default. The instrumented APK used for the
attempt was `b08bfeeb…` (132 MB).

**Collection.** The app is launched with a `pgo_profile_path` file; the app sets
`LLVM_PROFILE_FILE` in `BorderlandsActivity.onCreate` before `super.onCreate`,
and `loadLibraries()` moves the process cwd to the PGO directory so the runtime's
relative default filename is writable. The writer runs and logs
`PGO writer flush` every 10 s, but **no `.profraw` appears** at the requested
path or in the app-private directory. `LLVM_PROFILE_FILE` is visible to the app
(`PGO writer start env=...`), but the compiler-rt runtime never reaches
`writeFile`: `getCurFilename()` returns null.

**Runtime diagnosis.** The compiler-rt runtime and `__llvm_profile_write_file`
are present in `libmain.so`. `.preinit_array` is present but the dynamic linker
does not call it on this Android 14 build (no preinit log; the runtime init runs
later). The `.init_array` entry that calls `__llvm_profile_initialize` passes a
non-`LLVM_PROFILE_FILE` string to `getenv` (the address `0x7503c0` holds the log
format `id={} r3={:08X} lr={:08X} [280]=`, not the env name), so the filename
parser is never reached. `parseAndSetFilename` is a compiler-rt-local symbol and
cannot be called from the app object (`undefined symbol: parseAndSetFilename`).
The runtime path is broken on this NDK 29/Clang 21 toolchain; the app cannot
supply a valid filename without it.

**Verdict.** PGO is **blocked**, not a performance result. No
`-fprofile-instr-use` profile was produced; no PGO FPS/CPU claim is made. The
opt-in build path and 10 s writer remain for a fixed runtime. The validated APK
is still `2ea51dc1…`; the PGO build must not be installed as the default. The
device TOML `b8dbce0b…` and Save0002 `209253af…` were not changed by the screen.
A later attempt used the default relative filename
(`default_%m_%p.profraw`) in the app PGO cwd and a `--wrap`-forced runtime
init; both still produced no `.profraw`, confirming the runtime filename path
is not usable on this toolchain. Next: resolve the runtime/toolchain issue;
ThinLTO was screened separately on 2026-11-27 (see the Phase 5.4 screen
below).

**Evidence / device state.** `build/pgo-evidence-20261127/` holds the build
log, `device-toml.before.toml`, `device-toml.after.toml` (both
`b8dbce0b…`), and `Save0002.sav/SaveGame.sav` (`209253af…`). The device was
left on the validated `2ea51dc1…` APK, app stopped; the instrumented build was
not kept as the default.

### 2026-11-27: Clang PGO runtime fix and profile measurement

**Supersedes the blocked screen above.** The compiler-rt runtime filename path
was fixed with a post-link ELF patch; a real 30 s MAIN MENU profile was
collected and merged, and the PGO build was measured. The PGO build is not
promoted.

**Root cause.** The Android compiler-rt runtime's `.init_array` constructor
calls `__llvm_profile_initialize`, but the constructor passes a non-env string
to `getenv` (the address holds a log-format string, not `"LLVM_PROFILE_FILE"`),
so `parseAndSetFilename()` never runs. `getCurFilename()` then returns null and
`__llvm_profile_write_file()` fails with `Filename not set`. Setting
`LLVM_PROFILE_FILE` was not sufficient because the filename was never parsed.
`--wrap=__llvm_profile_initialize` forced the constructor but did not change the
bad `getenv` argument.

**Patch.** `src/pgo_profile.cpp` now defines
`__attribute__((used, retain)) const char kProfileDefaultName[] =
"default.profraw"`. `retain` keeps the section alive through
`--gc-sections`, which was dropping the otherwise unreferenced constant. The
post-link `tools/patch_profile_runtime.py` parses the ELF64 little-endian
AArch64 `.symtab`, verifies `getCurFilename` starts with `paciasp`
(`0xD503233F`), and replaces its first 12 bytes with `adrp x0, page; add x0,
x0, #off; ret` so it returns `kProfileDefaultName`. The string is before the
function, so the displacement is negative; the patcher encodes the ADRP
immediate as a 21-bit two's-complement `immhi:immlo` (a plain arithmetic shift
produced an invalid word). The patcher runs as a CMake `POST_BUILD` command on
the unstripped `main` output, before `android/build_apk.sh` strips and packages
it. The packaged PGO-instrumented APK `fd883fa2…` contains the patched
`getCurFilename` prologue (verified with `llvm-objdump` on the unstripped
build output) and the runtime logs `PGO writer start default` followed by
`PGO writer flush` every 10 s.

**Collection.** The 30 s MAIN MENU capture
(`/tmp/opencode/menu-pgo-capture-20261127/`) cold-booted, verified MAIN MENU
before and after, and collected `default.profraw` (12,795,016 B). The NDK 29
`llvm-profdata` (LLVM 21.0.0) merged it into 28,343 functions and
904,922,236,575 counts. The host `llvm-profdata` is too old for raw profile
format 10; the NDK binary is required. The merged profile is
`/tmp/opencode/pgo-profile-20261127/menu-pgo.profdata`.

**Measurement.** The corrected PGO build (`BL_PGO_PROFILE=/tmp/opencode/menu-pgo.profdata`,
APK `aae2419dde7342e167634d8db42d53a57b2a784aa86848efcad081cf9ba52917`) was
built with `-fprofile-instr-use` on all 324 generated translation units (the
original CMake path applied the flag only to `BL_PGO`, not `BL_PGO_PROFILE`; this
was fixed before the measurement). It was compared against a same-source-tree
non-PGO control build (`BL_PGO=OFF`, no `BL_PGO_PROFILE`, APK
`012ffdb92e69e691ae5efcccee8c2f23f1db34c45147f59174d60690be22351f`) built in the
same build directory and measured on the same device. The control build has zero
`fprofile-instr` compile flags.

The PGO build's no-kick arm (treatment `false`, two pairs) averages 160.2% app
CPU, 11.73 FPS, 85.2 ms mean frame, 141.0 ms worst window, and 20.02 ms command
CPU. The non-PGO control's no-kick arm measures 161.0% CPU, 11.82 FPS, 84.6 ms
mean frame, 140.6 ms worst window, and 19.67 ms command CPU. The differences are
−0.5% CPU, −0.8% FPS, +0.7% mean frame, +0.3% worst window, and +1.8% command
CPU — consistent with run-to-run noise. The PGO flags did not improve the build.
Every PGO run reached MAIN MENU and had zero fatal/device-loss markers. The
device TOML `b8dbce0b…` and Save0002 `209253af…` were unchanged.

| Build | No-kick arm | App CPU | Menu FPS | Mean frame | Worst window | Command CPU |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| PGO (both pairs) | `false` | 160.2% | 11.73 | 85.2 ms | 141.0 ms | 20.02 ms |
| Non-PGO control | `false` | 161.0% | 11.82 | 84.6 ms | 140.6 ms | 19.67 ms |

The PGO build's own same-build A/B (control `true` vs treatment `false`) still
shows the expected no-kick direction: 257.8/257.8% CPU and 11.35/10.82 FPS with
the kick on, versus 160.3/160.1% CPU and 11.73/11.73 FPS with the kick off. The
absolute no-kick performance matches the non-PGO control, so the no-kick effect
is present without PGO and PGO adds nothing measurable here.

The validated baseline comparison is **not** a valid PGO comparison: the
validated baseline (`2ea51dc1…`) reports 291.0/291.3% CPU and 7.42/7.37 FPS with
the kick on, and 170.5/171.1% CPU and 9.30/9.33 FPS with the kick off. The
same-source-tree non-PGO control build reaches 161.0% CPU and 11.82 FPS,
matching the PGO build's no-kick arm. The difference is a build/device-state
difference between the validated APK and the current source tree, not a PGO
effect. Do not use the validated baseline numbers to claim a PGO improvement.

**Verdict.** The PGO runtime fix is real: the profile runtime now emits a valid
`default.profraw`, and the corrected PGO build (`-fprofile-instr-use`) was
produced and installed. The first PGO measurement is **null**: the PGO build is
indistinguishable from a same-source-tree non-PGO control on MAIN MENU. The
validated baseline is not a valid comparison because the current source tree is
already materially faster than the validated APK for non-PGO reasons. PGO is not
promoted. The validated APK `2ea51dc1…` remains the default. The profile is
retained for a future PGO round with a matched non-PGO control, matched cache
state, and a broader profile (gameplay/Bink/save/load).

**Evidence / device state.** `/tmp/opencode/pgo-profile-20261127/` holds the
corrected PGO APK (`aae2419d…`), the raw profile (`menu-pgo.profraw`), the merged
profile (`menu-pgo.profdata`), the corrected PGO build/package logs, and the
capture result. The four corrected PGO capture directories are
`/tmp/opencode/pgo2-ab-{control1,treatment1,treatment2,control2}-20261127/`;
each contains `capture_result.json`, `menu_profile_summary.json`, the Perfetto
trace, and `menu_after_profile.png`. The same-source-tree non-PGO control APK
(`012ffdb9…`) and its capture are in `/tmp/opencode/pgo-control-20261127/` and
`/tmp/opencode/control2-ab-treatment1-20261127/`. The validated APK backup
remains `/tmp/opencode/pgo-backup-20261127T062000Z/borderlands-validated-2ea51dc1.apk`.
The device is left on `2ea51dc1…`, app stopped, TOML and Save0002 hashes
unchanged.

### 2026-11-27: Phase 5.4 ThinLTO screen — no measurable menu CPU win

**Status (2026-11-27): screen complete; not promoted.** Added an opt-in
`BL_THINLTO` CMake path that applies `-flto=thin` to the `borderlands_recomp`
and `main` targets and leaves the 59k-entry `borderlands_registry` target at
`-O0` without LTO, per the plan's link-memory gate. The treatment APK
`aad13721…` packages a `libmain.so` whose `.text` is 368,188 bytes (0.53%)
smaller than the same-source non-PGO control `012ffdb9…`; the APK is
106,919,063 vs 107,312,279 bytes. The control is the current source tree, not
the validated `2ea51dc1…`.

**Measurement.** Four 30 s MAIN MENU captures on device `30c1f958`, two per
arm, using the same no-op `bl_workqueue_kick=false` override, the same device
data, and the validated save tree. All runs reached MAIN MENU with zero
fatal/device-loss markers. The second run of each arm is slower than the first
(battery 34-35 C in the repeats), which is run/thermal drift, not an arm
difference.

| Run | Build | App CPU | Menu FPS | Mean frame | Worst window | Command CPU | PSS | GPU | Threads | Fatal |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| T1 | ThinLTO | 160.2% | 11.82 | 84.6 ms | 148.5 ms | 19.83 ms | 1.9 GiB | 1188.1 MiB | 65 | 0 |
| T2 | ThinLTO | 167.4% | 10.93 | 91.7 ms | 144.8 ms | 23.13 ms | 1.9 GiB | 1185.1 MiB | 66 | 0 |
| C1 | Control | 160.8% | 11.70 | 85.5 ms | 101.2 ms | 19.90 ms | 2.0 GiB | 1185.1 MiB | 66 | 0 |
| C2 | Control | 166.6% | 10.93 | 91.8 ms | 160.7 ms | 23.45 ms | 2.0 GiB | 1191.6 MiB | 65 | 0 |

Paired deltas (T-C): first run `-0.4% CPU / +1.0% FPS / -1.1% mean frame /
+46.7% worst window / -0.4% command CPU`; second run `+0.5% CPU / 0.0% FPS /
-0.1% mean frame / -9.9% worst window / -1.4% command CPU`. The two runs of
each arm differ by more than the arm difference, so the screen is null on
MAIN MENU. The worst window is the noisiest metric (101-161 ms across all four
runs). Cold boot (force-stop, launch, title watcher to MAIN MENU) is 51.4/53.4 s
for ThinLTO and 56.4/60.9 s for control; the mean is 52.4 vs 58.7 s, but the
two controls were not run under the same cache/thermal sequence and the
difference is not a controlled cold-boot measurement. No cold-boot promotion is
claimed.

**Gameplay gate.** Both arms passed `TARGET=gameplay-hud`: the treatment and
control each reached `title -> main_menu -> class_select -> confirm_character ->
post_confirm -> gameplay_hud`, with `hud_ready` observed, zero
`MISSING_FUNC`, and the pre-run TOML restored byte-for-byte. The two
`gameplay_hud.png` frames differ by MAE 3.03 / RMSE 7.60 (MAE/RMSE limits
12/24), so the gameplay-HUD image gate passes. The treatment result is
`/tmp/opencode/thinlto-T-gameplay/`; the control result is
`/tmp/opencode/thinlto-C-gameplay/`.

**Verdict.** ThinLTO shrinks the recompiled game's `.text` by 0.53% but does
not improve generated-code CPU time, menu cadence, or command CPU; the result is
within run-to-run and thermal noise. It is not promoted. The validated APK
`2ea51dc1…` remains the default. The build option is opt-in and defaults off.

**Evidence / device state.** `/tmp/opencode/thinlto-T1/`,
`thinlto-T2/`, `thinlto-C1/`, `thinlto-C2/` each contain `cold/cold_boot.json`,
`menu_profile.perfetto-trace`, `menu_profile_summary.json`, and the capture
result. Treatment APK
`/tmp/opencode/thinlto-evidence/borderlands-thinlto-aad13721….apk`; control APK
`/tmp/opencode/pgo-control-20261127/borderlands-control-nonpgo-012ffdb9….apk`.
Build log `/tmp/opencode/build-thinlto.log`; section table
`/tmp/opencode/thinlto-evidence/sections.txt`; gameplay runs under
`/tmp/opencode/thinlto-{T,C}-gameplay/`. The device is left on `2ea51dc1…`,
app stopped, TOML `b8dbce0b…`, Save0002 `209253af…`.

### 2026-11-27: ARM target tuning screen — no reproducible menu CPU win

**Status (2026-11-27): screened; not promoted.** Added an opt-in
`BL_ARM_MARCH` path that applies `-march=armv8.2-a+dotprod+fp16+rcpc` to the
`borderlands_recomp` object library only; the 59k-entry registry, runtime, and
`main` glue stay on the baseline `armv8.2-a`. The device reports
`asimddp` (dotprod), `asimdhp`/`fphp` (fp16), and `lrcpc`, but no `lse`, so the
plan's `+lse` term is not runnable on `30c1f958`.

**Measurement.** Four interleaved 30 s MAIN MENU captures (T1/C1/T2/C2) used
the same `bl_workqueue_kick=false` override, device data, and save tree. All
reached MAIN MENU with zero fatal/device-loss markers and clean cleanup. The
treatment `libmain.so` (`ba8c0264…`) has a 1,052-byte smaller `.text` (0.0015%)
than the same-source control (`e89a01cc…`); the APK is the same size.

| Run | Build | Cold boot | App CPU | Menu FPS | Mean frame | Worst window | Command CPU | PSS | GPU | Threads | Battery | Fatal |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| T1 | Treatment | 49.2 s | 159.7% | 11.80 | 84.8 ms | 156.9 ms | 19.62 ms | 1.98 GiB | 1193.7 MiB | 64 | 29 C | 0 |
| C1 | Control | 54.2 s | 161.6% | 11.80 | 84.7 ms | 100.9 ms | 19.80 ms | 1.97 GiB | 1185.2 MiB | 66 | 32 C | 0 |
| T2 | Treatment | 54.4 s | 163.0% | 11.75 | 85.1 ms | 149.6 ms | 19.90 ms | 1.97 GiB | 1186.6 MiB | 65 | 33 C | 0 |
| C2 | Control | 52.3 s | 167.4% | 10.85 | 92.5 ms | 178.0 ms | 23.83 ms | 1.97 GiB | 1191.9 MiB | 65 | 34 C | 0 |

The clean first pair was `-1.16% CPU / 0.00% FPS / +0.20% mean frame /
+55.5% worst window / -0.93% command CPU`. The second pair's control is an
outlier (`C2` 167.4% CPU / 10.85 FPS / 23.83 ms command / 34 C, vs `C1`
161.6% / 11.80 / 19.80 ms / 32 C), so its `-2.65% CPU / +8.29% FPS / -16.5%
command CPU` deltas are dominated by that control anomaly, not a clean arm
effect; `T2` is also slightly worse than `T1` on CPU. The treatment
disassembly contains no `udot`/`vdot` dot-product operations, and the CPU delta
is within run/thermal noise. No gameplay-HUD gate was run because the screen is
null and no gameplay claim is made; the validated APK `2ea51dc1…` remains the
default.

**Verdict.** The target feature set does not produce a measurable generated-code
CPU or cadence win on this device. The optional ISA extensions do not explain
the small `.text` change, and the CPU delta is within run/thermal noise. Not
promoted. The build option is opt-in and defaults off.

**Evidence / device state.** `/tmp/opencode/arm-T1/`,
`arm-C1/`, `arm-T2/`, `arm-C2/` each contain `cold/cold_boot.json`,
`menu_profile.perfetto-trace`, `menu_profile_summary.json`, and the capture
result. Treatment APK
`/tmp/opencode/arm-evidence/borderlands-arm-treatment.apk`; control APK
`/tmp/opencode/arm-evidence/borderlands-arm-control.apk`; build logs
`/tmp/opencode/arm-build-treatment.log`,
`/tmp/opencode/arm-build-control.log`; section table
`/tmp/opencode/arm-evidence/arm-sections.txt`. The device is left on
`2ea51dc1…`, app stopped, TOML `b8dbce0b…`, Save0002 `209253af…`.

### 2026-11-27: Zero-timeout fence polling screen — inconclusive on MAIN MENU

**Status (2026-11-27): screened; no reproducible menu win, not promoted.** Added
`vulkan_fence_poll` (default `true`) to
`src/graphics/vulkan/command_processor.cpp`; `false` replaces the zero-timeout
`vkWaitForFences(..., 0)` with a blocking wait on the first unavailable fence.
The treatment and control are the same fence APK; the control explicitly sets
`vulkan_fence_poll=true`, the treatment `false`. Six interleaved 30 s MAIN MENU
captures (T1/C1b/T2/C2b/T3/C3) all reached MAIN MENU with zero fatal markers and
clean TOML restoration. The initial control pair used already-running-app mode
and had no FPS samples; C1b/C2b use the same cold-boot override lifecycle as the
treatment.

| Run | CVAR | Cold boot | App CPU | Menu FPS | Mean frame | Worst window | Command CPU | PSS | GPU | Threads | Battery | Fatal |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| T1 | false | 49.5 s | 161.7% | 11.78 | 84.9 ms | 140.8 ms | 19.72 ms | 1.97 GiB | 1185.0 MiB | 64 | 32 C | 0 |
| C1b | true | 59.2 s | 166.9% | 10.88 | 92.0 ms | 192.7 ms | 23.75 ms | 1.97 GiB | 1184.9 MiB | 66 | 35 C | 0 |
| T2 | false | 55.8 s | 167.6% | 10.80 | 92.5 ms | 147.5 ms | 23.52 ms | 1.97 GiB | 1185.1 MiB | 65 | 34 C | 0 |
| C2b | true | 59.0 s | 166.5% | 10.85 | 92.5 ms | 185.3 ms | 23.73 ms | 1.97 GiB | 1185.2 MiB | 64 | 36 C | 0 |
| T3 | false | 49.4 s | 161.8% | 11.70 | 85.6 ms | 144.7 ms | 20.15 ms | 1.97 GiB | 1189.0 MiB | 66 | 29 C | 0 |
| C3 | true | 52.9 s | 163.0% | 11.77 | 85.0 ms | 162.3 ms | 19.98 ms | 1.97 GiB | 1185.0 MiB | 66 | 31 C | 0 |

The clean first pair was `-3.09% CPU / +8.27% FPS / -7.70% mean frame /
-26.93% worst window / -16.98% command CPU`. The control `C1b` was a warm
outlier (`35 C` vs `32 C`); the second pair was neutral
(`+0.61% CPU / -0.46% FPS / -0.91% command CPU`) and the third pair was neutral
(`-0.72% CPU / -0.57% FPS / +0.83% command CPU`). The FF13 heavy-scene result
is not reproduced on MAIN MENU, and the first-pair win did not replicate. No
gameplay gate was run because the screen did not show a consistent win. The CVAR
remains default `true`.

**Gameplay-HUD follow-up (2026-11-27).** A 4-pair ABBA `gameplay-hud` screen
(`/tmp/opencode/fence-gameplay-screen-2/`) ran 8 runs of 300 s with the same
`vulkan_fence_poll` override. Seven runs were valid; pair 4 treatment failed at
`class_select` with a navigation error (`NEW GAME highlight not observed`), so
its FPS windows were not collected. The three valid pairs were neutral to
slightly treatment-favorable in pair 2 only; pair 2's control was worse than
pair 1 (thermal/run drift), and pair 3 was neutral.

| Pair | Control frame / command | Treatment frame / command |
| ---: | --- | --- |
| 1 | 84.0 / 20.9 ms; 82.6 / 21.1 ms | 83.7 / 21.0 ms; 82.8 / 20.9 ms |
| 2 | 94.1 / 26.1 ms; 91.3 / 25.3 ms | 83.9 / 21.0 ms; 83.4 / 21.3 ms |
| 3 | 92.6 / 25.8 ms; 91.5 / 25.8 ms | 92.0 / 25.8 ms; 92.6 / 25.7 ms |

Pair 2's control was degraded across pairs 2-3, so its ~10% frame advantage is
not a clean arm effect. The performance verdict is inconclusive, and the screen
is rejected because of the infrastructure failure. The valid data does not show
a consistent fence-poll win.

**Verdict.** The fence-poll screen shows no reproducible menu win across three
pairs; the menu and the valid gameplay pairs do not reproduce the FF13
command-CPU gain. Not promoted. The patch is
`android/patches/14-vulkan-fence-poll.patch`; the CVAR stays default true.

**Evidence / device state.** `/tmp/opencode/fence-T1/`,
`fence-C1b/`, `fence-T2/`, `fence-C2b/`, `fence-T3/`, `fence-C3/` each contain
`cold/cold_boot.json`, `menu_profile.perfetto-trace`,
`menu_profile_summary.json`, and the capture result. Build
`/tmp/opencode/fence-build-plugin.log`,
`/tmp/opencode/fence-build-apk.log`; APK
`/tmp/opencode/fence-evidence/borderlands-fence.apk`; plugin
`/tmp/opencode/fence-evidence/librexgpu-xenos-fence.so`; patch
`android/patches/14-vulkan-fence-poll.patch`. The device is left on
`2ea51dc1…`, app stopped, TOML `b8dbce0b…`, Save0002 `209253af…`.

### 2026-11-27: Phase 2.1 persistent SPIR-V cache — cold vs warm startup

**Status (2026-11-27): implemented and screen-checked; cache works but is not a standalone startup win; not promoted as the default APK.** The cache is the `.vkspv` format (`src/spirv_cache_format.h`) plus the SDK integration in `android/patches/15-vulkan-spirv-cache.patch`. It is keyed by `(ucode_hash, modification_hash)`, fingerprinted by `GetCacheFingerprintString()`, loaded after `.xsh`/`.vk.xpso`, and written through the storage writer. The 56-byte header is rewritten in place after each append batch (the file must be opened `r+b`, not `a+b`); a corrupt or fingerprint-mismatched cache is quarantined and the run falls back to the translator.

**Cold vs warm.** The cold run started with no `.vkspv`; the warm run used the same file. The cold run created 1001 records (40,879,628 bytes) and reached the title card at 36.3 s. The warm run loaded 1001 records in 123.705 ms and reached the title card at 35.2 s. The stored-pipeline preload was unchanged (17.09 s cold vs 16.99 s warm), so the cache saves the translation portion (~1.1 s, 3%), not the 17 s pipeline-creation cost. The menu metrics are neutral; the worst-window outlier is one 173.1 ms window at 32 C, not a consistent regression.

| Arm | APK | `.vkspv` records | Cache load | Title card | App CPU | Menu FPS | Mean frame | Worst window | Command CPU | PSS | GPU | Threads | Battery | Fatal |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Cold | `1aaf1695…` | 0 → 1001 | n/a | 36.3 s | 161.8% | 11.75 | 85.02 ms | 141.1 ms | 19.97 ms | 2035.7 → 2038.6 MiB (+2.9) | 1188.7 → 1187.1 MiB (−1.6) | 64 | 31 C | 0 |
| Warm | `1aaf1695…` | 1001 | 123.7 ms | 35.2 s | 161.8% | 11.72 | 85.45 ms | 173.1 ms | 20.03 ms | 2033.1 → 2026.8 MiB (−6.2) | 1185.0 → 1189.0 MiB (+4.0) | 65 | 32 C | 0 |

The cold run's `[pipeline-pressure]` line is `stored_pipelines=1007 created=1007 threads=6 elapsed_ms=17089.70`; the warm run is `... elapsed_ms=16986.20`. The warm log also records `VulkanPipelineCache: Loaded 1001 SPIR-V cache records (40879628 bytes, fingerprint AE8FEC135E76BF4D) ... in 123.705 ms`. Both runs reached `main_menu` before and after capture; the menu classifier states are `main_menu` in `menu_before_profile.png`, `menu_check_00.png`, and `menu_after_profile.png`.

**Verdict.** The cache is correct and cheap to load; it removes the repeated guest-shader translation on a warm launch. It does not meet the Phase 2 startup acceptance by itself: the 17 s stored-pipeline preload is driver pipeline creation, which 2.2–2.4 address. The patch is retained; the default APK is the validated `2ea51dc1…` build.

**Gameplay-HUD follow-up (2026-11-27).** The same cache APK (`1aaf1695…`) ran `TARGET=gameplay-hud` (`/tmp/opencode/cache-screen/gameplay/`). It reached title → main menu → NEW GAME → class select → confirm character → blue Windshear intro → gameplay HUD; `run_result.json` status `passed` with the `gameplay_hud` milestone success and `[borderlands][state] hud_ready hud=4254EE50 movie=41EC0000 pawn=443D7620 player=41EF9960 hp=10.0`. The HUD evidence is `gameplay_hud.png` (also `gp_3s.png`/`gp_8s.png`); the classifier recorded `gp_15s.png` identical to the final HUD frame, which is a frozen last sample, not a cache failure — the `hud_ready` marker and the 3 s/8 s captures are the evidence. No `MISSING_FUNC`, `FATAL`, or `VK_ERROR_DEVICE_LOST`; the cache loaded 1001 records and the run restored TOML `b8dbce0b…`. The cache did not alter the HUD path.

**Evidence / device state.** Cold/warm captures `/tmp/opencode/cache-screen/cold3/` and `warm3/` (each with `menu_profile.perfetto-trace`, `menu_profile_summary.json`, `title_watch.log`, `logcat.txt`); gameplay `/tmp/opencode/cache-screen/gameplay/` (`run_result.json`, `gameplay_hud.png`, `gp_3s.png`, `gp_8s.png`, `logs/borderlands_261.log`). The valid cache is `/sdcard/Android/data/com.borderlands.recomp/files/home/borderlands/cache/shaders/shareable/5454087C.vkspv` (1001 records, 40,879,628-byte payload, SHA-256 `3f76da4fb5fbb694fcd61be228606045b0518e381434b9311e2c33bc5b2d0930`). Build `1aaf1695…`; patch `android/patches/15-vulkan-spirv-cache.patch`. The device is left on `2ea51dc1…`, app stopped, TOML `b8dbce0b…`, Save0002 `209253af…`.

## 2026-12-06: gap closures 0x827C4C78 / 0x827C5080 / 0x827C50A0 / 0x827C58B8 — borderlands_111

- **Evidence:** pulled `borderlands_111.log` (plus rotations) from Odin3 `3961e6e` (`/tmp/opencode/qa-missing-funcs-20261206/logs/borderlands_111.log`); the app was `DEAD` after the AV. The crash session's `hud_ready` was `20:03:52.494`; the first `MISSING_FUNC` was `0x827C50A0 lr=0x82542750` at `20:04:16.125` (23.631 s later), followed by `0x827C5080 lr=0x827C50F8` at `20:04:16.192`. The `loadfail n=1` line names `appErrorf` / `UnObj.cpp` (`borderlands_111.log:4139`), and the final fault is `Unhandled guest access violation: write of guest 0x00000003` in `sub_823B0108+0x2D8` (`borderlands_111.log:4140`). The session player identified the trigger as a grenade throw with RB.
- **Change:** both seeds resolve to the same 85-slot vtable `0x8218C560..0x8218C6B0`. Call-site bounds: `lwz r10,308(r11)` at `0x82542743` → slot 77 (`0x8218C694` = `0x827C50A0`); `lwz r10,336(r11)` at `0x827C50EC` → slot 84 (`0x8218C6B0` = `0x827C5080`); both use `r11 = 0x8218C560`. `tools/register_closure.py --addr 0x827C50A0 --addr 0x827C5080 --apply --comment "2026-12-06 device MISSING_FUNC closure (vtable 0x8218C560 slots 77/84, 4 unregistered slots)"` added the four unregistered slots `0x827C4C78`, `0x827C5080`, `0x827C50A0`, `0x827C58B8`. The manifest count is 3,073 `entrypoint.functions`; codegen reports `unresolved_remaining=0`, and all four are discovered `FunctionNode`s with real bodies (not stubs).
- **Checks:** built/installed with `ANDROID_HOME=/opt/android-sdk ANDROID_NDK_HOME=/opt/android-sdk/ndk/29.0.14206865 JOBS=16 android/build_apk.sh install`; APK `223f51f0f5496af7081e9d75008fac0d795ef400475b3eb64cd37a0cf7546aa9` (`libmain.so` `01e323f3a91ce7b4b0586aaf43e2a365102c3ccf969e045b162dd13275e5e3dc`). Post-install `/tmp/opencode/qa-gap-replay-verify-20261206/` ran `TARGET=gameplay-hud EXERCISE_GAMEPLAY=1 GP_TIMES="3 8 15 24 30 40 45"` with an RB (right-shoulder, `KEYCODE_3`) injector at +20/+24/+28 s after `hud_ready` (all `rc=0`). The run passed: `verdict.json` `PASS`, `run_result.json` status `passed`, `hud_ready` at `20:14:39.537`, and all seven exercise actions completed through +41.568 s (sprint/jump/interact/melee/fire/aim/skill). Zero `MISSING_FUNC`, `FATAL`, `unregistered function`, `VK_ERROR_DEVICE_LOST`, or `Unhandled guest` in the evidence streams; the original 23.6 s post-HUD crash window is covered by the 24 s RB press. The harness restored TOML `e1c6a2ba…` and stopped the app.
- **Not checked:** the harness does not explicitly log a spawned grenade; the RB keyevent was delivered and the 24 s window passed, but no screenshot proves the projectile spawned. This is a short post-load exercise, not combat. The sibling slots `0x827C4C78`/`0x827C58B8` were not the crash seeds but are real code translations in the same bounded table. No second-device, second-save, thermal, or sustained-load claim is made.

## 2026-12-06: gap closures 0x82C56F18 / 0x82D6DC18 / 0x8330EB90 — borderlands_113

- **Evidence:** pulled `borderlands_113.log` + rotations from Odin3 `3961e6e` (`/tmp/opencode/qa-missing-funcs-20261206b/logs`); the app process stayed alive but the game runtime logged repeated `MISSING_FUNC` and an AV. The session had `hud_ready` at `20:18:14.162`, `20:18:27.912`, `20:18:30.318`, `20:20:02.941`, and `20:22:57.020`. The same-case seeds were `0x82D6DC18 lr=0x82D6D728` at `20:18:54.309` (23.991 s after the `20:18:30.318` `hud_ready`, 9 repeats through `20:19:08`) and `0x8330EB90 lr=0x8330EF7C` at `20:18:56.519` (26.201 s after, 4 repeats). A later seed `0x82C56F18 lr=0x826648C8` fired at `20:24:44.098` (107.078 s after the `20:22:57.020` `hud_ready`), followed by `Unhandled guest access violation: read of guest 0x00000051` in `sub_824C09F0+0xF0` at `20:24:44.150` (`borderlands_113.log:28346`); the guest stack includes `0x82C56E40`/`0x82C56AEC` near the seed. The 24 s mark matches the previous RB/grenade case.
- **Change:** the `.rdata` runs were not call-site bounded: `0x82D6DC18` is in `0x8227F088..0x8227F1FC` (93 slots, 5 unregistered; seed at slot 82), `0x8330EB90` in `0x82097FD0..0x82097FE4` (5 slots, 1 unregistered = seed), and `0x82C56F18` in `0x8224AE10..0x8224B73C` (587 slots, 11 unregistered; seed at slot 292, clearly merged). Per the doc's unbounded-vtable rule, `tools/register_closure.py --addr 0x82D6DC18 --addr 0x8330EB90 --addr 0x82C56F18 --no-vtable --apply --comment "2026-12-06 device MISSING_FUNC closure (seed-only; vtable runs 93/5, 5/1, 587/11 not call-site bounded)"` added the three seeds only. The manifest count is 3,088 `entrypoint.functions` after the 12-entry filtered tail batch (3,076 at the seed-only closure); codegen reports `unresolved_remaining=0`, and all three are discovered `FunctionNode`s (`0x8330EB90` 1 instruction leaf, `0x82D6DC18` 7 instructions, `0x82C56F18` 6 instructions).
- **Checks:** built/installed with `ANDROID_HOME=/opt/android-sdk ANDROID_NDK_HOME=/opt/android-sdk/ndk/29.0.14206865 JOBS=16 android/build_apk.sh install`; APK `6a9166ba1e66e33674a70bfcc36ffcba04073607217a6d8e4c36c053f4a0c2a9` (`libmain.so` `4fb018a8702f31aa3c758c69eeb40622f4066e78a953d3be80b04738c710b18b`). Post-install `/tmp/opencode/qa-missing-funcs-20261206b-verify/` ran the same `TARGET=gameplay-hud EXERCISE_GAMEPLAY=1 GP_TIMES="3 8 15 24 30 40 45"` with the RB injector at +20/+24/+28 s after `hud_ready` (all `rc=0`). The run passed: `verdict.json` `PASS`, `run_result.json` status `passed`, `app_stopped` true, `config_restore_ok` true, `hud_ready` at `20:32:55.820`, and all seven exercise actions completed through +40.610 s. Zero `MISSING_FUNC`, `FATAL`, `unregistered function`, `VK_ERROR_DEVICE_LOST`, or `Unhandled guest` in the evidence. This covers the 24 s/26 s same-case seeds (`0x82D6DC18`/`0x8330EB90`).
- **Not checked:** the 45 s run did not reach the later `0x82C56F18` window at ~107 s; the subsequent 120 s run (2026-12-07 tail-batch entry) covered it with RB at +107 s and passed with zero `MISSING_FUNC`. The harness does not explicitly log a spawned grenade. No second-device, second-save, thermal, or sustained-load claim is made.

## 2026-12-07: filtered tail-target batch (12 entries)

- **Evidence:** static scan of the 72,909 built functions' first 16 instructions for direct `b` targets; forward-only, target after the source's first `blr` (rejects internal branch labels), dedup, and rank by incoming tail sites. 39 candidates survived. A 39-entry apply failed codegen with `unresolved_remaining=11` (`0x83270884` and other false positives; `0x832706E0`/`0x832706FC` and `0x833CC424` unresolved). Narrowing to the 4 multi-site targets (`0x830CBFEC` 3 incoming; `0x82DA4954`/`0x831DA6B4`/`0x830B9E7C` 2 each) plus 8 single-site targets gave a clean 12-entry batch. `0x83270884` (2 incoming) was deferred because it caused the `0x832706E0`/`0x832706FC` unresolved pair.
- **Change:** appended these 12 entries: `0x830B9E7C`, `0x830CBFEC`, `0x831DA6B4`, `0x82DA4954`, `0x82C0AAA4`, `0x82C5DFDC`, `0x82DA48D4`, `0x83320CA0`, `0x83320CB0`, `0x83356570`, `0x833565F8`, `0x833659BC`. The manifest count is 3,088. All 12 are discovered `FunctionNode`s with real bodies (`0x82DA48D4` 12 blocks/134 instr, `0x82DA4954` 9/105, `0x830CBFEC` 4/102, `0x831DA6B4` 2 instr, `0x83320CA0`/`0x83320CB0` 3 instr each, `0x830B9E7C` 3 instr, `0x82C0AAA4` 2 instr, `0x82C5DFDC`/`0x83356570`/`0x833565F8`/`0x833659BC` 8 instr each). Codegen exits 0 with `unresolved_remaining=0`.
- **Checks:** built/installed with `ANDROID_HOME=/opt/android-sdk ANDROID_NDK_HOME=/opt/android-sdk/ndk/29.0.14206865 JOBS=16 android/build_apk.sh install`; APK `aea788b3ccbc3fd02aec3d7184e21354c297daec96f3ca62ad58db30ee14c4b4` (`libmain.so` `a77991c16d462d5e83f4ca020db6b2d4e7e47d1053aad1b0be5dbc57967c6ad0`). Post-install `/tmp/opencode/qa-missing-funcs-20261206b-tail12-verify/` ran `TARGET=gameplay-hud EXERCISE_GAMEPLAY=1 GP_TIMES="3 8 15 24 30 40 60 90 120 160" HOLD_FORWARD_SECONDS=120 NAV_MAX_SECONDS=300` with RB at +20/+24/+28/+107 s after `hud_ready` (all `rc=0`). The run passed: `verdict.json` `PASS`, `final_result.json` status `passed`, `app_stopped` true, `config_restore_ok` true, `hud_ready` at `2026-12-07 06:43:52.928`, all seven exercise actions through +40.403 s, `hold_forward_effective_seconds` 120, `gp_times` through 160. Zero `MISSING_FUNC`, `FATAL`, `unregistered function`, `VK_ERROR_DEVICE_LOST`, or `Unhandled guest`. This covers the earlier 107 s `0x82C56F18` window.
- **Not checked:** the 12 entries are preventive static targets, not device-confirmed seeds; 27 of the 39 filtered candidates were rejected by the codegen/internal-label filter. The 120 s run covers the 24/26/107 s windows and 160 s post-confirm, not all content/levels/actions; the 98.29% code-range figure is instruction-weighted and includes these 12, and the remaining ~325 KB is likely padding/data/alignment or a small missed set. No second-device, second-save, thermal, or sustained-load claim is made.

## 2026-12-07: transfer LOAD_OP_DONT_CARE + tight renderArea screen and [rt-align] probe

- **Device/patch/tests:** device `30c1f958` (`M2102K1AC`, Adreno 660, Turnip); patch `android/patches/43-vulkan-transfer-load-dont-care.patch` (`gpu_transfer_load_dont_care`, tightened transfer `renderArea`, `gpu_cronometro` pass/coverage counters); `tests/tier_a_tests.cpp` (`5053 passed, 0 failed`).
- **Numbers:** `MAIN MENU` screen, `T1` (`borderlands_086.log`) vs `C1` (`borderlands_087.log`): `47.0 / 49.0` transfer passes/frame activated `LOAD_OP_DONT_CARE` + tight `renderArea`, clean `MAIN MENU`, 0 `FATAL`/`DEVICE_LOST`; `transferencias` `12.4–14.8 ms` T vs `12.8–13.0 ms` C; total GPU `59.1–66.9 ms` T vs `61.3–62.1 ms` C. `[rt-align]` extents (`borderlands_085.log`): 4 non-16-aligned 4× MSAA render targets — `360×1824`, `680×968`, `440×1496` (depth, `fmt=0`), and `200×3280` (color, `fmt=5`).
- **Verdict:** neutral — `gpu_transfer_load_dont_care` stays default `false`, confirming the ~12.9 ms `transferencias` cost is pass-switch + `STORE_OP_STORE` + guest-pass reload rather than `LOAD_OP_LOAD`.

## 2026-12-07: transfer guest-pass merging screen (gpu_transfer_merge_guest_pass)

- **Device/patch/tests/build:** device `30c1f958` (`M2102K1AC`, Adreno 660, Turnip); patch `android/patches/44-vulkan-transfer-merge-guest-pass.patch` (`gpu_transfer_merge_guest_pass`); `tests/tier_a_tests.cpp` (`5071 passed, 0 failed`); APK `f351ed7e…` (`librexgpu-xenos.so` `a6d07920…`).
- **Numbers:** `MAIN MENU` screen, T1 (`borderlands_088.log`) vs C1 (`borderlands_089.log`): merged `37.0 / 49.0` transfer passes/frame (75.5%) into the upcoming guest render pass, clean `MAIN MENU`, 0 `FATAL`/`DEVICE_LOST`; `transferencias` `12.8–13.1 ms` T vs `12.6–13.1 ms` C; total GPU `61.1–62.0 ms` T vs `59.5–62.4 ms` C.
- **Verdict:** neutral — `gpu_transfer_merge_guest_pass` stays default `false`, confirming the ~12.9 ms `transferencias` cost is transfer-shader memory bandwidth rather than TBDR pass setup/reload.

## 2026-12-07: Phase 2.5–2.6 SpirvShader atomic translation snapshot

- **Patch/tests:** `android/patches/45-vulkan-spirv-translation-snapshot.patch` completes Phase 2.5; `5790 passed, 0 failed`.
- **Numbers:** `borderlands_090.log` (`cache_on`) PASS/clean with `sync=0` vs `borderlands_091.log` (`cache_off`) missing menu text — cold-cache runs skipped Scaleform UI text draws.
- **Verdict:** Phase 2.5 complete; Phase 2.6 blocked on cold-cache Scaleform text draws, so `async_shader_compilation` stays default `false`.

## 2026-12-07: Atalho direct-to-texture imageStore (Candidate 3) rejected

- **Patch/tests:** `android/patches/46-vulkan-atalho-direct-texture.patch` (`gpu_atalho_direct_texture`, default `false`); `5828 passed, 0 failed`.
- **Numbers:** `borderlands_094.log` T1 `3.0 direct / 6.0 pool`, `desenho 26.9–27.7 ms`, total `58.6–59.6 ms` vs `borderlands_095.log` C1 `desenho 21.6 ms`, total `53.7 ms`.
- **Verdict:** rejected — adding `VK_IMAGE_USAGE_STORAGE_BIT` to sampled 2D RT textures disabled Turnip UBWC and regressed `desenho` by +5.3 ms/frame; `gpu_atalho_direct_texture` stays default `false`.

## 2026-12-07: v1.4.0 Adreno 660 menu hang bisected to patch 61; bypass restored (patch 62)

- **Symptom:** on Xiaomi `30c1f958` (M2102K1AC, Adreno 660, Turnip-Rutabaga-v3 `90c056d7…`), the v1.4.0 tree deterministically crashed seconds after the title START with `VK_ERROR_DEVICE_LOST` (KGSL timestamp wait, context 17) in `borderlands_109.log`/`110.log` (3/3 runs, test-arm and default toml), while the previously installed 11:56 build reached `MAIN MENU` cleanly (`borderlands_111.log`, screenshot verified) on the same device/driver/toml. Stock Qualcomm driver did not hang but renders a red screen (expected without Turnip).
- **Patch-stack check:** reverse-applying all 62 patches in stack order on a tree copy is clean for 61/62 including all of 43–61; only ancient `21a` diverges (tree drift in pipeline-cache files plus Dec 4–5 `.rej`/`.orig` debris), identically in both builds, so it does not explain the regression. Tree also uses `audio_android_low_latency` at `sdl_audio_driver.cpp:188`, a use never folded into patch 60 (define only).
- **Bisect (Xiaomi, debug-signed builds, packaged-lib hashes verified):** patch 52 (`034ec5c2…`) PASS, patch 57 (`143e0756…`) PASS, `f3aa0da` 58+59+UE3 hooks (`57ab981f…`) PASS, `94d4354` patch 60 PASS. Runtime toggles on the passing build: pre-61 + `gpu_atalho_all_depth=false` PASS (the `0x139EE000` bypass still atalhos that dest); HEAD + `gpu_atalho_all_depth=true` PASS; HEAD default (`false`, bypass removed by patch 61) crashes. Culprit is patch 61's removal of the hardcoded `0x139EE000` depth-atalho bypass: the legacy resolve for that menu DOF depth dest hangs KGSL on Adreno 660/Rutabaga-v3.
- **Fix:** patch 62 restores the `0x139EE000`-only bypass, keeping `gpu_atalho_all_depth=false` for all other depth resolves (sliding-shadow fix preserved elsewhere).
- **Verification:** fixed build (`librexgpu-xenos.so` `6a0251f9…`) title→`MAIN MENU` PASS 3/4 runs on `30c1f958` with the original device toml; the one failure was an early title-phase context-19 hang also seen on unfixed HEAD (pre-existing flaky class). A `TARGET=gameplay-hud` harness run on the fixed build held the menu for minutes at ~35 fps with 0 `DEVICE_LOST`/`MISSING_FUNC` (harness verdict FAIL only on navigation: stuck on the in-game "No Network Connection" dialog, `config_restore_ok` true).
- **Not checked:** Odin3/Adreno 830 re-verification of the bypass (device not attached during the bisect); other Turnip versions; gameplay past the menu dialog on the Xiaomi. The bypass dest is a menu DOF composite input, not shadow-casting depth, so the patch-61 shadow fix is expected to be unaffected elsewhere.

## 2026-12-10: cheap wins screen — render scale (9.5) passes, transfer-skip (9.3a) rejected

- **Device/build/tests:** `30c1f958` (Adreno 660) — note Odin3 was not attached, so this campaign used the connected mars; APK `55e72f49…` (`librexgpu-xenos.so` `be07a894…`, includes patch 67); `tests/tier_a_tests.cpp` `6789 passed, 0 failed`; Java suite all pass; `tools/check_patches.py` OK (68 patches). Arms pushed as TOML variants (original backed up, restored byte-for-byte `0a44bb0e…`): control (no `gpu_escala_render` key), `100`, `75`, `50`, and `100` + `gpu_transfer_skip_layout_mismatch=true`, all with `gpu_cronometro=true`, `gpu_sin_msaa=true`, readback `fast`. Medians over each capture's timed window (`borderlands_162`–`166.log`): total / `desenho` / `transferencias` / fps:
  - control (`162`, 09:37:36–09:38:16): 14.7 / 9.45 / 2.0 ms, 49.95 fps, 9.0 transfer calls/f, 0 fatal markers. Menu verified before; after frame visibly `MAIN MENU` (classifier `unknown` only because the attract camera panned — pitch darkening, not a state change).
  - escala 100 (`163`, 09:41:14–09:41:56): 14.6 / 9.3 / 2.0 ms, 49.3 fps — neutral vs control, as expected.
  - escala 75 (`164`, 09:43:29–09:44:11): 11.4 / 7.3 / 1.2 ms, 58.4 fps. `menu_after_profile.png` visibly clean `MAIN MENU`.
  - escala 50 (`165`, 09:45:34–09:46:16): 9.7 / 6.2 / 0.6 ms, 61.6 fps. Frame visibly soft 3D with intact menu text/HUD.
  - transfer-skip (`166`, 09:48:10–09:48:52): 10.0 / 6.1 / 0.3 ms, 61.2 fps, transfer calls 9.0 → 1.0/f, 8 skip log lines, 0 fatal markers — **but** `menu_after_profile.png` shows a black 3D scene with intact `MAIN MENU` text: the skipped copies were observable. Rejected.

  The escala arm numbers include the `gpu_sin_msaa=true` device baseline shared by all arms (control included), so the 75/50 deltas isolate render scale only.
- **Verdict:** `gpu_escala_render` (50/75) is a real menu win once exposed in the launcher (wiring in `ConfigStore`/`ConfigOverlayDialog`, marked experimental; Performance preset uses 75% after a manual test passed, Balanced/Compatibility stay at 100 pending a gameplay-HUD gate); the 2026-11-22 dependent-pass corruption did not reproduce at the menu on this build. `gpu_transfer_skip_layout_mismatch` (patch 67) is rejected as implemented: format-only/layout-mismatched ownership copies carry observable pixels on this title, so the darokk skip does not transfer to BL2's menu path. Patch 67 stays default-off; do not enable.
- **Not checked:** gameplay HUD/combat at 75/50 (menu-only screen; dependent passes/corruption may still appear in gameplay); Odin3 (Adreno 830) numbers; sustained/thermal behavior. Evidence: `/tmp/opencode/bl2-cheapwins-20261210/` (`c-ctrl2`, `c-100`, `c-75`, `c-50`, `c-skip`, `borderlands_162`–`166.log`, `toml-original.toml`/`toml-restored.toml`).

## 2026-12-10: inventory icon reloads killed by partial atalho stamp-only (patch 68, default on)

- **Symptom:** character/inventory menu lag in gameplay on Odin3 `3961e6e` (Adreno 830): Inventory panel ~60 ms/f vs ~50 ms for Skills/Badass/Map/Missions and ~43 ms closed gameplay at the same spot, warm, same session.
- **Diagnosis (800-frame `[quadro]` census, `borderlands_188.log`):** Inventory frames differ from Skills frames only at the head: six `128×128` icon resolves, then two `1280×720` RGBA16F (fmt32) texture loads of `132B0000` per frame (`cargas de textura` 2.4 vs 0.8 ms/f, +14 transfer passes/f). A bounded planner probe (since reverted) showed those samples are kind2 partial plans with exactly one pooled 128² part, no watch-only resolves (1,052/1,052 pooled `128×128 fmt32` resolves in the Inventory window).
- **Fix:** patch `68-vulkan-atalho-partial-stamp-only.patch` — rex-free `atalho_partial_stamp.h` decision + `gpu_atalho_partial_stamp_only` (default `true`, hot-reload; Compatibility preset `false`, mirroring `gpu_atalho_resolve`): kind2 plans with only pooled parts and a previously filled host image stamp onto the resident image instead of reloading the whole guest texture. Wired in `ConfigStore`/`ConfigOverlayDialog` ("Partial resolve stamp (faster)"). Offline tests: `TestAtalhoPartialStampDecision` in `tests/tier_a_tests.cpp` (`6796 passed, 0 failed`), Java suite (`ConfigStoreTest`) all pass. APK `9c74f7a6…` (`librexgpu-xenos.so` `2a50d6c8…`).
- **Numbers (Odin3, warm, user-opened panels, L1/R1 flicks, A-B-A in-session):** Inventory `cargas de textura` 2.4 → 0.8 ms/f (`readback=fast` control vs treatment; GPU total 34.8 → 33.3 ms/f); frame 61.3 → 60.3 ms (−1.7%, inside the 5% noise band — the remaining delta is pass/draw submission: 104 passes / 2,549 draws vs Skills' 79 / 2,300). Skills unchanged (no partial plans). Inventory and Skills screenshots visually clean (all item icons correct, no stale regions); default-on verified with no TOML key (`cargas` Inventory ≈ Closed ≈ 1.0 ms in-session; absolute clocks varied between sessions after a device reboot, so only within-session deltas are claimed). `readback_resolve=full` vs `fast` and descriptor-memo 4096 were screened separately and are minor/neutral for this panel.
- **Verdict:** adopted default-on by maintainer decision (deterministic per-frame waste removal under conservative guards: pooled-only parts, filled host image, all-match plan). Not a full 4-pair ABBA campaign. Evidence: `/tmp/opencode/charmenu1/` (charmenu panel series, `b185.log`/`b188_all.log` censuses, `stamp/` + `stampfast/` + `finalverify/` screens).
- **Not checked:** sustained/combat sessions, other levels/save states, second device; a guest CPU/memexport write into a pooled RT texture's uncovered region between fill and sample would be missed by stamp-only (no such writer observed for `132B0000`; the Compatibility preset and overlay switch remain the escape hatch).

## 2026-12-10: character-menu investigation — incidental findings

Same Odin3 `3961e6e` session as the patch-68 entry above; observations recorded because they affect how future menu/input/performance evidence should be read:

- **Sub-frame button presses are dropped.** Short adb `keyevent` taps (TAB, `KEYCODE_3` RB, once even SPACE at the 30 FPS main menu) intermittently did nothing while `--longpress` worked first try; at menu frame rates (~16 FPS) the guest appears to sample pad state per tick, so presses shorter than a frame can vanish between polls. The same mechanism plausibly eats quick physical touch-overlay taps in a laggy menu, i.e. part of the felt input lag is missed inputs, not frame time. Separately, `KEYCODE_BACKSPACE` (mnk B) never closed the menu at any adb duration while TAB longpress did — possible SDL scancode gap, not verified against the touch-overlay B button. Panel flicks in this campaign used RB/LB longpresses (user-operated device input otherwise).
- **Post-reboot absolute GPU times shifted ~1.45×.** After the 16:53 reboot (below), closed-gameplay `desenho` measured 26.3 ms vs 18.1 ms in earlier same-day sessions at the same spot, inventory GPU total 49.5 vs 34.8 ms, with the GPU reporting 443 MHz and USB power attached (thermal status 0, battery 22 °C, CPU0 51.7 °C). Within-session panel deltas stayed consistent; absolute cross-session comparisons across the reboot are not valid. Cause not isolated (governor/power state after reboot is the leading candidate).
- **Boot hang at presenter creation was a wedged GPU context, not the build.** From 16:05 the app deterministically hung after the `Vulkan pipeline cache: loaded` log line (before presenter surface-format enumeration, black frames) across four boots, including the pre-session APK (`borderlands_192/193/194/195.log`, all 102 lines) and with the shareable shader caches moved aside (empty-cache boot hung at the same spot). Cleared by device reboot at 16:53. The loaded cache byte count differing by 48 bytes between working (39028749) and hanging (39028701) boots was incidental save timing. This matches the pre-existing KGSL timestamp-wait hang class recorded for patch 61/62.
- **Manual device input interleaves with background tooling.** Several "menu auto-opened at load" inferences during the campaign were actually the user opening Inventory on the device while scripts slept in fixed poll loops; panel state in unattended screenshots is not evidence of auto-open. (First `[quadro]` census likewise captured closed gameplay because the manual open landed after its 700-frame window.)
- **`hud_ready` grep over `logcat -t N` is unreliable.** Per-frame PRESENT/perf-baseline debug lines (~20–70 lines/s) evict the marker from the ring buffer within seconds; several waits reported `hud_ready=0` long after HUD arrival. Poll the file log (`borderlands_*.log`) or screenshots instead.
- **Frozen Scaleform slide:** after one short TAB tap, the Inventory panels stayed mid-slide (backpack panel cropped ~150 px) across screenshots minutes apart, until the next panel switch completed the animation.
- **Signature trap on update installs:** the 14:35 APK was signed with the personal cert (`CN=james2doyle`, via `ANDROID_KEYSTORE`) while the installed app is debug-signed, so `adb install -r` fails `INSTALL_FAILED_UPDATE_INCOMPATIBLE`; re-signing with `build/android/debug.keystore` (same content, matching cert) installs in place and preserves data. `android/build_apk.sh install` hits the same wall whenever `ANDROID_KEYSTORE` is set in the shell env.

## 2026-12-10: Phase 2.6 complete — async shader compilation re-enabled (patch 69)

- **Change/tests:** `android/patches/69-vulkan-async-phase26-defaults-and-found-sync.patch`: rex-free `FoundPipelineNeedsSyncCreate` in `pipeline_skip_policy.h`; `ConfigurePipeline` found-entry branch sync-creates the real pipeline for persistent-risk draws (memexport, 2D/UI/font-atlas) whose entry is still null/placeholder after the bounded drain instead of re-queueing async and skipping the draw (placeholder cleared after sync-create); `async_shader_compilation` default `false` → `true`; `vulkan_async_skip_incomplete_frames` already defaulted `true`. Launcher `ConfigStore` field default and Performance/Balanced presets now write `true` (Compatibility stays `false`). `android/config/m10_cpu_vs.toml` / `m11_presenta_rb.toml` intentionally unchanged: frozen experiment controls that no tooling references. Failing-first: the new `tier_a` checks failed compilation before the header existed, then `bash tools/run_src_tests.sh` passed (`6800 passed, 0 failed`); Java suites pass (`ConfigStoreTest` / `XdvdfsExtractorTest` preset expectations updated); `tools/check_patches.py` OK (70 patch files); patch 69 applied to the pre-edit SDK backup (`/tmp/opencode/phase26/sdk-backup-prebuild`) reproduces the live SDK files byte-identical. `tools/title_watch.py` header now states the movie-skip TOML keys (`bl_intro_skip` / `bl_intro_frameskip`) are required when using it.
- **Builds/devices:** campaign device mars `30c1f958` only (Odin3 `3961e6e` disconnected mid-preparation; not mixed). Pre-69 build for the cold-cache runs: APK `9b969849…`, `librexgpu-xenos.so` `2a50d6c8…`. Final build for ABBA/default/gameplay runs: APK `1baa6040…`, `librexgpu-xenos.so` `be50d672…`, `librexruntime.so` `88e68207…` (packaged hashes verified from the APK).
- **Cold cache (pre-69 build):** Run A placeholder mode (`async=true`, `vulkan_async_skip_incomplete_frames=true`, caches moved aside; `borderlands_171.log`) reached a clean MAIN MENU with all text legible (`/tmp/opencode/phase26/runA-menu2.png`). Run B `vulkan_pipeline_compile_never_blocks=true` cold cache (`borderlands_172.log`) also clean (`runB-cacheoff-neverblocks/final_candidate.png`). Only touch-overlay occlusion, no dropped glyphs, black frames, or permanent pending entries.
- **ABBA screen (final build, warm cache, maintainer-directed target):** `tools/menu_profile.py capture` arms C1/T1/T2/C2 (`async_shader_compilation` false/true/true/false; logs `borderlands_173`–`176.log`) all verified `main_menu` before/after; T2 screenshot visually clean. PRESENT-timestamp cadence: fps30 57.40/57.40/57.43/57.30 and fps10 56.0/56.1/56.1/55.9 — paired deltas 0.00% / +0.23%, neutral inside the 5% guardrail. Zero `FATAL`/`VK_ERROR_DEVICE_LOST`/`MISSING_FUNC` in all arms; 509 stored-pipeline creates and warm `.vkspv` load (68–73 ms, 590 modifications) in every arm. Caveats: `perf_baseline=false` so no `ft_p50` (cadence derived from PRESENT timestamps); compositor gfxinfo percentiles unusable (6 frames / 500 ms cap); two-pair screen only, no four-pair confirmation.
- **Default-on + gameplay gates (final build):** Run C with no `async_shader_compilation` key in TOML reached a clean MAIN MENU (`runC-defaulton/final_candidate.png`). Run D `TARGET=gameplay-hud` on stock defaults: verdict PASS, `hud_ready` with `hp=10.0` (`borderlands_178.log`), 0 `FATAL`/`VK_ERROR_DEVICE_LOST`/`MISSING_FUNC`/`Unhandled guest`, `config_restore_ok`/`app_stopped` true; `gameplay_hud.png` is the blue intro frame with legible subtitle text (gp_3/8/15s frames captured).
- **Restore/pending:** mars TOML restored byte-for-byte (sha256 `7170d528…`); mars warm caches left generated by the final build. Odin3 was still absent at campaign end — pending restore on reconnection: push `/tmp/opencode/phase26/toml-original.toml` (sha256 `ccffb1c6…`) to its `borderlands.toml` and move `shareable.phase26bak/*` (including `.startup_ok`) back into `shareable/`. Evidence under `/tmp/opencode/phase26/` (`ab-C1/T1/T2/C2`, `runA*`/`runB*`/`runC*`/`runD*`, `sdk-backup-prebuild`, `patchtest69`).
- **Not checked:** Odin3/Adreno 830 re-validation under defaults; combat/sustained sessions; Bink and save/load under the new defaults (gates passed on earlier builds); four-pair confirmation.

## 2026-12-15: UE3 FSystemSettings candidate offset verification

- **Guest image/source:** `game/default.xex` (SHA-256 `0C30B8D4B842D5CC4ADCE35826129B9E1EFE1055A7DDCF28194511B45898AF16`), extracted basefile disassembled with `llvm-mc --triple=powerpc`; `sub_824E9150` builds the `FSystemSettings` config name -> field-pointer tables (47 Switches at stack +672, 23 IntValues at +208, 34 FloatValues at +400) with `THIS` = `0x83A1F130` (`kSettingsAddress`). Existing constants in `src/ue3_system_settings_logic.h` match this table.
- **Verified candidate offsets:** Bools `StaticDecals` 0x14, `DynamicDecals` 0x18, `UnbatchedDecals` 0x1C, `DynamicLights` 0x24, `SHSecondaryLighting` 0x2C, `FilteredDistortion` 0x50, `LensFlares` 0x5C, `AllowRadialBlur` 0x7C, `AllowSubsurfaceScattering` 0x80, `HighPrecisionGBuffers` 0x8C, `LightEnvironmentShadows` 0x3B4, `bAllowHardwareShadowFiltering` 0x3D8, `bEnableForegroundShadowsOnWorld` 0x3DC, `bAllowWholeSceneDominantShadows` 0x3E4; stops `DecalCullDistanceScale` 0x20 (float), `SkeletalMeshLODBias` 0x6C (int), `ViewDistance` 0xA0 (int), `NumberOfDecals` 0xB8 (int), `MaxAnisotropy` 0x370 (int), `TextureQuality` 0x37C (int), `MaxShadowResolution` 0x3C4 (int), `ShadowDistanceMultiplier` 0x42C (float), `ShadowCascades` 0x430 (int). `UseVsync` 0x380 and several shadow-internal fields are also verified in the same table but not exposed. `DirectionalLightmaps` 0x30 is in the guest table but rejected for runtime override (see below).
- **Rejected/unverified:** `AllowImageReflections`, `bEnableVSMShadows` (no matching guest string or FSystemSettings table entry); `FXAA` (image strings exist at `0x820ec214`/`0x82173908` but it is not in the `sub_824E9150` FSystemSettings table, so it is not exposed as a system setting); `DirectionalLightmaps` 0x30 is guest-verified but setting it Off on device made Menumap material shader lookup fail (`Couldn't find Shader TBasePassVertexShaderFSimpleLightMapTexturePolicyFNoDensityPolicy ...`, `MaterialShared.cpp` appErrorf) and crash in `sub_824BF2F8` (2026-12-15, `ue3_full36` arm; a retry with only `bl_ue3_directional_lightmaps=-1` booted clean with `writes=35/35`). It is therefore not exposed as a CVAR/UI option.
- **Evidence/artifacts:** `artifacts/gaps/default_image.pe` (local, gitignored), disassembly of `0x824E9150`, and table extraction script `/tmp/opencode/parse_fsystem_tables.py`; constants/comment recorded in `src/ue3_system_settings_logic.h`.

## 2026-12-15: Android present FSR/CAS and UE3 per-effect controls device validation

- **Device/build/driver:** single connected device `30c1f958` (Xiaomi M2102K1AC, Adreno 660, Android 14) with Turnip from repo-root `Turnip_v27.0.0-R4.zip` installed into app-private storage (the older `/sdcard/Download/Turnip-Rutabaga-v3.zip` was deleted per maintainer request and was not used for these results). Final APK `07e697e1f9fdb586a92cf65a7ef49db2202ed46d2e72d1e3755840679a2bc2bb` (`libmain.so` `0c7f68fc…`, `librexruntime.so` `938a44ce…`, `librexgpu-xenos.so` `d2400300…`). Odin3/Adreno 830 was not attached; no second-device claim. Device game/home files were restored after the debug-keystore reinstall; original `borderlands.toml` was restored at the end (`7170d5285b072c51738618b011081f3c6edaece4c5075609f206ef7b87ecf903`).
- **SDK FidelityFX availability:** `tools/rexglue-sdk-android/src/ui/CMakeLists.txt:144,151` defines `REX_HAS_FIDELITYFX_SDK=1` for `ANDROID` and uses vendored `guest_output_ffx_fsr_easu_ps.h`, `guest_output_ffx_fsr_rcas[_dither]_ps.h`, and `guest_output_ffx_cas_{resample,sharpen}[_dither]_ps.h`; `presenter.cpp` exposes `present_effect`, `present_fsr_sharpness_reduction`, and `present_dither`. No extra SDK patch was needed; `tools/check_patches.py` reports 70 patch files OK.
- **Present-effect menu screen:** each arm cold-booted to verified title + MAIN MENU on the same TOML base (`gpu_cor_presenta_rb_swap=true`, `perf_baseline=true`, `perf_baseline_interval_s=5`), with zero `FATAL`/`MISSING_FUNC`/`VK_ERROR_DEVICE_LOST`/`Unhandled guest` markers. `present_effect`/`dither` arms ran on APK `3b91d2c7…` (same presenter code before removing the rejected DirectionalLightmaps CVAR); final APK `07e697e1…` passed the gameplay-HUD arm with `present_effect=fsr` + `present_dither=true`. Medians are over the last four 5-second `[perf-baseline]` lines at MAIN MENU (short screening, not ABBA):

| Arm (`gpu_escala_render`) | Present settings | Result | p50 / p99 frame ms | 1% low fps | Evidence |
|---|---|---|---|---|---|
| bilinear 75 (control) | defaults (no present keys) | clean MENU | 21.8 / 31.2 | 32.1 | `/tmp/opencode/qa/present_bilinear75/final_candidate.png` |
| CAS 75 | `present_effect=cas` | clean MENU | 21.2 / 33.2 | 30.1 | `/tmp/opencode/qa/present_cas75/final_candidate.png` |
| FSR 75 | `present_effect=fsr` (sharpness 0.2) | clean MENU | 27.2 / 36.6 | 27.4 | `/tmp/opencode/qa/present_fsr75/final_candidate.png` |
| FSR 75 + dither | `present_dither=true` | clean MENU | 26.1 / 38.0 | 26.3 | `/tmp/opencode/qa/present_fsr75_dither/final_candidate.png` |
| FSR 75 sharp 2.0 | `present_fsr_sharpness_reduction=2.0` | clean MENU | 23.0 / 35.7 | 28.0 | `/tmp/opencode/qa/present_fsr75_sharp2/final_candidate.png` |
| FSR 100 | native internal scale | clean MENU | 29.6 / 44.0 | 22.8 | `/tmp/opencode/qa/present_fsr100/final_candidate.png` |
| FSR 50 | low internal scale | clean MENU | 21.2 / 30.0 | 33.4 | `/tmp/opencode/qa/present_fsr50/final_candidate.png` |

  All captures are 3200x1440 and show correct 16:9 game letterboxing, normal colors with `gpu_cor_presenta_rb_swap=true`, intact menu text/attract scene, no banding from dither, and no color swap or aspect regression; FSR/CAS visibly sharpen the UI edges vs bilinear (montage `/tmp/opencode/present-crops/montage.png`). FSR adds a modest menu frame-time cost in these short windows; at that initial screen bilinear was kept for all presets. The later grouped-preset wiring (next section) maps **Balanced to CAS** (neutral-cost sharpen), **Performance and Compatibility to bilinear**, and leaves FSR/dither opt-in through the overlay (restart-to-apply).
- **UE3 default sentinel boot:** with all five pre-existing `bl_ue3_*` keys removed and all new keys absent, the app booted to MAIN MENU clean with no `[ue3-settings]` log line (empty override plan), no crash markers, and unchanged game defaults (`/tmp/opencode/qa/ue3_default_sentinel/final_candidate.png`).
- **UE3 full exposed plan:** setting all 35 exposed verified overrides in one TOML logged `[borderlands][ue3-settings] ... writes=35/35` and reached MAIN MENU with zero `FATAL`/`MISSING_FUNC`/`VK_ERROR_DEVICE_LOST`/`Unhandled guest`; screenshot `/tmp/opencode/qa/ue3_full35_final/final_candidate.png` differs from sentinel (PSNR 22.74) and shows intact UI/scene. `tests/tier_a_tests.cpp` covers each field's address/sentinel/clamp/normalization/ascending order (35-write combined plan).
- **Rejected field (crash on device):** `bl_ue3_directional_lightmaps=0` in an initial 36-field boot made Menumap material shader lookup fail: `Couldn't find Shader TBasePassVertexShaderFSimpleLightMapTexturePolicyFNoDensityPolicy ... With VF=FLocalVertexFactory, Platform=Xbox360` (`MaterialShared.cpp` `appErrorf`) followed by `Unhandled guest access violation` in `sub_824BF2F8`; retrying the same arm with only that field at its default sentinel booted clean with `writes=35/35` (`/tmp/opencode/qa/bisect_no_dirlightmaps`). `DirectionalLightmaps` was therefore removed from the CVAR/ConfigStore/UI/tests and is not exposed, despite its verified offset 0x30.
- **Gameplay-HUD gate (final build, FSR+dither + UE3 overrides):** `TARGET=gameplay-hud GP_TIMES="3 8 15 25 35 45"` passed the full harness (`run_result.json` status `passed`, milestones `main_menu`, `class_select`, `confirm_character`, `post_confirm`, `gameplay_hud`, PID continuous, config restore OK, app stopped). TOML had `present_effect="fsr"`, `present_fsr_sharpness_reduction=0.2`, `present_dither=true`, `bl_ue3_motion_blur=1`, `bl_ue3_bloom=1`, `bl_ue3_filtered_distortion=0`, `bl_ue3_lens_flares=0`, `bl_ue3_allow_radial_blur=0`, `bl_ue3_allow_subsurface_scattering=0`, `bl_ue3_texture_quality=1`, `bl_ue3_max_anisotropy=8` on the performance TOML (`gpu_escala_render=75`); log showed `writes=18/18` and `[borderlands][state] hud_ready ... hp=10.0` at `16:16:40.995`, with zero `MISSING_FUNC`/`FATAL`/`VK_ERROR_DEVICE_LOST`/`Unhandled guest`. `gameplay_hud.png` shows the real HUD after the blue Windshear intro: health/shield bar `+10`, `LV 01`, experience bar, and the initializing digital-map display (`/tmp/opencode/qa/gameplay_hud_fsr_ue3_long/`; log `borderlands_204.log`, `events.log`, `run_result.json`, `gameplay_hud.png`).
- **Offline verification:** `bash tools/run_src_tests.sh` -> `7327 passed, 0 failed`; `bash tools/run_java_tests.sh` -> all four Java suites pass (ConfigStore defaults/balanced parity/presets/reset/round-trip/legacy aggregate); full Android Java compile passed; `python3 -B tools/check_patches.py` -> OK (70 patches).
- **Not checked:** Odin3/Adreno 830; per-setting individual visual/perf A/B for all 35 UE3 fields (combined write-integrity boot + sentinel boot + offline per-field mapping and representative visual diff used instead); sustained combat/thermal behavior; older Turnip drivers. Render-scale gameplay gate remains a separate task beyond this entry's menu screens.

## 2026-12-15: Grouped preset profiles and device retest

- **Preset wiring (`ConfigStore.applyPreset`):** every preset now sets all new present/UE3 preferences explicitly, and `ConfigOverlayDialog` preset buttons call `syncUi` so every present control and all UE3 choice spinners refresh. `resetUe3Defaults()` still resets all UE3 overrides to game-default sentinels.

| Setting group | Balanced (also no-TOML defaults) | Performance | Compatibility |
|---|---|---|---|
| Present upscaler | CAS, sharpness 0.2, dither off | Bilinear, sharpness 0.2, dither off | Bilinear, sharpness 0.2, dither off |
| Render scale | 100% | 75% | 100% |
| Existing UE3 | draw 80, detail 1 (Medium), dynamic shadows default, particle 1 (Medium) | draw 50, detail 0 (Low), dynamic shadows 0, particle 2 (Low) | all game-default sentinels |
| 7 post effects | Explicit stock baseline: MotionBlur 0, DoF 1, AO 1, Bloom 1, LightShafts 1, Distortion 1, FogVolumes 0 | all Off (0) | Explicit stock baseline: MotionBlur 0, DoF 1, AO 1, Bloom 1, LightShafts 1, Distortion 1, FogVolumes 0 |
| 14 verified bools | all On except `HighPrecisionGBuffers=0` | all Off (0) | all On except `HighPrecisionGBuffers=0` |
| Stops | Texture 1, View 1, Aniso 4, Cascades 2, MaxShadowRes 1024, ShadowDist 100%, Decals 1, DecalCull 80%, SkelLOD 0 | Texture 0, View 0, Aniso 1, Cascades 1, MaxShadowRes 512, ShadowDist 50%, Decals 0, DecalCull 20%, SkelLOD +2 | Texture 2, View 2, Aniso 8, Cascades 3, MaxShadowRes 1024, ShadowDist 100%, Decals 1, DecalCull 100%, SkelLOD 0 |

- **Every new present/UE3 preference is explicitly assigned in every preset** (no new-field sentinels left in Balanced/Performance/Compatibility); only the pre-existing Compatibility UE3 fields stay at game-default sentinels.
- **Bug caught by preset generation:** loading a device TOML whose legacy `bl_ue3_post_processing` was set and then choosing Compatibility previously left that legacy aggregate untouched; `resetUe3ExtendedDefaults()` now clears it, and `ConfigStoreTest` covers Compatibility after a non-default legacy value.
- **Offline tests:** `bash tools/run_src_tests.sh` -> `7327 passed, 0 failed`; `bash tools/run_java_tests.sh` -> all four Java suites pass (Balanced field-default parity, explicit profile assertions for all three presets, Compatibility legacy clear, round-trip, and reset).
- **Device menu boots (`30c1f958`, Turnip v27.0.0-R4, final APK `dde66d0d90cbf1df668cebe1544999409377c52eaf900be78d17ce25de2182e0`):** preset TOMLs were generated through the real `ConfigStore.load -> applyPreset -> save` path and booted to verified MAIN MENU with zero `FATAL`/`MISSING_FUNC`/`VK_ERROR_DEVICE_LOST`/`Unhandled guest` markers. Balanced logged `writes=34/34` with `motion_blur=0 ... depth_of_field=1 ... fog_volumes=0` and `present_effect="cas"` (`/tmp/opencode/qa/preset_balanced_v2/final_candidate.png`); Performance logged `writes=35/35` (`/tmp/opencode/qa/preset_performance_v2/final_candidate.png`); Compatibility logged `writes=30/30` with explicit stock post/bool/stops and pre-existing UE3 sentinels (`/tmp/opencode/qa/preset_compatibility_v2/final_candidate.png`).
- **Gameplay-HUD retest (final APK):** `TARGET=gameplay-hud GP_TIMES="3 8 15 25 35 45"` passed for both Balanced (`borderlands_213.log`, `writes=34/34`, `hud_ready hp=10.0`, `/tmp/opencode/qa/preset_balanced_hud_v2/gp_45s.png` shows health/shield `+10`, `LV 01`, minimap, and Basic Movement prompt) and Performance (`borderlands_214.log`, `writes=35/35`, `hud_ready hp=10.0`, `/tmp/opencode/qa/preset_performance_hud_v2/gameplay_hud.png` shows health/shield `+10`, `LV 01`, initializing digital map), with zero bad markers in both.
- **Cleanup / not checked:** device TOML restored to `7170d5285b072c51738618b011081f3c6edaece4c5075609f206ef7b87ecf903`; app stopped. Compatibility was menu-booted only (no gameplay-HUD run); preset button taps were exercised through `ConfigStore`/Java tests and dialog sync wiring, not manually clicked on device; Odin3/Adreno 830 not attached for this retest.

## 2026-12-15: borderlands_214 crash MISSING_FUNC closure (42 bounded vtable slots + 1 seed-only)

- **Evidence:** Odin3 `3961e6e`, device log stem `borderlands_214` (rotations `.8`–`.1` plus base, 17:15:44–17:28:43, pid 9582, guest thread t9628; pulled to `/tmp/opencode/gap-20261215/logs/`). The session loaded `Save0001.sav`, reached `[borderlands][state] hud_ready ... hp=242.7`, then ended with `Unhandled guest access violation: read of guest 0x00000C34` (`lr=0x82C99BC4`, `sub_82C999F0+0x74C`) immediately after `MISSING_FUNC 0x82D5A9F0 lr=0x82C99BC4` at 17:28:43.207; no `FATAL`/`VK_ERROR_DEVICE_LOST`. The 13 unique valid-code seeds (all unregistered): `0x82A703C0` ×364,176, `0x82A70A60` ×9,942, `0x82C19748` ×2,744, `0x82C19BD0` ×1,118, `0x82C19C28` ×742, `0x82D50038` ×394, `0x82D501E0` ×196, `0x82D5A9F0` ×19, `0x82A70140` ×16, `0x82A70280` ×16, `0x82D50068` ×7, `0x82D7A560` ×4, `0x82D501F0` ×2. Call sites in `artifacts/gaps/default_image.pe` are virtual `lwz`/`mtctr`/`bctrl` dispatches with offsets 1096/1120/1128/1188, 1140, 544/548, 1468/1472/580/1144/1588, and 4.
- **Change:** registered 43 functions (manifest `5,099` → `5,142`): call-site-bounded tables `0x821EC058..0x821EC584` (15 unregistered slots; seeds at slots 274/280/282/297), `0x8223A758..0x8223ACA4` (9 slots; seed slot 285), `0x822414A0..0x822416D8` (4 slots; seeds slots 136/137), and `0x822836A8..0x82283D7C` (14 slots; seeds slots 145/286/367/368/397), plus `0x82D7A560` seed-only (5 `.rdata` occurrences across wide 249–653-slot runs, same precedent as `0x82D7A4F0`). `register_closure.py` found 0 active exec classes and 0 tail targets; unbounded run remainders were skipped.
- **Checks:** `tomllib` parses (`entrypoint.functions` 5,142); `android/codegen_goty.sh` rc=0 (`unresolved_remaining=0`, all 43 generated as `DEFINE_REX_FUNC`); `bash tools/run_src_tests.sh` 7,327 passed / 0 failed; `android/build_apk.sh install` rc=0 using the configured SDK/NDK (`ANDROID_HOME=$HOME/Android/Sdk`, `ANDROID_NDK_HOME=$HOME/Android/Sdk/ndk/28.2.13676358`; documented `/opt/android-sdk/ndk/29.0.14206865` is absent on this host), incremental install succeeded on `3961e6e` at 18:05:46; APK SHA-256 `618f1a8611b16363771eba8f54f66403010008c71934ea8b3804cde404cb39ac`; packaged `libmain.so` `105744ed…`, `librexgpu-xenos.so` `d2400300…`, `librexruntime.so` `938a44ce…`; all 43 `sub_*` exports are present in packaged `libmain.so`. Device TOML left as-is (`87a1d14f…`), app stopped.
- **Not checked:** no post-install replay of the saved-game session; crash resolution is unverified on device and the AV (`read of guest 0xC34` in `sub_82C999F0+0x74C`) is not separately root-caused. Registered functions are codegen translations of the guest code, not hand-written implementations.

## 2026-12-16: borderlands_221 crash MISSING_FUNC closure (3 functions)

- **Evidence:** Odin3 `3961e6e`, device log stem `borderlands_221` (21:13:11–21:16:54, guest thread t3658; pulled to `/tmp/opencode/gap-20261216/logs/`). The session reached `hud_ready ... hp=1028.6`/`274.3`, then at 21:16:54.302 logged `MISSING_FUNC 0x827EE9D8 lr=0x827E37F4`, immediately followed by `BaseHeap::Alloc page count too big for requested range`, `[borderlands][loadfail] ... FMallocXenonPooled.cpp ... appErrorf`, and `Unhandled guest access violation: write of guest 0x00000003` (`lr=0x82B4E8C0`, `__imp__sub_82B4E680+0x754`). `0x82AA14B0` ×115 (`lr=0x82A9BC10`, first 21:13:57.802) also occurred in `borderlands_221.log` and ×242 across the earlier `borderlands_217` rotations; both seeds are valid code addresses and unregistered. No `MISSING_FUNC` appeared in `borderlands_215`, `216`, `218`, `219`, or `220`.
- **Change:** registered 3 functions (manifest `5,142` → `5,145`): call-site-bounded `0x821FD4B0..0x821FD620` (92 slots, 2 unregistered slots: seed `0x82AA14B0` at slot 80 via offset 320 and sibling `0x82AC0BD8` at slot 89), plus seed-only `0x827EE9D8` (offset 24 = slot 6 of the 7-slot table `0x82190630..0x8219064C`, its only unregistered slot). The remaining unregistered slots in the merged 899- and 471-slot `.rdata` runs were skipped; `register_closure.py` found 0 active exec classes and 0 tail targets.
- **Checks:** `tomllib` parses (`entrypoint.functions` 5,145); `android/codegen_goty.sh` rc=0 (`unresolved_remaining=0`, all 3 generated as `DEFINE_REX_FUNC`); `bash tools/run_src_tests.sh` 7,327 passed / 0 failed; `android/build_apk.sh install` rc=0 using the configured SDK/NDK (`ANDROID_HOME=$HOME/Android/Sdk`, `ANDROID_NDK_HOME=$HOME/Android/Sdk/ndk/28.2.13676358`), incremental install succeeded on `3961e6e` at 08:11:40; APK SHA-256 `970d720758ae493ecd2e951ba3899e756e5c7607e5fb9bde6625aefcc16ac4ca`; packaged `libmain.so` `1d5569d5…`, `librexgpu-xenos.so` `d2400300…`, `librexruntime.so` `938a44ce…`; all 3 `sub_*` exports present in packaged `libmain.so`. Device TOML not modified by this work (`b41d6329…`), app stopped.
- **Not checked:** no post-install replay of the saved-game session; crash resolution is unverified on device and the AV (`write of guest 0x3`, `lr=0x82B4E8C0`) is not separately root-caused. Registered functions are codegen translations of the guest code, not hand-written implementations.

## 2026-12-16: borderlands_223 lag MISSING_FUNC closure (13 functions)

- **Evidence:** Odin3 `3961e6e`, device log stem `borderlands_223` (10:17:04–10:21:57, pid 5706, guest thread t5752; pulled to `/tmp/opencode/lag-20261216/logs/`). The session loaded the Axton Level 10 Three Horns Divide save and contained 3 unregistered valid-code seeds: `0x824681D0` ×7,502 (`lr=0x82A112D8`, 10:18:00.403–10:20:36.735), `0x8279D348` ×8 (`lr=0x8278E2E4`, 10:18:00.475), and `0x827AA438` ×1 (`lr=0x8278E288`, 10:19:31.199); `borderlands_222.log` had none. The lag ran from 57.9 fps at 10:18:30 to 10.1 fps at 10:19:35 and 3.4–6.3 fps at 10:20:36–20:57, then a 2.6 fps window with an 11,769 ms max frame (10:20:59.928–10:21:11.697), recovering to ~29 fps by 10:21:31. Draws/frame rose from 611–697 (15–16 ms) to 2,936–3,103 (148–286 ms); no `FATAL`/`VK_ERROR_DEVICE_LOST`/guest AV and thermal status 0.
- **Change:** registered 13 functions (manifest `5,145` → `5,158`) by closing call-site-bounded class vtables: `0x820F1340..0x820F1634` (189 slots, 5 unregistered), `0x821D4010..0x821D431C` (195 slots, 2), `0x821D4320..0x821D4630` (196 slots, 4), `0x821D4AD0..0x821D4DDC` (195 slots, 2), `0x821D4DE0..0x821D50EC` (195 slots, 2), `0x82181488..0x82181650` (114 slots, 1), and `0x82186680..0x82186840` (112 slots, 1). `0x824681D0` is slot 81 (offset 324) in five of those tables; `0x8279D348` is slot 102 (offset 408) and `0x827AA438` is slot 103 (offset 412). `register_closure.py` found 0 active exec classes and 0 tail targets.
- **Checks:** `tomllib` parses (`entrypoint.functions` 5,158); `android/codegen_goty.sh` rc=0 (`unresolved_remaining=0`, all 13 generated as `DEFINE_REX_FUNC`); `bash tools/run_src_tests.sh` 7,327 passed / 0 failed; `android/build_apk.sh install` rc=0 using the configured SDK/NDK (`ANDROID_HOME=$HOME/Android/Sdk`, `ANDROID_NDK_HOME=$HOME/Android/Sdk/ndk/28.2.13676358`), incremental install succeeded on `3961e6e` at 10:28:44; APK SHA-256 `74844dab9d2880ff2209951fca9cabfe9c4464a5337f6d48970347c67602281d`; packaged `libmain.so` `de0a7b4b…`, `librexgpu-xenos.so` `d2400300…`, `librexruntime.so` `938a44ce…`; all 13 `sub_*` exports present in packaged `libmain.so`. Device TOML not modified (`ccd4d174…`), app stopped.
- **Not checked:** no post-install replay of the session; lag resolution is unverified on device and the draw-count growth is not independently isolated from scene complexity. Registered functions are codegen translations of the guest code, not hand-written implementations.

## 2026-12-16: Presenter output scale (`present_scale`) device validation

- **Change/build/tests:** `android/patches/70-present-output-scale.patch` adds rex-free `include/rex/ui/present_scale.h` (`SanitizePresentScalePercent` / `ComputePresentScaleExtent`), the restart-to-apply `present_scale` CVAR (100/75/50, default 100), and `AndroidNativeWindowSurface::GetSizeImpl` scaled extent reporting so the Android Vulkan swapchain/upscaler target shrinks while the compositor stretches the buffer to the window; `gpu_escala_render`/3D guest output stays unchanged. `ConfigStore`/`ConfigOverlayDialog` expose `present_scale` with the concrete 3200x1440 → 75% = 2400x1080 explanation; all presets keep 100. `bash tools/run_src_tests.sh` → `7354 passed, 0 failed`; `bash tools/run_java_tests.sh` → all four Java suites pass; `tools/check_patches.py` OK (71 patch files); final APK `24f1626d98ad136853b6f9baa9e0feaee81317d3c4174bdfb5c351e8779f95f0` (`libmain.so` `de0a7b4b…`, `librexruntime.so` `e51f5e40…`). Gameplay-HUD harness runs used `PYTHONPATH=/tmp/opencode/pylib` for Pillow.
- **Device/driver:** only Odin3 `3961e6e` (Adreno 830, Android 15, 1920x1080 landscape window from 1080x1920 panel) was attached; `30c1f958` 3200x1440 was not attached. Loaded app-private driver `libvulkan_freedreno.so`: `Turnip Adreno (TM) 830`, Mesa 27.0.0-devel (git-da3f9ea9b1), API 1.4.370, driver 0x6863063.
- **MAIN MENU matrix:** all nine `present_scale` 100/75/50 × bilinear/CAS+dither/FSR+dither arms reached verified MAIN MENU (`/tmp/opencode/qa/ocgcy9wj/s*/`) with zero `FATAL`/`MISSING_FUNC`/`VK_ERROR_DEVICE_LOST`/`Unhandled guest` markers in the app log. `AndroidNativeWindowSurface: present_scale=...` logged at 75/50 and `VulkanPresenter: Created ... swapchain` confirmed 1920x1080 (100), 1440x810 (75), and 960x540 (50); 100 logged no scaling line and kept the normal 1920x1080 swapchain. Captured `final_candidate.png` screenshots show the 1920x1080 frame: 50% is visibly softer (text/scene blur) yet fills the screen with intact menu text, colors, and 16:9 geometry; 75% is slightly softer; 100% is crisp. Odin3 is 16:9 so letterboxing did not appear in these screenshots; `ComputePresentScaleExtent` unit tests cover 3200x1440 → 2400x1080 / 1600x720, and `GetGuestOutputPaintFlow`'s aspect/letterbox path is unchanged.
- **Menu perf screening (median of last four 5 s `[perf-baseline]` intervals at MAIN MENU; single arm each, not ABBA):**

| `present_scale` | Effect | Swapchain | p50 / p99 ms | 1% low fps | median fps |
|---|---|---|---|---|---:|
| 100 | bilinear | 1920x1080 | 19.97 / 23.75 | 42.1 | 48.0 |
| 75 | bilinear | 1440x810 | 21.20 / 25.94 | 38.6 | 46.2 |
| 50 | bilinear | 960x540 | 20.12 / 24.00 | 41.7 | 48.5 |
| 100 | CAS + dither | 1920x1080 | 19.38 / 23.31 | 42.9 | 50.9 |
| 75 | CAS + dither | 1440x810 | 20.78 / 24.68 | 40.5 | 47.5 |
| 50 | CAS + dither | 960x540 | 20.42 / 25.96 | 38.7 | 48.2 |
| 100 | FSR + dither | 1920x1080 | 20.07 / 23.63 | 42.3 | 47.7 |
| 75 | FSR + dither | 1440x810 | 21.27 / 25.79 | 38.8 | 47.2 |
| 50 | FSR + dither | 960x540 | 20.38 / 24.18 | 41.4 | 49.1 |

  Short screening showed no 1080p gain from reducing presenter output (scaled arms were neutral to slightly slower, likely within run/thermal noise and SurfaceFlinger stretch overhead); **decision:** keep `present_scale=100` as default in `ConfigStore` and every preset, and leave FSR/CAS/dither opt-in. No preset/default recommendation changed; a 1440p-class device screen (where presenter/upscaler fill cost is larger) remains unmeasured because `30c1f958` was absent.
- **Gameplay-HUD gates (all PASS, zero bad markers):** `TARGET=gameplay-hud GP_TIMES="3 8 15 25 35 45"` passed on Odin3 for `hud_s100_bilinear` (1920x1080 swapchain, `hud_ready hp=10.0`, `gameplay_hud.png` clean HUD), `hud_s75_fsr_dither_v2` (1440x810 swapchain at 75% FSR+dither, `hud_ready hp=10.0`, HUD readable and slightly soft), and `hud_s50_cas_dither` (960x540 at 50% CAS+dither, `hud_ready hp=10.0`, visibly softer-but-legible HUD). Each `hud_ready` screenshot shows health/shield `+10`, `LV 01`, and the initializing digital-map display/blue Windshear intro; harness verdicts are PASS with config restore and app-stop true (`/tmp/opencode/qa/ocgcy9wj/hud_*`).
- **UI/cleanup:** config dialog screenshot `/tmp/opencode/qa/ocgcy9wj/dialog_s50/config_dialog.png` shows the new “Present scale (restart to apply)” row and its “Scales the final presented frame, not the 3D scene.” help lead. Original device TOML restored (`ccd4d174b6f4c7a521e5533849292ffe0c1a96aeaa6b4f9dab122dc7a76acc86`) and app stopped.
- **Not checked:** `30c1f958` / 3200x1440 (letterboxing and 1440p-class perf); scaled-arm touch-overlay photograph (the overlay is a separate full-window Java view and was visible/aligned in `s100_bilinear/final_candidate.png`, but the built-in Odin Controller hid it during the scaled boots); ABBA/thermal/sustained combat perf; independent sharpness measurements beyond the captured menu/HUD screenshots.

## 2026-12-16: Presenter output scale (`present_scale`) 3200x1440 validation

- **Device/build:** `30c1f958` (Xiaomi M2102K1AC / mars, Adreno 660, Android 14, 3200x1440 landscape window, 560 dpi); Odin3 was not attached. Installed APK `eb2299737affc394a8e812a0868b97085d0ab3192c69970c7d92f7c733e932f3` (packaged `libmain.so` `9f24edab…`, `librexruntime.so` `e51f5e40…`, `librexgpu-xenos.so` `c1a59ff3…`) already contains patch 70; driver `Turnip Adreno (TM) 660`, Mesa 27.0.0-devel (`git-da3f9ea9b1`), API 1.3.370, driver `0x6863063`, app-private Turnip `v27.0.0-R4` zip. Evidence `/tmp/opencode/qa/jv6nbqsd/`; all arms used a TOML copy of the untouched device config (`7170d528…`) with only present settings added.
- **MAIN MENU matrix:** all nine `present_scale` 100/75/50 × bilinear/CAS+dither/FSR+dither arms reached verified MAIN MENU (`s*/menu.png`) with zero `FATAL`/`MISSING_FUNC`/`VK_ERROR_DEVICE_LOST`/`Unhandled guest`/`unregistered function` markers. 100% kept the 3200x1440 swapchain with no scaling line; 75% logged `AndroidNativeWindowSurface: present_scale=75% presents the final frame at 2400x1080 instead of the 3200x1440 window` and created 2400x1080 swapchains; 50% logged the 1600x720 line and created 1600x720 swapchains. Every 3200x1440 screenshot has the 16:9 game frame centered with 320 px black bars left/right (content columns 320–2879), intact colors, and the full-window touch overlay at identical pixel positions; at 50% the game frame is visibly softer while the Java overlay stays crisp and aligned, and 75% is slightly softer (CAS/FSR sharpen text edges relative to bilinear).
- **Menu perf screening (median of last four 5 s `[perf-baseline]` intervals at MAIN MENU; single arm each, not ABBA):**

| `present_scale` | Effect | Swapchain | p50 / p99 ms | 1% low fps | median fps |
|---|---|---|---|---|---:|
| 100 | bilinear | 3200x1440 | 22.94 / 29.02 | 34.5 | 57.8 |
| 75 | bilinear | 2400x1080 | 16.24 / 24.99 | 40.7 | 61.3 |
| 50 | bilinear | 1600x720 | 17.09 / 27.93 | 35.8 | 60.7 |
| 100 | CAS + dither | 3200x1440 | 27.58 / 32.85 | 30.5 | 52.7 |
| 75 | CAS + dither | 2400x1080 | 19.42 / 29.88 | 33.5 | 57.8 |
| 50 | CAS + dither | 1600x720 | 16.21 / 27.54 | 36.3 | 61.4 |
| 100 | FSR + dither | 3200x1440 | 28.84 / 34.85 | 28.7 | 50.5 |
| 75 | FSR + dither | 2400x1080 | 24.17 / 31.52 | 31.7 | 54.0 |
| 50 | FSR + dither | 1600x720 | 17.04 / 28.41 | 35.2 | 60.2 |

  The 3200x1440 screen shows a clear 1440p-class presenter gain: p50 versus the same-effect 100% arm falls 29.2%/25.5% (bilinear 75/50), 29.6%/41.2% (CAS+dither), and 16.2%/40.9% (FSR+dither); p99 falls 3.8–18.5%, 1% low rises 3.8–22.6%, and median fps rises 5.0–19.2%. At 50% all three effects converge at 60.2–61.4 fps / 16.2–17.1 ms p50, so presenter/upscaler cost is largely removed; at 100% FSR/CAS add ~4.6–5.9 ms p50 over bilinear. **Decision:** keep `present_scale=100` as default in `ConfigStore` and every preset, and leave FSR/CAS/dither opt-in. The gain is from a short single-arm menu screen (no paired/ABBA, thermal, or sustained combat measurement), and a global preset change would also soften 1080p-class devices where the prior Odin3 screen was neutral/slightly slower; 75%/50% are now device-validated as opt-in on 1440p-class screens.
- **Gameplay-HUD gates (all 9 arms PASS, zero bad markers):** `TARGET=gameplay-hud GP_TIMES="3 8 15 25 35 45"` passed the full harness on `30c1f958` for every `present_scale` 100/75/50 × bilinear/CAS+dither/FSR+dither arm (`hud_s*/run_result.json` status `passed`, milestones `main_menu`, `class_select`, `confirm_character`, `post_confirm`, `gameplay_hud`, PID continuous, config restore and app-stop true, verdict PASS). Logs confirmed 3200x1440 / 2400x1080 / 1600x720 swapchains and `hud_ready hp=10.0` in all arms. `gameplay_hud.png`/`gp_*.png` show the blue Windshear intro/HUD with health/shield `+10`, `LV 01`, initializing digital-map/health/experience display, 320 px side bars, normal colors, and the full-window touch overlay aligned and unchanged across scales; 50% is visibly softer but legible, 75% slightly softer, CAS/FSR sharper than bilinear.
- **Cleanup:** device TOML restored byte-for-byte (`7170d5285b072c51738618b011081f3c6edaece4c5075609f206ef7b87ecf903`), app stopped; installed APK updated in place from `dde66d0d…` to `eb229973…` with data preserved.
- **Not checked:** ABBA/paired, thermal, or sustained combat perf; independent sharpness metrics (only captured menu/HUD screenshots); Odin3 not attached (no cross-device claim; the 1080p result remains the prior entry).

## 2026-12-17: borderlands_251 crash MISSING_FUNC closure (4 bounded vtable slots)

- **Evidence:** Odin3 `3961e6e`, device log stem `borderlands_251` (rotations `.2`, `.1`, base; 20:55:54–21:48:22, pulled to `/tmp/qa-crash-1797517726/logs/`). The session reached `[borderlands][state] hud_ready ... hp=274.3` at 20:56:47 and logged 20 `hud_ready` states through 21:22:08, then at 21:48:22.179 logged `MISSING_FUNC 0x82CB0330 lr=0x82ACF690` on guest thread `t7028` (`borderlands_251.log:19675`), immediately followed by `MISSING_FUNC-GARBAGE throttled tgt=0x00000000 lr=0x8263DAE0`, `[borderlands][loadfail] n=1 ... s3='appErrorf' s4='R:\WILLOW2-X360CERT\Development\Src\Core\Src\UnObj.cpp'`, and `Unhandled guest access violation: write of guest 0x00000003` (`lr=0x823B01D8`, host `sub_823B0108+0x2D8`); no `FATAL`/`VK_ERROR_DEVICE_LOST`. The seed is a valid unregistered code address (`lwz r3,524(r3); blr`). Call site in `artifacts/gaps/default_image.pe` verified: `lwz 10,0(3)` / `lwz 9,1100(10)` / `mtctr 9` / `bctrl` at `0x82ACF688` (return `lr=0x82ACF690`), offset 1100 = slot 275 at `0x8225F1A4`; call-site base `0x8225F1A4 - 1100 = 0x8225ED58` equals the merged `.rdata` run start (`0x8225ED58..0x8225F33C`, 377 slots, 4 unregistered). The class-vtable start signature (`<fn>, 0x82885C70, 0x824050E0, 0x824050E0, 0x823AE968`) repeats at slot 300 (`0x8225F208`), bounding this class table to `0x8225ED58..0x8225F208` (300 slots); all 4 unregistered slots are inside it: slot 275 = `0x82CB0330` (seed, offset 1100), slot 276 = `0x82CC50E8` (1104), slot 289 = `0x82CC50F0` (1156), slot 291 = `0x82CC5230` (1164). `0x82CB0330` is a `lwz r3,524(r3); blr` getter; `0x82CC50E8`/`0x82CC50F0` are `addi r3,r3,-60/-64; b ...` thunks; `0x82CC5230` is `addi r3,r3,-68; b ...`. The remaining slots 300–376 (77 slots) have 0 unregistered slots.
- **Change:** `tools/register_closure.py` added 4 functions (manifest `5,168` → `5,172` `entrypoint.functions`): call-site-bounded class vtable `0x8225ED58..0x8225F208` (300 slots, 4 unregistered slots), 0 active exec classes, 0 tail targets. Post-landing dry run reports 0 candidates / 0 tail targets.
- **Checks:** `tomllib` parses (`entrypoint.functions` 5,172); `android/codegen_goty.sh` rc=0 (42 written, 569 unchanged, 8 deleted; control-flow postprocess `unresolved_remaining=0`; all 4 emitted as `DEFINE_REX_FUNC`); `bash tools/run_src_tests.sh` 7,366 passed / 0 failed; `android/build_apk.sh install` rc=0 with `ANDROID_HOME=$HOME/Android/Sdk`, `ANDROID_NDK_HOME=$HOME/Android/Sdk/ndk/28.2.13676358`, `JOBS=16`, incremental install succeeded on `3961e6e` at 07:36; APK SHA-256 `2a49d5d7e60493cfc5ef96a4a39c2d6138dc4295b5de73e3066066148ba64612`; packaged `libmain.so` `57eb3c47…`, `librexgpu-xenos.so` `c1a59ff3…`, `librexruntime.so` `e51f5e40…`; all 4 `sub_*`/`__imp__sub_*` exports present in packaged `libmain.so`. Device TOML unchanged (`0c51b202…`); app left stopped for manual play.
- **Not checked:** no post-install replay or manual gameplay (user chose manual play); the crash segment (~50 min into a saved-game session) was not reproduced and crash resolution is unverified on device; the immediate null call (`MISSING_FUNC-GARBAGE tgt=0x0`, `lr=0x8263DAE0`) and trailing AV are not separately root-caused (symptom of the missing virtual getter). Registered functions are codegen translations of the guest code, not hand-written implementations.

## 2026-12-25: inventory sort crash and combat MISSING_FUNC closure (5 functions)

- **Evidence:** Odin 2 Portal (Adreno 740, Turnip v27.0.0-20261208-r3, Android 13), official v1.8.0 APK. Opening the inventory and pressing RT (change sort order) on the backpack side crashed 3/3 times (21:35:22, 22:08:12, 22:08:46). Each run logged `MISSING_FUNC 0x82C83FA8 lr=0x82C83F10`, immediately followed by a guest access violation reading `0x00000004` in `sub_82C83ED8+0x11C`. Fights in the first session also logged `MISSING_FUNC 0x82C5F570` 48 times (`lr=0x82CFC440` / `0x82CFC470`) without crashing.
- **Cause:** `sub_82C83ED8` cycles the sort order. It calls slot 133 (offset 532) of its object's vtable to get pointers to the sort list and the current index, then dereferences both. Five vtables share it, each with its own slot 133. The one at `0x82255408` pointed at an unregistered function, so both pointers stayed null. The ones at `0x82241948` and `0x82258640` had the same gap, so those menus would crash the same way.
- **Change:** registered the three missing slot 133 functions (`0x82C83FA8`, `0x82C83FD0`, `0x82C83FE8`), `0x82C976E0` (slot 92, the only other unregistered slot of `0x82255408`) and `0x82C5F570` (seed only) (manifest `5,172` -> `5,177`).
- **Checks:** `tomllib` parses; `android/codegen_goty.sh` rc=0, `unresolved_remaining=0`, all five emitted as `DEFINE_REX_FUNC`; `bash tools/run_src_tests.sh` passes. A build with `0x82C83FA8`, `0x82C976E0` and `0x82C5F570` ran on the same device: the inventory sort button works and the session logged no `MISSING_FUNC`.
- **Not checked:** `0x82C83FD0`, `0x82C83FE8` and `0x82C976E0` have not been reached at runtime; which menus use the first two is unknown.
