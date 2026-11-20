// borderlands - project-side suppression for the noreturn title loaders.
//
// The SDK implementations of XamLoaderLaunchTitle / XamLoaderTerminateTitle
// call KernelState::TerminateTitle() and never return. Returning from the call
// site (the old stub behavior) falls through into invalid guest paths and
// breaks clean exit/relaunch. Forward to the SDK by default; the bring-up
// suppression is now an explicit cvar.
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/types.h>

#include "borderlands_cvars.h"
#include "hook_utils.h"
#include "sdk_internal_decls.h"

namespace {

void LaunchTitle_guarded(mapped_string raw_name_ptr, u32 flags) {
  if (!REXCVAR_GET(bl_loader_exit_suppress)) {
    rex::kernel::xam::XamLoaderLaunchTitle_entry(raw_name_ptr, flags);
    return;
  }
  static borderlands::hooks::CappedLog log("XamLoaderLaunchTitle suppressed");
  if (log()) {
    REXKRNL_INFO("[borderlands] XamLoaderLaunchTitle suppressed (flags={:#x})", flags);
  }
}

void TerminateTitle_guarded() {
  if (!REXCVAR_GET(bl_loader_exit_suppress)) {
    rex::kernel::xam::XamLoaderTerminateTitle_entry();
    return;
  }
  static borderlands::hooks::CappedLog log("XamLoaderTerminateTitle suppressed");
  if (log()) {
    REXKRNL_INFO("[borderlands] XamLoaderTerminateTitle suppressed");
  }
}

}  // namespace

REX_HOOK_RAW(__imp__XamLoaderLaunchTitle) {
  rex::ppc::HostToGuestFunction<LaunchTitle_guarded>(ctx, base);
}

REX_HOOK_RAW(__imp__XamLoaderTerminateTitle) {
  rex::ppc::HostToGuestFunction<TerminateTitle_guarded>(ctx, base);
}
