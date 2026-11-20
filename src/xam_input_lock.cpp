// borderlands - project-side fix for a ReXGlue 0.10.0 input race.
//
// Crash: rexruntimerd.dll+0x1211d1 (access violation) in
//   std::_Destroy_range<std::allocator<rex::input::DeviceInfo>>,
//   reached from rex::input::InputSystem::RefreshDevices().
//
// In the 0.10.0 SDK, InputSystem::GetState/SetState/GetCapabilities/
// GetKeystroke call RefreshDevices() on every call, which clears and rebuilds
// the devices_ vector (DeviceInfo holds two std::strings) with no lock. Xenia
// serializes these calls (xam_input.cc takes input_system->lock()); ReXGlue
// dropped that. Borderlands polls XInput from more than one guest thread (e.g.
// during the Prelude movie), so two threads can free the same strings -> heap
// corruption.
//
// Fix: this file defines its own __imp__XamInput* bodies. They shadow the SDK's
// DLL exports at link time (the generated code binds them by symbol; REX_EXTERN
// is plain extern "C", not dllimport), take one process-wide mutex, and forward
// to the SDK's unchanged *_entry functions. Remove this file once the SDK
// serializes InputSystem itself.
#include <atomic>
#include <mutex>

#include <rex/hook.h>
#include <rex/input/input.h>
#include <rex/logging.h>
#include <rex/types.h>

#include "borderlands_cvars.h"
#include "sdk_internal_decls.h"

namespace {

std::mutex& InputLock() {
  static std::mutex m;
  return m;
}

void NoteActive() {
  static std::atomic<bool> logged{false};
  if (!logged.exchange(true)) {
    REXKRNL_INFO("[borderlands] XamInput serialization hook active (input race fix)");
  }
}

template <auto Entry>
void Forward(PPCContext& ctx, uint8_t* base) {
  if (!REXCVAR_GET(bl_input_lock)) {
    rex::ppc::HostToGuestFunction<Entry>(ctx, base);
    return;
  }
  NoteActive();
  std::lock_guard<std::mutex> lock(InputLock());
  rex::ppc::HostToGuestFunction<Entry>(ctx, base);
}

}  // namespace

REX_HOOK_RAW(__imp__XamInputGetCapabilities) {
  Forward<rex::kernel::xam::XamInputGetCapabilities_entry>(ctx, base);
}

REX_HOOK_RAW(__imp__XamInputGetCapabilitiesEx) {
  Forward<rex::kernel::xam::XamInputGetCapabilitiesEx_entry>(ctx, base);
}

REX_HOOK_RAW(__imp__XamInputGetState) {
  Forward<rex::kernel::xam::XamInputGetState_entry>(ctx, base);
}

REX_HOOK_RAW(__imp__XamInputSetState) {
  Forward<rex::kernel::xam::XamInputSetState_entry>(ctx, base);
}

REX_HOOK_RAW(__imp__XamInputGetKeystroke) {
  Forward<rex::kernel::xam::XamInputGetKeystroke_entry>(ctx, base);
}

REX_HOOK_RAW(__imp__XamInputGetKeystrokeEx) {
  Forward<rex::kernel::xam::XamInputGetKeystrokeEx_entry>(ctx, base);
}
