// borderlands - project-side override for XexCheckExecutablePrivilege.
//
// SDK (src/kernel/xboxkrnl/xboxkrnl_modules.cpp) implements
// XexCheckExecutablePrivilege_entry(u32 privilege) as a BOOL check of bit
// `privilege` in the XEX system-flags header: mask = 1 << privilege; return
// (flags & mask) != 0. Privilege values are bit indices into
// xex2_system_flags (include/rex/system/util/xex2_info.h): 11 = 0x800
// (XEX_SYSTEM_INSECURE_UTILITY_DRIVE), 23 = 0x800000
// (XEX_SYSTEM_ACCESS_UTILITY_PARTITIONS).
//
// The guest mount gate sub_8319EF60 checks privilege 11 at loc_8319F2B0
// immediately before XamTaskSchedule (0x835589FC) + KeWaitForSingleObject:
// `li r3,11; bl __imp__XexCheckExecutablePrivilege; cmplwi r3,0; bne
// loc_8319F380`. Return 0 falls through to the schedule path; non-zero
// takes the sub_8319EAD8 alternate path and never schedules callback
// 0x8319ED28, so the gate event 0x8394D078 never wakes (see
// xam_mount_shadow.cpp). The same gate checks privilege 23 at loc_8319EFEC
// (`li r3,23`), and sub_8318EFFC checks 11 then 23 (`beq` proceeds, non-zero
// fails with r3=0/5). Borderlands' XEX has bits 11/23 set, so the SDK
// returns 1 and blocks the schedule on a host with no utility drive.
//
// Fix: force return 0 (privilege absent) for 11 and 23 to take the
// mount-gate schedule path; forward all other privileges to the SDK's
// entry unchanged. Only argument registers are read; guest state is
// otherwise untouched.
// Remove this file once the SDK reports host-appropriate privileges.
#include <atomic>
#include <cstdint>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/types.h>

#include "borderlands_cvars.h"
#include "sdk_internal_decls.h"

namespace {

void NoteActive() {
  static std::atomic<bool> logged{false};
  if (!logged.exchange(true)) {
    REXKRNL_INFO("[borderlands] XexCheckExecutablePrivilege hook active (override={})",
                 REXCVAR_GET(bl_xex_privilege_override) ? 1 : 0);
  }
}

// BOOL XexCheckExecutablePrivilege(privilege bit-index).
u32 XexCheckExecutablePrivilege_guarded(u32 privilege) {
  NoteActive();
  if (REXCVAR_GET(bl_xex_privilege_override) && (privilege == 11 || privilege == 23)) {
    return 0;
  }
  return rex::kernel::xboxkrnl::XexCheckExecutablePrivilege_entry(privilege);
}

}  // namespace

REX_HOOK_RAW(__imp__XexCheckExecutablePrivilege) {
  rex::ppc::HostToGuestFunction<XexCheckExecutablePrivilege_guarded>(ctx, base);
}
