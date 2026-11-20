// borderlands - project-side deterministic stub for XamVoiceSetMicArrayIdleUsers.
//
// The game reaches this export DYNAMICALLY via GetProcAddressByOrdinal(0x48C),
// which resolves through the global PPC function registry (see
// hook_registry.cpp), NOT through the ELF symbol. The registry entry is swapped
// at startup, so both paths run this body.
//
// Cause (SDK src/kernel/xam/xam_voice.cpp): the export is a bare
// REX_EXPORT_STUB, which logs and returns WITHOUT touching ctx.r3. PPC
// returns in r3, and r3 still holds arg0 on entry, so the guest reads back
// its own first argument as the status code. SetMicArrayIdleUsers(non-zero
// mask) then looks like FAILED(HRESULT) and pushes voice init down an error
// path whose device list head is NULL (fault seen as guest read-0x4 in
// sub_82F7A7E0 right after the STUB line).
//
// Fix: return X_ERROR_SUCCESS (0) deterministically.
// Remove this file once the SDK gives setters a real success return.
#include <atomic>
#include <cstdint>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/types.h>

#include "borderlands_cvars.h"

namespace {

void NoteActive() {
  static std::atomic<bool> logged{false};
  if (!logged.exchange(true)) {
    REXKRNL_INFO("[borderlands] XamVoiceSetMicArrayIdleUsers hook active (stub={})",
                 REXCVAR_GET(bl_voice_micarray_stub) ? 1 : 0);
  }
}

u32 MicArrayIdleUsers_guarded(u32 users) {
  (void)users;
  return 0;
}

}  // namespace

REX_HOOK_RAW(__imp__XamVoiceSetMicArrayIdleUsers) {
  NoteActive();
  if (REXCVAR_GET(bl_voice_micarray_stub)) {
    rex::ppc::HostToGuestFunction<MicArrayIdleUsers_guarded>(ctx, base);
  }
}
