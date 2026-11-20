// borderlands - project-side compatibility toggle definitions.
#include "borderlands_cvars.h"

namespace {
constexpr const char* kCategory = "Borderlands";
}  // namespace

REXCVAR_DEFINE_BOOL(bl_intro_skip, true, kCategory,
                    "Skip the startup/intro movie playlist tick (movies_intro_skip)")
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

REXCVAR_DEFINE_BOOL(bl_workqueue_kick, true, kCategory,
                    "Kick the TID11 work-queue wait on event 0x400088CC")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_input_lock, true, kCategory,
                    "Serialize XamInput* calls to fix the RefreshDevices() data race")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_content_root_intern, true, kCategory,
                    "Intern XamContentCreate* root names to fix the deferred string_view use-after-scope")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(bl_thread_pin_middle, false, kCategory,
                    "Pin game threads to the middle CPU cluster (Android sched_setaffinity)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
