# Android Borderlands 2 Performance Improvement Plan

- **Status:** Proposed; no performance code changes have been applied by this plan.
- **Date:** 2026-11-24
- **Target:** Android arm64 Borderlands 2 on the local ReXGlue 0.10.0 Android fork.
- **Primary device:** `30c1f958` (`M2102K1AC` / `mars`, Adreno 660, Mesa Turnip `git-b00479181d`).

## 1. Goal

Reduce the costs that are still visible in the current port:

1. Warm-boot pipeline preload.
2. First-use shader and pipeline stalls.
3. Turnip/KGSL submission and fence serialization.
4. GPU command-thread and generated-game CPU overhead.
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
| Pipeline preload | 919 stored pipelines take 14.5–15.3 s with six workers; see [VALIDATION.md](VALIDATION.md#2026-11-24-codegen-hardening-and-pipeline-thread-abba) | Warm boot is expensive. |
| Driver pipeline cache | Guest pipelines call `vkCreateGraphicsPipelines(..., VK_NULL_HANDLE, ...)` at `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:3601` | Every launch rebuilds driver pipeline state. |
| Stored shader translation | Serial loop at `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:632` | Startup translation does not use available CPU workers. |
| Async compilation | Disabled in `android/config/m11_presenta_rb.toml:7` | Avoids current placeholder behavior, but does not solve first-use stalls. |
| Pipeline misses | Synchronous placeholder creation at `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:1199` and `:1251` | GPU command thread can block on pipeline creation. |
| Submission end | Queue drain and worker wait at `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:829` | Compile bursts stall the command thread. |
| Shader translation | New shaders translate synchronously in `IssueDraw` at `tools/rexglue-sdk-android/src/graphics/vulkan/command_processor.cpp:4630` | First-use shader bursts stall frames. |
| Fence polling | Zero-timeout `vkWaitForFences` at `tools/rexglue-sdk-android/src/graphics/vulkan/command_processor.cpp:6233` | Same Turnip/KGSL serialization pattern measured in FF13. |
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

### Standard commands

```sh
# Offline checks before touching the SDK.
bash tools/run_src_tests.sh
python3 -B tools/ab_test.py --self-test
python3 -B tools/run_log.py --self-test
python3 -B tools/verify_run.sh --self-test

# Regenerate only when manifest/codegen inputs changed.
android/codegen_goty.sh

# Build and install the exact APK under test.
ANDROID_HOME=/opt/android-sdk \
ANDROID_NDK_HOME=/opt/android-sdk/ndk/29.0.14206865 \
  JOBS=16 android/build_apk.sh install

# Verify packaged GPU library identity before interpreting a run.
unzip -p build/android/borderlands.apk lib/arm64-v8a/librexgpu-xenos.so | sha256sum
```

Use fresh output directories for every device campaign. `android/run_test.sh` force-stops the app and clears logcat; never invoke it mid-session.

## 5. Phase 0 — Baseline and instrumentation

### Tasks

- [ ] Record the current APK SHA-256, packaged GPU/runtime library hashes, SDK HEAD/dirty state, NDK version, Turnip driver identity, and effective `borderlands.toml`.
- [ ] Run two cold boots with the current APK and record:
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
- [ ] Record guest-vblank cadence, presented-frame cadence, and input-to-present latency at a fixed menu pose and gameplay-HUD pose.
- [ ] Inventory graphics pipelines that have color attachments but no fragment-shader module. Record whether BL2 emits this state and whether Turnip clears/writes those targets deterministically.
- [ ] Capture the effective Turnip/Mesa environment (`TU_DEBUG`, `MESA_SHADER_CACHE_*`) and add a pre-driver `driver.env`/`env.txt` capture path if the app cannot currently report it.
- [ ] Capture a fixed menu pose and a fixed gameplay-HUD pose for later image comparison.
- [ ] Confirm `tools/ab_test.py`, `tools/run_log.py`, and `tools/verify_run.sh` self-tests pass.
- [ ] Create a rollback copy of the current SDK and APK under `/tmp/opencode/`.

### Exit criteria

A repeatable baseline exists, with hashes and config identity recorded. The no-fragment-stage inventory and descriptor/upload counters are available before CPU-recording or shader-safety work. No optimization phase starts before this baseline is captured.

## 6. Phase 1 — Low-risk scheduling, UI, and audio wins

### 1.1 Disable zero-timeout fence polling — FF13 0085

- [ ] Port `vulkan_fence_poll` with default `false`.
- [ ] Keep completion detection in blocking frame-in-flight and explicit waits.
- [ ] A/B against the baseline with the same save, camera, driver, and draw count.

Target: `tools/rexglue-sdk-android/src/graphics/vulkan/command_processor.cpp:6187`.

Upstream reference: FF13 measured 42.1 → 33.3 ms/frame in a heavy Turnip scene after disabling zero-timeout polling.

### 1.2 Untimed GPU command-thread wait — FF13 0065

- [ ] Signal `write_ptr_index_event_` from `CallInThread` on all platforms.
- [ ] Add `gpu_command_wait_untimed=true` and `gpu_command_wait_spin_count=0`.
- [ ] Verify write-pointer updates, shutdown, and queued callbacks all wake the worker.

Targets:

- `tools/rexglue-sdk-android/src/graphics/command_processor.cpp:261`
- `tools/rexglue-sdk-android/src/graphics/command_processor.cpp:308`

Expected result: lower command-thread CPU and wakeup count; no material frame-time regression.

### 1.3 Idle-dialog repaint suppression — FF13 0035

- [ ] Add `ImGuiDialog::WantsContinuousPaint()`.
- [ ] Override it for the achievement toast so it requests continuous paint only while visible.
- [ ] Keep guest-presented frames as the normal repaint trigger.

Target: `tools/rexglue-sdk-android/src/ui/imgui_drawer.cpp:642`.

BL2 already contains the SDL poll-sentinel and presenter-format fixes; do not reapply FF13 0036 or 0038.

### 1.4 FIFO present A/B

- [ ] Run an A/B with `vulkan_allow_present_mode_immediate=false`, `vulkan_allow_present_mode_mailbox=false`, and `vulkan_allow_present_mode_fifo_relaxed=false` to force FIFO.
- [ ] Compare UI-thread CPU, frame cadence, latency, and thermals.
- [ ] Keep the current default if FIFO increases judder or input latency.

Target: `tools/rexglue-sdk-android/src/ui/vulkan/vulkan_presenter.cpp:267`.

### 1.5 Audio fill-stall watchdog — BioShock idea

- [ ] Track the last real SDL fill callback using the existing timing state at `tools/rexglue-sdk-android/src/audio/sdl/sdl_audio_driver.cpp:436`.
- [ ] If fills stop for roughly 100 ms, pace/refund credits so guest audio waits cannot deadlock.
- [ ] If the stall persists, schedule a non-blocking reopen on a detached thread.
- [ ] Never synchronously close a wedged audio stream from the mixer thread.
- [ ] Add bounded diagnostics: last-fill age, stall count, reopen count, and credit refunds.

Do not copy BioShock's AAudio LOW_LATENCY switch. BL2 deliberately disables it and uses a larger SDL buffer because of measured Android callback gaps at `sdl_audio_driver.cpp:186`.

### 1.6 Display-driven guest vblank — Liberty idea

- [ ] Add an init-only `vsync_display_source` CVAR, default `false`.
- [ ] On Android, drive guest vblanks from `AChoreographer` when available; call both `MarkVblank()` and the local `NotifyVblank()` path.
- [ ] Preserve the existing adaptive-vsync wait and timer fallback for devices without a usable looper/choreographer.
- [ ] A/B at a fixed menu pose and gameplay-HUD pose; measure vblank cadence, presented cadence, p99 frame time, and input latency.

Target: `tools/rexglue-sdk-android/src/graphics/graphics_system.cpp:157`.

Liberty uses Choreographer to avoid phase drift between a free-running guest timer and the panel. BL2 already has a custom adaptive-vsync grid, so this is an optional source change, not a replacement for the existing wait logic.

### 1.7 Android game category and driver environment

- [ ] Add `android:appCategory="game"` to the application manifest.
- [ ] Read an app-private `driver.env`/`env.txt` before loading Vulkan and log the effective non-secret driver variables.
- [ ] Record `TU_DEBUG` and Mesa shader-cache settings in every device run.
- [ ] Only after the baseline, A/B `TU_DEBUG=sysmem` against the current Turnip environment with the same driver, APK, scene, and matched cache state.

Targets: `android/app/src/main/AndroidManifest.xml:10`, `android/app/src/main/java/com/borderlands/recomp/BorderlandsActivity.java:74`.

GTA V kept `appCategory=game`; Liberty uses pre-driver environment files and measured `TU_DEBUG=sysmem` as faster for its pass-heavy renderer. That result is not automatically transferable to BL2's EDRAM path, so keep the current environment unless a local ABBA wins.

### 1.8 Audio buffering A/B — HellsGate and Liberty corroboration

- [ ] Compare Android `audio_maxqframes=12`, `24`, and `32` with the existing SDL pump reserve and watchdog unchanged.
- [ ] Record end-to-end audio delay, callback gaps, underruns, and guest load completion.
- [ ] Keep the smallest buffer that survives repeated gameplay-HUD and Bink runs without crackle or credit starvation.

BL2 currently defaults to 12 queued frames plus a 32-frame SDL pump reserve. HellsGate and Liberty both use 32 queued frames on Android, but their device/audio stacks differ; treat this as a measurement, not a default change.

### 1.9 Fence-wait robustness audit — GTA V and Liberty lesson

- [ ] Audit `UINT64_MAX` fence waits in the command processor, submission tracker, and presenter.
- [ ] Add bounded wait slices or watchdog diagnostics only where a broken driver can return early or hang indefinitely.
- [ ] Never treat `VK_TIMEOUT` as completion; preserve ordered fence reclamation and device-loss handling.
- [ ] Verify shutdown, surface loss, and dropped-submission paths still release all referenced objects.

Targets: `tools/rexglue-sdk-android/src/graphics/vulkan/command_processor.cpp:6217`, `tools/rexglue-sdk-android/src/ui/vulkan/vulkan_submission_tracker.cpp:122`, `tools/rexglue-sdk-android/src/ui/vulkan/vulkan_presenter.cpp:2705`.

GTA V found an Adreno/Plume path where `vkWaitForFences(UINT64_MAX)` returned `VK_TIMEOUT` early; treating that as success reused in-flight command buffers. Liberty also bounds never-signalled fences. BL2 must not copy a timeout value blindly, but it should make completion semantics explicit.

### Phase 1 acceptance

- No new `FATAL`, `MISSING_FUNC`, `VK_ERROR_DEVICE_LOST`, audio hang, or input regression.
- Command-thread CPU decreases or remains neutral.
- UI CPU decreases or remains neutral.
- Choreographer pacing causes no title, menu, Bink, or guest-timer desynchronization.
- Fence-wait changes never reclaim an incomplete submission.
- Any frame-time improvement survives at least two ABBA pairs.

## 7. Phase 2 — Persistent caches and non-blocking compilation

This is the highest-value phase. Implement the caches before enabling broad async compilation so cold-cache behavior remains measurable.

### 2.1 Persistent translated-SPIR-V cache — HellsGate pattern

- [ ] Add a `.vkspv` cache keyed by ucode hash plus shader modification.
- [ ] Store SPIR-V, validity, texture/sampler bindings, and used-texture mask; restore them before translation.
- [ ] Fingerprint translator/modification version, device features, MSAA support, EDRAM path, render scale, and every translator-affecting CVAR.
- [ ] Bound record sizes and counts, validate payload lengths, and truncate only the corrupt tail.
- [ ] Serialize writes through the existing `Vulkan Storage writer` thread; do not add synchronous cache I/O to the GPU thread.
- [ ] Add cache hit/miss, load-time, and saved-byte counters.

Target: `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:449`.

BL2 currently persists guest ucode (`.xsh`) and pipeline descriptions (`.vk.xpso`) but retranslates required modifications on every launch. HellsGate's `.vkspv` layer removes that repeated work.

### 2.2 Device-wide `VkPipelineCache` — FF13 0041 plus Liberty/GTA V validation

- [ ] Add a device-owned `VkPipelineCache` without `VK_PIPELINE_CACHE_CREATE_EXTERNALLY_SYNCHRONIZED_BIT`; Vulkan internally synchronizes cache use across pipeline-creation threads.
- [ ] Pass it to every graphics/compute pipeline creation site: guest pipelines, render targets, texture loads, presenter, and built-in resolve/transfer pipelines.
- [ ] Include renderer ABI, API version, vendor/device IDs, driver version, and `pipelineCacheUUID` in the cache identity and filename.
- [ ] Validate `VkPipelineCacheHeaderVersionOne` before loading; reject and restart empty on mismatch or driver rejection.
- [ ] Cap untrusted cache-file size before reading.
- [ ] Save only after a generation change, through the storage/background path, using temporary file plus rename.
- [ ] Keep the existing Bionic storage rewind at `pipeline_cache.cpp:488`; do not duplicate it.

Liberty's identity and size validation plus GTA V's background atomic save make cache corruption and driver changes recoverable. HellsGate likewise retries PSO-cache creation with empty data after a driver/GPU mismatch.

### 2.3 Early merge and parallel stored translation — FF13 0069 / HellsGate

- [ ] Merge the driver cache before built-in pipelines are created.
- [ ] Load cached SPIR-V first; translate only misses.
- [ ] Translate stored shader modifications on worker threads, one shader with all its modifications per work item.
- [ ] Use one translator per worker or protect shared binding maps with a mutex.
- [ ] Add setup-stage timing logs for cache load, translation, shader-module creation, and pipeline creation.

Target: `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:449`.

### 2.4 Never compile on the GPU thread — FF13 0071 plus Liberty admission control

- [ ] Add `vulkan_pipeline_compile_never_blocks=true`.
- [ ] Bound queued plus unconsumed completed jobs; promote first-use work ahead of speculative preload.
- [ ] If full, reject or drop only unstarted speculative work; never evict an active or published result.
- [ ] Queue missing pipelines to creation workers without compiling a placeholder.
- [ ] Skip pending draws and hold incomplete frames.
- [ ] Remove the end-of-submission queue drain and worker wait.
- [ ] Publish completed handles on the owner thread and clear pending state when background creation fails.
- [ ] Add bounded counters for queued, active, completed, synchronous, translated, skipped, and held work.

Targets:

- `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:829`
- `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:1199`
- `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:3724`

Liberty's `NativePipelineCompiler` is the reference for bounded admission, demanded-job promotion, exact deduplication, and owner-thread publication. Port the policy, not its renderer-specific result type.

### 2.5 Async shader translation — FF13 0079

- [ ] Keep ucode analysis on the GPU command thread.
- [ ] Translate SPIR-V and compute pipeline layouts on creation threads.
- [ ] Make translated/valid flags atomic and publish `translated` last.
- [ ] Skip a draw if its shader was untranslated when textures were requested but its pipeline published in between.
- [ ] Ensure failed translation cannot leave a pipeline pending forever.

Target: `tools/rexglue-sdk-android/src/graphics/vulkan/command_processor.cpp:4623`.

### 2.6 Re-enable async compilation only after 2.1–2.5 pass

- [ ] Set `async_shader_compilation=true`.
- [ ] Set `vulkan_async_skip_incomplete_frames=true`.
- [ ] Run cache-off and cache-on cold boots.
- [ ] Verify no missing draws, black frames, or permanent pending entries.

### 2.7 Cache durability, compaction, and safe-start recovery

- [ ] Deduplicate/compact `.xsh`, `.vkspv`, and `.vk.xpso` during startup or maintenance, preserving the last valid record.
- [ ] Write a startup-complete marker only after a verified guest milestone; quarantine the driver cache on the next launch if the previous process died before it.
- [ ] Keep the prior known-good cache as `.old` until the new cache has survived a successful run.
- [ ] Do not reduce pipeline-thread count automatically unless a local A/B shows a reliability benefit; BL2's one-thread ABBA was about 3.2x slower and did not prove one.

HellsGate uses a startup marker and cache quarantine for failed starts, and its `pipeline_storage_merge.py` shows the dedupe model. BL2's existing pipeline-pressure and thread-placement results remain the authority for local scheduling defaults.

### Phase 2 acceptance

- Zero synchronous pipeline creations after warm-up.
- Zero shader translations on the GPU command thread after warm-up.
- Warm stored-pipeline preload drops materially from 14.5–15.3 s.
- A fully warm launch performs no guest-shader translation, and every pipeline creation for the captured menu/HUD set is a driver-cache hit.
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

## 9. Phase 4 — Shader translator optimizations

All translator changes require fresh caches and image comparison.

### 4.1 Structured forward-jump control flow — FF13 0102

- [ ] Detect shaders whose jumps are all forward, with no calls/returns and only empty loops.
- [ ] Replace the program-counter switch with guarded structured flow for that subset.
- [ ] Add `spirv_structured_forward_jumps` as an init-only CVAR.
- [ ] Invalidate stored pipeline descriptions or bump the relevant version.

Target: `tools/rexglue-sdk-android/src/graphics/pipeline/shader/spirv_translator.cpp:637`.

Upstream reference: −22% GPU time in the measured FF13 plaza scene.

### 4.2 Texture signedness by selects — FF13 0086

- [ ] Replace per-component texture-sign `OpSwitch` with selects.
- [ ] Run PWL gamma conversion inside one uniform non-flattened branch.
- [ ] Add `spirv_texture_sign_branch` as an init-only CVAR.
- [ ] Compare color-critical scenes and Bink frames.

Target: `tools/rexglue-sdk-android/src/graphics/pipeline/shader/spirv_translator_fetch.cpp:1954`.

Upstream reference: −12.6% GPU work in the measured FF13 scene.

### 4.3 Implicit-LOD sampling — FF13 0048

- [ ] Use implicit derivatives with fetch LOD as bias for eligible pixel-shader 1D/2D/cube fetches.
- [ ] Keep explicit gradients for 3D/stacked textures and register-gradient fetches.
- [ ] Add `vulkan_texture_fetch_implicit_lod` as an init-only CVAR.

Target: `tools/rexglue-sdk-android/src/graphics/pipeline/shader/spirv_translator_fetch.cpp:1469`.

### 4.4 One shared-memory texel-buffer view — FF13 0092

- [ ] Query `maxTexelBufferElements`.
- [ ] Use one `R32_UINT` view when it covers guest memory and storage buffers require multiple bindings.
- [ ] Keep memexport writes on storage buffers.
- [ ] Add `vulkan_shared_memory_texel_buffer` as an init-only CVAR.
- [ ] Include the switch in cache/precompile identity.

Target: `tools/rexglue-sdk-android/src/graphics/pipeline/shader/spirv_translator.cpp:4056`.

### 4.5 Optional Xenos multiply relaxation — FF13 0053 + 0100

- [ ] Add `vulkan_shader_xenos_multiply` and `_vertex` switches.
- [ ] Cover vector mul/mad as well as scalar/dot paths.
- [ ] Clamp special-function infinities when relaxation is enabled.
- [ ] Keep exact Xbox math as the default until broad image validation passes.

### 4.6 Turnip shader hardening — Liberty lesson

- [ ] If Phase 0 finds color-attachment pipelines with no fragment stage, add a minimal empty fragment module for that case on Turnip.
- [ ] Keep it separate from the async placeholder and magenta diagnostic shaders; it must not discard, write depth, or alter color output.
- [ ] Add an init-only `vulkan_empty_fragment_for_no_ps` CVAR and include it in pipeline/cache identity.
- [ ] Add an optional post-translation SPIR-V loop watchdog for structured loops in void functions, default `false` until validated; skip self-continue single-block loops.
- [ ] Choose the iteration budget from observed BL2 loop counts; Liberty uses 16384 as a reference, not a universal value.
- [ ] Run the watchdog before shader-module creation and before `.vkspv` publication; preserve Phi predecessors and structured-control invariants.
- [ ] Validate every rewritten module with SPIR-V tools and compare frame hashes/images against the unwatched shader.
- [ ] Do not copy Liberty's skipped light-volume shader; fix or bound the shader path instead of removing BL2 content.

Targets: `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:3219`, `tools/rexglue-sdk-android/src/graphics/vulkan/pipeline_cache.cpp:1333`.

Liberty traced HDR garbage to a Turnip pipeline with no fragment shader and added an empty fragment stage. It also bounds recompiled shader loops so a stale constant or NaN predicate cannot reset the GPU. These are correctness gates for later async/shader work, not expected frame-time wins. BL2 already has an early-fragment-tests hint at `pipeline_cache.cpp:1085`; do not duplicate it.

### Phase 4 acceptance

- No SPIR-V validation errors or pipeline creation failures.
- Menu, gameplay, shadows, post-processing, and Bink screenshots match the control at identical poses.
- No NaN/Inf flashes, black frames, color shifts, missing geometry, or new GPU hangs.
- No-fragment-stage targets remain deterministic on Turnip.
- Watchdog instrumentation proves legitimate BL2 loops stay far below the budget.
- Gains survive fresh-cache repeat runs.

## 10. Phase 5 — Generated-code and build optimizations

### 5.1 Local non-volatile registers

- [ ] Add `non_volatile_as_local = true` under `[entrypoint]` in `borderlands_goty_manifest.toml`.
- [ ] Keep `non_argument_as_local=false`.
- [ ] Scan forced function entries for tail-branch fragments before codegen.
- [ ] Regenerate through `android/codegen_goty.sh`; never edit generated output.
- [ ] Validate startup, movie teardown, save/load, and gameplay.

The local generator already supports the flag at `tools/rexglue-sdk-android/src/codegen/config.cpp:115`.

Upstream reference: FF13 measured about −9% game-code time. It found `non_argument_as_local` caused startup deadlocks; do not enable it here without separate evidence.

### 5.2 Clang PGO

- [ ] Add an opt-in CMake mode for instrumented builds.
- [ ] Write profile data periodically from a background thread so force-stop does not lose it.
- [ ] Collect a profile covering menu, gameplay, battles/movement where available, Bink, and save/load.
- [ ] Merge with the NDK `llvm-profdata`.
- [ ] Rebuild with `-fprofile-instr-use`.
- [ ] Recollect after material codegen changes.

Upstream reference: FF13 measured another −6–10% after register localization.

### 5.3 ARM target tuning

- [ ] Evaluate `armv8.2-a+lse+rcpc+dotprod+fp16` as an opt-in build variant.
- [ ] Do not hardcode `-mtune=cortex-a715`; BL2's target device is not FF13's Thor.
- [ ] A/B boot, generated-code CPU time, and device compatibility.

Current baseline is only `-march=armv8.2-a` at `android/app/src/main/cpp/CMakeLists.txt:38`.

### 5.4 Semantic interposition and ThinLTO A/B

- [ ] A/B `-fno-semantic-interposition` on the recompiled game and `main` targets; BL2 already links with `-Bsymbolic-functions`.
- [ ] Verify every `REX_HOOK_RAW`/dynamic ordinal override and exported SDL entry point still resolves correctly.
- [ ] Evaluate ThinLTO only after PGO is stable; keep the large O0 registry objects out of the LTO unit if link memory/time becomes excessive.
- [ ] Record generated-code CPU time, cold boot, APK size, link memory, and hook-coverage checks for each variant.

GTA V measured about 10% less PLT overhead after `-Bsymbolic-functions` plus `-fno-semantic-interposition`; Liberty uses ThinLTO for `libmain`. BL2 already has the symbolic linker flag, native TLS, and a split O0 registry build, so only the incremental flags should be tested.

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

- [ ] Add a bounded descriptor-tuple memo keyed by descriptor-set layout, active image/sampler handles, and resource generation.
- [ ] Retire memo entries immediately from lookup, but recycle their descriptor sets only after the referencing submission completes; never rewrite a pending set.
- [ ] Invalidate tuples on texture load, eviction, resolve-output replacement, sampler change, and frame/slot reset.
- [ ] Extend partial uploads from float constants to the bool/loop and fetch-constant ranges the active shaders actually read; coalesce adjacent dirty ranges.
- [ ] Measure descriptor writes, uniform-upload bytes, and command-thread CPU before and after each change.

Target: `tools/rexglue-sdk-android/src/graphics/vulkan/command_processor.cpp:7838`.

BL2 already uploads only used float constants. The remaining TODO is to reuse texture/sampler bindings when unchanged. GTA V's per-slot fetch memo reports roughly 25k hits/frame in its scene; Liberty's descriptor tuple cache adds the submission-lifetime rules needed to make that safe.

### 6.4 Allocation, draw merging, and vertex-order research

- [ ] Profile per-draw allocations and destruction first; introduce stable command/descriptor slots only if they are a measured hotspot.
- [ ] Recycle slots after fence completion and in bounded batches; preserve destructor order and mixed-pool ownership.
- [ ] Study draw merging only for provably side-effect-free subsets. BL2 already merges compatible transfer invocations; do not bypass memexport, queries, or EDRAM dependencies.
- [ ] Prototype background triangle reordering only for stable opaque triangle-list draws with no primitive restart, memexport, or query side effects.
- [ ] Keep original index order until the reordered copy is ready; cap the pending queue and fall back cleanly on failure.

Liberty's command pool, state coalescing, draw merging, and background vertex-cache optimizer are useful designs, but they belong to a different renderer. Port only a measured, narrowly safe subset.

### 6.5 Android performance hints and thermal guard — conditional

- [ ] Prototype runtime-loaded `APerformanceHint` sessions for the busiest critical-path threads, default off.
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

- [ ] First inventory actual host render-target extents, especially MSAA targets.
- [ ] Confirm whether any hot target has a non-16-aligned width or height.
- [ ] Only then test padding host allocations to 16-pixel multiples.
- [ ] Clamp viewport, resolve, and copy bounds to guest-visible dimensions.
- [ ] Do not alter guest pitch or EDRAM ownership.

Normal 1x BL2 targets are already tile-aligned. MSAA heights can be 40 pixels at `tools/rexglue-sdk-android/src/graphics/pipeline/render_target/cache.cpp:819`.

BioShock measured 22 → 46 FPS after aligning a 540p Adreno 710 target, but that result is not automatically transferable.

### 12.2 FP16 and VRS research only

- [ ] Do not implement in the first performance pass.
- [ ] Revisit only if Phase 4 leaves the port GPU-bound and profiling identifies fragment ALU as the limiter.
- [ ] Treat BioShock's custom GLSL FP16/VRS work as a design reference, not portable code.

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
| Fence polling off | Frame-time p50/p99, GPU busy time, command-thread off-CPU | No resolve/presentation artifacts |
| Untimed command wait | Command-thread CPU, wakeups | No lost wakeup or shutdown hang |
| UI idle/FIFO | UI-thread CPU, cadence, thermals | No input latency or menu flicker |
| Choreographer vblank | Vblank/present cadence, p99, input latency | No timer, menu, Bink, or movie desynchronization |
| Audio watchdog/buffering | Callback gaps, underruns, delay, load completion | No audio stretching, starvation, or dropout |
| Fence-wait hardening | Long-wait count, timeout/device-loss recovery | No incomplete submission reclaimed |
| Persistent SPIR-V cache | Translation count/time, cache bytes | Fingerprint rejection, identical shader output |
| Driver pipeline cache | Warm preload, cache hit/merge time | Identity mismatch rejection, no stale pipelines |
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

Use `tools/ab_test.py` for one-CVAR experiments. For multi-patch phases, compare the complete stack to the restored baseline and keep intermediate APKs for bisection.

## 16. Cache and rollback rules

- Back up the SDK before every phase.
- Keep the previous known-good APK and packaged library hashes.
- Treat `.xsh`, `.vkspv`, and `.vk.xpso`/driver cache as separate versioned artifacts; a translator or pipeline-layout change must invalidate every dependent layer.
- For translator or pipeline-description changes, use fresh caches or bump the relevant version.
- Never compare a fresh-cache treatment against a stale-cache control.
- Quarantine suspect cache files after a failed startup, but retain the last known-good set for rollback.
- Restore the actual pre-run device TOML and driver environment after every campaign.
- Stop after three failed fix attempts for the same defect and reassess rather than accumulating speculative changes.
- Record results in [VALIDATION.md](VALIDATION.md); leave commit/push decisions to the maintainer.

## 17. Completion checklist

- [ ] Phase 0 baseline, no-fragment-stage inventory, and descriptor/upload counters captured.
- [ ] Phase 1 scheduling/UI/audio/pacing changes validated or rejected with evidence.
- [ ] Persistent translated-SPIR-V cache implemented and validated.
- [ ] Persistent driver pipeline cache implemented and validated.
- [ ] Bounded pipeline admission and non-blocking compilation validated.
- [ ] Pipeline creation and shader translation no longer block the GPU command thread.
- [ ] Async compilation re-enabled and validated.
- [ ] Submit-before-wait validated on Turnip.
- [ ] Turnip empty-fragment and loop-watchdog decisions recorded.
- [ ] Shader translator changes validated with fresh caches and image comparisons.
- [ ] Descriptor/constant memoization measured and either adopted or rejected.
- [ ] Register-localization, build/link flags, and PGO decisions recorded.
- [ ] Streaming eviction, compiler-thread scheduling, and thermal-hint decisions recorded.
- [ ] Conditional alignment work either completed or explicitly deferred.
- [ ] All results and rollback notes added to `docs/VALIDATION.md`.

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
