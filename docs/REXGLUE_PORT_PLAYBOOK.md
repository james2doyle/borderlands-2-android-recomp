# ReXGlue 0.10.0 Port Playbook (Xbox 360 → Windows/Android)

Sections 0–10 record the historical **Borderlands 1** Windows bring-up from 2026-10-31 (CDT).
Goal: the next title should go from "XEX on disk" to "boots and plays" in **a few build cycles, not dozens**.

> **Current scope:** the active project target is **Borderlands 2**. Use section 11 and
> [android/README.md](../android/README.md) for current Android notes. Borderlands 1 hashes,
> function addresses, gap sets, and runtime results in sections 0–10 are historical examples,
> not Borderlands 2 validation data.

Legend: **[verified]** = observed during the documented bring-up. **[inferred]** = reasoned/expected, not directly tested.
Companion kit (scripts, hooks, templates): `<ReXGlueKit>  (in this repo: tools\gaps, src\ hooks, scripts\launch_test.ps1)\`.

---

## 0. TL;DR fast path (do these in order)

```powershell
# --- variables (PowerShell 7; redefine in every new shell) ---
$P   = 'C:\path\to\MyTitlePort'                     # project root
$KIT = '<path to ReXGlueKit, or this repo''s tools folder layout>'
$R   = "$P\tools\rexglue-sdk-bin\win-amd64\win-amd64\bin\rexglue.exe"
$env:PATH = "C:\Program Files\LLVM\bin;$env:PATH"
```

1. **Prereqs check** (§1). LLVM clang/lld at `C:\Program Files\LLVM\bin`, CMake ≥ 3.25, Ninja, Python 3 + `cryptography`.
2. **SDK**: unzip the official v0.10.0 Windows zip into `$P\tools\rexglue-sdk-bin\win-amd64\` and check its sha256 (§1). Never edit the SDK binaries.
3. **Project skeleton**: run `rexglue init` (Borderlands was init-ed before this session; check the args with `& $R init --help` **[inferred]**). It generates `generated/rexglue.cmake`, `src/main.cpp` and `src/<name>_app.h`. Then:
   - Copy `$KIT\templates\CMakePresets.json` over the generated presets. The generated ones lack LLVM/LLD/prefix-path **[verified]**.
   - Replace CMakeLists with `$KIT\templates\CMakeLists.txt` (rename `mytitle`). It must keep `GPU_PLUGINS xenos`.
   - Copy the 3 hooks from `$KIT\hooks\` into `src\` **before the first build**. They fix SDK bugs, not title bugs (§5).
   - Manifest: follow `$KIT\templates\manifest_snippet.toml`. Overrides go **only** under `[entrypoint.functions.*]` or an include.
4. **First codegen, verbose** (~5–6 min on Borderlands). Fix any `UnresolvedCall 0xX from 0xY` by adding `[entrypoint.functions.0xX]`:
   ```powershell
   New-Item -ItemType Directory -Force "$P\artifacts\codegen","$P\artifacts\build","$P\artifacts\gaps" | Out-Null
   & $R --log-level debug --log-file "$P\artifacts\codegen\run1.log" codegen "$P\mytitle_manifest.toml" --ignore-stamp
   ```
   The global flags go before the subcommand **[verified form]**. Check `& $R --help` if the CLI differs.
5. **Gap pass, BEFORE the first launch**. This is the single biggest saving (§4):
   ```powershell
   python "$KIT\gaps\xex_extract.py"    "$P\game\default.xex" "$P\artifacts\gaps\default_image.pe"
   python "$KIT\gaps\gap_candidates.py" --codegen-log "$P\artifacts\codegen\run1.log" --out "$P\artifacts\build\gap_candidates.csv"
   python "$KIT\gaps\finalize.py" --image "$P\artifacts\gaps\default_image.pe" --candidates "$P\artifacts\build\gap_candidates.csv" `
          --out-toml "$P\functions_gaps.toml" --out-csv "$P\artifacts\build\gap_classification.csv"
   ```
   Add `includes = ["functions_gaps.toml"]` under `[entrypoint]`, then re-run codegen.
