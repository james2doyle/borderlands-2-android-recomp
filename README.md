# Borderlands 2 (Xbox 360) For Android

> The majority of this project was built using [Ante on Antigma](https://portal.antigma.ai/login?ref=TQXQVTS6):

[![Built with Ante on Antigma](https://github.com/AntigmaLabs/ante/raw/main/docs-site/static/assets/ante-readme-banner-demo2-cinematic-technical-1280x470.png)](https://portal.antigma.ai/login?ref=TQXQVTS6)

---

An Android arm64 static recompilation of the Xbox 360 *Borderlands 2* (Title ID `0x5454087C`). It statically recompiles the game's PowerPC code with the [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk).

**This repository distributes no game code or data.** You need your own legally dumped copy of the game.

## Status

Android arm64 *Borderlands 2* bring-up is active on Turnip Adreno GPUs: boot, title card, Main Menu, Class Select, Windshear Waste intro, and gameplay HUD entry all work, with incremental `MISSING_FUNC` closure ongoing. See [android/README.md](android/README.md) for SDK setup, device deployment, GPU configuration, and current status.

## Features

- **On-device `.iso` setup & extraction:** On first launch, pick your Xbox 360 *Borderlands 2* `.iso` directly on the device via Android's file picker (supports XISO, XGD2, and XGD3). The launcher verifies `default.xex` SHA-256, checks free storage, and extracts game files on-device without needing `adb push`.
- **Pre-launch & in-game Settings overlay:** One-tap presets (*Balanced*, *Performance*, *Compatibility*) and curated `borderlands.toml` toggles (Turnip R/B color swap fix, disable MSAA, readback resolve, async shader compilation, pipeline compile threads, little-core helper thread placement, startup intro skip, performance baseline logging) with **Save & Restart** and **Re-import .iso**.
- **Custom Turnip Vulkan driver picker:** Install a custom ARM64 Mesa Turnip driver `.zip` directly from the Settings overlay (or revert to the stock Vulkan driver) with a prompt to restart and apply.
- **Full Xbox 360 touch overlay & physical gamepad support:** Customizable on-screen Xbox 360 pad (drag to move, resize, show/hide, opacity, haptics) that automatically hides when a USB or Bluetooth controller is connected.

## Controls

### Settings & Overlay

| Action                | Touch Screen                                            | Physical Controller                      | Android / Keyboard        |
| --------------------- | ------------------------------------------------------- | ---------------------------------------- | ------------------------- |
| Open Settings overlay | Bottom-center **HOME** button (auto-hides with gamepad) | **Home / Guide** (`KEYCODE_BUTTON_MODE`) | **Back** (`KEYCODE_BACK`) |
| Pre-launch Settings   | **Settings** button on setup screen                     | —                                        | —                         |
| Edit touch layout     | **Settings → Edit Layout** or top-center gear icon      | —                                        | —                         |
| Menu / Start shortcut | **START** button                                        | **Start**                                | `Enter` / `D-Pad Center`  |

### Gameplay (Xbox 360 Layout)

| Input      | Action                   | Input       | Action      |
| ---------- | ------------------------ | ----------- | ----------- |
| Left Stick | Move                     | Right Stick | Aim         |
| `L3`       | Sprint                   | `R3`        | Melee       |
| `A`        | Jump                     | `B`         | Crouch      |
| `X`        | Use / Reload             | `Y`         | Swap Weapon |
| `LB`       | Action Skill             | `RB`        | Grenade     |
| `LT`       | Aim Down Sights (ADS)    | `RT`        | Fire        |
| `BACK`     | ECHO Menu                | `START`     | Pause       |
| D-Pad      | Weapon / Menu Navigation |             |             |

## Android build

With the extracted game files and Android SDK/NDK prerequisites in place, run:

```sh
android/codegen_goty.sh
android/build_apk.sh install
android/push_game.sh   # optional: or pick your .iso directly on the device
```

The manifest (`borderlands_goty_manifest.toml`), gap file (`functions_gaps_goty.toml`), and codegen wrapper (`android/codegen_goty.sh`) retain `goty` in their filenames for compatibility, but their target is *Borderlands 2*. See [android/README.md](android/README.md) for details.

## Development

| What                                                                                                                 | Where                                                                                                                                                                                                                                                |
| -------------------------------------------------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Android bring-up and device setup                                                                                    | [android/README.md](android/README.md)                                                                                                                                                                                                               |
| Android completion, gameplay-entry, and menu-rendering plans                                                         | [docs/ANDROID_BORDERLANDS2_COMPLETION_PLAN.md](docs/ANDROID_BORDERLANDS2_COMPLETION_PLAN.md), [docs/ANDROID_GAMEPLAY_ENTRY_PLAN.md](docs/ANDROID_GAMEPLAY_ENTRY_PLAN.md), [docs/ANDROID_MENU_RENDERING_PLAN.md](docs/ANDROID_MENU_RENDERING_PLAN.md) |
| Engineering playbook (toolchain, manifest rules, SDK workarounds, crash debugging; §0–10 are historical, §11 is BL2) | [docs/REXGLUE_PORT_PLAYBOOK.md](docs/REXGLUE_PORT_PLAYBOOK.md)                                                                                                                                                                                       |
| Project-side hooks (input, movie teardown, UE3/Willow probes, crash/load guards)                                     | [src/](src/)                                                                                                                                                                                                                                         |
| Hook CVAR toggles and dynamic PPC-registry overrides                                                                 | [src/borderlands_cvars.h](src/borderlands_cvars.h), [src/hook_registry.cpp](src/hook_registry.cpp)                                                                                                                                                   |
| Android ReXGlue manifest & recovered function starts                                                                 | [borderlands_goty_manifest.toml](borderlands_goty_manifest.toml), [functions_gaps_goty.toml](functions_gaps_goty.toml)                                                                                                                               |
| Android native build & ReXGlue CMake boilerplate                                                                     | [android/app/src/main/cpp/CMakeLists.txt](android/app/src/main/cpp/CMakeLists.txt), [generated/rexglue.cmake](generated/rexglue.cmake)                                                                                                               |
| Android test & log/closure harnesses                                                                                 | [tools/README.md](tools/README.md)                                                                                                                                                                                                                   |
| Publish guard (Linux/macOS/Windows)                                                                                  | [scripts/check-publish.sh](scripts/check-publish.sh). Enable with `git config core.hooksPath .githooks`                                                                                                                                              |

## Troubleshooting & Reporting Crashes

### GPU Driver & Experimental UE3 Settings
- **Adreno + custom Mesa Turnip required:** Non-Adreno GPUs are not yet supported. On Adreno devices, install a custom Mesa Turnip `.zip` from [Banners-Turnip Releases](https://github.com/The412Banner/Banners-Turnip/releases) (e.g. `Turnip-v27.0.0-20261208-r3.zip`).
- **Not all driver versions work properly:** Older Turnip/Rutabaga builds (such as Mesa 26.3 `git-b00479181d` on Adreno 660) can hit `VK_ERROR_DEVICE_LOST` (`tu_knl_kgsl.cc`) crashes and missing sky/crushed-black visuals when experimental UE3 overrides (especially `UE3 dynamic shadows = Off` or the *Performance* preset) are enabled. Updating to Turnip `v27.0.0-20261208-r3` or leaving the experimental UE3 settings at **Default** resolves both.

### Resetting Settings (Bad Config Recovery)
If a setting causes boot crashes or broken graphics, you can reset your config without wiping game data or saves:
- **In-app:** Open **Settings**, select the **Balanced** preset, and tap **Save & Restart** (or switch/remove the custom Turnip driver under **GPU Driver**).
- **If the app crashes before Settings opens:** Delete `borderlands.toml` using a file manager or `adb`:
  ```sh
  adb shell rm /sdcard/Android/data/com.borderlands.recomp/files/home/borderlands.toml
  ```
  The next launch boots with clean Balanced defaults while keeping your extracted game files and saves intact. Avoid Android's **Clear Storage** (`pm clear`), which deletes extracted game data and saves.

### `MISSING_FUNC` (unregistered function)
Because ReXGlue statically recompiles PowerPC functions ahead of time, entering an untested area, menu, skill, or cutscene can hit a function address not yet registered in `borderlands_goty_manifest.toml`. When that happens, the app logs a `MISSING_FUNC` / `unregistered function` line with the 32-bit guest address (e.g. `0x82XXXXXX`).

### Collecting logs
- **On-device log files:** `/sdcard/Android/data/com.borderlands.recomp/files/home/borderlands/logs/borderlands_*.log`
- **Via `adb`:**
  ```sh
  adb logcat -d | grep -E "MISSING_FUNC|unregistered function|FATAL|VK_ERROR_DEVICE_LOST"
  ```

### How to report a crash or `MISSING_FUNC`
Open a GitHub Issue and include:
1. The `MISSING_FUNC` address(es) or `FATAL` lines (plus the last ~50 lines of `borderlands.log` or `logcat`).
2. Your device model, Android version, and GPU driver (Stock Vulkan or Turnip `.zip` version).
3. Your `borderlands.toml` preset/settings and what you were doing in-game right before the crash.

For developers registering new `MISSING_FUNC` addresses locally, see [docs/ANDROID_GAP_REPLAY_LOOP.md](docs/ANDROID_GAP_REPLAY_LOOP.md) and `tools/register_closure.py`.

<details>
<summary>Agent instructions for reporting a crash or <code>MISSING_FUNC</code></summary>

If you are using an AI coding agent with an `adb`-connected device to report a crash or `MISSING_FUNC`, paste these instructions:

```text
Collect crash diagnostics for com.borderlands.recomp from the connected adb device and draft (or open with gh) a GitHub Issue:
1. Pull device info: `adb shell getprop ro.product.model` and `adb shell getprop ro.build.version.release`.
2. Check active GPU driver: check if `/data/data/com.borderlands.recomp/files/drivers/turnip/libvulkan_freedreno.so` exists or check `Borderlands` logcat for Turnip vs stock Vulkan.
3. Read `/sdcard/Android/data/com.borderlands.recomp/files/home/borderlands.toml` (if present).
4. Search `/sdcard/Android/data/com.borderlands.recomp/files/home/borderlands.log` and `adb logcat -d` for `MISSING_FUNC`, `unregistered function`, `FATAL`, `SIGSEGV`, `SIGABRT`, or `VK_ERROR_DEVICE_LOST`, and capture only the matching lines plus the last ~50 lines of context (do not dump the full log).
5. Summarize the exact in-game step before the crash, any `0x82XXXXXX` missing function addresses, device/driver/config details, and open or draft the issue without attaching any game files or personal paths.
```

</details>

## Legal

- Borderlands 2 is © Gearbox Software / 2K. This project is not affiliated with them.
- No game content is distributed.
- License: **BSD-3-Clause** for this repo's own code, scripts and docs; see [LICENSE](LICENSE). The ReXGlue SDK (downloaded, not included) is BSD-3-Clause with its own third-party notices. No game code, data or recompiled output is included, so you must supply your own legally obtained copy. Not legal advice.
