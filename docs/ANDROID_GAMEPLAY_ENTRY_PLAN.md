# Android Borderlands 2 Gameplay-Entry Gap Loop Plan

Repeatable workflow for unblocking the Android arm64 *Borderlands 2* path from `CLASS SELECT` -> `Confirm Character` -> gameplay entry on ReXGlue (`0.10.0` SDK + `0.11` codegen semantics backport in `android/patches/08-rexglue-codegen-0.11-semantics.patch`).

See [`AGENTS.md`](../AGENTS.md) for manifest, security, and publishing rules, and [`docs/VALIDATION.md`](VALIDATION.md) for dated run results.

## 1. Gap Recovery (Deterministic 3-Way Closure)

From the newest device log (`<outdir>/logs/borderlands_*.log`) or observed `MISSING_FUNC` addresses:

```sh
# Dry-run inspection (disassembles seeds + computes 3-way closure)
python3 -B tools/register_closure.py --log /tmp/opencode/<run>/logs/borderlands_*.log --disasm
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
bash android/codegen_goty.sh > /tmp/opencode/codegen.log 2>&1
ANDROID_HOME=/opt/android-sdk ANDROID_NDK_HOME=/opt/android-sdk/ndk/29.0.14206865 \
  JOBS=16 android/build_apk.sh install
```

Verify the newly registered symbol(s) appear as `DEFINE_REX_FUNC(sub_XXXXXXXX)` in `generated/default/borderlands_recomp*.cpp`.

## 3. Double-`A` Gameplay-Entry Test

```sh
GP_TIMES="3 8 15 25 35 45" BOOT_WAIT=30 bash tools/test_gameplay_entry.sh /tmp/opencode/<run>
```

`tools/test_gameplay_entry.sh` deterministically:
1. Ensures `bl_intro_frameskip = true` and `bl_a29d08_full = true` on device `borderlands.toml` (leaving `borderlands.toml.bak-20261121-d78` untouched).
2. Cold-boots via `tools/start_new_game.sh` (`BOOT_WAIT=30` recommended) to `CLASS SELECT`.
3. Sends `A1` (`654,1239`) -> captures `confirm_char.png`, then `A2` (`654,1239`) -> captures `gp_<t>s.png` across `GP_TIMES` (stopping early if `pidof` exits) and checks `pidof com.borderlands.recomp`.
4. Pulls the newest `borderlands_*.log` (plus rotated segments) to `<outdir>/logs/` and prints `[a29d08]`, `[d78]`, `MISSING_FUNC`, `FATAL`, `VK_ERROR_DEVICE_LOST`, and guest AV summaries.
5. Always force-stops `com.borderlands.recomp` and restores `borderlands.toml` from `borderlands.toml.bak-20261121-d78` (`cmp -s` verified) in its `EXIT` trap.

If `VK_ERROR_DEVICE_LOST` (`tu_knl_kgsl.cc:837`) occurs due to device thermal throttling, wait 60–90 s to cool down between runs. If a run wedges before `CLASS SELECT` (`binkwake ok=false` / `WATCHDOGSLEEP` with identical black frames), re-run once.

## 4. Verify & Milestone Commit

- Run deterministic post-run checks:
  ```sh
  bash tools/verify_run.sh /tmp/opencode/<run> [0xADDR ...]
  ```
- Inspect `<outdir>/ng_intro.png`, `<outdir>/confirm_char.png`, and `<outdir>/gp_*.png` visually.
- If new `MISSING_FUNC`s appear, repeat from Step 1.
- Current frontier (`1546` entries): Windshear Waste 3D intro reached through `+35 s` (`start-881-batch-r2`); next 32-function closure is queued in `borderlands_883.log`.
- On milestone completion (e.g. gameplay HUD / movement / save load), update `docs/VALIDATION.md`, run `pwsh -NoProfile -File scripts/check-publish.ps1 -All`, and commit locally (`git commit`) without pushing.
