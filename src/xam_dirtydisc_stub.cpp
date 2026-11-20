// borderlands - project-side stub: guest Disc Read Error is fatal in SDK
// (xam_ui.cpp exit(1)). On Android, missing optional files trigger it even
// for non-fatal content. Continuing lets MenuMap load attempt proceed.
#include <atomic>
#include <cstdint>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/types.h>

#include "borderlands_cvars.h"
#include "hook_utils.h"
#include "sdk_internal_decls.h"

namespace {

void DirtyDiscError_guarded(u32 user_index) {
  if (!REXCVAR_GET(bl_dirty_disc_suppress)) {
    rex::kernel::xam::XamShowDirtyDiscErrorUI_entry(user_index);
    return;
  }
  static borderlands::hooks::CappedLog log("XamShowDirtyDiscErrorUI suppressed");
  if (log()) {
    REXKRNL_INFO("[borderlands] XamShowDirtyDiscErrorUI suppressed, guest continues");
  }
}

}  // namespace

REX_HOOK_RAW(__imp__XamShowDirtyDiscErrorUI) {
  rex::ppc::HostToGuestFunction<DirtyDiscError_guarded>(ctx, base);
}
