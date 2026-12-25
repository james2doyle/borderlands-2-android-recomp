# Android SDK patches

These patches apply to the pinned ReXGlue 0.10.0 Android tree fetched by
`android/fetch_sdk.sh` (`Gabrick75/fh2-recompiled`, commit
`6f88eeca7782fe8d894462e4f40156485fc9c350`). `fetch_sdk.sh` replaces
`tools/rexglue-sdk-android`, so reapply them after every fetch. The numeric
prefix is the application order; use `--fuzz=0` so context drift fails loudly.

## Runtime hardening (01-04)

```sh
sdk=${REXSDK_DIR:-tools/rexglue-sdk-android}
for p in android/patches/0[1-4]-*.patch; do
  patch --dry-run --forward --fuzz=0 -d "$sdk" -p1 < "$p"
  patch --forward --fuzz=0 -d "$sdk" -p1 < "$p"
done
```

- `01-rexglue-android-thread-name.patch` — skip the host-side guest-thread
  rename on Android. The `std::string` temporary in `PosixThread::SetName`
  corrupted a Scudo heap chunk shortly after first present in the BioShock 1
  port.
- `02-rexglue-android-profile-settings.patch` — persist
  INT32/INT64/FLOAT/DOUBLE profile settings (constructors plus scalar
  serialization), and make profile saves fail soft on an unwritable content
  directory or a null host file.
- `03-rexglue-android-save-rename.patch` — in
  `NtSetInformationFile(XFileRenameInformation)`, strip a leading `\??\` and
  resolve `ObDosDevices` (`0xFFFFFFFD`) relative targets against the source
  file's directory. This is the `Save.tmp` -> `DLContentInfo.pkg` commit path.
- `04-rexglue-android-critical-section-warn.patch` — report contended
  `RtlEnterCriticalSection` and cross-thread / zero-count
  `RtlLeaveCriticalSection` instead of aborting the guest.

All four were built, installed, and reached `MAIN MENU` via
`tools/reach_menu.sh` on device `30c1f958` (2026-11-20). The game was
force-stopped after each validation. Save/profile behavior itself is not yet
exercised because the current overlay only exposes A/START navigation.

## Driver and render diagnostics (05-06)

- `05-turnip-native-bc1-rebind.patch` — Turnip BC1 upload rebind workaround.
  Apply only to a compatible pre-workaround SDK; see `android/README.md`.
- `06-present-rb-swap-turnip.patch` — diagnostic swap-shader R/B compensation
  toggle for the M53 blue-hue triage; not part of the runtime hardening set.

Apply each explicitly when the target tree/driver needs it:

```sh
for p in android/patches/0[5-6]-*.patch; do
  patch --dry-run --forward --fuzz=0 -d "$sdk" -p1 < "$p"
  patch --forward --fuzz=0 -d "$sdk" -p1 < "$p"
done
```

## BL2 local delta (07, apply last)

`07-rexglue-android-bl2-local-delta.patch` is the accumulated port delta over
the tree above (pinned base plus every patch listed before it). It contains the
BL2 teardown guards and the runtime probes used to diagnose the post-movie
level load: stop-APC queue/delivery, pending-task force, MegaIntro identity,
event wakeup, APC and wait-park dumps, the watchdog table dump, and the local
rendering/UI fixes that were only in the working tree.

Apply it last:

```sh
patch --dry-run --forward --fuzz=0 -d "$sdk" -p1 \
  < android/patches/07-rexglue-android-bl2-local-delta.patch
patch --forward --fuzz=0 -d "$sdk" -p1 \
  < android/patches/07-rexglue-android-bl2-local-delta.patch
```

It was generated against the full 01-06 set. If 05/06 are skipped, expect
conflicts in the graphics files. It is a diagnostic/working-tree snapshot, not
a release-quality patch: the new CVARs default to off, and the probes are TEMP.
A fresh SDK fetch still needs this file (or an intentional removal of the probe
dependencies in `src/`).

## 0.11 codegen semantics (08, apply after 07)

`08-rexglue-codegen-0.11-semantics.patch` ports the upstream 0.10.1/0.11
code-generator fixes onto the Android tree:

- `fctid`/`fctidz` saturate at exactly 2^63 (v0.11, upstream PR #577).
- `srad`/`sraw` set CA from the sign when the shift moves out every bit.
- `vpkuwus`/`vpkuhus` pack through `vTemp` when the destination aliases a
  source (v0.10.1 movie fix, upstream #449).
- `stwcx.`/`stdcx.` use `std::atomic` compare-exchange and drop the redundant
  CR0/fence emission (v0.10.1, upstream #450).

`vcmpbfp` already carried an equivalent NaN/CR6 fix in this Android tree, so it
is intentionally not in this patch.

```sh
patch --dry-run --forward --fuzz=0 -d "$sdk" -p1 \
  < android/patches/08-rexglue-codegen-0.11-semantics.patch
patch --forward --fuzz=0 -d "$sdk" -p1 \
  < android/patches/08-rexglue-codegen-0.11-semantics.patch
```

Rebuild the host `rexglue` code generator after applying it; the prebuilt
`out/linux-amd64/rexglue` is 0.10.0 and will not emit the new forms.

## Pipeline-pressure diagnostics (09, apply last)

`09-vulkan-pipeline-pressure.patch` adds the init-only
`vulkan_pipeline_pressure_log` CVAR (default false). When enabled, it logs the
effective pipeline-thread count, stored-pipeline preload duration, and a bounded
sample of asynchronous queue depth and compile latency. It does not change
pipeline scheduling or image output.

```sh
sdk=${REXSDK_DIR:-tools/rexglue-sdk-android}
patch --dry-run --forward --fuzz=0 -d "$sdk" -p1 \
  < android/patches/09-vulkan-pipeline-pressure.patch
patch --forward --fuzz=0 -d "$sdk" -p1 \
  < android/patches/09-vulkan-pipeline-pressure.patch
```

Rebuild the Android runtime after applying it.

## Watchdog lifetime hardening (10, apply after 07)

`10-remove-unsafe-bink-joinkick.patch` removes the temporary watchdog path that
released a Bink worker semaphore using cached wait-park metadata. The wait
snapshot can outlive the worker or its closed semaphore; on Odin3 this produced
a native `SIGSEGV` 206 ms after `WATCHDOGJOINKICK`. The guest movie path now
runs without that cross-thread release.

```sh
sdk=${REXSDK_DIR:-tools/rexglue-sdk-android}
patch --dry-run --forward --fuzz=0 -d "$sdk" -p1 \
  < android/patches/10-remove-unsafe-bink-joinkick.patch
patch --forward --fuzz=0 -d "$sdk" -p1 \
  < android/patches/10-remove-unsafe-bink-joinkick.patch
```

Rebuild `librexruntime.so` and the APK after applying it.

## Performance foundations (11)

`11-performance-offline-foundations.patch` adds bounded cache-file helpers, a demanded-first pipeline-admission policy, and immutable shader-translation publication. It also wires hard cache limits/quarantine and bounded admission into the Vulkan pipeline cache. The cache-bound and admission paths are init-only and default off; shader publication is a behavior-preserving synchronization refactor.

```sh
sdk=${REXSDK_DIR:-tools/rexglue-sdk-android}
patch --dry-run --forward --fuzz=0 -d "$sdk" -p1 \
  < android/patches/11-performance-offline-foundations.patch
