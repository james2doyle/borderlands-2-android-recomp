// borderlands - project-side compatibility toggle definitions.
#include "borderlands_cvars.h"

#include "d3d9_poll_yield.h"

namespace {
constexpr const char* kCategory = "Borderlands";
}  // namespace

REXCVAR_DEFINE_BOOL(bl_intro_skip, false, kCategory,
                    "Skip the startup/intro movie playlist tick (movies_intro_skip)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_intro_frameskip, false, kCategory,
                    "Skip MegaIntro via EOS frame-jump; requires bl_a29d08_full")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_movie_stop_apc_deliver, false, kCategory,
                    "Deliver the movie-stop APC from the game thread F1 wait loop")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_movie_stop_force_pending_done, false, kCategory,
                    "Clear the dead pending-task counter in the movie-stop teardown wait")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_movie_stop_clear_active_around_drain, true, kCategory,
                    "Temporarily clear 0x83A096F0 around sub_824D8E20 inside forced "
                    "sub_824D85F8 teardown on tid=6 when Bink object [8]==0")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_touch_input_log, false, kCategory,
                    "Log touch/virtual-gamepad state transitions ([borderlands][touch]) for "
                    "deterministic replay")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_movie_wait_bypass, false, kCategory,
                    "Bypass the engine movie-wait entry once the movie-stop APC is pending")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_movie_f1_wait_skip, false, kCategory,
                    "Skip the F1 consumer call after the movie stop instead of spinning on its wait")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_async_event_kick, false, kCategory,
                    "Re-set the event for guest threads still parked on one (async wakeup loss)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_async_apc_deliver, false, kCategory,
                    "Deliver pending user APCs from the game thread F1 spin")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_a29d08_full, true, kCategory,
                    "Run the full execGetGearboxAIFactory body (required to advance past MegaIntro EOS)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_movie_basename_rewrite, true, kCategory,
                    "Rewrite empty Movies\\.bik opens to Attract.bik")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_menumap_rewrite, true, kCategory,
                    "Rewrite MenuMap.umap opens to CookedXbox360/Menumap.xxx")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_dirty_disc_suppress, true, kCategory,
                    "Continue instead of exiting on XamShowDirtyDiscErrorUI")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_loader_exit_suppress, false, kCategory,
                    "Suppress (return from) XamLoaderLaunchTitle/TerminateTitle instead of exiting")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_package_mount_stub, true, kCategory,
                    "Answer package mount/query exports with ERROR_FILE_NOT_FOUND")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_media_verify_success, true, kCategory,
                    "Answer XamMediaVerification* exports with deterministic success")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_device_id_stub, true, kCategory,
                    "Answer storage-device queries with dummy device 0x1")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_voice_micarray_stub, true, kCategory,
                    "Answer XamVoiceSetMicArrayIdleUsers with success")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_xex_privilege_override, true, kCategory,
                    "Report Xex privileges 11/23 (utility drive/partition) as absent")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_mount_presignal, false, kCategory,
                    "Pre-signal mount gate event 0x8394D078 on the scheduling thread")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_workqueue_kick, false, kCategory,
                    "Kick the TID11 work-queue wait on event 0x400088CC")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_d3d9_ring_poll_yield, true, kCategory,
                    "Backoff-yield after bounded busy runs in D3D9 ring poll sub_82E67CD8")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_d3d9_query_poll_yield, false, kCategory,
                    "Backoff-yield after bounded busy runs in D3D9 query poll sub_82E68B08")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_INT32(bl_d3d9_poll_yield_interval,
                     borderlands::kD3D9PollYieldDefaultInterval, kCategory,
                     "Busy D3D9 polls per bounded spin window (1..4096)")
    .range(borderlands::kD3D9PollYieldMinInterval,
           borderlands::kD3D9PollYieldMaxInterval)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_input_lock, true, kCategory,
                    "Serialize XamInput* calls to fix the RefreshDevices() data race")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_content_root_intern, true, kCategory,
                    "Intern XamContentCreate* root names to fix the deferred string_view use-after-scope")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_thread_placement, false, kCategory,
                    "Move named light helper threads to the little CPU cluster (Android)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REXCVAR_DEFINE_BOOL(bl_ue3_names, false, kCategory,
                    "Resolve UE3 object/FFrame names through GNames in the load-fail probes")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_engine_state_probe, true, kCategory,
                    "Log edge-triggered UE3 HUD/pawn readiness from AWillowHUD::execGetHUDMovie")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_reflect_probe, false, kCategory,
                    "One-shot bounded UClass property walk from the engine-state probe "
                    "([borderlands][reflect])")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_INT32(bl_ue3_draw_distance_scale, 0, kCategory,
                     "UE3 MaxDrawDistanceScale percent applied in "
                     "FSystemSettings::ApplyNewSettings (0=game default, "
                     "25..150 = 0.25..1.50; foliage scaled alongside)")
    .range(0, 150)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_INT32(bl_ue3_detail_mode, -1, kCategory,
                     "UE3 DetailMode applied in FSystemSettings::ApplyNewSettings "
                     "(-1=game default, 0=Low, 1=Medium, 2=High, 3=Ultra)")
    .range(-1, 3)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_INT32(bl_ue3_dynamic_shadows, -1, kCategory,
                     "UE3 DynamicShadows UBOOL applied in "
                     "FSystemSettings::ApplyNewSettings (-1=game default, "
                     "0=Off, 1=On)")
    .range(-1, 1)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_INT32(bl_ue3_post_processing, -1, kCategory,
                     "UE3 post-processing UBOOLs applied in "
                     "FSystemSettings::ApplyNewSettings (-1=game default, "
                     "0=Off/Reduced, 1=On)")
    .range(-1, 1)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_INT32(bl_ue3_particle_lod_bias, -1, kCategory,
                     "UE3 ParticleLODBias applied in "
                     "FSystemSettings::ApplyNewSettings (-1=game default, "
                     "0=High, 1=Medium, 2=Low)")
    .range(-1, 2)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
