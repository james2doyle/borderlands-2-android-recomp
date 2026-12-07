// borderlands - project-side compatibility toggles.
//
// These gate the bring-up workarounds in src/. Defaults preserve the behavior
// that reached the current Windows/Android milestones; set one to false in
// borderlands.toml or --<name>=false to A/B it without a rebuild.
#pragma once

#include <rex/cvar.h>

// Startup/intro movie playlist skip (movies_intro_skip.cpp).
REXCVAR_DECLARE(bool, bl_intro_skip);
// MegaIntro EOS frame-jump (SDK watchdog); off: play the movie out. Requires
// bl_a29d08_full so the post-movie UnrealScript frame advances past opcode 22.
REXCVAR_DECLARE(bool, bl_intro_frameskip);
// Deliver the queued movie-stop APC from the game thread's F1 wait loop.
REXCVAR_DECLARE(bool, bl_movie_stop_apc_deliver);
// Clear the dead pending-task counter in the movie-stop teardown wait.
REXCVAR_DECLARE(bool, bl_movie_stop_force_pending_done);
// Temporarily clear 0x83A096F0 around sub_824D8E20 inside the forced
// sub_824D85F8 teardown on tid=6 when the Bink object [8]==0.
REXCVAR_DECLARE(bool, bl_movie_stop_clear_active_around_drain);
// Log touch/virtual-gamepad state transitions ([borderlands][touch]) for
// deterministic replay of a touch session through mnk keybinds.
REXCVAR_DECLARE(bool, bl_touch_input_log);
// Bypass the engine movie-wait entry once the movie-stop APC is pending.
REXCVAR_DECLARE(bool, bl_movie_wait_bypass);
// Skip the F1 consumer call after the movie stop; never block on the dead
// movie-callback wait.
REXCVAR_DECLARE(bool, bl_movie_f1_wait_skip);
// Re-set the event for guest threads still parked on one (async wakeup loss).
REXCVAR_DECLARE(bool, bl_async_event_kick);
// Deliver pending user APCs (async read completions) from the F1 spin.
REXCVAR_DECLARE(bool, bl_async_apc_deliver);
// Run the full execGetGearboxAIFactory body (result write plus FFrame.Code
// advance) instead of the partial result-only override. Required by
// bl_intro_frameskip; keep separate for one-CVAR A/B tests.
REXCVAR_DECLARE(bool, bl_a29d08_full);
// Empty Movies\.bik -> Attract.bik rewrite (movies_empty_basename_guard.cpp).
REXCVAR_DECLARE(bool, bl_movie_basename_rewrite);
// MenuMap.umap -> CookedXbox360/Menumap.xxx rewrite.
REXCVAR_DECLARE(bool, bl_menumap_rewrite);
// Suppress XamShowDirtyDiscErrorUI (which exits in the SDK).
REXCVAR_DECLARE(bool, bl_dirty_disc_suppress);
// Suppress the noreturn XamLoaderLaunchTitle/TerminateTitle exits.
REXCVAR_DECLARE(bool, bl_loader_exit_suppress);
// Deterministic XamContent mount/package stubs.
REXCVAR_DECLARE(bool, bl_package_mount_stub);
// Deterministic XamMediaVerification* success.
REXCVAR_DECLARE(bool, bl_media_verify_success);
// Deterministic storage-device id (0x1) stubs.
REXCVAR_DECLARE(bool, bl_device_id_stub);
// Deterministic XamVoiceSetMicArrayIdleUsers success.
REXCVAR_DECLARE(bool, bl_voice_micarray_stub);
// Force XexCheckExecutablePrivilege 11/23 to 0.
REXCVAR_DECLARE(bool, bl_xex_privilege_override);
// Pre-signal the XamTaskSchedule mount gate event 0x8394D078.
REXCVAR_DECLARE(bool, bl_mount_presignal);
// Kick the TID11 work-queue wait on 0x400088CC.
REXCVAR_DECLARE(bool, bl_workqueue_kick);
// Independently gate adaptive backoff yields in the measured D3D9 busy-wait polls.
REXCVAR_DECLARE(bool, bl_d3d9_ring_poll_yield);
REXCVAR_DECLARE(bool, bl_d3d9_query_poll_yield);
// Busy polls in each bounded spin window; consulted only when a poll-yield gate is enabled.
REXCVAR_DECLARE(int32_t, bl_d3d9_poll_yield_interval);
// Serialize XamInput* calls around InputSystem::RefreshDevices().
REXCVAR_DECLARE(bool, bl_input_lock);
// Intern XamContentCreate* root names into process-lifetime storage.
REXCVAR_DECLARE(bool, bl_content_root_intern);
// Move only named light helper threads to the little CPU cluster (Android).
// Critical game, renderer, streaming, and pipeline threads stay schedulable.
REXCVAR_DECLARE(bool, bl_thread_placement);
// Resolve UE3 object/FFrame names through GNames in the load-fail probes.
REXCVAR_DECLARE(bool, bl_ue3_names);
// Log edge-triggered UE3 engine/HUD readiness from AWillowHUD::execGetHUDMovie.
REXCVAR_DECLARE(bool, bl_engine_state_probe);
// One-shot bounded UClass property walk (AWillowHUD and AWillowPlayerController)
// from the same probe, logging [borderlands][reflect] <Class>.<Prop> off=0x...
REXCVAR_DECLARE(bool, bl_reflect_probe);
// UE3 GSystemSettings overrides applied in FSystemSettings::ApplyNewSettings
// (sub_824ED050, ue3_system_settings.cpp). Sentinels preserve game defaults:
// draw distance 0 = default (else percent 25..150 -> 0.25..1.50), detail mode
// -1 = default (else 0=Low, 1=Medium, 2=High, 3=Ultra), dynamic shadows
// -1 = default (else 0=Off, 1=On), post-processing -1 = default (else
// 0=Off/Reduced, 1=On applied to all 7 post-processing fields), particle
// LOD bias -1 = default (else 0=High, 1=Medium, 2=Low).
REXCVAR_DECLARE(int32_t, bl_ue3_draw_distance_scale);
REXCVAR_DECLARE(int32_t, bl_ue3_detail_mode);
REXCVAR_DECLARE(int32_t, bl_ue3_dynamic_shadows);
REXCVAR_DECLARE(int32_t, bl_ue3_post_processing);
REXCVAR_DECLARE(int32_t, bl_ue3_particle_lod_bias);
