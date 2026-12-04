# Android Borderlands 2 — GOTY Disc 2 (DLC) Support Plan

## Overview

On Xbox 360, *Borderlands 2: Game of the Year Edition* ships as two discs:
- **Disc 1:** Standard *Borderlands 2* base game (`Title ID 0x5454087C`, `Media ID 0x00A8D174`, `default.xex` SHA-256 `0C30B8D4…`).
- **Disc 2:** A DLC installer disc containing STFS (`PIRS`/`LIVE`) packages under `Content/0000000000000000/5454087C/00000002/` (Campaigns, Mechromancer, Psycho, UVHM Pack 1, Creature Slaughterdome, Collector's Edition, Premiere Club, etc.).

This document outlines the work required to let users import Disc 2 `.iso` on-device and load its DLC inside the Android arm64 ReXGlue port.

---

## Pre-Implementation Verification

Before writing code, verify these two runtime constraints:

1. **SDK `ContentManager` STFS support:** Check `tools/rexglue-sdk-android` to see whether `XamContentCreateEnumerator` (`content_type = 0x00000002` / `kMarketplaceContent`) and `XamContentCreateEx` already mount raw STFS `PIRS` files directly, or if they expect unpacked directories under `files/home/content/0000000000000000/5454087C/00000002/<package>/`.
2. **Title Update (TU) compatibility:** Base `default.xex` is version `0.0.0.2`. Later GOTY DLCs (especially Psycho, Tiny Tina's Assault on Dragon Keep, and UVHM) may depend on UnrealScript/native changes introduced in post-launch Title Updates. Determine which DLCs load cleanly on `0.0.0.2` vs. which require a newer TU XEX (which would require a separate manifest/codegen target).

---

## Implementation Phases

### Phase 1: On-Device Disc 2 `.iso` Importer (Android Java)
- **Extend `XdvdfsExtractor.java`:**
  - Add `inspectDlcDisc(FileChannel channel)` that probes XDVDFS offsets and verifies the presence of `Content/0000000000000000/5454087C/00000002/` (without requiring a root `default.xex` matching Disc 1).
  - Stream-extract the DLC packages into a staging directory (`files/home/content.tmp/`) with progress and cancellation support.
  - If the SDK requires unpacked directories rather than raw STFS `PIRS` containers, add a pure-Java STFS (`PIRS`/`LIVE`) unpacker (`StfsUnpacker.java`) to unpack each package's file table during import.
- **Add UI entry point in `ConfigOverlayDialog.java`:**
  - Add an **Import DLC Disc (.iso)** button under the Game section (available once Disc 1 is installed), launching an SAF picker (`REQ_PICK_DLC_ISO`) and prompting to restart once import completes.
- **Unit tests:**
  - Extend `tests/XdvdfsExtractorTest.java` with synthetic Disc 2 XDVDFS tests (and `StfsUnpackerTest.java` if STFS unpacking is needed).

### Phase 2: `XamContent` DLC Enumeration & Mounting (`src/`)
- **Audit `bl_package_mount_stub` (`src/xam_content_stubs.cpp` / `src/xam_mount_shadow.cpp`):**
  - Currently, `bl_package_mount_stub` returns deterministic stubs so base-game boot doesn't stall on missing packages.
  - Add a hot-reload CVAR (`bl_dlc_mount`, default `false` during bring-up) that delegates `0x00000002` (`kMarketplaceContent`) enumeration and mount calls to the SDK's real `ContentManager` (or mounts the unpacked DLC folders into the VFS under the root name requested by UE3).
- **Verify `XamContentGetLicenseMask`:**
  - Ensure full license mask (`0xFFFFFFFF` or per-package entitlement) is returned so UE3 does not lock out mounted DLC packages.

### Phase 3: `MISSING_FUNC` Closure & Runtime Verification
- Boot to **Main Menu → Downloadable Content** and **Class Select** (checking for Mechromancer / Psycho) and Fast Travel stations (checking for DLC hubs: Oasis, Badass Crater of Badassitude, Hunter's Grotto, Unassuming Docks).
- Capture any newly hit `MISSING_FUNC` addresses from `borderlands.log` / `logcat`, register verified closures in `borderlands_goty_manifest.toml` via `tools/register_closure.py`, and rebuild with `android/codegen_goty.sh`.
- Validate each DLC transition with screenshots (never log lines alone), per project verification rules.

---

## Risks & Open Questions
- **Storage space:** Disc 2 adds ~2–4 GB on top of Disc 1's ~6 GB; `StatFs` free-space checks must run before extracting.
- **Title Update mismatch:** If `0.0.0.2` crashes in UnrealScript when loading late-cycle DLC packages (e.g., missing native functions or changed UClass layouts), those DLCs will need either compatibility gating or a TU-patched XEX target.
