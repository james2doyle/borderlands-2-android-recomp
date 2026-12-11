# Android Borderlands 2 Performance Improvement Plan

- **Status:** CPU busy-waits promoted (`bl_workqueue_kick=false`,
  `bl_d3d9_ring_poll_yield=true`) and warm pipeline cache promoted
  (`11.33 s → 0.22 s`); the current limiter is GPU frame time
  (~34.3 ms/frame with `gpu_atalho_resolve=true`, ~60–62 ms/frame with
  `gpu_atalho_resolve=false`).
- **Date:** 2026-12-07
- **Target:** Android arm64 Borderlands 2 on the local ReXGlue 0.10.0 Android fork.
- **Reference device:** `30c1f958` (`M2102K1AC` / `mars`, Adreno 660, Mesa Turnip `git-b00479181d`). Campaigns use whichever device is currently connected, but its serial, model, GPU, and driver identity must be recorded and must not change within a campaign.

## 0. Measured performance profile — current priority

The 2026-11-26 MAIN MENU capture is the current optimization baseline. It used the installed APK SHA-256 `a8a3b541393b380df04feac5ddaeafe04d7e6ef2ed7df0556623edf193b432cb`, left `gpu_command_wait_untimed` and `perf_baseline` default-off, verified MAIN MENU before and after capture, and restored the device TOML byte-for-byte. Full evidence is in [VALIDATION.md](VALIDATION.md#2026-11-26-android-main-menu-system-profile).

| Area | Measured result | Planning consequence |
|---|---|---|
| App CPU | 76.12 CPU-seconds in 30 seconds, or 253.74% of one core | The menu is CPU-bound; generated guest/runtime work is the first optimization target. |
| Hot threads | TIDs 13132 and 13099 ran 29.77 s (99.2%) and 28.11 s (93.7%); a third thread ran 7.39 s (24.6%) | Resolve the two saturated guest-code paths before adding more scheduling experiments. |
| Busy-wait paths | `sub_82E61E18` ring drain and `sub_82B56700` query wait account for 91.6% of the hottest thread's samples, about 27.3 CPU-seconds | These two D3D9 busy-wait loops are the primary optimization target. |
| Callstacks | One hot thread is dominated by `libmain.so` guest functions; the other by pthread mutex lock/unlock plus ReXGlue global-critical-region/XObject paths | Separate generated-game cost from runtime lock/object overhead; the mutex-heavy thread is running, not idle-blocked. |
| Work-queue kick A/B | `bl_workqueue_kick=false` was neutral/slightly worse: 76.790 versus 76.576 CPU-seconds; hot threads unchanged | This run used a mid-session override, which ReXGlue does not reload. Treat it as suspect/invalid, not evidence; the valid cold-boot four-pair campaign promoted the default instead. |
| System CPU | 52.67% non-idle across eight cores | Device-wide headroom exists, but the app already consumes about 2.54 cores. |
| Menu cadence | 11.67 FPS, 85.8 ms mean frame time, 155.2 ms worst window | CPU reductions must improve or preserve cadence and worst-window behavior. |
| Command processor | 21.0 ms CPU/frame, about 0.25 core at the measured cadence | Phase 1.2 command-thread waiting is secondary, not the primary menu bottleneck. |
| Memory | PSS 2,063,351 → 2,035,567 KiB at +19.8 s; RSS +8.9 MiB by +30.1 s; native heap flat at 373.4 MiB; 65 threads throughout | The footprint is high but stable; no 30-second leak is evidenced. |
| GPU memory | Perfetto counter constant at 1,246,208,000 bytes; later dumpsys value +8.5 MiB over the longer raw capture | Treat GPU memory as a guardrail, not the current optimization lead. |
| Thermal/stability | Battery 27–28 C, CPU zones up to 83 C, Thermal Status 0; no missing-function, device-loss, fatal, or ring-overflow marker | No immediate stability failure, but sustained-load thermal behavior remains a gate. |

### Priority order

1. **The no-kick work-queue default is promoted.** The save/load
   gate is closed: the 2026-11-26 load run reaches the Claptrap's Place gameplay HUD (`+90` health,
   `LV 01`, `7/37` ammo, minimap, objective, crosshair), and the earlier "dark/unknown level-load
   screen" was a classifier false positive. The ring gate is gameplay-HUD validated with no
   regression and is now default-on for CPU efficiency. The no-kick work-queue candidate is four-pair confirmed on
   gameplay-HUD (2026-11-27: mean frame −9.50%, command CPU −16.93%, worst frame −19.24% median)
   and `bl_workqueue_kick` is default false (promoted 2026-11-27, new-build APK `2ea51dc1…`). The Bink gate is
   closed with 4/4 `post_confirm` passes and vision-checked Windshear movie frames.
2. **Reduce GPU frame time and evaluate CPU/GPU overlap.** Corrected 2026-12-06 watchdog attribution shows guest tid 22 entering the D3D9 ring/query polls after movie playback, not a stale movie clock. Matched Perfetto profiles show `bl_d3d9_ring_poll_yield` cutting app CPU by 39.9% and the hottest ring thread by 69.2%, but cadence remains neutral because Vulkan timestamps report about 34.3 ms of GPU work per frame (17.9 ms drawing, 7.6 ms transfers, 3.9 ms resolve shortcut). `vulkan_max_frames_in_flight=2` is rejected (mean frame +8.79%, command CPU +5.42%, worst window +19.45%); keep default 1 and address the measured GPU stages rather than adding queueing. Exact current transfer-pass reuse also stays default-off: its four-pair CONTINUE screen is correct but has no cadence win (mean frame +1.62% median). Do not treat ring-yield CPU savings as an FPS win. Phase 5.1 register localization remains blocked by a call/ABI codegen defect; Phase 5.4 semantic interposition is a no-op; PGO, ThinLTO, and ARM target tuning remain unpromoted after their 2026-11-27 screens. Either generated-code path stays an isolated, default-preserving experiment with hook and correctness gates.
3. **Validate every gameplay claim before promotion.** MAIN MENU proves the current CPU ceiling
   but does not authorize a gameplay optimization. For each candidate, capture matched Bink and
   gameplay-HUD CPU, frame, image, audio, and thermal evidence. The ring gate's gameplay-HUD recheck
   passes, but the Bink gate is closed 2026-11-27 only for the post-confirm movie path; the
   post-confirm target does not reach a gameplay HUD, so matched gameplay-HUD Bink metrics are still
   unavailable.
4. **Keep caches focused on boot and first-use cost.** Phase 2 remains the boot/pipeline priority, but a warm cache cannot fix the measured steady-state guest CPU saturation by itself.
5. **Retain memory and thermal guardrails.** Reject changes that grow PSS/GPU allocation, thread count, or sustained skin temperature materially; do not trade stability for a small CPU win.

### Remaining work by ROI

| Priority | Next task |
|---|---|
| High | **Combat EDRAM resolve & descriptor throughput (Phase 8)** — Odin3 (`3961e6e`, Adreno 830) heavy combat runs at `12.5–18.9 FPS` (`52–80 ms/f`) with **~18.2 non-atalho resolves/frame** (`9.9/f` `RGBA16F` bloom, `3.9/f` `RG16F`, `2.5/f` `1280×720` `2_10_10_10`) and **7.3k–10.5k descriptor writes/frame** (`37–46 MB/s` constant uploads). |
| Rejected (2026-12-07) | Atalho direct-to-texture `imageStore` (Candidate 3) — adding `STORAGE_BIT` disabled Turnip UBWC, regressing `desenho` by +5.3 ms/frame; `46-vulkan-atalho-direct-texture.patch` stays default-off. |
| Closed (2026-12-10) | Finish async shader compilation (Phase 2.5–2.6) — Phase 2.6 complete (`69-vulkan-async-phase26-defaults-and-found-sync.patch`): cold-cache boots clean, ABBA neutral, gameplay-HUD PASS. Odin3 re-validation pending. |
| Closed (2026-12-07) | Verify `EXT_shader_stencil_export` on device (Candidate 5) — already enabled (`* VK_EXT_shader_stencil_export` in `borderlands_089.log` on `30c1f958`); single-draw export path is active. |
| Medium | Adreno 16-px RT alignment padding (Phase 12.1) — 4 confirmed non-16-aligned 4× MSAA targets (`360×1824`, `680×968`, `440×1496`, `200×3280`), Low effort/risk. |
| Medium | Stencil `DONT_CARE` on non-stencil pass epochs (Candidate 4) — est. 0.3–1.5 ms/frame of `desenho`, Medium effort/risk. |
| Medium | ADPF / thermal guard wiring (Phase 6.5) — sustained-session stability, Low–Med effort / Low risk. |
| Low–Med | Budgeted texture eviction + worker niceness (Phase 6.1–6.2) — smoother streaming / less background jitter, Low effort/risk. |
| Low | Cache compaction & safe-start recovery (Phase 2.7) — boot resilience / disk hygiene, Medium effort / Low risk. |
| Low | Gameplay/combat PGO profile (Phase 5.2) — speculative CPU win (MAIN MENU PGO was null), Medium effort / Low risk. |

### Immediate work items

- [x] Resolve the hot `libmain.so` addresses (`0x82E61E18`, `0x82E67CD8`, `0x82E68B08`, `0x82E6F1B8`, and `0x82E6EEF8`) to generated functions and callers using the matching APK/XEX/codegen identity.
- [x] Attribute the mutex-heavy thread to the `sub_82E6F1B8` work-queue worker and its global-critical-region/XObject path. The earlier `bl_workqueue_kick=false` A/B is suspect/invalid because its override was pushed after boot and ReXGlue does not reload it; do not change the kick default based on that result.
- [x] Add a default-off adaptive bounded yield in `sub_82E67CD8` and screen it independently against the measured ring-drain CPU path.
- [x] Add a separate default-off adaptive bounded yield in `sub_82E68B08` only after the ring-poll result is known.
- [x] Attribute the hot `0x400088CC` work-queue thread to the every-wait `bl_workqueue_kick` pre-signal. Disabling the kick removes the thread from the hot table; the no-kick arm is now four-pair confirmed on gameplay-HUD and the no-kick default is promoted to false on 2026-11-27.
- [x] Capture matched gameplay-HUD CPU profiles with `tools/ab_test.py --target gameplay-hud`; the ring gate passed correctness and no-regression validation (2/2 pairs, no significant FPS gain), and the work-queue candidate passed its four-pair confirmation (2026-11-27: 8/8 runs; mean frame −9.50%, command CPU −16.93%, worst frame −19.24% median).
- [x] Save/load gate closed 2026-11-26: the load reaches the Claptrap's Place gameplay HUD
   (vision-verified `+90`, `LV 01`, `7/37`, minimap, objective, crosshair). Evidence:
   `/tmp/opencode/save-load-repro/load-run1/`; classifier false positive corrected in
   [VALIDATION.md](VALIDATION.md).
- [x] Bink gate closed 2026-11-27: 4/4 `post_confirm` passes and vision-checked Windshear movie
   frames. The post-confirm target does not reach a gameplay HUD, so no Bink CPU/FPS comparison is
   claimed.
- [x] Record the rejected Phase 5.1 and no-op Phase 5.4 interposition screens (both in the 2026-11-27 VALIDATION.md entries); PGO was profiled and screened 2026-11-27 (30 s MAIN MENU profile; null result against a same-source-tree non-PGO control; not promoted); ThinLTO was screened 2026-11-27 (0.53% smaller `.text`, null MENU CPU result, gameplay-HUD pass, not promoted); the `armv8.2-a+dotprod+fp16+rcpc` target screen was complete 2026-11-27 (1,052-byte smaller `.text`, null MENU CPU result, not promoted).

### D3D9 adaptive busy-poll backoff

`src/d3d9_poll_yield.cpp` wraps `sub_82E67CD8` and `sub_82E68B08` independently. Each hook
runs the original guest poll first and reads only `ctx.r3`; a zero result is a completed wait,
while a nonzero result is still busy. The hook never writes guest registers or memory.

- `bl_d3d9_ring_poll_yield=true` gates `sub_82E67CD8` (enabled for efficiency, not FPS).
- `bl_d3d9_query_poll_yield=false` gates `sub_82E68B08`.
- `bl_d3d9_poll_yield_interval=16` is the busy-poll spin window (clamped to `1..4096`).
  Each site has its own thread-local state. A zero result clears the spin counter, the 16-yield
  burst counter, and the backoff index.
- After the spin window, the policy performs a 16-yield burst, then sleeps 50, 100, 200, 400,
  800, then 1000 us, saturating at the cap. A fresh window starts on the next busy run.
- On Linux, the ring's backoff is now a bounded futex wait for `rex_cp_rptr_seq` progress when
  the already-loaded GPU plugin exports it. The sequence is sampled before the original guest
  poll, and the wait uses the current backoff value as a relative timeout. Missing symbols and
  non-Linux builds retain the original `sleep_for` fallback. The query poll is unchanged.
- `rex::thread::MaybeYield()` supplies the host scheduler yield and memory barrier.
- Bounded `[borderlands][d3d9 ring poll]` / `[borderlands][d3d9 query poll]` logs record yield
  and backoff activation; ring yield defaults on, query yield remains off.

The spin window and backoff were chosen from upstream ReXGlue's 16-yield/50-1000 us shape
(commit `ecf56926f2b2efcb1622205c2be230e7b5674f02`). The fixed endless-yield policy was replaced
before the device campaign; `tests/tier_a_tests.cpp` was changed first and failed against the old
boolean policy. It now covers cadence, completion reset, mid-burst reset, invalid/hot-reloaded
intervals, the 4096 clamp without counter overflow, and the full backoff sequence. The
2026-12-05 event-driven ring variant also has a real-futex timeout regression test; the prior
menu/gameplay results below describe the older timed-backoff implementation, not this new variant.

When rescreening a gate, pin both arms explicitly; ring yield now defaults true and query yield
false. The corrected tool cold-boots before applying the override, so the TOML is live when
`title_watch.py` starts the app:

```sh
# Ring poll disabled treatment; control uses the new default-on behavior.
python3 -B tools/menu_profile.py capture --serial 30c1f958 --duration 30 \
  --cvar bl_d3d9_ring_poll_yield --value false --out /tmp/menu-ring-no-yield

# Query poll treatment; run only after the ring result is known.
python3 -B tools/menu_profile.py capture --serial 30c1f958 --duration 30 \
  --cvar bl_d3d9_query_poll_yield --value true --out /tmp/menu-query-yield
```