6. **Configure and build once** (~12–13 min full build on Borderlands, relwithdebinfo):
   ```powershell
   Set-Location $P
   cmake --preset win-amd64-relwithdebinfo
   cmake --build --preset win-amd64-relwithdebinfo
   ```
   Only one cmake/ninja/clang at a time. Check `Get-Process ninja,clang*,cmake -ea 0` first.
7. **First launch, with logging and dumps already on** (`crash_dump.cpp` is in, flush interval 1 s):
   ```powershell
   & "$KIT\scripts\launch_test.ps1" -Exe "$P\out\build\win-amd64-relwithdebinfo\mytitle.exe" -GameDir "$P\game" -Secs 90
   ```
   The script never kills by default. If a human may be playing, **do not** pass `-KillOnTimeout`.
8. **Crash?** Match the signature in §6. Fix in batch, not one address at a time.

---

## 1. Toolchain and environment prerequisites

| Item | Where / version | Notes |
|---|---|---|
| ReXGlue SDK | v0.10.0 Windows bin: `https://github.com/rexglue/rexglue-sdk/releases/download/v0.10.0/rexglue-sdk-0.10.0-win-amd64.zip` | sha256 `ad4485da853fbe932e9f5dbb643f9b5fe85dc73775ebbad4df6879fe6df0c11b`, 44,751,910 B. Extract under `tools\rexglue-sdk-bin\win-amd64\` → `...\win-amd64\win-amd64\bin\rexglue.exe` (nested folder as on Borderlands). **[inferred]** that the Borderlands local copy is byte-identical to this asset (version + date match). Nightlies exist up to 0.10.0.24 (2026-10-02). Don't switch mid-port. |
| SDK source (for reading bugs) | `github.com/rexglue/rexglue-sdk` @ `c94f5eb` (2026-08-21), kept in `tools\rexglue-sdk` | Read-only reference: `src/kernel/xam/*.cpp`, `src/input/*`. |
| LLVM | `C:\Program Files\LLVM\bin` (clang, clang++, lld, llvm-objdump, llvm-readobj) | The presets hard-code this path. |
| CMake ≥ 3.25, Ninja | on PATH | Presets use the Ninja generator. |
| Windows SDK / VS Build Tools C++ | installed | **[inferred]** needed for clang's Windows headers/libs; it was present on the dev PC. |
| Python 3 + `cryptography` | `pip install cryptography` | Only `xex_extract.py` needs it (46.0.4 was used). |
| git, gh | `C:\Program Files\Git\cmd\git.exe`, `C:\Program Files\GitHub CLI\gh.exe` | Not needed for the build. |
| ripgrep | **not installed** on the dev PC | Use `Select-String`. |

Runtime flags that matter (pass to the exe):
`--game_data_root=<game dir>` `--gpu_plugin=xenos` `--log_level=debug` `--log_flush_interval=1`
Logs land in `<exe_dir>\logs\<name>_NNN.log`.

---

## 2. Manifest rules and gotchas

- **Top-level `[functions]` in the main manifest is silently ignored** **[verified]**. The loader only hands the `[entrypoint]` table to the recompiler. Use one of:
  - `[entrypoint.functions.0x830779A0]` + `name = "sub_830779A0"` in the main manifest, or
  - `[entrypoint] includes = ["functions_gaps.toml"]`, where the included file uses plain `[functions.0xADDR]` tables **[verified, 178 entries]**.
- Name every added function `sub_<ADDR>` (8 hex digits, upper case) to match analyzer naming.
- `game_root = "game"` and `file_path = "game/default.xex"` are relative to the manifest. The XEX file name is case-insensitive on Windows; Borderlands has `Default.xex`.
- Codegen sources: `UnresolvedCall 0xTARGET from 0xSITE` = a call target the analyzer didn't discover. Add TARGET to the manifest.
- `--ignore-stamp` forces regeneration. Without it, codegen may skip when the stamp matches **[inferred from flag name]**.
- CMake also runs codegen itself through the `<name>_codegen` custom target in `generated/rexglue.cmake`, whenever the manifest changes.
- **Never hand-edit `generated/`.** Every fix goes into the manifest, an include, or `src\`.

---

## 3. Build config templates

`$KIT\templates\CMakePresets.json` (copied from Borderlands, title-agnostic). The key part of `windows-base`:

```json
"generator": "Ninja",
"binaryDir": "${sourceDir}/out/build/${presetName}",
"environment": { "PATH": "C:/Program Files/LLVM/bin;$penv{PATH}" },
"cacheVariables": {
  "CMAKE_C_COMPILER":   "C:/Program Files/LLVM/bin/clang.exe",
  "CMAKE_CXX_COMPILER": "C:/Program Files/LLVM/bin/clang++.exe",
  "CMAKE_LINKER_TYPE":  "LLD",
  "CMAKE_PREFIX_PATH":  "${sourceDir}/tools/rexglue-sdk-bin/win-amd64/win-amd64"
}
```

Presets: `win-amd64-debug|release|relwithdebinfo` (+ linux/mac/arm64 variants). Borderlands used **relwithdebinfo**, which gives PDBs for mapping crashes.

`$KIT\templates\CMakeLists.txt`: cmake 3.25, C++23, `include(generated/rexglue.cmake)`, sources = main + the 3 hooks, `add_executable(<name> WIN32 ...)`, then **`rexglue_setup_target(<name> GPU_PLUGINS xenos)`**.
- Without `GPU_PLUGINS xenos`, `rexgpu-xenosrd.dll` is not copied next to the exe **[verified]**.

`generated/rexglue.cmake` facts:
- `include()`s `generated/default/sources.cmake` **only if that file exists at configure time**.
- On a fresh tree, run codegen *before* the first `cmake --preset`. Otherwise, re-run configure after the codegen target has produced the sources **[inferred from the file's logic]**.
- The SDK is found via `find_package(rexglue 0.10.0 CONFIG)` on `CMAKE_PREFIX_PATH`, or via `-DREXSDK_DIR=<source tree>`.

Timings on the dev PC **[verified]**: codegen 311–330 s; full build ≈ 12.6 min; incremental (hooks only) much faster.

---

## 4. Gap-function discovery (do it before the first launch)

**Why:** the 0.10.0 analyzer misses functions that are only reached indirectly:
- vtable / function-pointer-table targets
- code that follows a `bctr` (jump-table or tail-call ends)

At runtime each one becomes `[FATAL] Call to invalid or unregistered function at guest address 0x…`, and you get **one crash per address, per launch**. On Borderlands two were fixed by hand at about 20 min each (codegen + build + launch). The batch pass then registered 178 more in one cycle, and the game ran.

Pipeline (kit `gaps\`, all read-only on inputs):

| Step | Script | In → Out |
|---|---|---|
| 1 | `xex_extract.py <xex> <pe>` | Decrypts (retail key, then devkit zero key) and decompresses (basic compression, type 1) → flat PE. LZX (type 2) is **not** supported. Output is the game's code: keep it private. |
| 2 | `gap_candidates.py --codegen-log run.log --out gap_candidates.csv [--min-gap 8]` | Parses `FunctionNode 0xADDR (sub_X): DISCOVERED with N blocks, M instructions` (first occurrence per address). Gap = next.start − (start + 4·M). Columns `"prev","gapStart","gap","next"` (hex without 0x; gap in bytes). |
| 3 | `classify.py --image pe --candidates csv --out cls.csv [--watch ADDR…]` | Labels each gap padding / data / code and lists candidate starts with high/medium/low confidence. Evidence used: `.pdata`, pointers in data sections, `lis`+`addi/ori` pairs, direct `b/bl`, prologue. Useful alone for eyeballing. |
| 4 | `finalize.py --image pe --candidates csv --out-toml functions_gaps.toml --out-csv gap_classification.csv [--import-range LO-HI] [--ptr-hi HEX] [--watch …]` | Imports `classify.analyze()`. A segment is registered only when (a) it is referenced from outside, i.e. a data pointer with a pointer neighbour, a `lis/addi`, or a branch from outside the gap, (b) all its words are valid, and (c) it starts after a terminator or padding. XEX import thunks are auto-detected (record words + `mtctr r11; bctr`). |

**Kit self-test [verified 2026-10-31]:** on the Borderlands `run2.log` and image, the kit gave:
- `gap_candidates.csv`: **byte-identical** to the original (452 rows)
- the same **178** `[functions.*]` addresses as the shipped `functions_gaps.toml`, with both auto-detected and explicit `--import-range 83346620-83347C00`

Borderlands numbers, for scale: 61,153 discovered functions; 452 gaps ≥ 8 B (32,148 B). Segment classes: 178 function, 154 continuation, 288 unreferenced-code; 13 padding gaps; 1 import-thunk gap.

Review before trusting:
- `unreferenced-code` segments are **not** registered. If a runtime FATAL names one, add it by hand under `[entrypoint.functions]` and report it as a heuristic miss.
- 4-byte gaps are skipped (`--min-gap 8`). Borderlands had 87 non-zero 4-byte gaps; none were ever hit **[verified: no FATAL after the batch]**.
- Virtual-call thunks (`lwz r11,0(r3); lwz r11,off(r11); mtctr r11; bctr`) ARE functions. An earlier, looser auto-detector wrongly dropped 11 of them at 0x82C9B050..; the kit now requires opcode-0 record words before the `mtctr`.

Where a runtime FATAL address sits: `Select-String artifacts\build\gap_classification.csv -Pattern <ADDR>` shows its gap and verdict.

---

## 5. Known SDK 0.10.0 bugs — apply these project-side workarounds proactively

All three hooks shadow an SDK export at link time. The exe defines `__imp__<Name>` itself, which wins over the `rexruntimerd.dll` export (`REX_EXTERN` is plain `extern "C"`, not dllimport). The hook then forwards to the SDK's unchanged, exported `rex::kernel::xam::<Name>_entry`:

Dynamic ordinal lookups (`XexGetProcedureAddress`) do not go through the import table, so `src/hook_registry.cpp` also swaps the PPC function registry entries. It runs from `BorderlandsApp::OnPostInitLogging()` and logs a warning when the registry is empty. `GetPPCFuncRegistry()` is a header inline with module-local storage: on the Windows EXE/DLL split the EXE copy can be separate from `rexruntimerd.dll`'s populated copy, in which case only direct imports are hooked. Check for that warning before trusting a dynamic-lookup fix.

```cpp
namespace rex::kernel::xam { u32 XamInputGetState_entry(u32, u32, ppc_ptr_t<rex::input::X_INPUT_STATE>); }
REX_HOOK_RAW(__imp__XamInputGetState) {
  std::lock_guard<std::mutex> lock(InputLock());
  rex::ppc::HostToGuestFunction<rex::kernel::xam::XamInputGetState_entry>(ctx, base);
}
```

Types: `mapped_string`, `mapped_void`, `mapped_u32` are global aliases; `ppc_ptr_t<T>` is the typed guest pointer.

To check that the shadowing took effect, inspect the exe's imports:
`llvm-readobj --coff-imports out\build\win-amd64-relwithdebinfo\<name>.exe | Select-String XamInput`
- If the hooked name is still imported from rexruntimerd, the hook isn't linked.
- **[inferred]**: the exact expected output wasn't saved. Also check that the log shows the hook's one-time `[port] ... hook active` line.

| # | Bug | Symptom | Kit fix |
|---|---|---|---|
| 1 | `InputSystem::GetState/SetState/GetCapabilities/GetKeystroke` call `RefreshDevices()` on every call, rebuilding `devices_` with no lock. Xenia locks; ReXGlue dropped it. | AV at **`rexruntimerd.dll+0x1211d1`** in `std::_Destroy_range<allocator<rex::input::DeviceInfo>>` during intro movies (multi-threaded XInput polling) **[verified]** | `src/xam_input_lock.cpp`: one `std::mutex` around the six XamInput imports (Capabilities/Ex, GetState, SetState, GetKeystroke/Ex). |
| 2 | `xeXamContentCreate` captures `root_name.value()` (a `string_view` **into guest memory**) in a deferred lambda. The game reuses the buffer before the dispatch thread runs. | `[FATAL] Dispatch thread: deferred completion threw 'Invalid UTF-8'` when loading a save (main menu → Single Player) **[verified fixed]** | `src/xam_content_guard.cpp`: copies/interns the root name into process-lifetime storage and forwards with a stable host pointer (guest address kept). It logs and warns on non-UTF-8 input. Covers `XamContentCreateEx`, `XamContentCreate`, and `XamContentCreateInternal` (all share `xeXamContentCreate`). |
| 3 | `REX_FATAL` terminates without raising an SEH exception, and WER was disabled machine-wide (HKLM). | Silent exits with no dump. | `src/crash_dump.cpp`: an unhandled-exception filter writes `<exe_dir>\crashdumps\<exe>_<time>_<pid>_<tid>.dmp`; `BORDERLANDS_FULLDUMP=1` gives full memory. Concurrent faults wait for the first dump to finish. It does **not** catch REX_FATAL, so always run with `--log_flush_interval=1` to get the FATAL line on disk. |

**[inferred]** Other deferred XAM completions in `src/kernel/xam/*.cpp` may capture `mapped_string::value()` the same way. Grep the SDK source for `= .*\.value()` inside lambda captures when a title shows a FATAL from the dispatch thread.

---

## 6. Debugging recipes by crash signature

### 6.1 `[FATAL] Call to invalid or unregistered function at guest address 0xADDR`
1. `Select-String artifacts\build\gap_classification.csv -Pattern ADDR`. If the gap pass wasn't run yet, run it (§4) rather than fixing this one address.
2. If it's listed as continuation or unreferenced-code, check the bytes: prologue? Does the previous function end in `bctr`/`blr`?
3. Add `[entrypoint.functions.0xADDR]` (`name = "sub_ADDR"`) with a comment saying where it came from.
4. Run codegen, then build. Before relaunching, scan the log for *all* FATAL lines.

### 6.2 Access violation inside `rexruntimerd.dll` (or `rexgpu-*.dll`)
1. Get the module offset. The minidump from `crash_dump.cpp` works; so does the Windows Event Log "Application Error" entry (offset field).
2. Map it with the PDB that sits beside the DLL in the SDK `bin`:
   ```powershell
   $D = "$P\tools\rexglue-sdk-bin\win-amd64\win-amd64\bin\rexruntimerd.dll"
   llvm-objdump -d --symbolize-operands --start-address=0x1801211a0 --stop-address=0x180121200 $D   # imagebase + offset
   ```
   - The DLL image base comes from `llvm-readobj --file-headers $D` (ImageBase).
   - **[inferred, untested]** `llvm-symbolizer --obj=$D 0x<imagebase+offset>` should print function + file:line directly from the PDB.
3. Read the matching source in `tools\rexglue-sdk`. If the bug is in the SDK, work around it project-side (hook/shadow an export). Do **not** patch the SDK binaries.

### 6.3 `[FATAL] Dispatch thread: deferred completion threw '<what>'`
- This is a C++ exception from an SDK deferred lambda: async XAM/IO completions (`CompleteOverlappedDeferredEx`). No dump will be written.
- Find the last `[port]` or XAM log lines before it. `--log_level=debug --log_flush_interval=1` is mandatory, or the tail is lost.
- Suspect captured `string_view`s / guest pointers that outlive the call (bug #2 pattern). Fix by shadowing the export and passing stable copies.

### 6.4 Exits with no log tail
- You forgot `--log_flush_interval=1`; logs are buffered.
- Also check `<exe_dir>\crashdumps\`, and Event Viewer → Windows Logs → Application.

---

## 7. Benign warnings (ignore; counts from Borderlands log `borderlands_011.log`) [verified]

| Count | Line | Why harmless |
|---|---|---|
| 58 | `[NtCreateFile] FAILED` | Game probes optional movie/localized variants. |
| 6 | error `Unimplemented XLIVEBASE message` | Xbox Live, offline. |
| 3 | `XNetLogonGetTitleID STUB` | Networking stub. |
| 2 | `ResolvePath(UPDATE:\) failed - device not found` / 2× `VFS 'UPDATE:\' -> [no device]` | No title update mounted. |
| 2 | `NetDll_getsockopt STUB` | Networking stub. |
| 1 | SDL `gamecontrollerdb.txt` missing | Default mappings are used. |
| 1 | `VFS 'ShaderDumpxe:\CompareBackEnds'` | Debug shader path. |
| 1 | `XamShowAchievementsUI STUB` | UI stub. |
| debug | XMA `Write to unknown register (0601)`, `GetProcAddressByOrdinal` | Noise at debug level. |

---

## 8. What wasted time and usage on Borderlands, and the fix

1. **Fixing unregistered functions one at a time.** Each one cost codegen (~5.5 min), build, launch and log read. → Run the gap pass (§4) **before the first launch**.
2. **Manifest entries under top-level `[functions]`** were silently ignored, which cost one full codegen cycle. → Use `[entrypoint.functions.*]` / includes from the start.
3. **Default presets** (no LLVM, LLD or prefix path) and **missing `GPU_PLUGINS xenos`** each cost a configure/build/launch cycle. → Start from the kit templates.
4. **No crash data on the first crashes**: WER was disabled, logs were unflushed, and REX_FATAL writes no dump. → Ship `crash_dump.cpp` and always launch with `--log_flush_interval=1`.
5. **Rediscovering SDK bugs from symptoms** (input race, async save root name). → Apply the hooks in §5 on day one, since they are title-independent.
6. **Killing an interactive session.** Launch 7 (≈19:30 CDT) was force-killed by the test script at 75 s while the maintainer was playing. → `launch_test.ps1` now leaves the game running by default. If a human may be at the keyboard, either skip interactive tests or announce them visibly, and never `-KillOnTimeout`.
7. **Huge logs in tool output.** A 3 MB log (`_013.log`) interrupted a histogram run. → Histogram with `Select-String` on the smaller log, or `Group-Object` over pattern matches only; never print whole logs.
8. **Overlapping builds.** → One cmake/ninja/clang at a time. Before rebuilding, check that no `<name>.exe` is running, because the linker can't overwrite a running exe.

---

## 9. Open items (Borderlands)

- **Reload-from-menu test**: boot, intro, gameplay and the first save load are verified. *Quit to main menu → Single Player → load again* is **untested** since the content-guard fix.
- **166 vs 178**: the runtime reported 60,261 registered functions, +166 over the previous build, but 178 gap entries were added. Not investigated. **[inferred]** Some gap starts may already be covered by a function the analyzer discovered after the new seeds (dedup), or two entries merged. Compare the codegen DISCOVERED list before/after to confirm.
- **Upstream bug reports (not filed)** for rexglue/rexglue-sdk:
  - (a) InputSystem race / missing lock
  - (b) `xeXamContentCreate` string_view capture
  - (c) REX_FATAL bypasses dumps (docs)
  - (d) top-level `[functions]` silently ignored (should warn)
  - (e) analyzer misses vtable-only and post-`bctr` functions
  - Not filed yet.
- **Build helper scripts**: the old `artifacts\build\launch_test.ps1` kills after `-Secs`. It is replaced by the kit version, but the old one is still in the Borderlands tree.
  - **[inferred]** `generated/rexglue.cmake` only includes `sources.cmake` if it exists at configure time, so a fresh clone needs codegen before configure. The public-repo `Play-Setup.ps1` handles this.
- **Duplicate game folders**: about 3.3 GB of duplicate inner game folders exist under `game\`. Left untouched on purpose (rule: don't move or delete game files). Maintainer to decide.
- **HKCU WER LocalDumps key** created earlier is inert (HKLM disables WER) and can be removed.

---

## 10. Per-title checklist (copy into the new project's notes)

- [ ] SDK zip hash checked; LLVM, CMake, Ninja and Python present
- [ ] `rexglue init`; presets and CMakeLists from kit; `GPU_PLUGINS xenos`
- [ ] 3 kit hooks in `src\` and in CMakeLists
- [ ] Manifest: overrides under `[entrypoint]`; `includes = ["functions_gaps.toml"]`
- [ ] Verbose codegen run; fix `UnresolvedCall`s
- [ ] xex_extract → gap_candidates → finalize; re-codegen
- [ ] Configure + build (relwithdebinfo)
- [ ] First launch via `launch_test.ps1` (flush=1, dumps on, no kill)
- [ ] Any FATAL/AV → §6 recipe; batch the fixes
- [ ] Save/load, menu round-trip, controller hot-plug tested

---

## 11. Android arm64 bring-up notes (Borderlands 2) [verified]

The historical Windows fast-path (§0) does not carry over directly. Current
Borderlands 2 project state and rules are tracked in
[android/README.md](../android/README.md). The `goty` filenames are legacy
identifiers for this target. Current lessons:

1. **One build at a time, finish-first workers.** Cap parallel subagents at 8;
   let all finish before starting new ones; dispatch only independent work in
   parallel. Stale objects are a common false alarm — rebuild (build16→build16b
   fixed a `bool` vs `void` mismatch + redeclared members) and re-verify from
   the final APK strings + `llvm-nm` before trusting a run.
2. **Gap batches stay runtime-proven.** Add only logged `MISSING_FUNC`
   addresses as `[entrypoint.functions.*]`; never register heap/garbage
   (`0x0`, `0x94...`). Prefer per-batch codegen (`android/codegen_goty.sh` +
   `android/build_apk.sh install`) over a full union like
   `functions_gaps_goty_final.toml` (it crashed
   at `sub_82B4F248`).
3. **Frontbuffer identity before pitch tuning.** Swapped fetch, offscreen
   color RT, and depth RT are distinct guest bases; at 1280x720 the fetch
   pitch already matches the resolve alignment, so width-ceil only matters for
   non-32 widths.
4. **Copy-only resolve is empty by design.** Ownership comes only from draw
   `Update` calls; treat empty dump as success (EDRAM authoritative) and keep
   ownership prep probe-only — minting a fresh target zeros the dump.
5. **Back up the SDK before edits.** `tools/rexglue-sdk-android/` is local-only;
   `android/fetch_sdk.sh` wipes it. `cp -a` first. Keep verified fixes outside
   that tree, as with the [Turnip BC1 rebind patch](../android/README.md#1-get-an-android-enabled-rexglue-sdk).
6. **Cap per-call probes or they evict the evidence.** A `[PROBE]` logging
   every `n % 200 == 0` on a ~1M-call/s guest wait loop printed ~5k lines/s,
   evicting the decisive boot window from the logcat ring — the pulled dump
   then showed no package-open/`Menumap.xxx` lines at all. Log the first N
   calls only (or a wall-clock rate limit). Same class of bug: the
   2026-11-11 run had `gpu_traco_*` cvars set in `borderlands.toml`, which
   slowed the guest ~an order of magnitude and filled `traco_despejo/`
   with ~42 GiB of dumps; read the config before reading the logs.
7. **`android/build_apk.sh` compiles the local SDK tree into
   `librexgpu-xenos.so`.** SDK source edits become part of a "project-only"
   rebuild, so verify packaged strings/BuildID after any SDK edit, keep SDK
   edits out of single-hypothesis tests otherwise, and never assume the APK
   contains (or lacks) a given SDK change from its timestamp alone.
8. **Check the mount-gate contract before extending heuristics.** The
   `XamTaskSchedule_guarded` pre-signal of event `0x8394D078` (from
   `src/xam_mount_shadow.cpp`) is off by default (`bl_mount_presignal=false`).
   When enabled it fires on the scheduling thread before callback
   `sub_8319ED28` stores `message+16`, so the gate can read stale mount status.
   Prefer letting the callback's own `KeSetEvent` (issued after the store)
   release the wait; treat any extra latch as a suspect, not a safety net.
   The `0x400088CC` work-queue kick (`bl_workqueue_kick`) is gated to the
   known `sub_82E6F1B8` caller and an event-typed object.

9. **A registered stub can be load-lethal while its trap is load-safe.**
   `0x82A29D08` (5 memory-safe instructions) deterministically routed NEW GAME
   loading into the code-162 `UnCorSc.cpp` fatal two runs in a row; with the
   MISSING_FUNC trap preserved the same inputs reached intro playback. Fix:
   leave it deliberately unregistered (manifest-noted with re-test condition)
   instead of assuming every plausible-text stub is safe to add.
10. **Wait-probes miss `KeDelayExecutionThread`.** The five instrumented
    entries (`KeWait*/NtWait*/NtSignalAndWait*`) never see alertable sleep
    loops through `sub_83187280` (`lr=0x831872D4`), so a thread cycling
    pump sleep shows a STALE waiter-probe entry from an earlier unrelated
    wait. Cross-check park entries against live `lr=` before concluding
    join-vs-sleep, and log thread identity (`gobj=`/`start=`) to resolve
    which thread owns a joined thread object.
