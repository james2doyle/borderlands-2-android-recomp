# Native HDR ideas (from bl2hdr)

Source: https://github.com/raspy-corroded3/borderlands2-native-hdr — drop-in d3d9.dll adding real HDR to PC Borderlands 2 (Steam). Status beta 1.0.1-beta.1, NVIDIA-only tested. MIT, no game code.

This repo is different: PPC static recomp of Xbox 360 game/default.xex via ReXGlue 0.10.0, Windows D3D12 + Android arm64 Vulkan (librexgpu-xenos.so). Do not port D3D9on12/DXGI/x86-detour code. Port the ideas below.

Arch recap (bl2hdr docs/ARCHITECTURE.md): D3D9 -> D3D9on12 -> FP16 substitute backbuffer (CRC swap 0x54ED86A0 UberPostProcessBlend) -> own DXGI FP16 scRGB swapchain + D3D12 encode. Menu via ProcessEvent/CallFunction hooks + StaticConstructObject page.

## What to steal

1. CRC-identified tonemap swap. src/shader_swap.cpp maps 0x54ED86A0 -> hdr/replica/tint, 0x33244F80 Bink -> clamped. Milestone order: tint-live, replica pixel-equivalent, then hdr. Here: hash Xenos guest shaders at creation, land replica+tint first, hdr later. Xenon GlobalShaderCache CRCs will differ from PC SM3 — expect new hashes.
2. HDR tonemap math. shaders/tonemap.ps_3_0.hlsl: keep bloom/vignette/curve/saturate/16^3 LUT as SDR, extend only above 1.0 via linear segment scene*steepness (c9.w), roll off to peak, add only energy above white, params in c50 = (peak/paper, strength, paper/ui). Hue from grade, midtones untouched. Reuse as Xenos replacement or RexGPU post-pass. Strength=0 = SDR look.
3. FP16 pipeline + encode. backbuffer.cpp + output_dxgi.cpp + shaders/encode.hlsl (linear = c^2.2 * UIWhite/80, clamp to peak). Here: FP16 intermediate, HUD at 1.0 = UI white, final linearize+scale. Windows D3D12 first; Android Vulkan needs swapchain colorspace/HDR metadata + Turnip path — gate behind CVAR.
4. 3-way whites. Paper/UI/VideoWhiteNits + clamped Bink shader. Fits src/movies_intro_skip.cpp, src/movies_empty_basename_guard.cpp: scene HDR, cutscenes stay SDR.
5. In-game Video menu via UE3. src/menu.cpp + src/ue3.cpp: post-hook WillowScrollingListDataProviderVideoOptions.Populate, add row 9417 after 5001 WindowMode, page = new WillowScrollingListDataProviderOptionsBase via StaticConstructObject, AddSpinner/AddSlider/PushDataProvider, live-apply + save ini. Here: use src/ue3_sdk_helpers.h, src/hook_utils.h (GuestPtr/IsReadableGuestRange/CappedLog), src/load_fail_probe.cpp + bl_ue3_names precedent. Gate with bl_hdr_* in src/borderlands_cvars.h / src/borderlands_cvars.cpp, register in src/hook_registry.cpp, wire both CMake files per AGENTS.md.
6. Operability. TestPattern 16-tile peak finder, DebugHighlights magenta above SDR, LogShaders, StatsInterval, non-fatal fallback, no new DLL deps, ForceBorderless for HDR present. Here: peak pattern + highlight view as CVARs default-off (cf. gpu_traco rule), CappedLog only, keep logcat ring clean. Note their 32-bit OOM (PoolSize=256) — same class as our gap/log discipline.

## Do not port

- proxy.cpp D3D9on12 + UnwrapUnderlyingResource, DXGI flip-discard swapchain, window.cpp exclusive->borderless. We own present via SDL3/ANativeWindow + librexgpu-xenos (android/README.md).
- x86 patterns / 55 8B EC 6A FF detours / GObjects slot addresses. Use src/hook_registry.cpp OverrideRegistryEntries + entrypoint.functions manifests.
- Linux/macOS TODOs, except: Linux needs DXVK/Vulkan HDR path — same work as Android Vulkan HDR.

## Suggested first slice

- Add bl_hdr_enable / bl_hdr_test_pattern / bl_hdr_debug CVARs (default off).
- Land replica+tint shader ID logging, no output change.
- Then FP16 intermediate + encode behind bl_hdr_enable on Windows; Android after.
- Then Video-menu row reusing item 5; Bink clamp with item 4.

## Links

- https://github.com/raspy-corroded3/borderlands2-native-hdr/blob/main/docs/ARCHITECTURE.md
- https://raw.githubusercontent.com/raspy-corroded3/borderlands2-native-hdr/main/src/shader_swap.cpp
- https://raw.githubusercontent.com/raspy-corroded3/borderlands2-native-hdr/main/shaders/tonemap.ps_3_0.hlsl
- https://raw.githubusercontent.com/raspy-corroded3/borderlands2-native-hdr/main/shaders/encode.hlsl
- https://raw.githubusercontent.com/raspy-corroded3/borderlands2-native-hdr/main/src/menu.cpp
- https://raw.githubusercontent.com/raspy-corroded3/borderlands2-native-hdr/main/src/ue3.cpp
- Local: src/borderlands_cvars.h, src/hook_registry.cpp, src/hook_utils.h, src/ue3_sdk_helpers.h, src/willow_sdk_layouts.h, android/README.md, docs/ANDROID_MENU_RENDERING_PLAN.md