patch --forward --fuzz=0 -d "$sdk" -p1 \
  < android/patches/11-performance-offline-foundations.patch
```

Offline checks:

```sh
bash tools/run_perf_policy_tests.sh --benchmark
CXX=clang++ SANITIZE=thread bash tools/run_perf_policy_tests.sh
cmake --build tools/rexglue-sdk-android/out/build/linux-amd64 \
  --target rexgpu-xenos --config Release -j2
```

Rebuild `librexgpu-xenos.so` and the APK after applying it.

## Phase 0 baseline instrumentation (12, apply last)

`12-performance-phase0-baseline.patch` adds default-off `perf_baseline` counters for frame percentiles, vblank/present cadence, cache loads, pipeline/shader work, descriptor writes, uniform-upload bytes, no-fragment color pipelines, texture evictions, and input-to-present samples. It logs one aggregated line every 30 seconds by default and keeps sample buffers bounded. The companion Android app sources timestamp touch updates and non-repeated key-down events through JNI and write the approved pre-driver environment to app-private `driver.env`.

```sh
sdk=${REXSDK_DIR:-tools/rexglue-sdk-android}
patch --dry-run --forward --fuzz=0 -d "$sdk" -p1 \
  < android/patches/12-performance-phase0-baseline.patch
patch --forward --fuzz=0 -d "$sdk" -p1 \
  < android/patches/12-performance-phase0-baseline.patch
```

Offline checks:

```sh
bash tools/run_perf_policy_tests.sh
python3 -B tools/test_phase0_baseline.py
TMPDIR=/tmp/opencode python3 -B tools/test_android_harness.py
cmake --build tools/rexglue-sdk-android/out/build/linux-amd64 \
  --target rexgpu-xenos --config Release -j2
```

Rebuild `librexruntime.so`, `librexgpu-xenos.so`, `libmain.so`, and the APK after applying it.

## Phase 1 command-thread wait (13, apply after 12)

`13-command-processor-wait.patch` synchronizes command-processor callbacks, signals the work event on every platform, and adds init-only `gpu_command_wait_untimed` / `gpu_command_wait_spin_count` controls. Defaults preserve the existing timed/spinning path; treatment uses an untimed event wait from the first idle iteration. Header-only queue, wake-predicate, and wait-policy tests run in `tests/perf_policy_tests.cpp`.

```sh
sdk=${REXSDK_DIR:-tools/rexglue-sdk-android}
patch --dry-run --forward --fuzz=0 -d "$sdk" -p1 \
  < android/patches/13-command-processor-wait.patch
patch --forward --fuzz=0 -d "$sdk" -p1 \
  < android/patches/13-command-processor-wait.patch
```

Offline checks:

```sh
bash tools/run_perf_policy_tests.sh --benchmark
CXX=clang++ SANITIZE=thread bash tools/run_perf_policy_tests.sh
cmake --build tools/rexglue-sdk-android/out/build/linux-amd64 \
  --target rexgpu-xenos --config Release -j2
```

Rebuild `librexruntime.so`, `librexgpu-xenos.so`, `libmain.so`, and the APK after applying it.

## Phase 2.1 persistent SPIR-V cache (15, apply after 14)

`15-vulkan-spirv-cache.patch` adds the `.vkspv` persistent translated-SPIR-V cache to the Vulkan pipeline cache. It reads the cache after `.xsh`/`.vk.xpso` and before the translation loop, restores each hit's binding layout, and skips `TranslateAnalyzedShader`. Misses are appended to the same cache; the writer rewrites the 56-byte header in place after each batch so the next launch sees the final record count, payload size, and file hash. The file must be opened non-append (`r+b`); append mode sends every header write to EOF and leaves the initial header at offset zero. Corrupt or fingerprint-mismatched caches are quarantined next to the original (`.vkspv.bad`, `.vkspv.bad.N`), and the run falls back to the translator. A repo-side `src/spirv_cache_format.h` supplies the on-disk format and the caller fingerprint; the SDK build includes it through the translator header path.

The cache key is `(ucode_hash, modification_hash)`. The fingerprint covers `Modification::kVersion`, the translator feature set, MSAA/EDRAM path, render scale, and render-eighths; a mismatch starts a new file rather than reinterpreting old entries. Perf counters `spirv_cache_hits`, `spirv_cache_misses`, and `spirv_cache_writes` appear in the `[perf-baseline]` line.

Offline checks:

```sh
bash tools/run_src_tests.sh
cmake --build tools/rexglue-sdk-android/out/build/linux-amd64 \
  --target rexgpu-xenos --config Release -j2
