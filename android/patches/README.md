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
