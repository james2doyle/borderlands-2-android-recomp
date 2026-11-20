# Restore the Borderlands 2 Android menu backdrop

## Assignment

Restore the recognizable **3D Claptrap's Place vista behind the MAIN MENU** on
device `30c1f958` (`M2102K1AC` / `mars`, Adreno 660 with Mesa Turnip
`git-b00479181d`; earlier notes mislabeled this serial Redmi Note 10 / Adreno
618). Crisp menu text over black, flat teal, or teal/black bands is a failure.
Keep Attract playback and the title transition working. This is the Android
rendering gate only; the NEW GAME load, save/load, and Windows bring-up are
separate. Follow [AGENTS.md](../AGENTS.md) and use the
[completion plan](ANDROID_BORDERLANDS2_COMPLETION_PLAN.md) for those other gates.

## 2026-11-20 status summary (Milestones 36–37)

- **3D vista and cloudy sky restored:** Hoisting `SubmitBarriers(true)` above
  compute pipeline/descriptor/push-constant binds across `render_target_cache.cpp`
  and `texture_cache.cpp` (M18–M20), running the clean-EDRAM baseline settings
  (`gpu_depth_no_color_steal = false`, `execute_unclipped_draw_vs_on_cpu = true`),
  and applying the driver-gated Turnip native BC1 compute-pipeline rebind
  (`android/patches/turnip-native-bc1-rebind.patch`, M35–M36) restore the 3D
  Claptrap's Place backdrop and cloudy sky on durable APK `39618171…dc06`
  (`librexgpu-xenos.so` `9d458403…51a2`).
