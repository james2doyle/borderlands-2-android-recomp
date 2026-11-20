// borderlands - project-side deterministic stubs for the storage-device
// binding path (predicted next blocker after voice init; same hazard class
// as XamVoiceSetMicArrayIdleUsers).
//
// Like the mic-array export, these may be reached via dynamic ordinal lookup
// through the global PPC function registry (see hook_registry.cpp).
//
// The headless XamShowDeviceSelectorUI auto-succeeds with dummy device 0x1,
// but XamUserGetDeviceId (xam_user.cpp) and XamContentGetDefaultDevice
// (xam_content_device.cpp) are bare REX_EXPORT_STUBs: they log and return
// WITHOUT touching ctx.r3, so the guest reads back its own first argument.
// A non-zero device id then looks like failure/invalid device, causing a
// re-prompt loop or a NULL-device deref downstream.
//
// Fix: return the dummy device 0x1 / success deterministically. The first-hit
// register log records the caller's actual argument shape so the return
// contract can be verified against guest call sites.
// Remove this file once the SDK gives these real behavior.
#include <atomic>
#include <cstdint>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/types.h>

#include "borderlands_cvars.h"

namespace {

template <auto Symbol>
void NoteActive(const PPCContext& ctx, const char* symbol) {
  static std::atomic<bool> logged{false};
  if (!logged.exchange(true)) {
    REXKRNL_INFO(
        "[borderlands] {} hook active (stub={}); first hit r3={:08X} r4={:08X} r5={:08X} "
        "r6={:08X}",
        symbol, REXCVAR_GET(bl_device_id_stub) ? 1 : 0, static_cast<uint32_t>(ctx.r3.u64),
        static_cast<uint32_t>(ctx.r4.u64), static_cast<uint32_t>(ctx.r5.u64),
        static_cast<uint32_t>(ctx.r6.u64));
  }
}

// DWORD XamUserGetDeviceId(HANDLE user) -> device id; 0x1 = dummy device.
u32 UserGetDeviceId_guarded(u32 user) {
  (void)user;
  return 0x1;
}

// DWORD XamContentGetDefaultDevice() -> device id; 0x1 = dummy device.
u32 ContentGetDefaultDevice_guarded() {
  return 0x1;
}

}  // namespace

REX_HOOK_RAW(__imp__XamUserGetDeviceId) {
  NoteActive<&__imp__XamUserGetDeviceId>(ctx, "__imp__XamUserGetDeviceId");
  if (REXCVAR_GET(bl_device_id_stub)) {
    rex::ppc::HostToGuestFunction<UserGetDeviceId_guarded>(ctx, base);
  }
}

REX_HOOK_RAW(__imp__XamContentGetDefaultDevice) {
  NoteActive<&__imp__XamContentGetDefaultDevice>(ctx, "__imp__XamContentGetDefaultDevice");
  if (REXCVAR_GET(bl_device_id_stub)) {
    rex::ppc::HostToGuestFunction<ContentGetDefaultDevice_guarded>(ctx, base);
  }
}