Ring yield is now default-on for efficiency; query yield remains off. The 2026-11-26 campaign
accepted the ring gate as a promising
experimental candidate: reproducible 20–21% Perfetto app CPU reduction and neutral/better menu
cadence, with ring busy-wait samples falling from 933 to 3–4. The query gate was rejected
(FPS −3.2%, worst frame +5.2%, command CPU +7.4%) despite a 742→1 reduction in query
busy-wait samples. Full per-arm numbers, screenshots, and guardrails are in
[VALIDATION.md](VALIDATION.md#2026-11-26-corrected-override-lifecycle-and-adaptive-d3d9-backoff). Gameplay-HUD
validation of the ring gate is complete: 2/2 pairs passed, required confirm images passed, mean
frame −3.54% median (inside the 5% guardrail), worst frame −7.99%, and command CPU −7.54%. The
screen verdict is `keep_default_off`; this is not an FPS improvement. A later
2026-11-27 ABBA gameplay-HUD screen (`/tmp/opencode/ring-gameplay-screen-2/`)
reran the ring treatment for four 240 s runs; all runs passed correctness and
image gates and restored the TOML, but the performance verdict was
inconclusive because the treatment arm produced only one post-HUD FPS sample
while the control produced two. It does not change the `keep_default_off`
verdict. A diagnostic `gp_60s.png`
pair 2 comparison failed its thresholds (MAE 14.34, dhash 12) but is not a gate. The Bink gate
is closed 2026-11-27; save/load is validated by the vision-checked HUD frames. The earlier mid-session override A/B in
`/tmp/opencode/d3d9-ring-yield-ab-20261126-184338` is invalid: ReXGlue loads TOML only in
`SetupEnvironment()`, so the treatment file was pushed after boot and the policy never activated
(zero ring/query yield logs). The same invalid lifecycle invalidated the earlier
`bl_workqueue_kick` A/B; that result is not evidence either.

**Bink gate (2026-11-27, closed).** `tools/ab_test.py --cvar bl_d3d9_ring_poll_yield
--treatment-value true --target post-confirm --pairs 2 --gp-times "3 8 15" --duration 180 --cooldown 30`
ran 4/4 on device `30c1f958` with the validated APK `c6a18f67…`. Correctness pass: every run
reached the blue Windshear Bink intro (`blue_windshear_intro`), and the required `confirm_char.png`
images pass (MAE ~1.0, dHash 1–2). Vision re-check of all four `post_confirm.png` frames shows a
valid, advancing Windshear movie in every arm — no blank, black, frozen, menu, or error frame — with
the expected subtitle and touch overlay. The pair-2 treatment `title` milestone is a harness false
negative: its initial screenshot caught a black boot frame, but the title watcher detected the title
card at +48.5 s and `title_01.png` is a genuine BORDERLANDS 2 title card; the screen verdict is
inconclusive only because of that false negative. Performance is inconclusive because the
post-confirm target does not reach a gameplay HUD; no Bink CPU/FPS delta is claimed. The Bink gate is
closed; the no-kick default is now false (promoted 2026-11-27).

**Futex CONTINUE confirmation (2026-12-06, neutral).** After the two-pair screen was
classified inconclusive and `ab_test.py` was corrected to use CONTINUE verifier requirements,
the four-pair campaign in `/tmp/opencode/ring-futex-continue-abba4-20261206/` completed 8/8 runs
on Odin3 `3961e6e`, APK `9e3914fd…`. Correctness, required title-card images, configs, and
infrastructure all pass. Performance is `no_regression`: paired medians are mean frame **+0.11%**
(5% guardrail), command CPU **−2.25%** (5% improvement noise band), and worst window **+0.41%**
(10% guardrail). Mean-frame pair deltas remain dispersed (+14.21%, +2.00%, −9.70%, −1.78%), so the
neutral median is not an FPS improvement or a promotion signal. The screen verdict is
`pass (keep_default_off)`; `bl_d3d9_ring_poll_yield` was subsequently promoted to default-on for CPU efficiency, not FPS. This covers the short,
mostly idle load-save scenario, not combat. See [VALIDATION.md](VALIDATION.md) for the full gate
and per-pair evidence.

### Measured-profile acceptance

- Reproduce the 30-second MAIN MENU profile after each candidate change with the same APK/driver/config identity and `tools/profile_menu.sh`.
- Require a paired reduction in app CPU and the two saturated threads, with no material frame-time, worst-window, image, audio, or stability regression.
- Gameplay-HUD is rechecked and passes without regression; the Bink gate was closed 2026-11-27 for
  the validated ring-gate APK. A menu-only CPU win is not a gameplay win.
- Keep `gpu_command_wait_untimed` default-off unless a new campaign independently passes all Phase 1.2 gates.

Trace caveats: the valid analysis window is the first 30.000 seconds. The initial collector overran while catching up slow samples; the repo tool now skips missed slots and has a regression test. Perfetto reported 26 ftrace setup errors because the device lacks the atrace HAL, and three unwind errors left some frames unknown. Profiler overhead means the FPS numbers characterize a profiled menu, not an unperturbed baseline.

## 1. Goal

Reduce the costs that are still visible in the current port:

1. Generated guest-code and ReXGlue runtime CPU overhead, led by the two saturated MAIN MENU threads.
2. GPU command-thread, Turnip/KGSL submission, and fence serialization.
3. Warm-boot pipeline preload and first-use shader/pipeline stalls.
4. Descriptor, constant-upload, texture, and memory-pressure overhead.
5. Audio-device and streaming-resource stalls.

The plan must not regress the stabilized menu/EDRAM path, Bink playback, save/load, input, or Android stability. It is a runtime and renderer optimization plan, not a custom-renderer rewrite, 60 FPS unlock, resolution-scaling project, or Mali port.

See [AGENTS.md](../AGENTS.md) for build, manifest, and publishing rules. Record dated results in [VALIDATION.md](VALIDATION.md).

## 2. Source projects and applicability

| Source | Useful material | Applicability to BL2 |
|---|---|---|
| [ff13-lr-recomp](https://github.com/Lazaer-YZY/ff13-lr-recomp) | Vulkan pipeline cache, non-blocking compilation, fence/submission fixes, SPIR-V optimizations, codegen/PGO work | Primary implementation reference. Its SDK is 0.10.1; BL2 is a customized 0.10.0 tree, so port behavior rather than applying the whole series. |
| [bioshock1-native-recomp](https://github.com/EddyGameDev/bioshock1-native-recomp) | Audio stall recovery, budgeted eviction, compiler-thread scheduling, Adreno alignment lesson, log export | Idea source only. Its Android renderer is a custom GLES 3.2 backend on ReXGlue 0.11.0 and is not a drop-in fit for BL2's Vulkan/EDRAM path. |
| [hells-gate-recomp](https://github.com/florinp93/hells-gate-recomp) | Persistent translated-SPIR-V cache, driver PSO cache recovery, parallel precompile, cache compaction | Strong SDK-level reference. Its DiligentCore native D3D replacement is game-specific, but the `.vkspv` format, cache fingerprinting, precompile scheduling, and atomic PSO save patterns are reusable. |
| [LibertyRecompAndroid](https://github.com/vaduur/LibertyRecompAndroid) | Bounded pipeline compiler, descriptor/command lifetime pools, partial constant uploads, Choreographer vblank, audio queue tuning, ADPF/thermal guard | Android and Vulkan idea source. Its `gta4_native` renderer is a custom D3D replacement, so transport and draw-merging code is not a drop-in fit for BL2's emulated-Xenos command processor. |
| [gtav-recomp](https://github.com/andrewnakas/gtav-recomp) | Android UBO/shader fixes, fence-timeout handling, descriptor memoization, cache-save offload, frame-arena sizing, build/link tuning | Cross-platform reference with useful Android measurements. Its Plume native renderer is not portable to BL2, but the profiling, cache, lifetime, and build lessons are. |

As of 2026-11-24, FF13 patches `0035`, `0041`, `0048`, `0065`, `0069`, `0071`, `0082`, `0085`, `0086`, `0092`, and `0102` each pass `git apply --check` individually against the current BL2 SDK snapshot. Overlapping patches still need to be applied in upstream order and rebased against the local delta.

### Additional reference audit: prioritized conclusions

1. **Cache translated SPIR-V, not only guest ucode and pipeline descriptions.** HellsGate demonstrates that BL2 can skip repeat shader translation across launches, provided the cache fingerprint covers translator version, device features, MSAA/EDRAM path, and resolution scale.
2. **Bound pipeline-work admission and prioritize first use.** Liberty's compiler caps queued plus completed jobs, promotes demanded work, drops only unstarted speculative jobs, and publishes results on the owner thread. This is safer than an unbounded queue or GPU-thread fallback compilation.
3. **Memoize descriptor tuples and upload only live constant ranges.** BL2 already uploads only used float constants, but it still rewrites texture/sampler descriptors every draw and uploads full bool/loop and fetch-constant blocks. Liberty and GTA V show large repeat rates and fence-aware lifetime rules for these paths.
4. **Treat Android pacing and driver environment as first-class diagnostics.** Liberty's Choreographer vblank source, GTA V's `appCategory=game`, and Liberty's pre-driver `env.txt` pattern are reusable. They require A/B validation because BL2's guest vblank, M53 present path, and Turnip behavior are already timing-sensitive.
5. **Add Turnip hardening before broad async/shader work.** Liberty found no-fragment-stage color pipelines could write garbage and added an empty fragment shader plus a SPIR-V loop watchdog. BL2 should first inventory whether those cases exist, then keep both changes behind validation gates.
6. **Do not import the custom renderers.** HellsGate, Liberty, and GTA V replace or bypass large parts of the Xenos path. Their command pools, draw merging, in-pass resolves, dynamic quality controls, and game-specific frame hooks are design references only.

## 3. Current baseline

| Area | Current evidence | Consequence |
|---|---|---|
| MAIN MENU CPU | 2.54 cores app CPU; two guest/runtime threads at 99.2% and 93.7%; see [VALIDATION.md](VALIDATION.md#2026-11-26-android-main-menu-system-profile) | This is the primary current bottleneck and drives the priority order above. |
| Pipeline preload | 1,000 stored pipelines take 16.78–16.84 s with six workers; see [VALIDATION.md](VALIDATION.md#2026-11-25-mars-phase-0-baseline-instrumentation) | Warm boot is expensive. |
| Driver pipeline cache | `vulkan_pipeline_cache=true` requests a device-wide cache, but `VulkanDevice::pipeline_cache_` remains `VK_NULL_HANDLE`; `VulkanDevice::CreatePipelineCache` returns a local handle without storing it, and `VulkanPipelineCache::InitializeShaderStorage` discards it. First-party pipeline calls already pass `pipeline_cache()`, but the effective driver cache is still null. Partial `PipelineCacheFile`, atomic-save, and dirty-tracking scaffolding exists at `tools/rexglue-sdk-android/src/ui/vulkan/vulkan_device.cpp:959-1030`, `tools/rexglue-sdk-android/src/ui/vulkan/pipeline_cache_storage.h`, and `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:497-505,1127-1135,4297-4315`. | Every launch currently rebuilds driver pipeline state; Phase 2.2 is not active or validated. |
| Stored shader translation | Serial loop at `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:770` | Startup translation does not use available CPU workers. |
| Async compilation | Disabled in `android/config/m11_presenta_rb.toml:7` | Avoids current placeholder behavior, but does not solve first-use stalls. |
| Pipeline misses | Synchronous creation at `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:1370` and `:1442` | GPU command thread can block on pipeline creation. |
| Submission end | Queue drain and worker wait at `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:891` | Compile bursts stall the command thread. |
| Shader translation | New shaders translate synchronously in `IssueDraw` at `tools/rexglue-sdk-android/src/graphics/vulkan/command_processor.cpp:4635` | First-use shader bursts stall frames. |
| Fence polling | Zero-timeout `vkWaitForFences` at `tools/rexglue-sdk-android/src/graphics/vulkan/command_processor.cpp:6238` | Same Turnip/KGSL serialization pattern measured in FF13. |
| GPU wait path | Base `PrepareForWait()` is a no-op at `tools/rexglue-sdk-android/src/graphics/command_processor.cpp:759` | Recorded work may remain on the CPU while the GPU idles. |
| Command-thread idle | Up to 500 yields, then 5 ms timed waits at `tools/rexglue-sdk-android/src/graphics/command_processor.cpp:329` | Avoidable wakeups and clock reads. |
| Audio timeout | Worker timeout does not recover credits at `tools/rexglue-sdk-android/src/audio/audio_system.cpp:131` | A device stall can become a guest load hang. |
| Texture eviction | Unbounded pressure loop at `tools/rexglue-sdk-android/src/graphics/pipeline/texture/cache.cpp:315` | Streaming can produce allocation/destruction spikes. |

## 4. Constraints

- Back up `tools/rexglue-sdk-android` before editing it. The tree is ignored and contains local rendering fixes that are not reproducible by a fresh fetch.
- Run only one codegen or build at a time.
- Never hand-edit `generated/default/`.
- Verify APK identity and packaged `librexgpu-xenos.so` / `librexruntime.so` hashes before interpreting device results.
- Keep one experiment variable per A/B unless the phase explicitly tests a stack.
- Preserve the actual device TOML and restore it byte-for-byte after each campaign.
- Do not use `adb shell pm clear` to reset state.
- Treat menu, EDRAM, Bink, and Turnip behavior as correctness gates, not performance-only concerns.
- Do not commit or push as part of this plan unless the maintainer explicitly requests it.

### Execution policy

- Use the currently connected device for each campaign and record its identity explicitly. Do not mix devices within a campaign or transfer performance conclusions between devices without a new baseline.
- Write failing offline tests first in the repository's existing `tests/` and `tools/` suites whenever the behavior can be isolated without the guest image or a device.
- Keep each SDK experiment in a numbered patch after `09-vulkan-pipeline-pressure.patch`, with a baseline-preserving default and enough context for independent rollback.
- New performance CVARs default to the existing behavior during experimentation. Control runs omit the override; treatment runs enable the new path. Change the default only after the campaign passes.
- Extend the A/B harness with performance and cross-arm image verdicts before adding broader multi-key or per-role APK campaign features. Milestone success alone is not a performance pass.
- Screen changes with two ABBA pairs (`C,T,T,C`), then confirm adopted changes with four pairs (eight runs). Any correctness failure rejects the change immediately.

### Standard commands

```sh
# Offline checks before touching the SDK.
bash tools/run_src_tests.sh
bash tools/run_upload_buffer_memory_tests.sh
bash tools/run_performance_hint_tests.sh
python3 -B tools/ab_test.py --self-test
python3 -B tools/test_ab_perf_verdicts.py
python3 -B tools/run_log.py --self-test
python3 -B tools/verify_run.sh --self-test
python3 -B tools/test_menu_profile.py
python3 -B tools/test_menu_trace.py

# Validate tracing without booting, then capture a fresh MAIN MENU profile.
python3 -B tools/menu_profile.py preflight --serial 30c1f958
ADB_SERIAL=30c1f958 TRACE_PROCESSOR=/path/to/trace_processor \
  tools/profile_menu.sh /tmp/menu-profile 30

# One temporary runtime override; the original TOML is restored afterward.
python3 -B tools/menu_profile.py capture --serial 30c1f958 --duration 30 \
  --cvar bl_workqueue_kick --value false --out /tmp/menu-profile-treatment

# Regenerate only when manifest/codegen inputs changed.
android/codegen_goty.sh

# Build and install the exact APK under test.
ANDROID_HOME=/opt/android-sdk \
ANDROID_NDK_HOME=/opt/android-sdk/ndk/29.0.14206865 \
  JOBS=16 android/build_apk.sh install

# Verify packaged GPU/runtime library identity before interpreting a run.
unzip -p build/android/borderlands.apk lib/arm64-v8a/librexgpu-xenos.so | sha256sum
unzip -p build/android/borderlands.apk lib/arm64-v8a/librexruntime.so | sha256sum
```

Use fresh output directories for every device campaign. `android/run_test.sh` force-stops the app and clears logcat; never invoke it mid-session.

## 5. Phase 0 — Baseline and instrumentation

### Tasks

- [x] Record the connected device serial/model/GPU/driver, current APK SHA-256, packaged GPU/runtime library hashes, pinned SDK source commit, applied patch stack, modified-SDK content hashes, NDK version, and effective `borderlands.toml`. The ignored SDK has no independent Git HEAD, so provenance must not rely on `git status` inside that tree.
- [x] Run two cold boots with the current APK and record:
  - stored-pipeline preload duration;
  - pipeline creation thread count;
  - synchronous pipeline creations;
  - GPU-thread shader translations;
  - shader-module creations and persistent-cache hits/misses;
  - `vkUpdateDescriptorSets` calls and texture/sampler descriptor writes per frame;
  - uniform-upload bytes per frame, split into float, bool/loop, fetch, and system constants;
  - frame-time p50/p99/1% low;
  - audio callback gaps, underruns, `audio_maxqframes`, and SDL device-buffer size;
  - texture/resource eviction counts if available.

  Both process-cold treatment boots and the combined steady-state metrics are recorded in [VALIDATION.md](VALIDATION.md#2026-11-25-mars-phase-0-baseline-instrumentation).
- [x] Record guest-vblank cadence, presented-frame cadence, and input-to-present latency at a fixed menu pose and gameplay-HUD pose. The dedicated one-second probe measured 22.613 ms at MAIN MENU and 30.269 ms at the HUD to guest present.
- [x] Inventory graphics pipelines that have color attachments but no fragment-shader module. BL2 emitted nine creation events (seven unique vertex/render-pass signatures, color mask `0x1`). Deterministic Turnip target writes were not established by image inspection alone; the empty-fragment validation gate remains mandatory before Phase 2.
- [x] Capture the effective Turnip/Mesa environment (`TU_DEBUG`, `MESA_SHADER_CACHE_*`) and add a pre-driver `driver.env`/`env.txt` capture path if the app cannot currently report it. The capture exists and was empty for this campaign.
- [x] Capture a fixed menu pose and a fixed gameplay-HUD pose for later image comparison.
- [x] Write failing tests for performance metric parsing, paired control/treatment deltas, guardrail evaluation, and cross-arm image comparison; implement the verdict layer before using A/B results for promotion decisions. `tools/ab_perf_verdicts.py` now gates `gameplay-hud` campaigns on post-HUD frame/CPU metrics and a paired CONFIRM image, with the final gameplay frame diagnostic-only.
- [x] Add bounded, default-off instrumentation for the missing metrics, then A/B instrumentation off versus on to prove it does not materially change frame time or images. The final C,T,T,C campaign passed correctness, image, and no-regression gates; `perf_baseline` remains default-off.
- [x] Confirm `tools/ab_test.py`, `tools/run_log.py`, and `tools/verify_run.sh` self-tests pass.
- [x] Create a rollback copy of the current SDK and APK under `/tmp/opencode/`.

### Exit criteria

A repeatable baseline exists, with device, hash, patch-stack, and config identity recorded. Performance and cross-arm image verdicts are available, and the no-fragment-stage inventory and descriptor/upload counters are captured before CPU-recording or shader-safety work. If BL2 emits no-fragment color pipelines, validate the Turnip empty-fragment fix before Phase 2 async compilation. No optimization phase starts before this baseline is captured.

**Status:** Phase 0 baseline instrumentation is complete. The 2026-11-26 MAIN MENU system profile now supplies the steady-state CPU/memory/thermal baseline in Section 0. The no-kick work-queue default was promoted on 2026-11-27; the ring gate is default-on for efficiency, not FPS. Save/load and Bink are validated, but no gameplay FPS improvement is claimed.

## 6. Phase 1 — Low-risk scheduling, UI, and audio wins

Measured priority: secondary to the saturated guest/runtime CPU paths in Section 0. The command processor accounts for about 0.25 core at the measured menu cadence, so do not keep retrying Phase 1.2 merely because it is easy to isolate. Revisit command-thread waiting only after the hot guest/runtime work is reduced or a new profile shows command-thread off-CPU time is material.

### 1.1 Disable zero-timeout fence polling — FF13 0085

- [x] Port `vulkan_fence_poll` with default `true` during experimentation so control runs retain the current polling path; use `false` only for the treatment arm.
- [x] Keep completion detection in blocking frame-in-flight and explicit waits.
- [x] A/B against the baseline with the same save, camera, driver, and draw count; change the default to `false` only after acceptance.

Target: `tools/rexglue-sdk-android/src/graphics/vulkan/command_processor.cpp:6187`.

Upstream reference: FF13 measured 42.1 → 33.3 ms/frame in a heavy Turnip scene after disabling zero-timeout polling.

**Status (2026-11-27): screened on MAIN MENU; no reproducible menu win, not promoted.** Added `vulkan_fence_poll` (default `true`) to `command_processor.cpp`; `false` blocks on the first unavailable fence instead of zero-timeout polling. Six interleaved 30 s captures (T1/C1b/T2/C2b/T3/C3) showed a first-pair win (T1 161.7% CPU / 11.78 FPS / 19.72 ms command vs C1b 166.9 / 10.88 / 23.75 ms: `-3.09% CPU / +8.27% FPS / -16.98% command`), but C1b was a warm outlier (35 C vs 32 C) and the second pair was neutral (T2 167.6 / 10.80 / 23.52 vs C2b 166.5 / 10.85 / 23.73 ms: `+0.61% CPU / -0.46% FPS / -0.91% command`); the third pair was also neutral (T3 161.8 / 11.70 / 20.15 vs C3 163.0 / 11.77 / 19.98 ms: `-0.72% CPU / -0.57% FPS / +0.83% command`). The FF13 heavy-scene result is not reproduced on MENU; the first-pair win did not replicate across three pairs. A 4-pair ABBA gameplay-HUD follow-up ran 8 runs; 7 were valid and one treatment navigation run failed at `class_select`. The three valid pairs were neutral to slightly treatment-favorable in pair 2 only; pair 2's control degraded across pairs 2-3, and pair 3 was neutral. The performance verdict is inconclusive and the screen is rejected because of the infrastructure failure. The CVAR remains default true; the patch is `android/patches/14-vulkan-fence-poll.patch`. Full table: [VALIDATION.md](VALIDATION.md#2026-11-27-zero-timeout-fence-polling-screen--inconclusive-on-main-menu).

### 1.2 Untimed GPU command-thread wait — FF13 0065

- [x] Signal `write_ptr_index_event_` from `CallInThread` on all platforms.
- [x] Add `gpu_command_wait_untimed` and `gpu_command_wait_spin_count` with defaults that preserve the current timed/spinning path; enable untimed waiting and zero spin only in the treatment arm.
- [x] Verify write-pointer updates, shutdown, and queued callbacks all wake the worker. Offline queue/wake-predicate tests, host builds, and control/treatment device smokes pass. The performance ABBA was rejected and the CVAR remains default-off.

Targets:

- `tools/rexglue-sdk-android/src/graphics/command_processor.cpp:261`
- `tools/rexglue-sdk-android/src/graphics/command_processor.cpp:308`

Expected result: lower command-thread CPU and wakeup count; no material frame-time regression. The 2026-11-26 menu profile measured 21.0 ms command CPU/frame but about 2.54 cores total app CPU, so this is a secondary experiment until the guest/runtime hotspots are addressed.

### 1.3 Idle-dialog repaint suppression — FF13 0035 (Deprecated)

Deprecated (2026-12-02): ImGui repaint is not a measurable CPU/GPU hotspot on `MAIN MENU` or `gameplay-hud`.

### 1.4 FIFO present A/B (Deprecated)

Deprecated (2026-12-02): `PaintAndPresentImpl` is `0.37 ms` and `vsync=false` already improved `MAIN MENU` from `11.9` to `14.4–14.8 FPS`; forcing FIFO re-adds vblank wait latency.

### 1.5 Audio fill-stall watchdog — BioShock idea (Stability-only, deferred)

Deferred out of the FPS/latency optimization track (2026-12-02): addresses wedged-audio deadlock recovery (`sdl_audio_driver.cpp:436`), not frame time.

### 1.6 Display-driven guest vblank — Liberty idea (Deprecated)

Deprecated (2026-12-02): `AChoreographer` addresses 60 Hz phase drift, not a `13–16 FPS` (`63–75 ms`) GPU-bound frame.

### 1.7 Android game category and driver environment

- [x] Add `android:appCategory="game"` to the application manifest (`android/app/src/main/AndroidManifest.xml:12`).
- [ ] Write parser tests for comments, quoting, malformed lines, duplicate keys, and the non-secret variable allow-list; implemented `DriverEnvLoader` in `android/app/src/main/java/com/borderlands/recomp/BorderlandsActivity.java` reading `files/home/driver.env` before Vulkan load and logging only approved effective variables (`TU_DEBUG`, `MESA_SHADER_CACHE_DISABLE`, `MESA_SHADER_CACHE_MAX_SIZE`, `MESA_SHADER_CACHE_DIR`, `FD_MESA_DEBUG`).
- [x] Record `TU_DEBUG` and Mesa shader-cache settings in every device run (`driver.env` capture preserves applied overrides).
- [x] A/B `TU_DEBUG=sysmem` against the current Turnip environment on `MAIN MENU` (`30c1f958`): neutral-to-slightly-worse (`ft_p50` `65.38 ms` / `47.0 ms` GPU vs. `65.09 ms` / `46.8 ms` GPU control; `cargas de textura` `9.50` vs. `9.20 ms`), not enabled by default.

Targets: `android/app/src/main/AndroidManifest.xml:12`, `android/app/src/main/java/com/borderlands/recomp/BorderlandsActivity.java:38`.

GTA V kept `appCategory=game`; Liberty uses pre-driver environment files and measured `TU_DEBUG=sysmem` as faster for its pass-heavy renderer. That result is not automatically transferable to BL2's EDRAM path, so keep the current environment unless a local ABBA wins.

### 1.8 Audio buffering A/B — HellsGate and Liberty corroboration (Deprecated)

Deprecated (2026-12-02): only addresses audio crackle/credit starvation, not frame time or input latency.

### 1.9 Fence-wait robustness audit — GTA V and Liberty lesson (Stability-only, deferred)

Deferred out of the FPS/latency optimization track (2026-12-02): addresses broken-driver `vkWaitForFences(UINT64_MAX)` early `VK_TIMEOUT` / hang safety, not frame time.

### Phase 1 acceptance

- No new `FATAL`, `MISSING_FUNC`, `VK_ERROR_DEVICE_LOST`, audio hang, or input regression.
- Command-thread CPU decreases or remains neutral.
- UI CPU decreases or remains neutral.
- Choreographer pacing causes no title, menu, Bink, or guest-timer desynchronization.
- Fence-wait changes never reclaim an incomplete submission.
- Any frame-time improvement survives the four-run `C,T,T,C` screen and an eight-run confirmation campaign, with performance and image verdicts passing in both.

## 7. Phase 2 — Persistent caches and non-blocking compilation

This remains the highest-value boot/cache phase, but it is not the first response to the measured steady-state menu CPU bottleneck. Implement the caches before enabling broad async compilation so cold-cache behavior remains measurable. If Phase 0 found no-fragment color pipelines, validate the Turnip empty-fragment fix before enabling the async paths in 2.4–2.6.

### 2.1 Persistent translated-SPIR-V cache — HellsGate pattern

- [x] Write failing format tests for valid round trips, fingerprint mismatch, corrupt tail, truncated payload, oversized record/count/file, duplicate records, and atomic temporary-file rename.
- [x] Add a `.vkspv` cache keyed by ucode hash plus shader modification.
- [x] Store SPIR-V, validity, texture/sampler bindings, and used-texture mask; restore them before translation.
- [x] Fingerprint translator/modification version, device features, MSAA support, EDRAM path, render scale, driver environment, and every translator-affecting CVAR.
- [x] Enforce hard file, record, and count caps; validate payload lengths; quarantine suspect files while retaining a known-good rollback. The new `.vkspv` loader quarantines the whole file; the existing `.xsh`/`.vk.xpso` readers preserve their valid prefixes.
- [x] Apply the same caps and corruption policy to the existing `.xsh` and `.vk.xpso` readers, whose current file-derived counts are not bounded.
- [x] Serialize writes through the existing `Vulkan Storage writer` thread; do not add synchronous cache I/O to the GPU thread.
- [x] Add cache hit/miss, load-time, and saved-byte counters. Hits/misses/writes are `[perf-baseline]` counters; load time and payload size are logged at startup.

Target: `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:471` (`InitializeShaderStorage`).

BL2 currently persists guest ucode (`.xsh`) and pipeline descriptions (`.vk.xpso`) but retranslates required modifications on every launch. HellsGate's `.vkspv` layer removes that repeated work. The format and integration are implemented; the 2026-11-27 fresh-vs-warm screen and its verdict are recorded in [VALIDATION.md](VALIDATION.md#2026-11-27-phase-21-persistent-spirv-cache-screen). The cache loaded 1001 records (40,879,628 bytes) in 123.705 ms and moved the title card from 36.3 s cold to 35.2 s warm. The 17.0 s stored-pipeline preload was unchanged (17.09 s cold vs 16.99 s warm), so the cache saves the translation portion (about 1.1 s, 3%), not the pipeline-creation cost that dominates startup. The cache is correct and cheap to load, but it does not meet the Phase 2 acceptance by itself; 2.2–2.4 remain the startup-lever work.

### 2.2 Device-wide `VkPipelineCache` — FF13 0041 plus Liberty/GTA V validation

- [x] Add a device-owned `VkPipelineCache` without `VK_PIPELINE_CACHE_CREATE_EXTERNALLY_SYNCHRONIZED_BIT`; Vulkan internally synchronizes cache use across pipeline-creation threads.
- [x] Pass it to every graphics/compute pipeline creation site: guest pipelines, render targets, texture loads, presenter, and built-in resolve/transfer pipelines.
- [x] Include renderer ABI, API version, vendor/device IDs, driver version, and `pipelineCacheUUID` in the cache identity and filename.
- [x] Validate `VkPipelineCacheHeaderVersionOne` before loading; reject and restart empty on mismatch or driver rejection.
- [x] Cap untrusted cache-file size before reading.
- [x] Save only after a generation change, through the storage/background path, using temporary file plus rename.
- [x] Keep the existing Bionic storage rewind at `pipeline_cache.cpp:527-531`; do not duplicate it.

**Status (2026-12-02): implemented and device-verified (`android/patches/21-vulkan-pipeline-cache.patch`).** Fixed `PipelineCacheFile::Parse` (`VkPipelineCacheHeaderVersionOne` offsets + `headerVersion == 1`), added `kRendererAbi = 1` + identity-qualified `<ABI>-<API>-<Vendor>-<Device>-<Driver>.vkpipeline_cache`, wired `VulkanDevice::pipeline_cache_` at `VulkanProvider::Create` before presenter/built-in pipelines, and updated `TestPipelineCacheStorage` (`bash tools/run_src_tests.sh`: `4682 passed, 0 failed`). On `30c1f958`, Boot 1 created an empty cache and preloaded 1,007 graphics pipelines in **11.33 s** (saving `19,824,925 B`); Boot 2 loaded `19,824,925 B` and preloaded all 1,007 pipelines in **0.22 s** (~51× faster, title→menu `28.9 s → 17.0 s`, zero size growth across saves, `MAIN MENU` verified clean).

### 2.3 Early merge and parallel stored translation — FF13 0069 / HellsGate

- [x] Merge the driver cache before built-in pipelines are created (Phase 2.2 creates/loads `VkPipelineCache` in `VulkanProvider::Create` before presenter/built-in pipelines).
- [x] Load cached SPIR-V first; translate only misses.
- [x] Translate stored shader modifications on worker threads, one shader with all its modifications per work item.
- [x] Use one translator per worker and protect shared binding-layout/cache structures with a mutex.
- [x] Add setup-stage timing logs for cache load, translation, shader-module creation, and pipeline creation.

Target: `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:449`.

**Status (2026-12-02): implemented and device-verified (`android/patches/22-vulkan-parallel-stored-translation.patch`).** Grouped stored modifications per shader across `translation_workers=8` with per-worker `SpirvShaderTranslator` instances. On `30c1f958` (`1,023` stored shader modifications / `1,023` pipelines): warm `.vkspv` load `105.41 ms`, `stored_translation_ms=51.95 ms` (`1,023` hits, `0` misses), `VkShaderModule_ms=74.04 ms`, `creation_ms=25.31 ms`; cold `.vkspv` miss `stored_translation_ms=350.92 ms` (down from ~1.1 s serial), `VkShaderModule_ms=79.33 ms`, `creation_ms=23.63 ms`, `failures=0`, `MAIN MENU` verified clean.

### 2.4 Never compile on the GPU thread — FF13 0071 plus Liberty admission control

- [x] Add `vulkan_pipeline_compile_never_blocks` with default `false` during experimentation; enable it only in the treatment arm.
- [x] Bound queued plus unconsumed completed jobs; promote first-use work ahead of speculative preload.
- [x] If full, reject or drop only unstarted speculative work; never evict an active or published result.
- [x] Queue missing pipelines to creation workers without compiling a placeholder.
- [x] Skip pending draws and hold incomplete frames.
- [x] Remove the end-of-submission queue drain and worker wait.
- [x] Publish completed handles on the owner thread and clear pending state when background creation fails.
- [x] Add bounded counters for queued, active, completed, synchronous, translated, skipped, and held work.

Targets:

- `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:829`
- `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:1199`
- `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:3724`

**Status (2026-12-02): implemented and device-verified (`android/patches/23-vulkan-never-blocks-admission.patch`).** `vulkan_pipeline_compile_never_blocks` defaults to `false`. Offline tests `4682 passed, 0 failed`. On `30c1f958` `MAIN MENU` A/B (`false` vs. `true`): `ft_p50` medians `65.315 ms` vs. `65.864 ms` (neutral steady-state cadence, `queued=1023 sync=0 skipped=1`, `0` `FATAL`/`DEVICE_LOST`/`MISSING_FUNC`, `MAIN MENU` verified clean).

Liberty's `NativePipelineCompiler` is the reference for bounded admission, demanded-job promotion, exact deduplication, and owner-thread publication. Port the policy, not its renderer-specific result type.

### 2.5 Async shader translation — FF13 0079

- [x] Keep ucode analysis and translation-object creation on the GPU command thread.
- [x] Translate SPIR-V and compute pipeline layouts on creation threads.
- [x] Build translation results privately and publish one immutable snapshot atomically only after SPIR-V, errors/validity, texture/sampler bindings, binding-layout IDs, and shader-module preparation are complete; readers must never observe partially initialized state (`android/patches/45-vulkan-spirv-translation-snapshot.patch`).
- [x] Serialize or owner-thread `VkShaderModule` creation and publication rather than mutating the module handle from a worker.
- [x] Add failing publication-order tests proving readers cannot observe valid data with empty SPIR-V/bindings and that failure reaches a terminal state (`tests/tier_a_tests.cpp`, `4695 passed, 0 failed`).
- [x] Skip a draw if its shader was untranslated when textures were requested but its pipeline published in between.
- [x] Ensure failed translation cannot leave a pipeline pending forever.

Target: `tools/rexglue-sdk-android/src/graphics/vulkan/command_processor.cpp:4623`.

**Status (2026-12-02): partial implementation (`android/patches/24-vulkan-async-shader-translation.patch`, `bf7d9ff`).** Offline publication-order tests pass (`4695 passed, 0 failed`). `MAIN MENU` with `vulkan_pipeline_compile_never_blocks=true` reached `MAIN MENU` cleanly (`ft_p50` median `65.346 ms`, `0` `FATAL`/`DEVICE_LOST`/`MISSING_FUNC`), though warm `.vkspv` meant `0` live shader-translation misses were exercised on device and single-snapshot consolidation of `SpirvShader` bindings remains open. **Update (2026-12-07): Phase 2.5 complete** via `android/patches/45-vulkan-spirv-translation-snapshot.patch` (`5790 passed, 0 failed`); `cache_on` clean with `sync=0`, but `cache_off` skipped Scaleform UI text draws, so Phase 2.6 is blocked on cold-cache Scaleform text draws and `async_shader_compilation` stays default `false`.

### 2.6 Re-enable async compilation only after 2.1–2.5 pass

- [x] Set `async_shader_compilation=true`.
- [x] Set `vulkan_async_skip_incomplete_frames=true`.
- [x] Run cache-off and cache-on cold boots.
- [x] Verify no missing draws, black frames, or permanent pending entries.

**Status (2026-12-10): complete (`android/patches/69-vulkan-async-phase26-defaults-and-found-sync.patch`, `6800 passed, 0 failed`).** `async_shader_compilation` defaults `true` in the SDK and launcher Performance/Balanced presets (Compatibility stays `false`); `vulkan_async_skip_incomplete_frames` already defaulted `true`. Patch 69 adds `FoundPipelineNeedsSyncCreate` so an existing null/placeholder pipeline entry sync-creates for persistent-risk draws instead of re-queueing and skipping. Cold-cache boots are clean in placeholder mode (`borderlands_171.log`) and `vulkan_pipeline_compile_never_blocks` mode (`borderlands_172.log`); the two-pair ABBA MAIN MENU screen is cadence-neutral (PRESENT-rate 57.40/57.40/57.43/57.30 fps, 0 fatal markers); cache-on default-on boot and gameplay-HUD gate pass. See the 2026-12-10 Phase 2.6 entry in [VALIDATION.md](VALIDATION.md). Odin3 re-validation is pending (device disconnected mid-campaign).

### 2.7 Cache durability, compaction, and safe-start recovery

- [x] Deduplicate/compact `.xsh`, `.vkspv`, and `.vk.xpso` during startup or maintenance, preserving the last valid record and enforcing the hard caps from 2.1.
- [x] Write a startup-complete marker only after a verified guest milestone; quarantine only the suspect cache on the next launch if the previous process died before it.
- [x] Keep the prior known-good cache as `.old` until the new cache has survived a successful run.
- [x] Do not reduce pipeline-thread count automatically unless a local A/B shows a reliability benefit; BL2's one-thread ABBA was about 3.2x slower and did not prove one.

**Status (2026-12-07): implemented (`android/patches/52-vulkan-cache-compaction-safe-start.patch`) and verified on `30c1f958`.** `vulkan_cache_safe_start=true` (default on) and `vulkan_cache_compact_on_startup=false` (opt-in) via `cache_recovery.h` (`6249 passed, 0 failed` in `tests/tier_a_tests.cpp`). Verified compaction (`borderlands_104.log`: `236` SPIR-V records kept, 4 `.old` snapshots refreshed) and simulated crash-before-milestone recovery (`borderlands_106.log`: quarantined 4 suspect files, restored 4 from `.old` rollback with 0 errors, warm load in `22.10 ms`, marked `.startup_ok` after 30 presented frames).

HellsGate uses a startup marker and cache quarantine for failed starts, and its `pipeline_storage_merge.py` shows the dedupe model. BL2's existing pipeline-pressure and thread-placement results remain the authority for local scheduling defaults.

### Phase 2 acceptance

- Zero synchronous pipeline creations after warm-up.
- Zero shader translations on the GPU command thread after warm-up.
- Warm stored-pipeline preload drops materially from 14.5–15.3 s.
- A fully warm launch performs no guest-shader translation and materially reduces warm pipeline-creation time/count for the captured menu/HUD set. Standard Vulkan does not expose per-pipeline cache-hit results, so require explicit Turnip hit counters only if the driver provides trustworthy instrumentation; otherwise use warm latency, creation count, and cache-data evidence.
- Cache-off boot has no multi-hundred-millisecond GPU-thread compile stalls.
- Menu, Bink, gameplay-HUD, and save/load correctness gates pass.
- Cache fingerprint mismatch, corrupt tail, oversized file, and driver rejection safely discard incompatible data.
- Failed startup quarantines only the suspect cache and preserves a known-good rollback.

## 8. Phase 3 — Submit recorded work before GPU waits — FF13 0082

- [ ] Add a Vulkan `PrepareForWait()` override.
- [ ] Submit an open submission when it contains at least `vulkan_submit_before_wait_min_draws` draws.
- [ ] Apply it to both `WAIT_REG_MEM` polling and the ring-empty wait.
- [ ] Keep new wait diagnostics off by default.
- [ ] A/B against the Phase 2 build with the same scene and draw count.

Targets:

- `tools/rexglue-sdk-android/src/graphics/command_processor.cpp:759`
- `tools/rexglue-sdk-android/src/graphics/vulkan/command_processor.cpp`

Upstream reference: FF13 measured 50.0 → 42.2 ms/frame when the GPU was previously idle behind a guest wait.

### Acceptance

- GPU busy time increases without increasing total GPU work.
- No new submission-ordering, resolve, or presentation artifacts.
- Frame-time improvement survives repeat ABBA runs.

**Status (2026-12-01): screened on MAIN MENU (`30c1f958`); neutral, not promoted.** Tested `VulkanCommandProcessor::PrepareForWait()` gated by `vulkan_submit_before_wait_min_draws=1` on `MAIN MENU` (`tools/menu_dpad_baseline.py`); `ft_p50` was `68.2–68.9 ms` (neutral vs. `67.5–68.4 ms` baseline), so the edit was reverted.

## 9. Phase 4 — Shader translator optimizations

All translator changes require fresh caches and image comparison.

### 4.1 Structured forward-jump control flow — FF13 0102

- [x] Detect shaders whose jumps are all forward, with no calls/returns and only empty loops.
- [x] Replace the program-counter switch with guarded structured flow for that subset.
- [x] Add `spirv_structured_forward_jumps` as an init-only CVAR.
- [x] Invalidate stored pipeline descriptions or bump the relevant version.

Target: `tools/rexglue-sdk-android/src/graphics/pipeline/shader/spirv_translator.cpp:637`.

Upstream reference: −22% GPU time in the measured FF13 plaza scene.

**Status (2026-12-02): implemented (`android/patches/25-spirv-structured-forward-jumps.patch`), screened on `MAIN MENU` (`30c1f958`), kept default `false`.** `16` of `1,023` stored shader modifications qualified (`failures=0`); on `MAIN MENU`, `spirv_structured_forward_jumps=true` was neutral-to-slightly-slower (`ft_p50` median `66.273 ms` vs. `64.971 ms` control; `desenho` `17.3 ms` vs. `17.2 ms`), with `MAIN MENU` verified clean.

### 4.2 Texture signedness by selects — FF13 0086

- [x] Replace per-component texture-sign `OpSwitch` with selects.
- [x] Run PWL gamma conversion inside one uniform non-flattened branch.
- [x] Add `spirv_texture_sign_branch` as an init-only CVAR.
- [x] Compare color-critical scenes and Bink frames.

Target: `tools/rexglue-sdk-android/src/graphics/pipeline/shader/spirv_translator_fetch.cpp:1954`.

Upstream reference: −12.6% GPU work in the measured FF13 scene.

**Status (2026-12-01): implemented and promoted (`android/patches/18-spirv-sign-select-and-implicit-lod.patch`, `bea4eaf`).** `spirv_texture_sign_branch` defaults to `false` (branchless `OpSelect` + uniform `kGamma` branch, keyed in `GetCacheFingerprintString()`). Reduced `MAIN MENU` `desenho` from `23.9 ms` to `21.5–22.1 ms`; `gameplay-hud` verified clean.

### 4.3 Implicit-LOD sampling — FF13 0048

- [x] Use implicit derivatives with fetch LOD as bias for eligible pixel-shader 1D/2D/cube fetches.
- [x] Keep explicit gradients for 3D/stacked textures and register-gradient fetches.
- [x] Add `vulkan_texture_fetch_implicit_lod` as an init-only CVAR.

Target: `tools/rexglue-sdk-android/src/graphics/pipeline/shader/spirv_translator_fetch.cpp:1469`.

**Status (2026-12-01): implemented and promoted (`android/patches/18-spirv-sign-select-and-implicit-lod.patch`, `bea4eaf`).** `vulkan_texture_fetch_implicit_lod` defaults to `true` (keyed in `GetCacheFingerprintString()`). Further reduced `MAIN MENU` `desenho` to `18.8–20.4 ms` (`ft_p50 = 65.1–67.1 ms`, `15.0–15.4 FPS`); `gameplay-hud` verified clean.

### 4.4 One shared-memory texel-buffer view — FF13 0092

- [x] Query `maxTexelBufferElements`.
- [x] Use one `R32_UINT` view when it covers guest memory and storage buffers require multiple bindings.
- [x] Keep memexport writes on storage buffers.
- [x] Add `vulkan_vertex_fetch_texel_buffer` as an init-only CVAR (default `false`; `true` triggered Turnip `VK_ERROR_DEVICE_LOST` in Windshear Waste `CONTINUE` gameplay).
- [x] Include the switch in cache/precompile identity.

Target: `tools/rexglue-sdk-android/src/graphics/pipeline/shader/spirv_translator.cpp:4056`.

**Status (2026-12-02): implemented (`android/patches/20-vulkan-texel-buffer-vfetch.patch`, `dcbb8fd`), kept default `false`.** Uses binding `2` in `kDescriptorSetSharedMemoryAndEdram` (`R32_UINT` view when `maxTexelBufferElements >= 128M`, verified `134217728` on `30c1f958` Turnip, keyed in `GetCacheFingerprintString()`). Neutral on `MAIN MENU` (`ft_p50` `65.60 ms` vs. `65.51 ms`; `desenho` `16.67 ms` vs. `16.62 ms`), but caused `tu_knl_kgsl.cc:1750: VK_ERROR_DEVICE_LOST` 3.1 s after `hud_ready` on `CONTINUE` gameplay (eliminated when set to `false`).

### 4.5 Optional Xenos multiply relaxation — FF13 0053 + 0100

- [x] Add `vulkan_shader_xenos_multiply` and `_vertex` switches.
- [x] Cover vector mul/mad as well as scalar/dot paths.
- [ ] Clamp special-function infinities when relaxation is enabled.
- [x] Keep exact Xbox math as the default until broad image validation passes (promoted to `false` default after `MAIN MENU` + `gameplay-hud` visual checks on `30c1f958`).

**Status (2026-12-01): implemented and promoted (`android/patches/19-spirv-xenos-multiply-relax.patch`, `bea4eaf`).** Both CVARs default to `false` (keyed in `GetCacheFingerprintString()`). Further reduced `MAIN MENU` `desenho` to `16.4–18.1 ms` (−31% vs. `23.9 ms` baseline) and `ft_p50` to `63.7–65.9 ms` (`15.4–16.0 FPS`); `gameplay-hud` (`gameplay_hud.png`) verified clean with no NaN or shader artifacts.

### 4.6 Turnip shader hardening — Liberty lesson

- [x] If Phase 0 finds color-attachment pipelines with no fragment stage, add a minimal empty fragment module for that case on Turnip.
- [x] Keep it separate from the async placeholder and magenta diagnostic shaders; it must not discard, write depth, or alter color output.
- [x] Add an init-only `vulkan_empty_fragment_for_no_ps` CVAR and include it in pipeline/cache identity.
- [x] Add an optional post-translation SPIR-V loop watchdog for structured loops in void functions, default `false` until validated; skip self-continue single-block loops (`vulkan_spirv_loop_watchdog`, budget `vulkan_spirv_loop_watchdog_max_iters = 16384`).
- [x] Choose the iteration budget from observed BL2 loop counts; Liberty uses 16384 as a reference, not a universal value.
- [x] Run the watchdog before shader-module creation and before `.vkspv` publication; preserve Phi predecessors and structured-control invariants.
- [x] Validate every rewritten module with SPIR-V tools (`spvtools::SpirvTools(SPV_ENV_VULKAN_1_1).Validate`) and fall back cleanly to original SPIR-V on failure.
- [x] Do not copy Liberty's skipped light-volume shader; fix or bound the shader path instead of removing BL2 content.

Targets: `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:3219`, `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:1333`.

**Status (2026-12-02): implemented (`android/patches/26-vulkan-turnip-shader-hardening.patch`).** `vulkan_empty_fragment_for_no_ps` defaults to `true` (attached to all 5 `no_fragment_color_pipelines` on `30c1f958` `MAIN MENU`, `ft_p50` `65.419 ms`, `gameplay-hud` `hud_ready` clean, 0 `FATAL`/`DEVICE_LOST`/`MISSING_FUNC`). `vulkan_spirv_loop_watchdog` defaults to `false` (not yet runtime-exercised on device).

Liberty traced HDR garbage to a Turnip pipeline with no fragment shader and added an empty fragment stage. It also bounds recompiled shader loops so a stale constant or NaN predicate cannot reset the GPU. These are correctness gates for later async/shader work, not expected frame-time wins. BL2 already has an early-fragment-tests hint at `pipeline_cache.cpp:1085`; do not duplicate it.

### Phase 4 acceptance

- No SPIR-V validation errors or pipeline creation failures.
- Menu, gameplay, shadows, post-processing, and Bink screenshots match the control at identical poses.
- No NaN/Inf flashes, black frames, color shifts, missing geometry, or new GPU hangs.
- No-fragment-stage targets remain deterministic on Turnip.
- Watchdog instrumentation proves legitimate BL2 loops stay far below the budget.
- Gains survive fresh-cache repeat runs.

## 10. Phase 5 — Generated-code and build optimizations

Measured priority: elevated. The MAIN MENU profile shows two guest/runtime threads saturating about two cores, so register localization, semantic interposition, and build/link work should be evaluated before more command-thread wait tuning. Start with per-thread CPU and callstack attribution; do not assume every `libmain.so` hotspot is generated guest code until the address-to-function mapping is verified.

### 5.1 Local non-volatile registers

- [ ] Add `non_volatile_as_local = true` under `[entrypoint]` in `borderlands_goty_manifest.toml`.
- [ ] Keep `non_argument_as_local=false`.
- [ ] Scan forced function entries for tail-branch fragments before codegen.
- [ ] Regenerate through `android/codegen_goty.sh`; never edit generated output.
- [ ] Validate startup, movie teardown, save/load, and gameplay.

The local generator already supports the flag at `tools/rexglue-sdk-android/src/codegen/config.cpp:115`.

Upstream reference: FF13 measured about −9% game-code time. It found `non_argument_as_local` caused startup deadlocks; do not enable it here without separate evidence.

**Status (2026-11-27): rejected.** The codegen screen crashed in `sub_824E8194` reading guest `0x18` with `r31=0` (first build at `+0x10`, second at `+0x2C`). The caller `sub_824E8158` localizes `r31` and tail-calls `sub_824E8194`, but the callee reads `ctx.r31` (0) instead of the caller's localized `r31`. Initializing the local from `ctx.r31` did not fix it; the caller still does not sync its localized registers to `ctx` before calls/tail calls. A full call-site save/restore/sync and cross-call register-preservation policy is required. Do not enable `non_volatile_as_local` with the current codegen.

### 5.2 Clang PGO

**Status (2026-11-27): profile path fixed; first PGO measurement null, not promoted.** The compiler-rt runtime filename path was fixed with a post-link `getCurFilename` patch in `tools/patch_profile_runtime.py`, wired into the `main` target as a `POST_BUILD` command in `android/app/src/main/cpp/CMakeLists.txt`. A 30 s MAIN MENU profile was collected from the instrumented build and merged with the NDK 29 `llvm-profdata` (LLVM 21.0.0). The corrected PGO build (`-fprofile-instr-use`, CMake path fixed to apply the flag under `BL_PGO_PROFILE`) was compared against a same-source-tree non-PGO control build. The PGO build is indistinguishable from the control on MAIN MENU: 160.2% app CPU / 11.73 FPS / 20.02 ms command CPU (PGO) versus 161.0% / 11.82 FPS / 19.67 ms (control), consistent with run-to-run noise. The validated-baseline comparison is confounded by a build/device-state difference; do not read the validated baseline numbers as a PGO effect. PGO is not promoted; the validated APK `2ea51dc1…` remains the default. See [VALIDATION.md](VALIDATION.md#2026-11-27-clang-pgo-runtime-fix-and-profile-measurement) for the full table.

- [x] Add an opt-in CMake mode for instrumented builds (`BL_PGO`, `BL_PGO_PROFILE`).
- [x] Fix the compiler-rt profile filename path: post-link `getCurFilename` returns the local `kProfileDefaultName` string; the 10 s writer produces `default.profraw`.
- [x] Collect a 30 s MAIN MENU profile and merge it with the NDK `llvm-profdata` (28,343 functions).
- [x] Rebuild with `-fprofile-instr-use` and compare against a same-source-tree non-PGO control. The corrected PGO build is indistinguishable from the control on MAIN MENU (160.2/11.73/20.02 vs 161.0/11.82/19.67 ms or %); the validated-baseline comparison is confounded and is not evidence of a PGO win. The PGO build is not promoted; the validated APK remains the default. See the validation entry for the full table.
- [ ] Profile a broader runtime (gameplay, battles/movement, Bink, save/load) and re-run the PGO build before drawing a PGO conclusion.

Upstream reference: FF13 measured another −6–10% after register localization.

### 5.3 ARM target tuning

- [x] Evaluate `armv8.2-a+dotprod+fp16+rcpc` as an opt-in build variant; `lse` is not present on `30c1f958`.
- [x] Do not hardcode `-mtune=cortex-a715`; BL2's target device is not FF13's Thor.
- [x] A/B boot, generated-code CPU time, and device compatibility.

**Status (2026-11-27): screened; no reproducible menu CPU win, not promoted.** Added an opt-in `BL_ARM_MARCH` path that applies `-march=armv8.2-a+dotprod+fp16+rcpc` to the `borderlands_recomp` object library only; the 59k-entry registry, runtime, and `main` glue stay on the baseline `armv8.2-a`. The device reports `asimddp` (dotprod), `asimdhp`/`fphp` (fp16), and `lrcpc`, but no `lse`, so the plan's `+lse` term is not runnable on this device. The treatment `libmain.so` (`ba8c0264…`) has a 1,052-byte smaller `.text` (0.0015%) than the same-source control (`e89a01cc…`); the APK is the same size. Four interleaved 30 s MAIN MENU captures (T1/C1/T2/C2) reached MAIN MENU with zero fatal/device-loss markers. The clean first pair was T1 159.7% CPU / 11.80 FPS / 19.62 ms command vs C1 161.6% / 11.80 / 19.80 ms: `-1.16% CPU / 0.00% FPS / +0.20% mean frame / +55.5% worst window / -0.93% command CPU`. The second pair's control is an outlier (`C2` 167.4% CPU / 10.85 FPS / 23.83 ms command / 34 C vs `C1` 161.6% / 11.80 / 19.80 ms / 32 C), so its `-2.65% CPU / +8.29% FPS / -16.5% command CPU` deltas are dominated by that control anomaly, not a clean arm effect; `T2` is also slightly worse than `T1` on CPU. The treatment disassembly contains no `udot`/`vdot` dot-product operations. No gameplay-HUD gate was run because the screen is null and no gameplay claim is made; the validated APK `2ea51dc1…` remains the default. Full table and evidence: [VALIDATION.md](VALIDATION.md#2026-11-27-arm-target-tuning-screen--no-reproducible-menu-cpu-win).

Current baseline is only `-march=armv8.2-a` at `android/app/src/main/cpp/CMakeLists.txt:38`.

### 5.4 Semantic interposition and ThinLTO A/B

- [x] A/B `-fno-semantic-interposition` on the recompiled game and `main` targets; BL2 already links with `-Bsymbolic-functions`.
- [x] Verify every `REX_HOOK_RAW`/dynamic ordinal override and exported SDL entry point still resolves correctly.
- [x] Evaluate ThinLTO only after the PGO experiment is settled; keep the large O0 registry objects out of the LTO unit if link memory/time becomes excessive.
- [x] Record generated-code CPU time, cold boot, APK size, link memory, and hook-coverage checks for each variant.

GTA V measured about 10% less PLT overhead after `-Bsymbolic-functions` plus `-fno-semantic-interposition`; Liberty uses ThinLTO for `libmain`. BL2 already has the symbolic linker flag, native TLS, and a split O0 registry build, so only the incremental flags should be tested.

**Status (2026-11-27): no-op on this build.** Applied `-fno-semantic-interposition` to the `borderlands_recomp`, `borderlands_registry`, and `main` targets while keeping `-Wl,-Bsymbolic-functions`; cold boot reaches and holds MAIN MENU, and the menu profile has zero fatal markers. The menu capture used the already-running-app mode (no CVAR override), so its cleanup fields are intentionally empty; `menu_after` is `main_menu`. The treatment `libmain.so` (`fa9b43b8…`) differs from the validated `libmain.so` (`435a21ec…`) only in `.note.gnu.build-id` (20 bytes), `.dynsym` (3 bytes), and `.dynstr` (95 bytes). Its `.text` (68,841,320 bytes), `.rodata` (425,592 bytes), and `.data.rel.ro` (17,256 bytes) are **zero differing bytes**: the interposition flag changed no game code. Menu-level comparison: treatment app CPU 255.7% one-core vs 254.7% control, PSS 1994.6 vs 2016.6 MiB, GPU 1194.6 vs 1187.2 MiB; comparable, but the treatment `librexruntime.so` was rebuilt and is not byte-identical, so the menu comparison alone is not a clean flag A/B. The gameplay screen was not run because no game code changed; it was stopped after stage 1 and the device TOML/Save0002 hash was restored. **Conclusion:** do not enable `-fno-semantic-interposition` on this build; ThinLTO was screened separately (see below). Evidence: `/tmp/opencode/phase54-backup` (treatment APK `bca22de6…`, build log, menu summary, `libmain-section-diff.txt`); validated APK `c6a18f67…`.

**ThinLTO screen (2026-11-27).** Added `BL_THINLTO=ON`: `-flto=thin` on
`borderlands_recomp` and `main`; the 59k-entry `borderlands_registry` stays at
`-O0` without LTO. The treatment APK `aad13721…` has a 0.53% smaller `.text`
than the same-source control `012ffdb9…` and is 393,216 bytes smaller packaged.
Four 30 s MAIN MENU captures (two per arm) were null: the first pair was
`-0.4% CPU / +1.0% FPS / -1.1% mean frame` and the second `+0.5% CPU / 0.0% FPS
/ -0.1% mean frame`; the second run of each arm was slower on thermal drift.
Cold boot is 51.4/53.4 s (T) vs 56.4/60.9 s (C), not a controlled comparison.
Both arms passed `TARGET=gameplay-hud` with `hud_ready`, zero `MISSING_FUNC`,
and matching gameplay-HUD images (MAE 3.03 / RMSE 7.60 vs limits 12/24).
**Conclusion:** ThinLTO shrinks `.text` but does not improve generated-code
CPU, cadence, or command CPU; not promoted. Evidence:
`/tmp/opencode/thinlto-{T1,T2,C1,C2}/`, `/tmp/opencode/thinlto-evidence/`,
`/tmp/opencode/thinlto-{T,C}-gameplay/`.

### Phase 5 acceptance

- No startup, movie, input, save/load, gameplay, or hook-resolution regression.
- Generated-code CPU time improves or remains neutral.
- Build memory/link time and APK growth are recorded and accepted.
- PGO artifacts remain local and are not published.

## 11. Phase 6 — Streaming and resource scheduling

### 6.1 Budgeted texture eviction — BioShock idea

- [ ] Add a configurable per-submission texture eviction budget.
- [ ] Use a small budget under the soft memory limit.
- [ ] Retain a larger emergency drain when the hard limit is exceeded.
- [ ] Delay retirement until GPU completion.
- [ ] Avoid evicting resources used in the current or previous frame.
- [ ] Log eviction count, bytes reclaimed, and reason.

Target: `tools/rexglue-sdk-android/src/graphics/pipeline/texture/cache.cpp:300`.

### 6.2 Pipeline-worker niceness — BioShock idea

- [ ] Add Android-only `nice 10` placement for pipeline creation workers.
- [ ] Do not raise GPU/render priority.
- [ ] A/B preload duration, frame jitter, and audio callback gaps.

Target: `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:429`.

BioShock tried sustained performance mode and GPU-worker `-8` priority and reverted both.

### 6.3 Descriptor and constant-upload efficiency — Liberty/GTA V ideas

- [x] Add a bounded descriptor-tuple memo keyed by active image/sampler handles within each frame (`vulkan_descriptor_memo`, default `true`).
- [x] Retire memo entries on frame transition (`frame_current_` change) so referenced descriptor sets are never recycled before submission completion.
- [ ] Invalidate tuples on mid-frame texture load, eviction, resolve-output replacement, sampler change, and slot reset (current implementation relies on `VkImageView` handles never being destroyed mid-frame).
- [x] Add `vulkan_constant_dedup` (default `true`) to skip re-uploading unchanged `System`, `BoolLoop`, and `Fetch` constant buffers; partial range uploads for dirty `BoolLoop`/`Fetch` subranges remain open.
- [x] Measure descriptor writes, uniform-upload bytes, and command-thread CPU before and after each change.

Target: `tools/rexglue-sdk-android/src/graphics/vulkan/command_processor.cpp:7838`.

BL2 already uploads only used float constants. **Status (2026-12-01): implemented (`android/patches/17-vulkan-descriptor-memo-and-const-dedup.patch`, `bea4eaf`).** Cut `MAIN MENU` `descriptor_writes` by 50% (`589,329 → 296,675`) and `upload_bool_loop_bytes` by 66% (`35,360 → 12,000`).

### 6.3b Input-latency & EDRAM resolve-atalho findings (2026-12-01)

- **Input-latency defaults (`f42cb11`, `android/patches/16-vulkan-max-frames-in-flight.patch`):** `vulkan_max_frames_in_flight` (default `1`, hot-reloadable), `vsync` default `false`, `TouchControlsView` path reuse + 60 Hz stick-redraw throttle, and `tools/menu_dpad_baseline.py` improved `MAIN MENU` cadence from `11.9 FPS` (`83.8 ms`) to `14.4–14.8 FPS` (`67.5–68.4 ms`) and passed `gameplay-hud` ABBA (4/4).
- **EDRAM resolve/upload profile (`gpu_cronometro`, `30c1f958`):** With `desenho` reduced to `16.4–18.1 ms` (`MAIN MENU`) / `22.3 ms` (`gameplay-hud`), `dump + copia + cargas de textura` accounts for `19.6 ms/frame` (`22` EDRAM-resolved RT reloads, `10.6–12.3 Mpx/frame`). `gpu_atalho_resolve=true` (keeping the `0x139EE000u` depth guard) rendered `MAIN MENU` cleanly at `15.8–16.0 FPS` (`44.9 ms` GPU, net `1.7 ms` saved); lifting the `0x139EE000u` guard caused horizontal shadow-band lines on `k_24_8` targets and was reverted.

### 6.3c Direct GPU-to-GPU EDRAM resolve & texture-upload elimination

- [x] Fix R↔B channel swap in `gpu_atalho_resolve` (`android/patches/27-vulkan-atalho-rb-swap-fix.patch`): added `gpu_atalho_invert_swap` (default `true`) for `k_8_8_8_8` (`1F5F8000` uses `swap=1, endian=0`, where the normal `LoadTexture` path applies `k8in32` + view swizzle).
- [x] Verify `gpu_atalho_resolve=true` visually on `MAIN MENU` (`/tmp/menu_atalho_inv`: blue sky, yellow `CONTINUE`, `ft_p50 = 62.5–63.4 ms`, `81 frames / 5 s = 16.2 FPS`, `GPU por quadro = 44.8–45.6 ms`) and `gameplay-hud` (`/tmp/hud_atalho_rbfix`: `hud_ready`, `gameplay_hud.png` clean, `0` `MISSING_FUNC`).
- [x] Eliminated the intermediate SSBO + `vkCmdCopyBufferToImage` double-pass in `gpu_atalho_resolve` (`android/patches/28-vulkan-atalho-image-store.patch`): added `gpu_atalho_image_store` (default `true`) using `VK_IMAGE_USAGE_STORAGE_BIT` + `imageStore` (`atalho_conversao_imagem.cs.glsl` across `rgba8`, `rgb10_a2`, `rgba16f`, `r32f`, `rg16f`). Cut `atalho` GPU time by **23%** (`6.1–6.3 ms → 4.7–4.8 ms`, `MAIN MENU` `ft_p50 = 61.4–64.5 ms`, `16.2 FPS`) and passed `gameplay-hud` (`hud_ready`, `0` `MISSING_FUNC`, `gameplay_hud.png` clean).
- [ ] (`k_16_16_FLOAT` `rt fmt 6 → dest fmt 31` in `gpu_atalho_image_store` tested and reverted (`android/patches/29-vulkan-atalho-r16g16f.patch` removed): turned foreground geometry and Zer0 into black silhouettes (`luma=29` vs. `luma=51`).)
- [x] Switched `kDescriptorSetConstants` to `VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC` with per-frame `(buffer[5], range[5])` memoization (`vulkan_dynamic_constants_ubo=true`, `android/patches/30-vulkan-dynamic-constants-ubo.patch`). Cut `descriptor_update_calls` by **83%** (`56,511 → 9,518 / 5 s`) and `descriptor_writes` by **67%** (`374,170 → 125,034 / 5 s`), with neutral `MAIN MENU` `ft_p50` (`60.6–61.2 ms` vs. `60.2–60.6 ms`) and clean `gameplay-hud` (`hud_ready`, `0` `MISSING_FUNC`, `gameplay_hud.png` clean).
- [x] Added `gpu_readback_max_bytes` (default `1048576` = `1 MiB`, `android/patches/31-vulkan-readback-max-bytes.patch`) in `IssueCopy_ReadbackResolvePath()` to skip CPU readback of multi-megabyte resolves (`132B0000`, `139EE000`, `12F18000 > 1 MiB`) while preserving the `<= 1 MiB` auto-exposure/bloom readbacks. Jumped `MAIN MENU` to **`21.2 FPS`** (`ft_p50 = 46.0–47.1 ms`, `in2pres_p50 = 18.4–30.1 ms`, `luma = 51` with full foreground/Zer0 details intact after reverting `k_16_16_FLOAT`). The 2026-12-05 follow-up keeps that cap but exempts the `0x1F5F8000` guest frontbuffer, which `RequestSwapTexture` needs; a blanket cap caused the black screen, while uncapping every large resolve caused the later performance regression.
- [ ] (`transferencias` `vkCmdCopyImage` fast path tested and reverted: `MAIN MENU` had `0` hits because all ~49 transfer passes/frame are cross-format, depth, MSAA, or pitch-mismatched.)

Targets: `tools/rexglue-sdk-android/src/graphics/vulkan/render_target_cache.cpp:3586`.

### 6.4 Allocation, draw merging, and vertex-order research

- [ ] Profile per-draw allocations and destruction first; introduce stable command/descriptor slots only if they are a measured hotspot.
- [ ] Recycle slots after fence completion and in bounded batches; preserve destructor order and mixed-pool ownership.
- [ ] Study draw merging only for provably side-effect-free subsets. BL2 already merges compatible transfer invocations; do not bypass memexport, queries, or EDRAM dependencies.
- [ ] Prototype background triangle reordering only for stable opaque triangle-list draws with no primitive restart, memexport, or query side effects.
- [ ] Keep original index order until the reordered copy is ready; cap the pending queue and fall back cleanly on failure.

Liberty's command pool, state coalescing, draw merging, and background vertex-cache optimizer are useful designs, but they belong to a different renderer. Port only a measured, narrowly safe subset.

### 6.5 Android performance hints and thermal guard — conditional

- [x] Implement default-off runtime-loaded `APerformanceHint` API lookup, critical-thread
  registration, lifecycle/retry handling, and host tests (`android/patches/40-android-performance-hints.patch`;
  139 checks). The CVAR is `android_performance_hints=false`.
- [ ] Wire measured frame work with a valid display deadline and Activity pause/resume callbacks.
  `ReportFrameWork()` and `SetPerformanceHintActive()` deliberately have no production call site yet:
  vblank/present intervals are not frame-work measurements, so no ADPF session is created today.
- [ ] Report actual work duration against a target below the frame budget; re-rank threads slowly and close/recreate sessions on membership changes.
- [ ] Read thermal headroom where available, with KGSL temperature as fallback; prefer reversible frame-pacing changes before any quality reduction, and use hysteresis.
- [ ] Do not silently change resolution or draw distance in this performance plan.
- [ ] Do not use `sustainedPerformanceMode` or negative GPU-thread priority.
- [ ] Enable only if long-session profiling shows thermal throttling and an ABBA campaign improves sustained frame time without overheating or quality oscillation.

Liberty provides an implementation and GTA V documents severe charger/thermal throttling, but neither proves a BL2 win. This replaces the earlier blanket ADPF deferral with a measurement-gated prototype.

### 6.6 User-facing log export — BioShock/Liberty idea

- [ ] Mirror native runtime logs to an app-private file if not already available.
- [ ] Add an `EXPORT LOGS` action using Android's share sheet/FileProvider.
- [ ] Include APK/driver/config identity in the exported bundle.

This is a support feature, not a performance optimization.

## 12. Phase 7 — Conditional hardware work

### 12.1 Adreno 16-pixel alignment audit

- [x] First inventory actual host render-target extents, especially MSAA targets.
- [x] Confirm whether any hot target has a non-16-aligned width or height.
- [ ] Only then test padding host allocations to 16-pixel multiples.
- [ ] Clamp viewport, resolve, and copy bounds to guest-visible dimensions.
- [ ] Do not alter guest pitch or EDRAM ownership.

Normal 1x BL2 targets are already tile-aligned. MSAA heights can be 40 pixels at `tools/rexglue-sdk-android/src/graphics/pipeline/render_target/cache.cpp:819`.

**Inventory (2026-12-07).** The `[rt-align]` creation probe in
`android/patches/43-vulkan-transfer-load-dont-care.patch` confirmed 4
non-16-aligned 4× MSAA render targets on `MAIN MENU` on `30c1f958`
(`borderlands_085.log`): `360×1824`, `680×968`, `440×1496` (depth, `fmt=0`),
and `200×3280` (color, `fmt=5`). This checks off the first two inventory
items above; padding and guest-visible clamping remain open. The same patch's
`gpu_transfer_load_dont_care` (tightened transfer `renderArea` plus
`gpu_cronometro` pass/coverage counters; `5053 passed, 0 failed` in
`tests/tier_a_tests.cpp`) was screened on `30c1f958` `MAIN MENU`: `47.0 / 49.0`
transfer passes/frame activated `LOAD_OP_DONT_CARE` + tight `renderArea`, with
a clean `MAIN MENU` and 0 `FATAL`/`DEVICE_LOST`, but `transferencias` remained
neutral (`12.4–14.8 ms` T vs `12.8–13.0 ms` C; total GPU `59.1–66.9 ms` T vs
`61.3–62.1 ms` C). Default remains `false`.

BioShock measured 22 → 46 FPS after aligning a 540p Adreno 710 target, but that result is not automatically transferable.

### 12.2 FP16 and VRS research only

- [x] Screened opt-in `spirv_relaxed_precision_ps=true` (`android/patches/55-spirv-relaxed-precision-ps.patch`, `6455 passed, 0 failed`) on Odin3 (`3961e6e`, `borderlands_123.log`, 2026-12-07): **rejected** — caused jiggling meshes, low-quality ground textures, and black background textures (FP16 UV/coordinate quantization) with neutral `desenho` (`14.5–20.8 ms`, `20.2 FPS`). Keep default `false`.
- [ ] Treat BioShock's custom GLSL FP16/VRS work as a design reference, not portable code.

## 12b. Phase 8 — Combat EDRAM resolve & descriptor throughput

**Measured combat baseline (2026-12-07, Odin3 `3961e6e`, Adreno 830 / Mesa Turnip, `borderlands_118.log` & `borderlands_119.log`):**
- Heavy combat runs at **`12.5–18.9 FPS`** (`ft_p50 = 52.3–79.8 ms`, `ft_p99 = 72.9–104.7 ms`, `in2pres_p50 = 14.9–32.9 ms`) with `0` `FATAL`/`MISSING_FUNC`/`VK_ERROR_DEVICE_LOST`.
- Shader/pipeline compilation is **not** a combat bottleneck (`0–6` pipeline creates per 30 s window, `0` shader translations, `0` texture evictions).
- The active per-frame workload is dominated by **~28 EDRAM resolves/frame** (**~18.2/f missing `gpu_atalho_resolve`**) and **5,016–10,523 descriptor writes/frame** with **29.4–46.1 MB/s** of constant-buffer uploads.

### 8.1 Extend `gpu_atalho_resolve` coverage for combat post-processing & HDR resolves

Target: `tools/rexglue-sdk-android/src/graphics/vulkan/render_target_cache.cpp` (`gpu_atalho_resolve` eligibility + `atalho_conversao_imagem.cs.glsl`).

- [x] **8.1a `RGBA16` fixed-point bloom/downscale ping-pong (`9.9/f` combined: `8.9/f` `328×184` + `1.0/f` `640×360`, `rt=5 → dst=26`, `bias=-5`, plus `1.0/f` `rt=5 → dst=32`):** implemented in `android/patches/53-vulkan-atalho-rgba16f.patch` (`gpu_atalho_rgba16f=false` default, `6302 passed, 0 failed`). Verified on Odin3 (`3961e6e`, `borderlands_121.log`): cut `[atalho]` misses across 30 combat frames by **65%** (`533 → 186`), lifting combat to `15.4–22.3 FPS` (`p50 = 44.1–63.6 ms`, `0` `FATAL`/`DEVICE_LOST`).
- [ ] **8.1b `RG16F` resolves (`3.9/f` `640×360`, `rt=6 → dst=31`, `bias=0`):** diagnose why `29-vulkan-atalho-r16g16f.patch` previously turned foreground geometry/Zer0 dark (`luma=29` vs `51` — likely signedness, channel swizzle, or exponent bias on `k_16_16_FLOAT`), fix behind a default-off CVAR, and verify exact luma/visual parity.
- [ ] **8.1c `1280×720` `2_10_10_10` resolves (`2.5/f` combined: `1.5/f` `rt=10 → dst=7` + `1.0/f` `rt=2 → dst=7`):** inspect the `render target: formato, pitch ou posicao` rejection reason and evaluate whether a safe atalho path exists without EDRAM/pitch artifacts.
- [ ] **8.1d `640×360` secondary misses (`1.0/f` `rt=5 → dst=32` `bias=0`, `1.0/f` `rt=12 → dst=7` `bias=-6`):** evaluate after 8.1a–8.1c if still material.

### 8.2 Combat descriptor-write and constant-upload reduction

Target: `tools/rexglue-sdk-android/src/graphics/vulkan/command_processor.cpp` (`UpdateBindings` / `vulkan_descriptor_memo` / constant-buffer upload path).

- [x] Profile why combat emits **7,291–10,523 descriptor writes/frame** (4–6× higher than `MAIN MENU`): `kTextureDescriptorMemoMaxEntries = 512` filled immediately in combat and silently dropped all subsequent tuples; `vulkan_constant_dedup` was single-entry and missed on A-B-A-B combat draws.
- [x] Implemented `vulkan_descriptor_memo_capacity` (`0` = legacy 512, `512..8192` expanded) and `vulkan_constant_dedup_cache` (16-slot per-frame System+Fetch upload ring) in `android/patches/54-vulkan-combat-descriptor-and-upload-opt.patch` (`6361 passed, 0 failed`). Verified on Odin3 (`3961e6e`, `borderlands_122.log`): cut combat descriptor writes by ~45% (`9,949/f → 4,425–5,625/f`) and constant uploads by ~30% (`45.5 → 28.2–31.8 MB/s`), lifting combat to `19.1–20.4 FPS` (`p50 = 48.4–57.1 ms`).

### 8.3 Combat CPU vs GPU attribution (`gpu_cronometro`)

- [x] Captured `gpu_cronometro` combat run on Odin3 (`3961e6e`, `borderlands_122.log`): total GPU `28.4–42.2 ms/frame` = **`desenho` `14.4–25.1 ms`** (~60% of GPU, spikes looking into distance) + `transferencias` `7.0–8.4 ms` + `atalho` `4.5–5.0 ms` + `dump+copia+cargas` `2.5–3.7 ms`, plus `~10–15 ms` CPU/fence overhead.
- [ ] Verify whether `android_performance_hints=true` activates an ADPF session on Odin3 (`sun`) and whether it reduces combat `p99` variance.

### Phase 8 acceptance

- Combat `ft_p50` and `1% low FPS` improve reproducibly on Odin3 (`3961e6e`) without visual regressions (bloom/HDR, character lighting, shadows, HUD, Bink).
- Zero new `FATAL`, `MISSING_FUNC`, or `VK_ERROR_DEVICE_LOST`.
- Every new atalho format or descriptor optimization ships behind a default-off CVAR with offline tests in `tests/tier_a_tests.cpp` before promotion.

## 12c. Phase 9 — Cheap wins: render scale and transfer elimination

Source audit 2026-12-08 (darokk/himdo ReXGlue Vulkan fork, fh2-recompiled,
NFSMW-Recompiled-Mobile, RaymanOriginsRecomp, fh4droid survey); cheap-wave
screen 2026-12-10 on `30c1f958` (see [VALIDATION.md](VALIDATION.md#2026-12-10-cheap-wins-screen--render-scale-95-passes-transfer-skip-93a-rejected)).
All arms shared the device baseline (`gpu_sin_msaa=true`, cronometro on,
APK `55e72f49…`); medians over each capture's timed window:

| Arm | Total GPU | `desenho` | `transferencias` | fps | Verdict |
|---|---|---|---|---|---|
| control (no scale key) | 14.7 ms | 9.45 ms | 2.0 ms | 49.95 | baseline |
| `gpu_escala_render=100` | 14.6 ms | 9.3 ms | 2.0 ms | 49.3 | neutral, as expected |
| `gpu_escala_render=75` | 11.4 ms | 7.3 ms | 1.2 ms | 58.4 | **passes menu** (visually clean) |
| `gpu_escala_render=50` | 9.7 ms | 6.2 ms | 0.6 ms | 61.6 | **passes menu** (visibly soft 3D, intact text/HUD) |
| `100` + transfer-skip | 10.0 ms | 6.1 ms | 0.3 ms | 61.2 | **rejected**: black menu 3D scene |

### 9.5 Render scale preset wiring (launcher)

- [x] Expose `gpu_escala_render` in `ConfigStore` (`renderScalePct`, steps
  50/75/100, sanitized) and the settings overlay, marked **experimental**
  (restart to apply). Performance preset uses 75% (manual test passed);
  Balanced/Compatibility stay at 100.
- [x] Screen 100/75/50 at MAIN MENU on `30c1f958` (2026-12-10): 75 and 50 are
  clean, monotonic wins; the 2026-11-22 dependent-pass corruption did not
  reproduce at the menu on this build.
- [ ] Gameplay-HUD/combat gate at 75/50 before Balanced changes or any
  stronger claim (menu-only screen must not authorize a gameplay claim).

### 9.3a Layout-mismatch transfer skip — rejected

- [x] Implement predicate + CVAR (patch 67, default-off) with offline tests.
- [x] Screen on `30c1f958`: activated (transfer calls 9.0 → 1.0/f,
  `transferencias` 2.0 → 0.3 ms) but the menu 3D scene rendered black —
  the skipped copies carried observable pixels. **Rejected; do not enable.**
  The darokk optimization does not transfer to BL2's ownership path; future
  transfer work must prove per-copy unobservability, not layout mismatch.

### Remaining Phase 9 items (probe-gated, unchanged)

- **9.1 Occlusion queries** / **9.2 predicated tiling**: counter probes first
  (disable-hit count; bin-select/replay counts); implement only if BL2 hits
  the path. Zero-count probe closes the item.
- **9.3b async submission worker** / **9.4 bindless**: re-measure CPU/fence
  overhead after the escala win before committing; possibly smaller now.
- **9.6 thermal-adaptive quality + Turnip A/B** and **9.7 native renderer**:
  unchanged, long-term track.

### Phase 9 acceptance

- Each item ships behind a default-off CVAR with offline tests first and an
  ABBA screen with image gates; a correctness failure (black scene, pop-in,
  garbage bands) rejects immediately regardless of timing gains.
- Render-scale: Performance=75% is manual-test passed; Balanced stays 100 until the gameplay-HUD gate.

## 13. Already implemented: do not duplicate

| Item | Local evidence |
|---|---|
| Direct host resolve | `tools/rexglue-sdk-android/src/graphics/vulkan/render_target_cache.cpp:3643` |
| Resolve dedupe | Enabled in current device profiles |
| Adaptive vblank/futex wakeup | `tools/rexglue-sdk-android/src/graphics/graphics_system.cpp:182` |
| Bionic shader-storage rewind | `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:488` |
| glslang access-chain type fix | `tools/rexglue-sdk-android/thirdparty/glslang/SPIRV/SpvBuilder.cpp:1561` |
| Android thread-name heap workaround | `tools/rexglue-sdk-android/src/core/threading_posix.cpp:1477` |
| Save rename and `ObDosDevices` | `android/patches/03-rexglue-android-save-rename.patch` |
| Numeric profile persistence | `android/patches/02-rexglue-android-profile-settings.patch` |
| Critical-section warnings | `tools/rexglue-sdk-android/src/kernel/xboxkrnl/xboxkrnl_rtl.cpp:406` |
| Guest-memory write watches | `tools/rexglue-sdk-android/src/graphics/pipeline/texture/cache.cpp:920` |
| 16-bit index paths and dirty state/constant uploads | Existing primitive/command processors |
| Partial float-constant uploads | `tools/rexglue-sdk-android/src/graphics/vulkan/command_processor.cpp:7652` |
| Early-fragment-tests hint | `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:1085` |
| Async placeholder pixel shader | `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:380` |
| Background shader/pipeline storage writer | `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:791` |
| Transfer-invocation draw merging | `tools/rexglue-sdk-android/src/graphics/vulkan/render_target_cache.cpp:7977` |
| Android audio priority, stereo fold, and SDL pump reserve | `tools/rexglue-sdk-android/src/audio/audio_driver.cpp:30`, `tools/rexglue-sdk-android/src/audio/sdl/sdl_audio_driver.cpp:230` |
| Native ELF TLS and symbolic function linking | `android/app/src/main/cpp/CMakeLists.txt:39` |
| SDL poll-sentinel workaround | `tools/rexglue-sdk-android/src/ui/windowed_app_context_sdl.cpp:57` |
| Presenter pipeline-format caching | `tools/rexglue-sdk-android/src/ui/vulkan/vulkan_presenter.cpp:3026` |

## 14. Rejected or deferred imports

- BioShock's custom GLES renderer wholesale.
- BioShock's AAudio LOW_LATENCY configuration.
- HellsGate's DiligentCore D3D replacement, Liberty's `gta4_native` renderer, or GTA V's Plume renderer wholesale.
- Liberty/GTA V command-transport rewrites, game-specific frame hooks, skipped shaders, dynamic draw distance, traffic density, or render-scale defaults.
- In-pass resolves, load-op discard, and `TU_DEBUG=sysmem` as unconditional defaults; BL2's EDRAM/menu path requires local image and stability proof.
- `sustainedPerformanceMode` or negative GPU-thread priority.
- Blanket deferred/coalesced resolves; BioShock found Adreno feedback-loop regressions, and BL2's EDRAM path is sensitive.
- Bink CPU row-copy untiling; BL2 uses Vulkan texture-load shaders.
- FF13's game-specific effect-worker futex hooks and inline job system.
- Blanket fast-core affinity; BL2's selective-placement ABBA showed no measurable benefit.
- Half-precision shaders, forced GMEM, ADPF enabled by default, or alternate Turnip builds without new local evidence.
- Adreno 64-bit shader lowering or UBO rewrites without a demonstrated local feature gap; BL2 already uses uniform constant buffers.
- `non_argument_as_local`.

## 15. Validation matrix

| Change | Primary metric | Correctness gate |
|---|---|---|
| Guest/runtime CPU attribution and reduction | Per-thread CPU, app cores, hot callstacks, generated-code CPU | No guest synchronization, hook, image, audio, or stability regression |
| Fence polling off | Frame-time p50/p99, GPU busy time, command-thread off-CPU | No resolve/presentation artifacts |
| Untimed command wait | Command-thread CPU, wakeups | No lost wakeup or shutdown hang |
| UI idle/FIFO | UI-thread CPU, cadence, thermals | No input latency or menu flicker |
| Choreographer vblank | Vblank/present cadence, p99, input latency | No timer, menu, Bink, or movie desynchronization |
| Audio watchdog/buffering | Callback gaps, underruns, delay, load completion | No audio stretching, starvation, or dropout |
| Fence-wait hardening | Long-wait count, timeout/device-loss recovery | No incomplete submission reclaimed |
| Persistent SPIR-V cache | Translation count/time, cache bytes | Fingerprint rejection, identical shader output |
| Driver pipeline cache | Warm preload, warm creation time/count, merge time, optional driver hit counters | Identity mismatch rejection, no stale pipelines |
| Non-blocking compilation | Queue depth, synchronous creations, held frames | No missing draws or permanent pending state |
| Submit before wait | GPU busy time, submissions/frame | No ordering or EDRAM regression |
| Descriptor/constant memo | Descriptor writes, upload bytes, record CPU | No stale descriptor or use-after-free |
| Structured shaders/sign selects | GPU time, frame-time distribution | Image comparison, no NaN/Inf flashes |
| Empty fragment/loop watchdog | Pipeline failures, guarded loops, GPU hangs | Deterministic targets, exact image, valid SPIR-V |
| Implicit LOD/texel buffer | GPU time, texture/vertex path correctness | Mip/sample and vertex-fetch comparison |
| Register locals/PGO/build flags | Generated-code CPU, boot, APK/link cost | Hook coverage, startup, movie, save/load, gameplay |
| Eviction budget | Eviction count, streaming frame spikes | No texture loss or use-after-free |
| Driver environment | GPU time, thermals, frame cadence | No color shift, device loss, or cache contamination |
| Target alignment | GPU time on hot non-aligned targets | No pitch/resolve/viewport mismatch |
| Render scale (9.5) | Total/`desenho` GPU, fps | Menu + gameplay-HUD image gates; no dependent-pass corruption |
| Transfer skip (9.3a) | Transfer calls/draws, `transferencias` | 3D scene visible (black scene rejects, 2026-12-10) |

Use `tools/ab_test.py` for one-CVAR experiments. Screen with `--pairs 2` (`C,T,T,C`) and confirm adopted changes with `--pairs 4` (eight runs). The plan records the primary post-HUD mean-frame-time metric, 5% frame/command-CPU and 10% worst-window regression guardrails, a 5% improvement noise band, and a paired CONFIRM image threshold before each run; the final gameplay frame is diagnostic-only. The existing FPS log provides 5-second mean/worst windows for the guardrails; Phase 0 adds separate default-off per-frame p50/p99/1%-low instrumentation. Milestone success alone is not a pass; a neutral screen keeps the experimental default off. Use `tools/ab_perf_verdicts.py <campaign-dir>` to recompute verdicts for older campaign evidence. Add named multi-key profiles and per-role APK identities only after this verdict layer. For multi-patch phases, compare the complete stack to the restored baseline and keep intermediate APKs for bisection.

## 16. Cache and rollback rules

- Back up the SDK before every phase and record the pinned source commit, numbered patch stack, and modified-file hashes; the ignored SDK has no independent Git HEAD.
- Keep each SDK experiment as a numbered patch after `09`, with offline tests in the repository's existing `tests/` and `tools/` suites.
- Keep the previous known-good APK and packaged library hashes.
- Treat `.xsh`, `.vkspv`, and `.vk.xpso`/driver cache as separate versioned artifacts; a translator or pipeline-layout change must invalidate every dependent layer.
- Enforce hard file/record/count caps on every cache reader, preserve the last valid prefix, and quarantine only suspect files while retaining a known-good rollback.
- For translator or pipeline-description changes, use fresh caches or bump the relevant version.
- Never compare a fresh-cache treatment against a stale-cache control.
- Quarantine suspect cache files after a failed startup, but retain the last known-good set for rollback.
- Restore the actual pre-run device TOML and driver environment after every campaign.
- Stop after three failed fix attempts for the same defect and reassess rather than accumulating speculative changes.
- Record results in [VALIDATION.md](VALIDATION.md); leave commit/push decisions to the maintainer.

## 17. Completion checklist

- [x] 30-second MAIN MENU CPU/memory/GPU/thermal profile captured with repo tooling and recorded in `docs/VALIDATION.md`.
- [x] Ring-gate candidate: menu CPU/cadence gates pass; gameplay-HUD correctness/no-regression validation complete (2/2 pairs, mean frame no regression, command CPU −7.54%, worst frame −7.99%); not an FPS improvement.
- [x] Ring-gate Bink validation closed 2026-11-27: 4/4 `post_confirm` passes and vision-checked movie frames.
- [x] Ring-futex CONTINUE screen and `continue-hud` verifier recovery completed 2026-12-06: 4/4 valid runs, config/image/correctness/infrastructure pass, unchanged original-evidence hashes.
- [x] Ring-futex load-save confirmation completed 2026-12-06: four-pair ABBA, 8/8 valid runs, mean frame +0.11% / command CPU −2.25% / worst window +0.41% paired medians; correctness, image, config, and infrastructure pass. Performance is neutral, not an FPS improvement; the gate was subsequently promoted to default-on for CPU efficiency. This covers mostly idle post-load gameplay, not combat.
- [x] XMA unknown-register log-suppression screen completed 2026-12-06: four-pair ABBA removes ~95% of post-HUD log volume but is neutral (mean frame −1.21% / command CPU +2.33% / worst window −0.90%); default remains true, no performance promotion.
- [x] `vulkan_max_frames_in_flight=2` rejected on CONTINUE 2026-12-06: mean frame +8.79%, command CPU +5.42%, worst window +19.45%; keep default 1. Corrected evidence shows a D3D9 ring/query thread, not a stale movie clock; next work must reduce the measured drawing/transfer GPU cost rather than add queueing.
- [x] Exact transfer render-pass reuse screened on CONTINUE 2026-12-06 (`android/patches/42-vulkan-transfer-render-pass-reuse.patch`): 8/8 valid runs and real activation, but mean frame +1.62%, command CPU +0.03%, worst window +0.85% paired medians. Correctness/images pass; no cadence or GPU-time win is claimed, so `gpu_transfer_reuse_render_pass=false` remains the default. See [VALIDATION.md](VALIDATION.md#2026-12-06-exact-transfer-render-pass-reuse-stays-default-off).
- [x] Transfer `LOAD_OP_DONT_CARE` + tight `renderArea` screened on `30c1f958` `MAIN MENU` 2026-12-07 (`gpu_transfer_load_dont_care`, patch `android/patches/43-vulkan-transfer-load-dont-care.patch`, `gpu_cronometro` pass/coverage counters, `5053 passed, 0 failed` in `tests/tier_a_tests.cpp`): `47.0 / 49.0` transfer passes/frame activated `LOAD_OP_DONT_CARE` + tight `renderArea`, clean `MAIN MENU`, 0 `FATAL`/`DEVICE_LOST`, but `transferencias` neutral (`12.4–14.8 ms` T vs `12.8–13.0 ms` C; total GPU `59.1–66.9 ms` T vs `61.3–62.1 ms` C). Default remains `false`.
- [x] Transfer guest-pass merging screened on `30c1f958` `MAIN MENU` 2026-12-07 (`gpu_transfer_merge_guest_pass`, patch `android/patches/44-vulkan-transfer-merge-guest-pass.patch`, `5071 passed, 0 failed` in `tests/tier_a_tests.cpp`): `borderlands_088.log` T1 vs `borderlands_089.log` C1 merged `37.0 / 49.0` transfer passes/frame (75.5%) into the upcoming guest render pass with clean `MAIN MENU` and 0 `FATAL`/`DEVICE_LOST`, but `transferencias` remained neutral (`12.8–13.1 ms` T vs `12.6–13.1 ms` C; total GPU `61.1–62.0 ms` T vs `59.5–62.4 ms` C), confirming the ~12.9 ms cost is transfer-shader memory bandwidth rather than TBDR pass setup/reload. Default remains `false`.
- [x] Phase 2.5 SpirvShader atomic translation snapshot complete 2026-12-07 (`android/patches/45-vulkan-spirv-translation-snapshot.patch`, `5790 passed, 0 failed`): `borderlands_090.log` `cache_on` PASS/clean with `sync=0` vs `borderlands_091.log` `cache_off` missing menu text (skipped Scaleform UI text draws); Phase 2.6 blocked, `async_shader_compilation` stays default `false`.
- [x] Atalho direct-to-texture `imageStore` (Candidate 3) rejected 2026-12-07 (`gpu_atalho_direct_texture=false` default, patch `android/patches/46-vulkan-atalho-direct-texture.patch`, `5828 passed, 0 failed`): `borderlands_094.log` T1 (`3.0 direct / 6.0 pool`) `desenho 26.9–27.7 ms`, total `58.6–59.6 ms` vs `borderlands_095.log` C1 `desenho 21.6 ms`, total `53.7 ms`; +5.3 ms `desenho` regression from Turnip UBWC disable when `VK_IMAGE_USAGE_STORAGE_BIT` is added to sampled 2D RT textures.
- [x] Adreno 16-pixel alignment inventory completed 2026-12-07: the `[rt-align]` creation probe confirmed 4 non-16-aligned 4× MSAA render targets on `MAIN MENU` (`360×1824`, `680×968`, `440×1496` depth `fmt=0`, and `200×3280` color `fmt=5`), checking off the first two inventory items in Section 12.1; padding/clamping remain open.
- [x] Save/load gate closed 2026-11-26: the load reaches the Claptrap's Place gameplay HUD
      (vision-verified `+90`, `LV 01`, `7/37`, minimap, objective). The earlier D3D9
      query-completion "hang" and unlocated spin function were a screen-classifier false positive;
      see VALIDATION.md.
- [ ] Query gate rejected (cadence/command-CPU regression).
- [x] Work-queue/runtime-lock path attributed: the every-wait `0x400088CC` kick, not the mutex, is the cost; no-kick is four-pair confirmed on gameplay-HUD (2026-11-27: −9.50% mean frame / −16.93% command CPU / −19.24% worst frame) and the default is now false (promoted 2026-11-27). A focused same-build menu A/B confirms the new default (app CPU −41.3% median, FPS +26.0%, mean frame −20.4%, command CPU −39.2%); the single-run cross-build comparison is superseded.
- [x] Promote the no-kick work-queue default on 2026-11-27: four-pair confirmation complete, Bink gate closed, new APK `2ea51dc1…` installed, and a 4/4 post-promotion confirmation passed. The focused same-build menu A/B confirms the promotion on MAIN MENU as well; the inverted-arm check is documented in VALIDATION.md.
- [x] Phase 0 baseline, device/patch provenance, performance/image verdict layer, no-fragment-stage inventory, and descriptor/upload counters captured.
- [ ] Any observed no-fragment color pipeline is fixed and validated before async compilation.
- [ ] Phase 1 scheduling/UI/audio/pacing changes validated or rejected with evidence.
- [ ] Persistent translated-SPIR-V cache implemented and validated.
- [x] Persistent driver pipeline cache implemented and validated (`android/patches/21-vulkan-pipeline-cache.patch`; 1,007 stored pipelines `11.33 s → 0.22 s`, title→menu `28.9 s → 17.0 s` on `30c1f958`).
- [ ] Bounded pipeline admission and non-blocking compilation validated.
- [ ] Pipeline creation and shader translation no longer block the GPU command thread.
- [ ] Async translation publishes a complete immutable snapshot with no partial-state readers.
- [x] Async compilation re-enabled and validated (2026-12-10, patch 69).
- [ ] Submit-before-wait validated on Turnip.
- [ ] Turnip empty-fragment and loop-watchdog decisions recorded.
- [ ] Shader translator changes validated with fresh caches and image comparisons.
- [ ] Descriptor/constant memoization measured and either adopted or rejected.
- [x] Register-localization screen rejected 2026-11-27 (call/ABI defect); Phase 5.4 interposition screen no-op 2026-11-27; Clang PGO profile path fixed and first PGO build null against a same-source-tree non-PGO control 2026-11-27 (not promoted); ThinLTO screen complete 2026-11-27 (0.53% smaller `.text`, null MENU CPU, gameplay-HUD pass, not promoted).
- [ ] Streaming eviction, compiler-thread scheduling, and thermal-hint decisions recorded.
- [ ] Conditional alignment work either completed or explicitly deferred.
- [ ] All results and rollback notes added to `docs/VALIDATION.md`.
- [x] Phase 9.5 render-scale launcher wiring shipped (steps 50/75/100, presets stay 100); menu screen 2026-12-10 on `30c1f958`: escala 75 (11.4 ms GPU, 58.4 fps) and 50 (9.7 ms, 61.6 fps) clean vs control 14.7 ms/49.95 fps — gameplay-HUD gate still open before any preset change.
- [x] Phase 9.3a layout-mismatch transfer skip screened 2026-12-10: activated (calls 9.0→1.0/f) but black menu scene — rejected, patch 67 stays default-off.

## 18. References

- [FF13 optimization summary](https://github.com/Lazaer-YZY/ff13-lr-recomp/blob/326557a60a6716e666887809e7a8adcb8a5633ff/README.md#154-what-was-optimised)
- [FF13 measured decisions](https://github.com/Lazaer-YZY/ff13-lr-recomp/blob/326557a60a6716e666887809e7a8adcb8a5633ff/DECISIONS.md)
- [FF13 SDK patch series](https://github.com/Lazaer-YZY/ff13-lr-recomp/tree/326557a60a6716e666887809e7a8adcb8a5633ff/patches/rexglue-sdk)
- [FF13 shader/pipeline design](https://github.com/Lazaer-YZY/ff13-lr-recomp/blob/326557a60a6716e666887809e7a8adcb8a5633ff/docs/shader-pipeline.md)
- [BioShock status and optimization summary](https://github.com/EddyGameDev/bioshock1-native-recomp/blob/d1fc99efeb04fe3c4498e1514c6dd3bbc3111985/docs/10-STATUS.md#L3-L35)
- [BioShock v0.0.7.6 performance release](https://github.com/EddyGameDev/bioshock1-native-recomp/releases/tag/v0.0.7.6-experimental)
- [BioShock work log](https://github.com/EddyGameDev/bioshock1-native-recomp/blob/d1fc99efeb04fe3c4498e1514c6dd3bbc3111985/docs/19-WORKLOG.md)
- [BioShock audio failure analysis](https://github.com/EddyGameDev/bioshock1-native-recomp/blob/d1fc99efeb04fe3c4498e1514c6dd3bbc3111985/docs/20-KNOWN-ISSUES.md#L64-L126)
- [BioShock resource eviction/retirement](https://github.com/EddyGameDev/bioshock1-native-recomp/blob/d1fc99efeb04fe3c4498e1514c6dd3bbc3111985/renderer/src/gles3/gles3_resources.cpp#L1091-L1189)
- [HellsGate native renderer design](https://github.com/florinp93/hells-gate-recomp/blob/3ce28ec04511756795402a363da8d9779889733f/docs/NATIVE_RENDERER_DESIGN.md)
- [HellsGate persistent SPIR-V cache patch](https://github.com/florinp93/hells-gate-recomp/blob/3ce28ec04511756795402a363da8d9779889733f/patches/sdk/rexglue-sdk-v0.10.0.patch#L3498-L3816)
- [HellsGate PSO cache and precompile scheduling](https://github.com/florinp93/hells-gate-recomp/blob/3ce28ec04511756795402a363da8d9779889733f/src/renderer/renderer.cpp#L1282-L1394)
- [HellsGate pipeline-storage dedupe tool](https://github.com/florinp93/hells-gate-recomp/blob/3ce28ec04511756795402a363da8d9779889733f/tools/pipeline_storage_merge.py)
- [Liberty Android porting write-up](https://github.com/vaduur/LibertyRecompAndroid/blob/f4f6d8ae904d6d781671759d3d83c983768127d6/docs/android/PORTING.md)
- [Liberty Android settings and audio/driver guidance](https://github.com/vaduur/LibertyRecompAndroid/blob/f4f6d8ae904d6d781671759d3d83c983768127d6/docs/android/ADVANCED.md)
- [Liberty bounded pipeline compiler](https://github.com/vaduur/LibertyRecompAndroid/blob/f4f6d8ae904d6d781671759d3d83c983768127d6/glue/rexglue-sdk-main/src/graphics/gta4_native/native_pipeline_compiler.h)
- [Liberty descriptor tuple lifetime cache](https://github.com/vaduur/LibertyRecompAndroid/blob/f4f6d8ae904d6d781671759d3d83c983768127d6/glue/rexglue-sdk-main/src/graphics/gta4_native/native_descriptor_tuple_cache.h)
- [Liberty command recycling pool](https://github.com/vaduur/LibertyRecompAndroid/blob/f4f6d8ae904d6d781671759d3d83c983768127d6/glue/rexglue-sdk-main/src/graphics/gta4_native/native_owned_commands.h)
- [Liberty constant upload tracker](https://github.com/vaduur/LibertyRecompAndroid/blob/f4f6d8ae904d6d781671759d3d83c983768127d6/glue/rexglue-sdk-main/src/graphics/gta4_native/native_constant_upload.h)
- [Liberty SPIR-V loop watchdog](https://github.com/vaduur/LibertyRecompAndroid/blob/f4f6d8ae904d6d781671759d3d83c983768127d6/glue/rexglue-sdk-main/src/graphics/gta4_native/native_spirv_loop_watchdog.h)
- [Liberty Choreographer vblank source](https://github.com/vaduur/LibertyRecompAndroid/blob/f4f6d8ae904d6d781671759d3d83c983768127d6/glue/rexglue-sdk-main/src/graphics/graphics_system.cpp#L166-L244)
- [Liberty Android performance hints and thermal guard](https://github.com/vaduur/LibertyRecompAndroid/blob/f4f6d8ae904d6d781671759d3d83c983768127d6/glue/rexglue-sdk-main/gta4-recomp/src/android/android_power.cpp)
- [Liberty pipeline-cache identity and validation](https://github.com/vaduur/LibertyRecompAndroid/blob/f4f6d8ae904d6d781671759d3d83c983768127d6/glue/rexglue-sdk-main/include/rex/graphics/gta4_native/pipeline_cache_file.h)
- [GTA V Android status and measured A/B decisions](https://github.com/andrewnakas/gtav-recomp/blob/2a76184f563e4b604a88bea8eeed1334e77f3220/docs/ANDROID_STATUS.md)
- [GTA V arm64/Android performance notes](https://github.com/andrewnakas/gtav-recomp/blob/2a76184f563e4b604a88bea8eeed1334e77f3220/docs/ARM64_NOTES_FOR_ANDROID.md)
- [GTA V descriptor memo and constant-upload implementation](https://github.com/andrewnakas/gtav-recomp/blob/2a76184f563e4b604a88bea8eeed1334e77f3220/gtav/src/native/backend.cpp#L3746-L3793)
- [GTA V fence-timeout driver workaround](https://github.com/andrewnakas/gtav-recomp/blob/2a76184f563e4b604a88bea8eeed1334e77f3220/plume-gtav.patch#L788-L806)
- [GTA V Windows/CPU performance and build decisions](https://github.com/andrewnakas/gtav-recomp/blob/2a76184f563e4b604a88bea8eeed1334e77f3220/docs/WINDOWS_PERF_2026-10-29.md)
- [Vulkan pipeline-cache threading and synchronization rules](https://docs.vulkan.org/refpages/latest/refpages/source/vkCreatePipelineCache.html)