- **Remaining foreground defects:** Cyan stippling on foreground snow patches
  and the 2D dot grid on the glacier wall remain open. See
  [docs/VALIDATION.md](VALIDATION.md) (Milestones 25–37 and the
  [device test baseline](VALIDATION.md#android-menu-test-baseline-device-30c1f958))
   before running new A/Bs. The sections below preserve the earlier pre-M18
  investigation plan and historical context.

## Review findings

| Priority | Evidence | Implication |
|---|---|---|
| High | Both local depth-clear experiments record `CmdVkClearDepthStencilImage` before submitting its image barrier. Refresh also uses transfer-destination layout on images whose transfer-destination usage depends on the **seed** flag. `tools/rexglue-sdk-android/src/graphics/vulkan/render_target_cache.cpp:3122`, `:3341`, `:6090`; barrier emission at `tools/rexglue-sdk-android/src/graphics/vulkan/command_processor.cpp:3431`. | Confirmed Vulkan defect in the experiments, not proof of the original vista failure. Refresh also clears stencil and discards incoming transfers globally. Disable both experiments before collecting evidence. |
| High | The frame trace saves resolve names, then copies the **CPU guest mirror two swaps later**. `readback_resolve="fast"` can supply the previous completed slot. The same frame writes `12F18000` and `139EE000` repeatedly. `tools/rexglue-sdk-android/src/graphics/vulkan/command_processor.cpp:2595`, `:4028`, `:5295`; `artifacts/android/traco-menu-20261116-1118.txt:199`, `:241`, `:562`, `:661`, `:775`. | A file named after resolve 215 is not a capture of resolve 215. Old dumps cannot distinguish a wrong producer, an overwritten alias, or a bad depth/color conversion. |
| High | The 1280-wide color resolve to `12F18000` selected a 4× depth owner in one run and a color owner with no-steal in another. The vista still did not return. `artifacts/android/logcat-20261116-155624.txt:734`; `artifacts/android/logcat-20261116-164251.txt:243`; `docs/ANDROID_BORDERLANDS2_COMPLETION_PLAN.md:662`. | This proves owner selection changed, not which owner is guest-correct. No-steal changes the shared EDRAM ownership used by later transfers and both resolve types. Do not make all resolves prefer owners by aspect. `tools/rexglue-sdk-android/src/graphics/pipeline/render_target/cache.cpp:889`, `:1379`, `:1435`. |
| Medium | `gpu_atalho_resolve=false` does not disable the separate `[directo]` color-copy path to `1F5F8000`; it ran in the latest logs. That path reuses the EDRAM buffer prefix as linear staging. `tools/rexglue-sdk-android/src/graphics/vulkan/render_target_cache.cpp:2180`, `:2264`, `:2386`; `artifacts/android/logcat-20261116-164251.txt:35`. | Probe the route that actually ran. If the direct path is implicated, check its coverage, source pitch, endian, and scratch lifetime before touching the general dump path. |
| Medium | The active Vulkan SDK is built from the local, ignored tree. The fetcher restores only a pinned reference and replaces the destination. The APK wrapper reuses CMake's configuration and stages the first library match across two roots. `.gitignore:46`; `android/fetch_sdk.sh:13`; `android/build_apk.sh:35`, `:52`. | A clean checkout or a newer APK timestamp is not proof of equivalent code. Preserve the local source delta and verify the packaged library for each run. |

## 2026-11-19 update (read with the validation log)

A screenshot-verified menu census and in-frame probe changed the
first-bad-buffer picture; the authoritative record is `docs/VALIDATION.md`
("2026-11-19 session close-out (PAUSED)"). In short: the `4EAE` scene batch
does run at the menu (3 draws); the `A882` composite consumes **depth**
(`139EE000`, `132B0000`, `12F18000`), not scene RGB; the RGB path is draw 676
sampling `132B0000` as fmt54 HDR colour; the depth-copy resolves execute
against EDRAM spans owned by **colour** render targets; and the 132B0000
in-frame capture point must be its **colour-copy dispatch**, not the
frontbuffer (the depth copy is later). A verified-menu 132B0000 colour capture
is still missing, so do not treat "the menu never refreshes 132B0000" as
proven yet. Occlusion queries are ruled out: `occlusion_query_enable=false`
(fake sample count) changes which scene draws execute but the bands return
within seconds (run16), and the background's frame-to-frame instability
strengthens the feedback/ping-pong reading of `132B0000`.

## 1. Reproduce with a controlled build and run

- Preserve the dirty worktree, local SDK and working APK before editing. The
  on-disk APK was `1086e820…`; its packaged `librexgpu-xenos.so` matched staged
  SHA-256 `710f7372…` (Build ID `c487e2850596dffae0288b160d46fb5faf2b7244`).
  `artifacts/android/title-screen-20261116-164251.png` shows Attract, not a
  passing menu on that APK. The later-menu failure examples are
  `artifacts/android/menu-refresh-active-20261116-1636.png` and
  `artifacts/android/menu-3dest-corrupt-idle-20261116-1451.png`. The evidence
  and SDK are local; an agent in another checkout needs the relevant artifacts
  and local source delta first, not a fresh SDK fetch over the existing tree.
- Record APK hash, packaged GPU/runtime Build IDs, SDK source delta, Android
  codegen lineage, game-data identity, loaded driver ID/name/version, PID and
  effective graphics settings. Verify the CMake cache points at the intended
  SDK/NDK and the packaged GPU library matches that build. Build without
  `install`, verify the APK, then install the exact verified file. Use
  `android/codegen_goty.sh` only if generation inputs changed or the generated
  tree came from Windows; never edit `generated/default/`.
- Back up the device config (`files/home/borderlands.toml`). Set `gpu_depth_seed_far=false`,
  `gpu_depth_frame_refresh=false`, and `gpu_menu_depth_init=false` in **both**
  arms of subsequent A/Bs. These are default-on in the local SDK; the seed
  actually writes 0.0 and the forced resolve clear runs **after** the copy.
  Record and hold `gpu_depth_no_color_steal`, `gpu_dedupe_resolve`,
  `gpu_sin_msaa`, `direct_host_resolve`, `readback_resolve` and unrelated flags
  fixed until testing one of them. For uninstrumented runs, keep
  `gpu_atalho_resolve=false`, `gpu_log_quadros=0`, and trace/pixel-override flags
  off. Label this a new control, not a test of which removed override caused
  the symptom or a return to stock SDK.
- Use one authorized, unlocked device. Keep Turnip and the cache policy fixed.
  Do not use `pm clear` or install during a live capture. Driver selection must
  be verified in the Vulkan device log; hiding only the Turnip ZIP leaves the
  app-private cached driver active
  (`android/app/src/main/java/com/borderlands/recomp/BorderlandsActivity.java:95`).

```bash
# After selecting the approved device via ANDROID_SERIAL:
set -o pipefail
sha256sum game/default.xex build/android/borderlands.apk
unzip -p build/android/borderlands.apk lib/arm64-v8a/librexgpu-xenos.so | sha256sum
android/run_test.sh 90 --marker 'Attract\.bik' --settle 25 --logs 1
```

`run_test.sh` force-stops the app and clears logcat (`android/run_test.sh:76`);
run it only at the start of a cold boot. A marker timeout or nonempty screenshot
can still return success. Check Attract opens for this PID, press START once to
dismiss it and once at the title, then capture the actual menu with
`adb exec-out screencap -p` in the **same** process. Check immediately and after
idling. Keep focused `NFSMW-rex` logs, especially `[directo]`, resolve owners and
`KGSL timestamp wait failed` / `VK_ERROR_DEVICE_LOST`. Log device loss, lock
screen and host-induced restarts separately from bad frames. If no device is
available, stop at static/host checks and mark the visual gate untested.

## 2. Find the first bad color buffer

Start at the final swap resolve, `1F5F8000` (1280×720 fmt6; trace resolve 780).
Capture the producing color RT before reuse and the GPU shared-memory bytes
immediately after the actual resolve dispatch, both for one tagged menu frame.
On `[directo]`, take the source from the linear staging copy before it is reused
and the destination after the tiling dispatch. If the linear staging copy is
already wrong, verify the native attachment independently before blaming its
producer. Reuse the existing normal-path probe's submission handling
(`tools/rexglue-sdk-android/src/graphics/vulkan/render_target_cache.cpp:1538`),
not its frontbuffer-only gates; it does not run in the `[directo]` branch.
Select by pass signature, not historical draw index or a global every-Nth
counter. Record frame/submission, RT key/aspect, resolve type, extent, effective
pitch/sample selection, format and endian. Flush barriers before the copy;
read dedicated staging after the tagged fence and
invalidate noncoherent memory per the [Vulkan readback example](https://docs.vulkan.org/guide/latest/synchronization_examples.html).
Cap captures to the selected frame(s); no per-frame dumps or unbounded waits.
Decode the full tiled extent (`0x398000` bytes including padding) with the local
`tools/despejo_png.py` after `python3 -B tools/despejo_png.py --selftest`. The
helper is local-only; its output is diagnostic, not a frame timing guarantee.

| First bad boundary | Next action |
|---|---|
| Color RT already lacks the vista | Trace backward from base-720 **scene-color** draws (e.g. trace draw 241, fmt3, `artifacts/android/traco-menu-20261116-1118.txt:274`) through later format/owner changes. Capture color before and after the relevant draw batch or transfer. Log actual Vulkan attachment, viewport/scissor, depth/stencil tests and write masks; draw counts and estimated ownership alone do not prove fragments wrote. |
| Color RT is correct, resolved GPU bytes are wrong | On `[directo]`, compare the linear copy to the tiled result. Verify full source coverage and test dedicated scratch if the shared EDRAM prefix is clobbered. On dump+copy, capture EDRAM immediately after the dump to split source-view/sample/tile mapping from resolve destination pitch/endian. Keep `PrepareHostRenderTargetsResolveCopy` read-only. |
| Correct vista is present in the resolved GPU bytes, not on screen | Follow the actual bound swap image through texture load/invalidation, gamma and presenter output. Pair the image/screenshot with the same frame identity; don't tune Android surface or gamma settings before this result. |

Only chase the depth path if these snapshots put the first divergence there.
`A8823050F2DB3C74` reads fmt23 `139EE000` and fmt22 `12F18000`/`132B0000`
and writes a scalar mask, not the vista's RGB scene (`artifacts/android/traco-menu-20261116-1118.txt:178`,
`artifacts/android/ps-A882-composite-20261116.frag:6`, `:22`, `:62`). Capture its
actual input textures at the draw and the base-720 color before/after blending.
Match each alias to its immediately preceding writer by address **and** type,
format, extent and pitch. Guest depth resolves can advertise fmt6 in the trace
but be normalized to fmt22/23 (`tools/rexglue-sdk-android/src/graphics/util/draw.cpp:927`).
Do not infer invalid sampler values from packed depth bytes reinterpreted as
floats, or infer missing rows from an unverified detile. For MSAA depth, use an
aspect-correct sample capture or supported single-sample resolve, not direct
image-to-buffer copy of a multisampled image.

## 3. Patch and verify

1. Fix only the first proven divergence. Use one matched A/B variable and a
   focused regression: e.g. known color/depth words across a tile/pitch boundary
   or a 1×/4× ownership transfer compared to a known-good reference. Do not add
   address-specific clears, texture alias shortcuts, movie skips, or manifest
   gaps to make the screenshot look better. If a depth-clear probe must stay
   for diagnosis, submit the transition and end any render pass **before** the
   clear, allocate transfer-destination usage for either clear consumer, and
   keep both flags off by default. Check with Vulkan validation where available
   ([clear command requirements](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdClearDepthStencilImage.html)).
2. For acceptance, use one provenance-verified APK with temporary diagnostic
   overrides disabled. Require **three cold boots to the real vista** behind
   intact, responsive UI, unchanged clean Attract/title, and a **15-minute
   same-PID menu idle** with no black/flat-color backdrop, stripes, blocks or
   specks, and no crash or device loss. Capture entry and late frames: in a
   previous three-boot trial, one initially stripe-free menu corrupted about
   11 minutes later (`docs/ANDROID_BORDERLANDS2_COMPLETION_PLAN.md:708`). Count
   all attempts; crash retries do not erase failures. Report stock Vulkan
   separately if tested. No need to enter NEW GAME to close this gate.
3. Deliver the minimal SDK patch against the preserved baseline, the failing
   and passing same-stage captures, exact build/driver/config details and the
   test tally. Keep game data, generated files, binaries and logs out of Git.
   Preserve the source patch separately from the ignored SDK tree; document
   how to apply it to the pinned reference plus the required local delta.
   Broader packaging/codegen hardening is a follow-up: explicit artifact paths,
   an Android post-codegen receipt and allow-listing missing source inputs.

## 4. Reference techniques mined from rePOP and ff13-lr-recomp

Mined 2026-11-17 from FulGerNet/rePOP (docs/VALIDATION.md device-graphics
entries) and Lazaer-YZY/ff13-lr-recomp (DECISIONS.md, docs/shader-pipeline.md,
patches/rexglue-sdk/, tools/lr_gui_tex.py — upstream ReXGlue SDK on Adreno 740
+ Turnip). Two of their "content renders black" bug classes are already fixed
in this SDK lineage and are ruled out for us:

- Texture `exp_adjust` read from fetch word 4 instead of word 3 — near-black
  scenes (ff13 patch 0034). Fixed here: `spirv_translator_fetch.cpp` carries
  the word-3 fix with the Forza Horizon 2 account.
- `VulkanSharedMemory::kComputeWrite` declaring read-only access, so resolve
  writes were never made available. Fixed here: `shared_memory.cpp` declares
  `SHADER_WRITE`.
- Xenia async compilation's placeholder pipeline rendering nothing while the
  real pipeline compiles. Moot here: every run sets
  `async_shader_compilation = false`.

Ported into this tree:

- `tools/textura_png.py` (local-only, like `despejo_png.py`): decodes raw
  guest-texture dumps — Xenos tiling in blocks, DXT1/3/5, DXN, DXT5A and
  8/16/32/64-bit formats — to PNG, and prints FNV-1a-64 plus nonzero counts
  in the `[PROBE]` log format, so a host decode can be compared with device
  probe lines directly. Untile/DXT math from ff13's `tools/lr_gui_tex.py`
  (validated on real game textures); 32bpp offsets cross-checked against
  `despejo_png.py`'s SDK-mirroring formula; known-block tests cover both DXT
  endpoint orders and every selector (rePOP's regression-suite lesson), and
  the extent formula matches the resolve extents in `[quadro]` log lines.
  Validated end-to-end against a real probe dump: hash and nonzero counts
  reproduce the device log exactly. Run `--selftest` before trusting any
  decode. This is the offline half of §2's texture-content check.
- One boot-time log line stating whether each S3TC/DXN guest format stays
  block-compressed on the device or falls back to the decompressing load
  shaders (`texture_cache.cpp`, after the BC fallback queries; ff13 patch
  0052 idea) — tells offline decodes which device load path a DXT texture
  actually took.
- Texture-content watch `gpu_sonda_texbase` (`pipeline/texture/cache.cpp`,
  in PrepareTextureLoad): for one configured guest base, logs
  `[PROBE][texwatch]` per decision — fmt/dims/guest size, outdated mask,
  valid-skip vs re-upload — cap 24, off when empty. Arm with `1AA1E000`:
  no lines = the fetch never reaches the cache; call#1 upload from poison
  = creation upload served the never-written slot; repeat skip =
  stale-skip shape (then the KB settle-recheck applies); repeat upload =
  invalidation storm. The offline readout for the run is staged in
  `borderlands.toml.texwatch`.
- Draw-state probe `gpu_sonda_estado_shaders` (`command_processor.cpp`, in
  IssueDraw after the dynamic state is issued): for draws selected by vertex
  or pixel shader hash — first 8 per hash per boot — logs the host-side
  actuals the `[traco]` guest-register census cannot show: the bound render
  pass key, the normalized color mask feeding the pipeline, the dynamic
  viewport/scissor as issued, the alpha-test registers, and whether the
  bound pipeline is a placeholder. Arm it with the scene VS
  `4EAE3C6EE362AEB8` and the composite PS `A8823050F2DB3C74` on the next
  probe run.
- Vertex-data probe `gpu_sonda_verts_shaders` (`command_processor.cpp`): for
  the first 2 draws per listed vertex shader hash, dumps the raw guest bytes
  of every bound vertex fetch plus the index buffer info into
  `direto_sonda/`, for offline position/UV decoding. CPU-side read of the
  guest mirror only — no GPU work, no barriers, no draw state change. Arm it
  with the scene VS `4EAE3C6EE362AEB8`.
- Pipeline-rejection audit (backlog item closed): a failing
  `vkCreateGraphicsPipelines` already fails gracefully end-to-end — creation
  logs + false, `draw_fail` logs + false, the PM4 handler logs "Failed in
  backend" and continues; no abort anywhere, and zero such lines in every
  menu logcat. The failure log is now capped to once per failing
  description (8 distinct) so a permanently rejected pipeline cannot rotate
  logcat.

Probe-authoring rules for every probe below (their recorded failures,
matching our own probe saga):

- Adreno does not honour chained barrier visibility. Every probe or feed
  barrier must take its src stage/access from the render target's tracked
  last write (`current_stage_mask()` / `current_access_mask()`), never rely
  on a compute-read -> fragment-read dependency chain.
- CPU-derived probe values need a logged sanity line, not only screenshots
  (their depth-1.0 clear encoding survived visual checks).
- Keep logging capped, and confirm a new probe fires in its first run.

Frame anatomy reference: ff13's title frame is the same Xenos idiom as the
BL2 menu, working on Turnip — bright layer into the 1x colour RT, alias the
EDRAM as 4x depth, ALWAYS-depth/REPLACE-stencil fullscreen rectangle, alias
back to colour (black background), then menu draws, resolve, compose. Their
bad-frame signature ("later passes' draws missing from the RT at resolve time
while the base layer is there") is our band pattern; and skipping the colour
ownership transfers flips their background bright — a cheap diagnostic of
transfer direction on any BL2 frame. If no writer for fmt1 base0 exists even
in the guest PM4 stream, chase the guest-side condition (a host-stub
dependency) rather than the GPU — rePOP's "command-stream corruption and
missing work" lesson.

Designed but deliberately not yet ported: rePOP's TEXCHECK — a capped
on-device comparison of uploaded texture bytes against CPU-decoded pixels,
hashes-only logging and a kill-switch — is the intended shape of the
texture-content probe for the next device session, following the
probe-authoring rules above.

Windows is not a verified visual reference. If a patch is to be shared there,
first isolate fork-only helpers (`src/hook_utils.h:192`, `src/load_fail_probe.cpp:212`,
`:667`), regenerate with the Windows manifest **before** CMake configure, and
run the Windows smoke workflow in [AGENTS.md](../AGENTS.md). Do not copy the local
Android Vulkan workarounds into the official Windows SDK build.
