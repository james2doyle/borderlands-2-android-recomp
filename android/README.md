# Borderlands 2 — Android arm64

An Android arm64 build of the Borderlands 2 ReXGlue recompilation: SDL3
window/input/audio, the Xenos GPU plugin on Vulkan, and the recompiled game in
`libmain.so`.

The APK contains **no game code or data**. Build it against your own extracted
copy of the game (`game/default.xex`, `game/nxeart`, `game/WillowGame/`). The
current development tree already has `game.iso` and these extracted files; see
[../game/README.md](../game/README.md). ReXGlue consumes the extracted XEX, not
the ISO.

The `goty` in manifest, gap-file, and script names is a legacy identifier; the
current Android target is Borderlands 2.

## 1. Get an Android-enabled ReXGlue SDK

The Android platform layer is not in the upstream 0.10.0 release. The build
uses the BSD-3-Clause `sdk/` tree from
[Gabrick75/fh2-recompiled](https://github.com/Gabrick75/fh2-recompiled), which
is ReXGlue v0.10.0 (commit `c94f5eb`) plus Android arm64 support (SDL shared
library, `ASharedMemory` guest memory, arm64 fibers, ANativeWindow surface,
signal-handler chaining, Android GPU driver loading) and ARM memory barriers in
the code generator.

```sh
android/fetch_sdk.sh          # clones that tree into tools/rexglue-sdk-android
```

`REXSDK_DIR` overrides the location. This script replaces the destination, so
back up local SDK work before running it.

The [Turnip BC1 rebind patch](patches/05-turnip-native-bc1-rebind.patch) preserves
the sky workaround outside the local SDK tree. To apply it to a compatible
pre-workaround SDK, run the dry run first, then apply it from the repo root:

```sh
sdk=${REXSDK_DIR:-tools/rexglue-sdk-android}
patch --dry-run --forward --fuzz=0 -d "$sdk" -p1 < android/patches/05-turnip-native-bc1-rebind.patch
patch --forward --fuzz=0 -d "$sdk" -p1 < android/patches/05-turnip-native-bc1-rebind.patch
```

`fetch_sdk.sh` does not apply the patch. It was tested against the port's
pre-M36 SDK and does not reproduce the other local rendering fixes.

The runtime hardening patches in `patches/0[1-4]-rexglue-android-*.patch` are also
required for the save/profile and Android stability fixes. Apply them after
`fetch_sdk.sh` in the order documented in
[patches/README.md](patches/README.md).

**Why this port stays on the 0.10.0 Android base (instead of rebasing to 0.11):**
Key 0.11 codegen semantics fixes (FP-to-int64 overflow clamping, atomic
compare-exchange memory ordering, and shift-carry handling) are already
backported in `patches/08-rexglue-codegen-0.11-semantics.patch`. Because the
Android platform layer lives in a 0.10.0-based fork and this port carries
extensive local runtime hardening, Turnip/Vulkan compatibility, and performance
patches on top of it, a full rebase onto 0.11 would incur high merge and
regression risk for little gain. Prefer cherry-picking individual 0.11 fixes as
patches unless an Android-enabled 0.11 tree lands a concrete fix for a blocker
that cannot be backported cleanly.

## 2. Generate the recompiled code (host)

Codegen is a host x86-64 tool and is not cross-compiled. Use the **0.10.0**
ReXGlue code generator that matches the SDK, then run the Borderlands 2 wrapper:

```sh
android/codegen_goty.sh
```

The legacy-named wrapper uses `borderlands_goty_manifest.toml` and defaults to
`tools/rexglue-sdk-android/out/linux-amd64/rexglue`; set `REXGLUE` to override
the host binary. Before touching `generated/previous`, it resolves the XEX from
the manifest and requires both the documented Borderlands 2 SHA-256 and Title ID
`0x5454087C`; a valid but different title update therefore fails closed. It then
forces a full run, writes `generated/default/` (gitignored), splits the registry,
applies required post-codegen branch fixes, and preserves unchanged timestamps
for incremental builds. Use `python3 -B tools/xex_info.py --manifest
borderlands_goty_manifest.toml` for a read-only identity inspection without
codegen.

## 3. Build and install

```sh
ANDROID_HOME=/opt/android-sdk \
ANDROID_NDK_HOME=/opt/android-sdk/ndk/29.0.14206865 \
  android/build_apk.sh install
```

The script configures the NDK toolchain (arm64-v8a, API 29, `armv8.2-a`,
16 KB pages), builds `libmain.so`, `librexruntime.so`, `librexgpu-xenos.so`,
`libSDL3.so`, compiles SDLActivity + `BorderlandsActivity`, and packs/signs
the APK. Output: `build/android/borderlands.apk`.

## 4. Put the game on the phone

The app reads its data from its external files directory, so no storage
permission is needed. Push the complete extracted directory, then start the app:

```sh
android/push_game.sh
```

Pass `--no-start` to copy without launching. The script pushes all of `game/`,
fixes read permissions, and by default restarts the activity.

`HOME`, `XDG_DATA_HOME`, `TMPDIR` and `REX_APP_FOLDER` are set by the activity;
config, saves, shader cache and logs land under
`.../files/home/`. Watch progress with `adb logcat -s Borderlands SDL ReXGlue`
and the files under that folder. Use `android/run_test.sh 45` to capture a
screenshot and logs under `artifacts/android/`; it force-stops the app and clears
logcat, and the capture itself is not proof that the title screen was reached.
For automated NEW GAME navigation, complete run-log collection, config restoration,
and milestone verdicts, use the [state-driven gameplay-entry harness](../docs/ANDROID_GAMEPLAY_ENTRY_PLAN.md#3-state-driven-gameplay-entry-test).

## 5. Creating a signed release

Release APKs are built and signed **locally** (where `game/default.xex` already
lives for codegen) and uploaded to GitHub Releases with `gh`. Using a single
persistent release keystore ensures Android allows in-place upgrades over
previous releases without wiping `files/game/` or saves.

1. **Generate a release keystore once** in the repo root (`release.jks` is
   gitignored and blocked by `scripts/check-publish.sh` — never commit it):

   ```sh
   keytool -genkeypair -v -keystore release.jks -alias borderlands \
     -keyalg RSA -keysize 2048 -validity 10000
   ```

2. **Tag and push the release commit:**

   ```sh
   git tag v1.0.0
   git push origin v1.0.0
   ```

3. **Build, sign, and publish to GitHub Releases:**

   ```sh
   ANDROID_HOME=/opt/android-sdk \
   ANDROID_NDK_HOME=/opt/android-sdk/ndk/29.0.14206865 \
     bash android/release_apk.sh v1.0.0
   ```

`android/release_apk.sh` runs `tools/run_java_tests.sh` and
`scripts/check-publish.sh --all`, prompts for the `release.jks` password
interactively, signs `build/android/borderlands.apk`, writes its `.sha256`, and
creates (or updates) the GitHub Release via `gh`. Override defaults with
`ANDROID_KEYSTORE`, `ANDROID_KEY_ALIAS` (default `borderlands`),
`ANDROID_KEYSTORE_PASS`, and `ANDROID_KEY_PASS` if needed.

## GPU

The game starts with `--gpu_plugin=xenos` (the emulated Xbox 360 GPU). On
Adreno GPUs, install a custom Mesa Turnip driver `.zip` (for example from
[Banners-Turnip Releases](https://github.com/The412Banner/Banners-Turnip/releases),
such as `Turnip-v27.0.0-20261208-r3.zip`) via the first-run prompt, the in-app
Settings overlay, or `adb`:

```sh
adb push Turnip-v27.0.0-20261208-r3.zip \
  /sdcard/Android/data/com.borderlands.recomp/files/drivers/
```

On the next launch the activity extracts `libvulkan_freedreno.so` from the
newest `.zip` under `files/drivers/` into app-private storage and passes the
SDK's `--android_gpu_driver_*` cvars. Avoid older Rutabaga Mesa 26.3 builds
(`Turnip-Rutabaga-v3.zip`), which hit `VK_ERROR_DEVICE_LOST` and broken visuals
under the experimental UE3 overrides. An already extracted driver takes
precedence over the ZIP check. For a reversible stock comparison, stop the app,
back up and temporarily move both any driver `.zip` and the private
`files/drivers/turnip/libvulkan_freedreno.so`, and verify the loaded driver in
the Vulkan log. Do not clear app data to switch drivers.

**Mobile Vulkan compatibility pins.** The activity pins
`--no-vulkan_require_geometry_shader` and
`--no-vulkan_require_fill_mode_non_solid` on the command line. Command line
outranks `borderlands.toml` (`kCommandLine` > `kConfig`); these flags are
`kInitOnly`, and this app performs no runtime override. Many mobile GPUs lack
`geometryShader`, and `fillModeNonSolid` is unreliable on mobile, so requiring
either can reject the phone GPU; the SDK falls back to emulated primitives /
solid fill when a feature is absent (not device-verified here). No extra
`borderlands.toml` key or SDK patch is added for these keys. Present-mode
selection (`vulkan_allow_present_mode_*`), `video_mode_refresh_rate` (default
60 Hz, restart-required) and `fps_cap` (not implemented in this SDK) are
intentionally **not** pinned here: this port carries its own measured
Turnip/presentation patches (see `patches/06-*`, `patches/09-*`,
`patches/14-*`, `config/m11_presenta_rb.toml`) and tunes them with
`tools/ab_test.py`.

## Performance experiments

- `vulkan_pipeline_creation_threads` controls Vulkan pipeline compilation
  concurrency (`-1` auto, `0` synchronous, positive values cap worker threads).
- `vulkan_pipeline_pressure_log=true` enables bounded queue-depth and compile
  latency logs after applying `patches/09-vulkan-pipeline-pressure.patch`.
- `perf_baseline=true` enables the Phase 0 frame/cache/pipeline/descriptor/upload
  counters from `patches/12-performance-phase0-baseline.patch`. It is default-off
  and writes one aggregated line every 30 seconds. Touch updates and non-repeated
  Android key-down events feed input-to-present sampling. Approved pre-driver
  environment variables are captured in app-private `home/driver.env`.
- `bl_thread_placement=true` moves only named light helper threads to the
  sysfs-detected little CPU cluster. It does not pin the game, renderer,
  streaming, or pipeline threads.

Use the one-CVAR ABBA runner for device comparisons, for example:

```sh
python3 -B tools/ab_test.py \
  --cvar vulkan_pipeline_creation_threads --treatment-value 1 \
  --pairs 2 --cooldown 90 --out /tmp/ab_pipeline_threads
```

The harness enables pipeline-pressure logging in both arms and restores the
original device TOML afterward.

## Current menu graphics

With the clean-EDRAM test settings and the BC1 rebind workaround above, the
Turnip build shows the 3D Claptrap's Place backdrop and cloudy sky without the
vertical stripes. This was verified on an M2102K1AC / `mars` (Adreno 660,
Mesa Turnip `git-b00479181d`) with texture probes off. As of 2026-11-20 the
device also runs the M53 present fix (`gpu_cor_presenta_rb_swap`): the game's
declared `(B,G,R)` present-fetch swizzle is compensated in the gamma shader
because this packaged Turnip build does not apply view component swizzles,
which had globally exchanged red and blue at present (the "blue hue"; fixed
and user-confirmed to match the PC version — see the Milestone 53 entry in
`docs/VALIDATION.md`). The pre-fix cyan-stipple observations need
re-evaluation through the corrected present; the glacier-wall dots were not
rechecked at a matching camera angle. The verified device profile is now
[m11_presenta_rb.toml](config/m11_presenta_rb.toml) (the M36 menu profile
plus the present fix) used as the device's `files/home/borderlands.toml` to
reproduce these results. It's a device test profile, not an APK build
prerequisite or a default for other devices. See the
[device test baseline](../docs/VALIDATION.md#android-menu-test-baseline-device-30c1f958)
for cleanup and verification.

## Borderlands 2 gameplay checkpoint (2026-11-15)

Historical Turnip checkpoint recorded under serial `30c1f958`; see above for
the current device identification:

- On Turnip, START dismisses Attract, a second START opens the menu, and the
  relocated A selects NEW GAME. The stock Vulkan driver showed a blue screen
  in that comparison; it was not a working rendering baseline.
- MegaIntro opens and plays; the TEMP frameskip (`BinkForceEosIfMegaIntro` in
  `librexruntime.so`) jumps to the last frames for fast iteration. Input and
  audio callbacks flow.
- The post-movie NEW GAME load is the blocker, not the movie. The
  `0x82A29D08` accessor (virtual method via `[object+0x90]`, LR `0x824450D4`)
  must write `[object+0x94]` into the script frame. With the manifest trap, the
  VM spins on bytecode opcode 22; with the accessor registered, it advances
  about `0xF3` bytes and hits opcode 4, producing `Unknown code token %02X`
  (`UnCorSc.cpp:761`) and then the deliberate write-`0x3` trap.
- The XEX is Version 2 / BaseVersion 2 (TitleID `0x5454087C`) and matches the
  main XEX in the same ISO. The opcode-4 path is a script-package/VM mismatch
  symptom, not a movie/streaming handshake. `0x82A29D08` remains deliberately
  unregistered in the tracked manifest.
- The menu already contains a `My First Gun` save; loading it directly is the
  next bypass test for gameplay, save/load, and menu round trips.
- ADB went offline after the fatal on this run. The manifest keeps
  `0x82A29D08` unregistered. The APKs from this checkpoint predate the Nov 16
  rendering work; see the completion plan before selecting a save-load test APK.
- Authoritative details, evidence paths, and the cleanup list are in
  `docs/ANDROID_BORDERLANDS2_COMPLETION_PLAN.md`.

## Borderlands 2 bring-up (earlier 2026-11-11 baseline; historical)

The live manifest is the legacy-named `borderlands_goty_manifest.toml`; run
`android/codegen_goty.sh`, then `android/build_apk.sh install`. Runtime
`MISSING_FUNC` addresses are added incrementally as `[entrypoint.functions.*]`
entries; heap/garbage values (`0x0`, `0x94...`, `0x417A95A5`) must not be
registered. Subagents are capped at 8 and must all finish before new ones
start.

- Frontbuffer: `0x1F5F8000` is the VdSwap fetch (physical, 1280x720 fmt6);
  `0x12F18000` is offscreen color RT; `0x139EE000` is depth RT.
- At 1280 `fetch_pitch 40 == rb_align 40` (`mismatch=0`); the width-ceil
  path only fires on non-32-aligned widths (322x182, 140x172, 16x16).
- Dump ownership: `ownership_ranges_` comes only from `Update` draws, so a
  copy-only final resolve is normally empty. `TryResolveCopyDirectly` /
  `DumpRenderTargets` empty → `return true` (EDRAM authoritative);
  `RenderTargetCache::PrepareHostRenderTargetsResolveCopy` is probe-only
  (query `GetResolveCopyRectanglesToDump`, no mint/`ChangeOwnership`).
- 2026-11-11 baseline (APK `03a4ccf1...`): no `MISSING_FUNC`; presents
  continue ~30 Hz on the static frontbuffer but the guest fps counter is
  frozen at 29.7 (149 frames) — content stall, not a crash or render-loop
  death. Screenshot: pale-yellow striped bands on black.
- Instrumented APK `acbf633d...` (2026-11-11 09:49) verifies: the guest
  requests `D:\WillowGame\CookedXbox360\Menumap.xxx` directly
  (`[borderlands][probe] NtCreateFile disp=1 ... -> 0x00000000`); the
  `.umap` rewrite never fires; `_INT.bik`/`Attract.bik` open OK; the
  `0x8394D078` gate-wait probes never fired; GPU draws stayed heavy
  (~910–930/frame, ~9–11 fps) while the 60 s screenshot was solid black.
  This APK also compiles the 2026-11-11 09:15 SDK render-target-cache
  edits (unreviewed); the SDK `[PROBE][wait1]` spam was throttled to the
  first 10 calls in `xboxkrnl_threading.cpp` (local SDK edit).
  `android/build_apk.sh` compiles the SDK sources into `librexgpu-xenos.so`,
  so project-only rebuilds pick up SDK edits too — check packaged strings/
  BuildID before interpreting a run.
- The device `borderlands.toml` trace/dump cvars (`gpu_traco_*`, `gpu_log_cargas_texturas`,
  `gpu_traco_despejo_extra`, `gpu_teste_sem_recarga_apos_s`) were disabled 2026-11-11 (backup
  `borderlands.toml.trace-bak-20261111`) and a 90 s trace-off run reproduced the same black
  stall; they were not the cause. Current toml keeps only `gpu_log_cargas_texturas = 30`
  (Bink YCbCr probe). The ~41 GiB `traco_despejo/` dumps on device predate this (128 GB free).
  `run_test.sh` pulls ALL of `files/home/borderlands/logs/` (1264 files / 5.2 GB before
  pruning); keep it pruned to the last two runs or every pull takes ~3 min.
- Resolved by diff vs pristine `/tmp/fh2/sdk` (commit `6f88eec`): the 2026-11-11 09:15
  render-target-cache edits are neutral in the active path (probe-only
  `PrepareHostRenderTargetsResolveCopy`; atalho pitch edit gated by
  `gpu_atalho_resolve=false`; empty-direct-resolve `true` skips only a no-op dump). No RT A/B
  rebuild needed. Stripes-vs-black was capture timing (45 s heavy phase vs post-collapse).
- Current blocker: guest opens `Attract.bik`, Bink IO streams indefinitely, but 0 Bink YCbCr
  texture loads (`[cargas]`), GPU collapses to 3 draws/frame on a static black frontbuffer,
  guest audio callbacks stay 0, DPCs queued 0. Turnip device-lost aborts are flaky (1/5 runs:
  KGSL `VK_ERROR_DEVICE_LOST` → `FatalError`, symbolized). Next: guest-tid-targeted wait probe
  for Bink tids (19 BinkAsy2, 25 Bink Snd, 26 Bink IO).
- Bink mechanism (probed, APKs `4bfb7255`→`134a5b25`, SDK probes still in tree): one
  semaphore ping-pong cycle (producer tid 22 ↔ consumer tid 19), then tid 22 poll-spins
  (timed waits) while tid 19 parks infinite. Movie-bypass (refusing Attract.bik) was tried
  and **rejected/reverted**: guest then blocks with no presents at all, so UE3 does not
  continue on movie-open failure. Current APK `9d59f7e6...` (probes in, bypass out).
- Mount-gate pre-signal is now opt-in: the `XamTaskSchedule_guarded` pre-signal of
  gate event `0x8394D078` (`src/xam_mount_shadow.cpp`) defaults off
  (`bl_mount_presignal=false`). When enabled it fires before callback `sub_8319ED28`
  stores `message+16`, so the gate can read stale mount status. Gate-wait probes never
  fired in any run so far; the gate is not in the current path — deprioritized until a boot/mount
  progress review. The `0x400088CC` work-queue kick is gated to the known
  `sub_82E6F1B8` caller and an event-typed object (`bl_workqueue_kick`); it is off by default after the 2026-11-27 promotion.
- `ANDROID_NDK_HOME` must point at the versioned NDK folder
  (`$ANDROID_HOME/ndk/29.0.14206865`), not the `ndk/` root, or
  `android/build_apk.sh` fails its prerequisite check.
- Detailed per-run evidence and timelines live in
  `artifacts/android/iterations.md` (not committed). Project hooks live
  in `src/` (see top-level README) and are wired via
  `CMakeLists.txt` + `android/app/src/main/cpp/CMakeLists.txt`.
- Back up `tools/rexglue-sdk-android/` with `cp -a` before SDK edits;
  `android/fetch_sdk.sh` wipes local edits. Avoid `pm clear` without a
  data-restore plan (it wipes caches).

## Legal

Borderlands 2 is © Gearbox Software / 2K. No game code or data is distributed.
The ReXGlue SDK is BSD-3-Clause; SDL3 is zlib; the Android plumbing is
BSD-3-Clause from the gow2/fh2 ports.