```

The 4657 offline assertions cover the format round-trip, record/file hashes, binding-vector serialization, caps, fingerprint rejection, and quarantine-path metadata. The host build must succeed before the Android build.

Rebuild `librexgpu-xenos.so`, `libmain.so`, and the APK after applying it. Then run the fresh-cache vs warm-cache screen in `docs/VALIDATION.md` before promoting the patch. The 2026-11-27 screen loaded 1001 records (40,879,628 bytes) in 123.705 ms and moved the title card from 36.3 s cold to 35.2 s warm; the 17.0 s stored-pipeline preload was unchanged (17.09 s vs 16.99 s), so the cache saves the translation portion, not the pipeline-creation cost. It is a safe incremental cache, not a standalone startup win.

## Applying the whole set

The per-patch snippets below are for applying one patch at a time. To apply
everything, iterate in `sort -V` order — that is the verified order, and the
numeric prefix alone is not sufficient because `21a`/`21b` sort before `21`:

```sh
sdk=${REXSDK_DIR:-tools/rexglue-sdk-android}
for p in $(ls android/patches/*.patch | sort -V); do
  patch --dry-run --forward --fuzz=0 -d "$sdk" -p1 < "$p" || break
  patch --forward --fuzz=0 -d "$sdk" -p1 < "$p"
done
```

`tools/check_patches.py` validates every patch structurally (trailing newline,
hunk-header arithmetic, body-line prefixes, file headers, no CRLF) without
needing an SDK tree. It runs in `.githooks/pre-commit` for staged patches and in
CI for the whole set. It cannot check that context lines exist in the SDK — that
needs the pinned tree, which is gitignored and requires a network fetch.

There is no `29-*.patch`; the number is unused. `21a` applies cleanly directly
after `20` and depends on no later patch. `21b` applies on either side of `21`;
`sort -V` puts it before, which is what the verified chain uses.

The host code generator must exist before `android/codegen_goty.sh` will run.
`fetch_sdk.sh` does not build it, so preserve `out/linux-amd64/rexglue` across
fetches or rebuild it.

## 09 turnip-native-bc-rebind (second 09)

`09-turnip-native-bc-rebind.patch` widens the Turnip native-BC upload rebind
workaround from `05-turnip-native-bc1-rebind.patch` to every native BC format:
BC1/BC4 (64bpb) and BC2/BC3/BC5 (128bpb). Turnip can leave native BC upload
output unwritten when the bind is elided. It is a separate file from
`09-vulkan-pipeline-pressure.patch`; both carry the `09` prefix and `sort -V`
orders them by the rest of the name.

## 14 fence polling (apply after 13)

`14-vulkan-fence-poll.patch` adds the init-only `vulkan_fence_poll` CVAR
(default true) and switches `vkWaitForFences` in the submission-await loop
between zero-timeout polling (`0`) and a blocking wait (`UINT64_MAX`).

This patch was unusable until 2026-12-05: it ended mid-line with no trailing
newline, its first hunk carried one blank context line too many, and its second
hunk expected the `vkWaitForFences` call wrapped across two lines when the base
has it on one. It is now regenerated against pristine + patches 01-13 and
applies with `--fuzz=0`.

## 16-20 input latency, descriptors, and shader translation

- `16-vulkan-max-frames-in-flight.patch` — sets `vsync` to false and adds
  `vulkan_max_frames_in_flight` (1..3, default 1 here) to bound queued guest
  frames and reduce input-to-display latency. `33` later raises it to 2, which
  is the effective default in a full application of the set.
- `17-vulkan-descriptor-memo-and-const-dedup.patch` — adds
  `vulkan_descriptor_memo` (default true) to memoize texture/sampler descriptor
  sets within a frame, and `vulkan_constant_dedup` (default true) to skip
  re-uploading unchanged System/BoolLoop/Fetch constant buffers. Both are
  hot-reload.
- `18-spirv-sign-select-and-implicit-lod.patch` — adds
  `spirv_texture_sign_branch` (default false) to use per-component `OpSwitch`
  instead of `OpSelect` for texture signedness, and
  `vulkan_texture_fetch_implicit_lod` (default true) to use
  `OpImageSampleImplicitLod` with bias for eligible pixel-shader fetches. Both
  are init-only.
- `19-spirv-xenos-multiply-relax.patch` — adds
  `vulkan_shader_xenos_multiply` and `vulkan_shader_xenos_multiply_vertex`
  (both default false) to enforce Xbox 360 `0*inf=0` multiply semantics.
- `20-vulkan-texel-buffer-vfetch.patch` — adds
  `vulkan_vertex_fetch_texel_buffer` (default false) to read vfetch words via
  `OpImageFetch` on a full-size `R32_UINT` texel-buffer view of shared memory,
  falling back to storage-buffer loads when the view cannot be created.

## 21 device-wide VkPipelineCache, and why 21a/21b exist

`21-vulkan-pipeline-cache.patch` adds the device-wide Vulkan pipeline cache
(`.vkpipeline_cache`), loaded during provider creation and saved through the
storage writer thread.

It could not be applied to a freshly fetched SDK because it *modifies* code that
no earlier patch creates — its first hunk against
`include/rex/ui/vulkan/pipeline_cache_storage.h` is `@@ -12,22 +12,25 @@`, not
`@@ -0,0`. The missing pieces existed only in the on-disk tree, so patches 21,
23 and 32 all failed and the tip could not be rebuilt from git at all. Two
patches supply them:

- `21a-vulkan-pipeline-cache-foundation.patch` — the missing foundation in its
  **pre-21** form, so `21` then applies unchanged: the
  `pipeline_cache_storage.h` header (40-byte header, `kVersion = 1`), the
  `VulkanDevice` pipeline-cache API (`CreatePipelineCache`,
  `GetPipelineCacheData`, `pipeline_cache()`, `pipeline_cache_`,
  `pipeline_cache_path_`), the `vulkan_pipeline_cache` CVAR, the
  `pipeline_cache.cpp` save block and `MakePipelineCacheIdentity` wrapper, the
  `RequestPipelineCacheSave` / `WritePipelineCacheFile` definitions with the
  `StorageWriteThread` save-queue drain, and the pipeline-creation call sites
  that pass `vulkan_device->pipeline_cache()` instead of `VK_NULL_HANDLE`.
  Derived by reverse-applying patch 21 to the known-good tree.
- `21b-vulkan-pipeline-cache-call-sites.patch` — the
  `render_target_cache.cpp` pipeline-creation call sites and the
  `pipeline_admission.h` `dropped_out` plumbing.

## 22-26 parallel and asynchronous shader work

- `22-vulkan-parallel-stored-translation.patch` — parallelizes translation of
  shader modifications needed for stored pipelines, grouping work by shader so
  analysis and translation-object access stay on one worker. Falls back to a
  single worker when only one logical processor is available.
- `23-vulkan-never-blocks-admission.patch` — adds
  `vulkan_pipeline_compile_never_blocks` (default false) so guest graphics
  pipelines are never compiled on the GPU command thread; draws are skipped
  until worker-created pipelines are published. `pipeline_admission.h` and
  `PipelineAdmission` come from `11-performance-offline-foundations.patch`; this
  patch extends them.
- `24-vulkan-async-shader-translation.patch` — adds `published_value.h` and
  makes shader translation asynchronous, publishing immutable snapshots with
  release ordering.
- `25-spirv-structured-forward-jumps.patch` — adds
  `spirv_structured_forward_jumps` (default false) to lower eligible
  forward-only guest jumps to structured SPIR-V conditionals.
- `26-vulkan-turnip-shader-hardening.patch` — adds
  `vulkan_empty_fragment_for_no_ps` (default true) to attach a no-output
  fragment shader for color pipelines without a pixel shader, plus
  `vulkan_spirv_loop_watchdog` (default false) and
  `vulkan_spirv_loop_watchdog_max_iters` (default 16384) to bound structured
  SPIR-V loops in void shader functions.

## 27-28 and 34-35 atalho resolve

"Atalho" is the resolve shortcut: a resolve read back by only one texture of the
same format and size is copied directly instead of going through EDRAM.

- `27-vulkan-atalho-rb-swap-fix.patch` — enables `gpu_atalho_resolve` by
  default and adds `gpu_atalho_invert_swap` (default true) to invert
  `copy_dest_swap` in the atalho shader for `k_8_8_8_8`.
- `28-vulkan-atalho-image-store.patch` — adds `gpu_atalho_image_store`
  (default true) to write the resolve directly via compute `imageStore` instead
  of SSBO plus `CopyBufferToImage`. Adds
  `atalho_conversao_imagem.cs.glsl`.
- `34-vulkan-atalho-all-depth.patch` — adds `gpu_atalho_all_depth` (default
  true) to allow the shortcut for all `k_24_8` / `k_24_8_FLOAT` depth resolves.
- `35-vulkan-atalho-rg16f.patch` — adds `gpu_atalho_rg16f` (default false) for
  `k_16_16_FLOAT` render targets read through an `R16G16_UINT` view into
  `R16G16_SFLOAT` destinations.

With `gpu_atalho_resolve` off, `RequestSwapTexture` returns NULL on every
present and the screen is black; with it on but the resolve path wrong, the
screen is flat green. Neither symptom identifies the underlying fault, so
diagnose with the swap-view counts in the app log rather than by toggling.

## 30-33 readback, constants, and cache persistence

- `30-vulkan-dynamic-constants-ubo.patch` — adds
  `vulkan_dynamic_constants_ubo` (default true) to use dynamic uniform-buffer
  descriptors and memoize constant descriptor sets.
- `31-vulkan-readback-max-bytes.patch` — adds `gpu_readback_nonblocking`
  (default false) and `gpu_readback_max_bytes`.

  **`gpu_readback_max_bytes` defaults to 1048576 (1 MiB) with an explicit
  frontbuffer exemption.** A blanket 1 MiB cap skipped the 1280x720
  frontbuffer resolve at guest address `0x1F5F8000` (`ext_len=0x398000`,
  3.59 MiB). The guest never received its own frontbuffer, the texture-fetch
  key went invalid, and `RequestSwapTexture` returned NULL — logged as
  `XELOG_GPU PRESENT: swap_texture_view=NULL`. The cap now skips other large
  resolves (HDR scene/depth) for performance while
  `written_address == 0x1F5F8000u` is always read back. `0` still means
  unlimited, but using it as the default restores the multi-megabyte readback
  cost on every large resolve. The CVAR has no `kHotReload`, so it cannot be
  overridden from `borderlands.toml`.
- `32-vulkan-pipeline-cache-save-debounce.patch` — debounces
  `VkPipelineCache` saves to at most one per 5 seconds via
  `last_pipeline_cache_save_time_`.
- `33-vulkan-nonblocking-readback-fif2-paint-thread.patch` — enables
  nonblocking readback for the FIF2 paint thread and raises
  `vulkan_max_frames_in_flight` to 2.

## 36-37 dedup and driver fast paths

- `36-vulkan-index-buffer-dedup.patch` — caches the currently bound index
  buffer so redundant `vkCmdBindIndexBuffer` calls are skipped within a
  submission. The cache resets in `BeginSubmission`.
- `37-vulkan-non-turnip-fast-paths.patch` — adds
  `gpu_auto_non_turnip_fast_paths` (default true) to enable
  `gpu_readback_nonblocking` and `gpu_atalho_rg16f` by default on non-Turnip
  drivers. Turnip keeps both off.

## 43 transfer LOAD_OP_DONT_CARE and tight render area

- `43-vulkan-transfer-load-dont-care.patch` — adds
  `gpu_transfer_load_dont_care` (default false, hot-reload) so a transfer
  pass whose rectangles fully cover their tight bounding-box render area uses
  `VK_ATTACHMENT_LOAD_OP_DONT_CARE` instead of `LOAD` (dynamic rendering only)
  and tightens `renderArea` to that bounding box, clamped to the host extent;
  depth destinations additionally require `depth_transfer_not_equal_test=0`.
  The rex-free coverage decision lives in `transfer_load_coverage.h` (offline
  tests in `tests/tier_a_tests.cpp`: `5053 passed, 0 failed`), and the patch
  also adds the `gpu_cronometro` transfer-pass/full-coverage/don't-care
  counters and the bounded `[rt-align]` creation probe for non-16-aligned
  render targets. Screened neutral on `30c1f958` `MAIN MENU` (2026-12-07); the
  default remains false. See `docs/VALIDATION.md`.

## 44 transfer guest-pass merging

- `44-vulkan-transfer-merge-guest-pass.patch` — adds
  `gpu_transfer_merge_guest_pass` (default false) so eligible ownership
  transfers run inside the upcoming guest render pass instead of a separate
  single-attachment transfer pass, with guest-pass-compatible transfer
  pipelines and a `gpu_cronometro` merged-pass counter (offline tests in
  `tests/tier_a_tests.cpp`: `5071 passed, 0 failed`). Screened neutral on
  `30c1f958` `MAIN MENU` (2026-12-07): merged `37.0 / 49.0` transfer
  passes/frame (75.5%) with clean `MAIN MENU` and 0 `FATAL`/`DEVICE_LOST`,
  but `transferencias` remained neutral; the default remains false. See
  `docs/VALIDATION.md`.

## 45 SpirvShader atomic translation snapshot

- `45-vulkan-spirv-translation-snapshot.patch` — completes Phase 2.5 by
  publishing each `SpirvShader` translation result as one immutable atomic
  snapshot (offline tests in `tests/tier_a_tests.cpp`: `5790 passed, 0 failed`).
  Screened 2026-12-07: `cache_on` was clean with `sync=0`, but `cache_off`
  skipped Scaleform UI text draws, so Phase 2.6 stays blocked and
  `async_shader_compilation` remains default `false`. See
  `docs/VALIDATION.md`.

## 46 Atalho direct-to-texture imageStore

- `46-vulkan-atalho-direct-texture.patch` — adds
  `gpu_atalho_direct_texture` (default `false`, Candidate 3) to write the
  atalho resolve directly to the destination texture via compute
  `imageStore` (offline tests in `tests/tier_a_tests.cpp`:
  `5828 passed, 0 failed`). Rejected on `30c1f958` (2026-12-07): adding
  `VK_IMAGE_USAGE_STORAGE_BIT` to sampled 2D render-target textures disabled
  Turnip UBWC and regressed `desenho` by +5.3 ms/frame. See
  `docs/VALIDATION.md`.

## 47 Adreno 16-pixel render-target alignment

- `47-vulkan-rt-align-16.patch` — adds `gpu_rt_align_16` (default `false`,
  init-only, Phase 12.1) to pad non-16-aligned `VkImage` and `VkFramebuffer`
  extents up to 16-pixel multiples at the Vulkan layer only via
  `rt_extent_align.h` (offline tests in `tests/tier_a_tests.cpp`:
  `5872 passed, 0 failed`). Screened on `30c1f958` `MAIN MENU` (2026-12-07):
  all 4 non-16-aligned 4× MSAA targets padded cleanly (`360×1824→368×1824`,
  `680×968→688×976`, `440×1496→448×1504`, `200×3280→208×3280`), ~1 ms
  favorable steady-state GPU time, clean `MAIN MENU`; default remains `false`.

## 48 ADPF performance hints wiring

- `48-android-performance-hints-wire.patch` — wires `SetPerformanceHintActive`
  to SDL Android foreground/background lifecycle events, registers the SDL UI
  thread alongside the GPU command processor worker, and reports measured
  guest-frame work duration against an 85% 30-FPS target budget (`28.33 ms`)
  via `ReportFrameWork()` (offline tests: `run_performance_hint_tests.sh`
  `179 checks, 0 failures`; `tier_a_tests.cpp` `5882 passed, 0 failed`).
  Verified on `30c1f958` (2026-12-07): ADPF session created for 2 threads,
  clean `MAIN MENU`; `android_performance_hints` remains default `false`.

## 49 Stencil DONT_CARE on non-stencil pass epochs

- `49-vulkan-stencil-dont-care.patch` — adds `gpu_stencil_dont_care`
  (default `false`, hot-reload, Candidate 4) to enter dynamic-rendering guest
  passes with stencil `LOAD_OP_DONT_CARE` + `STORE_OP_NONE` and re-enter with
  `LOAD` + `STORE` only when a draw enables `stencilTestEnable` (offline tests
  in `tests/tier_a_tests.cpp`: `6089 passed, 0 failed`). Screened neutral on
  `30c1f958` `MAIN MENU` (2026-12-07): `57.3–63.1` passes/frame used
  `DONT_CARE`/`NONE` with `0.0` re-entries and clean `MAIN MENU`, but packed
  `D24S8` still transfers the 32-bit plane for depth; default remains `false`.

## 50 Async persistent-draw policy and held-frame accounting

- `50-vulkan-async-persistent-draws.patch` — fixes cumulative `held` frame
  accounting under `vulkan_async_skip_incomplete_frames` and adds
  `vulkan_async_never_skip_persistent_draws` (default `true`, hot-reload) to
  compile memexport / no-depth / 2D UI draws synchronously on async misses
  via `pipeline_skip_policy.h` (offline tests in `tests/tier_a_tests.cpp`:
  `6113 passed, 0 failed`). On `30c1f958` `cache_off` (`borderlands_102.log`),
  Scaleform menu text still had dropped glyphs under `never_blocks`, so
  `async_shader_compilation` remains default `false` (warm `cache_on` already
  precompiles in 0.22 s with `sync=0`).

## 51 Budgeted texture eviction and pipeline-worker niceness

- `51-vulkan-eviction-budget-and-worker-nice.patch` — implements Phase 6.1
  (`gpu_texture_eviction_soft_budget=0`, `gpu_texture_eviction_hard_budget=32`,
  hot-reload, via `eviction_budget.h` with current/previous-frame protection
  and capped `[texture-eviction]` summary logs) and Phase 6.2
  (`vulkan_pipeline_worker_nice=false`, init-only, Android `nice 10` on
  `CreationThread` workers). Offline tests in `tests/tier_a_tests.cpp`:
  `6140 passed, 0 failed`. Smoke-verified on `30c1f958` (`borderlands_103.log`,
  `[pipeline-worker-nice] pipeline creation workers niced to 10`, clean
  `MAIN MENU`, 0 `FATAL`/`DEVICE_LOST`). Defaults preserve legacy behavior.

## 52 Cache compaction and safe-start recovery

- `52-vulkan-cache-compaction-safe-start.patch` — implements Phase 2.7
  (`vulkan_cache_safe_start=true`, `vulkan_cache_compact_on_startup=false`,
  init-only) via rex-free `cache_recovery.h`: writes `.startup_pending` before
  cache load, marks `.startup_ok` and snapshots `.old` rollbacks after 30
  presented frames (`NotePresentedFrame()`), quarantines suspect cache files
  and restores `.old` rollbacks if the previous launch died before the
  milestone, and supports last-valid-record dedup/compaction for `.vkspv` and
  `.vk.xpso`. Offline tests in `tests/tier_a_tests.cpp`: `6249 passed, 0
  failed`. Verified on `30c1f958`: compaction (`borderlands_104.log`: `236`
  SPIR-V records kept, 4 `.old` snapshots refreshed) and simulated crash
  recovery (`borderlands_106.log`: quarantined 4 suspect files, restored 4 from
  `.old` rollback with 0 errors, `.vkspv_load_ms=22.10`, reached 30-frame
  milestone, clean `MAIN MENU`).

## 53 Atalho resolve for fixed-point RGBA16 (Phase 8.1a)

- `53-vulkan-atalho-rgba16f.patch` — implements Phase 8.1a
  (`gpu_atalho_rgba16f=false`, hot-reload) via `atalho_fixed16_eligibility.h`,
  `atalho_conversao_imagem.cs.glsl` (source kind 5 signed fixed-16 decode +
  UNORM16 quantization modes 5/6 + new `rgba16` UNORM SPIR-V pipeline), and
  8-byte texel sizing for `R16G16B16A16_UNORM` in `texture_cache.cpp`. Offline
  tests in `tests/tier_a_tests.cpp`: `6302 passed, 0 failed`. Verified on Odin3
  (`3961e6e`, Adreno 830 / Turnip, `borderlands_121.log`): eliminated all
  `rt=5 → dst=26/32` misses (`533 → 186` total `[atalho]` misses across 30
  combat frames, −65%), lifting combat to `15.4–22.3 FPS` (`p50 = 44.1–63.6 ms`,
  `0` `FATAL`/`DEVICE_LOST`). Default remains `false` pending ABBA confirmation.

## 54 Combat descriptor-memo capacity and constant-upload ring (Phase 8.2)

- `54-vulkan-combat-descriptor-and-upload-opt.patch` — implements Phase 8.2
  (`vulkan_descriptor_memo_capacity=0` legacy 512 / `512..8192` expanded,
  `vulkan_constant_dedup_cache=false` 16-slot per-frame System+Fetch upload
  ring, both hot-reload) via rex-free `descriptor_upload_cache.h`. Offline
  tests in `tests/tier_a_tests.cpp`: `6361 passed, 0 failed`. Verified on Odin3
  (`3961e6e`, `borderlands_122.log`, `capacity=4096`, `dedup_cache=true`,
  `gpu_atalho_rgba16f=true`): cut combat descriptor writes by ~45% (`9,949/f →
  4,425–5,625/f`) and constant uploads by ~30% (`45.5 → 28.2–31.8 MB/s`),
  lifting combat to `19.1–20.4 FPS` (`p50 = 48.4–57.1 ms`, `1% low =
  11.2–15.0 FPS`). `gpu_cronometro` split: `28.4–42.2 ms` GPU (`desenho`
  `14.4–25.1 ms`, `transferencias` `7.0–8.4 ms`, `atalho` `4.5–5.0 ms`,
  `dump+copia+cargas` `2.5–3.7 ms`). Defaults preserve legacy behavior.

## 55 Opt-in FP16 fragment ALU (`spirv_relaxed_precision_ps`, Phase 12.2)

- `55-spirv-relaxed-precision-ps.patch` — adds init-only
  `spirv_relaxed_precision_ps=false` (keyed in `.vkspv` cache fingerprint) via
  `relaxed_precision_policy.h` (`6455 passed, 0 failed` in
  `tests/tier_a_tests.cpp`). Screened on Odin3 (`3961e6e`, `borderlands_123.log`)
  and **rejected**: caused jiggling meshes, low-quality ground textures, and
  black background textures (FP16 UV/coordinate quantization) with neutral
  `desenho` (`14.5–20.8 ms`, `20.2 FPS`). Keep default `false`.

## 56 Android startup shader-compilation Toast

- `56-vulkan-shader-translation-toast.patch` — calls weak symbol
  `borderlands_android_show_toast` (implemented in
  `android/app/src/main/cpp/shader_toast_jni.cpp` →
  `BorderlandsActivity.showShaderToast`) to display `"Compiling shaders…"`
  during startup translation/preload and `"Shaders ready"` if it took > 1.5 s.

## 57 Promote Phase 8.1a/8.2 combat wins to defaults

- `57-vulkan-promote-phase8-defaults.patch` — promotes `gpu_atalho_rgba16f=true`,
  `vulkan_descriptor_memo_capacity=4096`, and `vulkan_constant_dedup_cache=true`
  to SDK defaults (and **Balanced** + **Performance** presets in
  `ConfigStore.java`; **Compatibility** keeps them off). Offline tests:
  `6455 passed, 0 failed`.

## 58 Suppress XMA unknown-register debug log spam by default

- `58-audio-xma-unknown-register-log-default-off.patch` — flips
  `audio_xma_unknown_register_log` default from `true` to `false` in
  `xma_decoder.cpp` to eliminate ~93% of runtime log volume (~81k lines per
  combat session) and 5 MB log rotations every ~30 s.

## 59 `desenho` GPU bucket breakdown probe

- `59-vulkan-desenho-breakdown-probe.patch` — adds default-off hot-reload CVAR
  `gpu_desenho_breakdown=false` (paired with `gpu_cronometro=true`) via
  rex-free `desenho_breakdown.h` (`6504 passed, 0 failed` in
  `tests/tier_a_tests.cpp`) to split `desenho` into `depth_only`,
  `scene_color`, `post_2d`, `other`, and `cpu_vs` draws. Verified on Odin3
  (`3961e6e`, `borderlands_126.log`): looking into distance (`2,200` draws,
  `37.3 ms` GPU, `desenho=21.6 ms`) = `scene_color 11.0 ms (925)` + `post_2d
  4.8 ms (31)` + `depth_only 4.5 ms (987)` + `other 1.3 ms (255, cpu_vs=255)`
  vs. ground/corner (`827` draws, `25.9 ms` GPU, `desenho=12.5 ms`).

## 60 Configurable Android AAudio low-latency hint

- `60-audio-android-low-latency-cvar.patch` — adds
  `audio_android_low_latency=false` CVAR in `sdl_audio_driver.cpp` to control
  `SDL_HINT_ANDROID_LOW_LATENCY_AUDIO` (`"1"` vs `"0"`), wired into
  `ConfigStore.java` Audio Latency modes (`Low`/`Balanced` → `true`, `Safe` →
  `false`) along with `audio_ganancia_pct=75` for gunshot headroom.

## 61 Gate all depth resolves (including `0x139EE000`) behind `gpu_atalho_all_depth=false`

- `61-vulkan-atalho-no-depth-default.patch` — flips `gpu_atalho_all_depth`
  default from `true` to `false` and removes the hardcoded
  `copy_dest_base == 0x139EE000u` bypass in `render_target_cache.cpp` so
  scene-depth resolves use the exact Xenos depth resolve path instead of raw
  `D32_SFLOAT` imageStore, fixing sliding/parallaxing ground shadows while
  keeping color `gpu_atalho_resolve` (and `gpu_atalho_rgba16f`) active.

## 62 Restore the `0x139EE000` depth-atalho bypass (Adreno 660 hang)

- `62-vulkan-atalho-139ee000-bypass-restore.patch` — restores the hardcoded
  `copy_dest_base == 0x139EE000u` bypass removed by 61, keeping
  `gpu_atalho_all_depth=false` as the default for all other depth resolves.
  Bisect on Xiaomi `30c1f958` (Adreno 660, Turnip-Rutabaga-v3) proved the
  removal crashes deterministically at the title→menu transition
  (`VK_ERROR_DEVICE_LOST`, KGSL timestamp wait) while pre-61 builds and
  `gpu_atalho_all_depth=true` pass; the legacy resolve path for the menu DOF
  composite depth dest hangs this driver/GPU. Scene-depth resolves elsewhere
  keep 61's exact Xenos path (sliding-shadow fix).

## 63 Render-eighths helper extraction (behavior-preserving)

- `63-render-eighths-helper.patch` — moves the percent->eighths conversion
  out of `RenderTargetCache::GetConfigRenderEighths` into the rex-free
  `include/rex/graphics/render_eighths.h` (`PercentToRenderEighths`,
  64-bit intermediates, clamped [1,8] with the 4x-MSAA even-eighths rule).
  Integer-identical results; offline tests in `tests/tier_a_tests.cpp`.
  Required by the Phase 9.5 launcher render-scale wiring.

## 64 Balanced SDK defaults (no-TOML working state)

- `64-balanced-sdk-defaults.patch` — aligns five SDK CVAR defaults with the
  launcher Balanced preset so a fresh home (no `borderlands.toml`) boots in
  the same working state as a saved Balanced config:
  `gpu_cor_presenta_rb_swap=false->true` (M53 present compensation),
  `readback_resolve="none"->"fast"`, `async_shader_compilation=true->false`
  (first-use draws stay correct instead of skipped),
  `gpu_sin_msaa=false->true`, and
  `execute_unclipped_draw_vs_on_cpu=false->true` (upstream Xenia default;
  prevents unclipped clears claiming whole EDRAM).
  `ConfigStore` field defaults mirror Balanced the same way (UE3 fields
  aligned to 80/1/-1/-1/1); `ConfigStoreTest` locks default==balanced parity.
  Explicit TOML values always override these defaults.

## 65 Cache identity filenames (per-device/driver separation)

- `65-cache-identity-filenames.patch` — keys `.vkspv`/`.xsh`/`.vk.xpso`
  filenames by the same pipeline-cache identity tag the driver cache
  already uses (`<title>.<ABI>-<API>-<vendor>-<device>-<driver>.<ext>`),
  via `PipelineCacheFile::SpirvCacheFilename` /
  `UcodeCacheFilename` / `PipelineStorageFilename` in
  `pipeline_cache_storage.h`. Two devices or drivers sharing one cache
  directory (e.g. Odin3 Turnip + mars Rutabaga over USB) keep separate
  file sets instead of quarantining each other's caches every boot.
  Missing tagged files adopt the legacy unqualified name by rename
  (one-time migration; fingerprint/header checks still gate contents).
  `tests/tier_a_tests.cpp` covers the filename encoding and
  suspect-classification of tagged names.

## 66 Warm-boot presentation hold (no black/smeared first frames)

- `66-warm-boot-present-hold.patch` — adds the rex-free
  `presentation_hold.h` policy and `vulkan_hold_present_while_creating`
  (default true): while stored-pipeline preload/creation is in flight
  (`IsCreatingPipelines()`), presentation is held instead of showing
  partial draws (black vista, missing characters) that snap in as
  pipelines publish. Guest command processing continues; only the swap
  is deferred. Offline tests in `tests/tier_a_tests.cpp`
  (`TestPresentationHoldPolicy`).

## 67 Layout-mismatch ownership-transfer skip (rejected on device)

- `67-vulkan-transfer-skip-layout-mismatch.patch` — adds the rex-free
  `transfer_skip_eligibility.h` predicate and `gpu_transfer_skip_layout_mismatch`
  (default `false`, hot-reload) in `ChangeOwnership`: skip the guest copy when
  source/dest pitch/MSAA/bpp layout differs (darokk pattern); format-only
  reinterpretation and host-depth sources still transfer. Offline tests in
  `tests/tier_a_tests.cpp` (`TestTransferSkipEligibility`).
  **Device screen 2026-12-10 (`30c1f958`): rejected** — transfer calls dropped
  9.0 → 1.0/f and `transferencias` 2.0 → 0.3 ms, but the menu 3D scene rendered
  black (menu text intact): the skipped copies carried observable pixels on
  BL2. Kept default-off; do not enable. See `docs/VALIDATION.md`
  (2026-12-10 cheap-wins screen).

## 68 Partial-coverage atalho stamp-only (default on)

- `68-vulkan-atalho-partial-stamp-only.patch` — adds the rex-free
  `atalho_partial_stamp.h` decision and `gpu_atalho_partial_stamp_only`
  (default `true`, hot-reload): for partial-coverage atalho plans (kind 2)
  whose parts are all pooled shortcut images and whose host texture was
  already filled, stamp the parts onto the resident host image instead of
  reloading the whole guest texture. Kills the two 1280x720 RGBA16F
  (`cargas de textura` 2.4 → 0.8 ms/f) reloads BL2's inventory icons force
  when they resolve 128x128 subrects into the shared scene texture
  (`132B0000`). Offline tests in `tests/tier_a_tests.cpp`
  (`TestAtalhoPartialStampDecision`); overlay switch in
  `ConfigOverlayDialog` (Compatibility preset off, mirroring
  `gpu_atalho_resolve`). **Device screen 2026-12-10 (`3961e6e`): adopted
  default-on by maintainer decision** — `cargas` −1.6 ms/f deterministic,
  frame −1.7% (inside the 5% noise band), Inventory/Skills visuals clean.
  See `docs/VALIDATION.md` (2026-12-10 atalho partial stamp-only entry).

## 69 Async compilation defaults + found-pipeline sync-create (Phase 2.6, default on)

- `69-vulkan-async-phase26-defaults-and-found-sync.patch` — completes
  Phase 2.6: adds the rex-free `FoundPipelineNeedsSyncCreate` decision to
  `pipeline_skip_policy.h` and wires `ConfigurePipeline`'s found-entry
  branch so a persistent-risk draw (memexport, 2D/UI/font-atlas) whose
  entry is still null/placeholder after the bounded drain sync-creates
  the real pipeline instead of re-queueing async and skipping the draw
  (placeholder cleared after sync-create). Flips `async_shader_compilation`
  default `false` → `true`; `vulkan_async_skip_incomplete_frames` already
  defaulted `true`. Launcher: `ConfigStore` field default and
  Performance/Balanced presets now write `true` (Compatibility stays
  `false`). Offline tests in `tests/tier_a_tests.cpp`
  (`TestPipelineSkipPolicy`, 4 new checks; `6800 passed, 0 failed`) and the
  Java suites. **Device 2026-12-10 (`30c1f958`):** cold-cache placeholder
  and never-blocks boots clean, two-pair ABBA MAIN MENU screen neutral,
  cache-on default-on boot and gameplay-HUD gate PASS. See
  `docs/VALIDATION.md` (2026-12-10 Phase 2.6 entry).

## 70 Presenter output scale (`present_scale`, default 100)

- `70-present-output-scale.patch` — adds the rex-free
  `include/rex/ui/present_scale.h` (`SanitizePresentScalePercent` /
  `ComputePresentScaleExtent`) and the restart-to-apply CVAR
  `present_scale` (`100` full frame, `75`/`50` percent; default `100`).
  `AndroidNativeWindowSurface::GetSizeImpl` reports the scaled final frame
  size, so the Android Vulkan swapchain, guest-output flow and FSR/CAS/dither
  final pass target the smaller extent while the compositor stretches the
  buffer to the window; the 3D scene still renders at the guest size
  (`1280x720` at `gpu_escala_render=100`). At `100` the input size is returned
  unchanged and no code path calls into scaling. Exposed in `ConfigStore`
  (`present_scale`) / `ConfigOverlayDialog` with the concrete 3200x1440 → 75%
  = 2400x1080 explanation and step sanitizer shared with `gpu_escala_render`.
  Offline tests: `TestPresentScaleExtent` in `tests/tier_a_tests.cpp`
  (`7354 passed, 0 failed`) and the Java `ConfigStoreTest` suite (all four
  Java suites pass); `tools/check_patches.py` OK (71 patch files).
  **Device 2026-12-16 (Odin3 `3961e6e`, 1920x1080, only attached device —
  `30c1f958` 3200x1440 was not attached):** all nine `present_scale`
  100/75/50 × bilinear/CAS+dither/FSR+dither arms reached verified MAIN MENU
  with clean swapchain logs (`1920x1080`, `1440x810`, `960x540`) and zero
  `FATAL`/`MISSING_FUNC`/`VK_ERROR_DEVICE_LOST`/`Unhandled guest` markers;
  50% screenshots visibly softer while filling/aspecting the screen; three
  representative gameplay-HUD harnesses (`100` bilinear, `75` FSR+dither,
  `50` CAS+dither) all PASSed with the HUD readable and `hud_ready hp=10.0`.
  Short 5 s menu perf baselines showed no gain at 1080p (p50 ~19.4–21.3 ms
  across arms, 75% often slightly slower); all presets stay at `present_scale
  = 100` before the 1440p-class device screen below. See `docs/VALIDATION.md`
  (2026-12-16 present output scale entry).
  **Device 2026-12-16 (Xiaomi `30c1f958`, 3200x1440, Adreno 660/Turnip
  v27.0.0-R4, APK `eb229973…`):** all nine 100/75/50 ×
  bilinear/CAS+dither/FSR+dither arms reached verified MAIN MENU and passed
  gameplay-HUD (`hud_ready hp=10.0`, zero bad markers) with swapchain extents
  3200x1440 / 2400x1080 / 1600x720, 320 px side bars and an aligned
  full-window touch overlay; 50% visibly softer but legible. Short 5 s menu
  perf screening showed a clear 1440p gain versus 100% (p50 22.94→16.24/17.09
  ms bilinear, 27.58→19.42/16.21 ms CAS+dither, 28.84→24.17/17.04 ms
  FSR+dither at 75/50%). Presets/default remain 100 because this is
  single-arm screening without ABBA/thermal/combat evidence and 1080p was
  neutral. See `docs/VALIDATION.md` (2026-12-16 3200x1440 present scale
  entry).

## 71 TEMP runtime probes default off (log spam suppression)

- `71-log-temp-probes-default-off.patch` — gates the leftover TEMP runtime
  diagnostic probes behind five default-off, hot-reloadable
  (`Lifecycle::kHotReload`) CVARs so the SDK stops flooding logcat /
  rotating the 5 MB session log every ~10 min, without changing game/runtime
  behavior. Four are `Log` CVARs in `logging.cpp`; `log_gpu_probes` is
  defined in `command_processor.cpp` (`librexgpu-xenos.so`) and declared per
  graphics TU:
  - `log_watchdog_probes=false` — `WatchdogThread()` `WATCHDOG*` /
    `WATCHDOGPARK` / `WATCHDOGAPC` / `WATCHDOGSLEEP` / `WATCHDOGMOVIE*` /
    `WATCHDOGTAB*` / `WATCHDOG*KICK` / `WATCHDOGNUDGE` lines.
  - `log_kernel_probes=false` — kernel wait/Bink `[PROBE][...]` lines
    (`waitN`, `binkpump`, `flagkick6/7/8`, `binkspin`, `binkwait[-ret]`,
    `binkset`, `binkrel`, `binkkick19/2`, `frameskip`, `threadcreate`,
    `semlife` create/close, `stopapc`, `dpc-queue`).
  - `log_gpu_stat_probes=false` — the verbose 5 s GPU per-frame stat lines
    (`faixas`, `trabalho de GPU fora da escala`, `GPU por quadro`,
    `transferencias`, `transfer load probe`, `stencil dontcare`,
    `atalho de resolve`, `atalho direct-to-texture`, `tempos`,
    `pacotes`). The `fps:` line parsed by `ab_perf_verdicts.py`,
    `menu_profile.py`, and `replay_continue_save.py` is never gated.
    Pre-existing opt-in gates remain: `gpu_desenho_breakdown`,
    `gpu_medir_pacotes` (now also requires `log_gpu_stat_probes`),
    `gpu_log_quadros == -1` `[quadroauto]`, and `gpu_cronometro` for the
    `GPU por quadro` line.
  - `log_present_probes=false` — `[presentador] adquisicion anticipada`
    every 600 frames (still requires `present_adquisicion_anticipada=true`).
  - `log_gpu_probes=false` — the remaining unconditional GPU/cache `[PROBE]`
    diagnostics: `vdswapcov` (`pipeline/render_target/cache.cpp`), `texvalid`
    (`pipeline/texture/cache.cpp`), `dmaskip`/`dmasrc`
    (`shared_memory.cpp`), `m53swap`/`atalhoswap`/`movietex`/`atalhoplan`
    (`vulkan/texture_cache.cpp`). Existing configured probe CVARs
    (`gpu_sonda_*`, `gpu_probe_*`, `gpu_traco_*`, `gpu_log_quadros`) keep
    their own gates. `forceatalho`/`atalhotake`/startup `resolvegate` entry
    lines in `vulkan/render_target_cache.cpp` stay ungated (37 startup
    `[PROBE]` lines/session): gating them was reverted because that build
    correlated with the documented intermittent MAIN MENU -> CLASS SELECT
    `moviestop` hang, while the reverted build passed the gameplay-HUD
    harness.
  Only log emission is gated; error/function-gap diagnostics (`MISSING_FUNC`,
  `MISSING_FUNC-GARBAGE`, `FLOOD_DETAIL`, execute-not-in-table, `FATAL`,
  `Unhandled guest`, `VK_ERROR_DEVICE_LOST`, `[borderlands][state]`,
  `[borderlands][touch]`) are unconditional. Watchdog mutant/event kicks, the
  Bink pump releases and `flagkick6/7/8` guest writes,
  `BinkForceEosIfMegaIntro()`'s frameskip, `binkkick19/2` fake wait statuses,
  DPC drain, APC queueing, and the 5 s counter exchanges/resets all stay
  active. The watchdog per-tick sentinel store (`0x8BADF00D` -> `0x8397CB78`)
  is intentionally left in place: `src/load_fail_probe.cpp` also arms that
  sentinel unconditionally at movie entry outside this SDK patch, so gating
  only the SDK re-arm would not remove the trap mutation; it emits no log
  lines by itself.
  Offline checks: `python3 -B tools/check_patches.py` (`72 patch file(s)`),
  `python3 -B tools/test_android_harness.py` (72 tests OK),
  `tools/test_ab_perf_verdicts.py`, `tools/test_menu_profile.py`,
  `tools/run_log.py --self-test`, `tools/verify_run.sh --self-test`.
  Device verification (Odin3 `3961e6e`, Adreno 830, 2026-12-17): APK
  `17d5ca5377b183a29b00b231131769449618490caee2c92f1785df3425f1293b`;
  packaged `librexruntime.so` `4aecb0bd…`, `librexgpu-xenos.so`
  `90a29b65…`, `libmain.so` `57eb3c47…` (stripped-build match verified).
  Default-off 60 s MAIN MENU logcat sample: 61 `NFSMW-rex` lines/min
  (baseline 869/min during an idle locked-screen sample), 0
  WATCHDOG/`[PROBE]`/`presentador`/verbose GPU-stat lines, 12 `fps:` lines;
  `final_candidate.png` shows MAIN MENU. `TARGET=gameplay-hud`
  `GP_TIMES="3 8 15"` harness PASS (`/tmp/opencode/final_gameplay_hud3`):
  milestones `main_menu`, `class_select`, `confirm_character`,
  `post_confirm`, `gameplay_hud`; `[borderlands][state] hud_ready ...
  hp=10.0`; 0 WATCHDOG/waitN/binkpump/flagkick/semlife/threadcreate/
  presentador/verbose GPU-stat lines; 22 `fps:`; 0 MISSING_FUNC/FATAL/
  DEVICE_LOST/guest AV; 20 SDL touch markers; `bl_intro_skip=true`,
  `bl_intro_frameskip=true`, `bl_a29d08_full=true` in the effective TOML;
  config restored byte-for-byte. A diagnostic run with
  `log_gpu_probes=true` also re-emitted 329 `[PROBE]` lines
  (vdswapcov/texvalid/atalhotake/...); the TOML-enabled re-emission check
  for the other four CVARs was not completed in this session.

## 72 depth resolve shortcut scale (apply after 71)

`72-vulkan-atalho-depth-scale.patch` fixes the values the resolve shortcut
(`gpu_atalho_resolve`) writes for depth. Host depth images hold guest D24FS8
depth remapped from [0, 2) to [0, 1). The normal path undoes that when it dumps
the render target; the shortcut copied the host value unscaled, so the game read
back half the depth it wrote.

- D24FS8 -> `k_24_8_FLOAT` is doubled. BL2's `0x139EE000` depth resolve is this
  pair (`rtfmt=1 dstfmt=23` in the `atalhotake` probe).
- D24S8 -> `k_24_8` keeps factor 1.
- Mismatched pairs reinterpret the stored bits, so they go to the normal resolve.

`gpu_atalho_depth_scale` (init-only, default true) selects the fix; false restores
the unscaled copy for A/B runs. The rule is in `atalho_depth_scale.h`, covered by
`TestAtalhoDepthScale` in `tests/tier_a_tests.cpp`.

Device check (Odin 2 Portal, Adreno 740, Turnip v27.0.0-20261208-r3, 2026-12-25):
standing still at the Liar's Berg save spawn, stock UE3 settings, 30 s per cold
boot, second run of each arm in reverse order. All arms used
`gpu_readback_nonblocking=true`, `clear_memory_page_state=false` and the patch 73
values.

| Shortcut | fps | Image |
|---|---|---|
| off | 33.8 / 34.1 | correct |
| on, `gpu_atalho_depth_scale=false` | 36.5 | false ground shadow, haze, far outlines lost |
| on | 36.5 / 36.6 | matches off |
| on, `gpu_atalho_all_depth=true` | 37.4 / 37.5 | matches off |

`gpu_atalho_all_depth` stays default false; patch 61 turned it off for sliding
shadows, which this scale may explain, but only one scene and the menu were
checked. Not checked on Adreno 660 or 830.

## 73 depth experiments default off (apply after 72)

`73-depth-experiments-default-off.patch` changes the defaults of
`gpu_menu_depth_init`, `gpu_depth_no_color_steal`, `gpu_depth_frame_refresh` and
`gpu_depth_seed_far` to false, matching `android/config/m11_presenta_rb.toml`.
The launcher never writes these keys, so every user without a hand-edited
`borderlands.toml` ran with them on.

In the scene above, turning all four on (with the shortcut and
`gpu_atalho_all_depth` on) dropped 37.5 to 25.7 fps and raised transfers from 5.5
to 14.9 ms. Outlines disappeared, waterfalls drew over the character in the menu
and a false glow appeared in game. They were not measured separately. With all four
off, the menu showed no stripes on 7/7 cold boots.

`gpu_menu_depth_init` was added for intermittent menu stripes, which did not
appear in those boots on this device. Recheck on Adreno 660, where they were seen.

## 74 red/blue order in the resolve shortcut (apply after 73)

`74-vulkan-atalho-swap-endian.patch` limits the `gpu_atalho_invert_swap` flip
(patch 27) to `k_8_8_8_8` resolves with no endian swap, which is how the
frontbuffer is resolved. Ordinary render-to-texture resolves use 8-in-32, where
`copy_dest_swap` already gives the right order, so the flip exchanged red and
blue in BL2's item cards and weapon pictures: fire pistols looked blue and the
red "level too high" card looked blue.

The rule is in `atalho_swap.h`, covered by `TestAtalhoSwapRedBlue`. Checked on an
Odin 2 Portal (Adreno 740) with the same save before and after: weapon pictures
are the right colour, and the main menu and gameplay are unchanged.

## Known cosmetic differences

A reconstruction from a fresh fetch plus all 41 patches differs from the
previous on-disk tree in three places, none functional: the intentional
`gpu_readback_max_bytes` fix in `command_processor.cpp`, one blank line in
`pipeline_cache.cpp`, and one line re-wrap in `render_target_cache.cpp`.
