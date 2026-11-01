// borderlands - project-side fix for a ReXGlue 0.10.0 input race.
//
// Crash: rexruntimerd.dll+0x1211d1 (access violation) in
//   std::_Destroy_range<std::allocator<rex::input::DeviceInfo>>,
// reached from rex::input::InputSystem::RefreshDevices().
//
// In the 0.10.0 SDK, InputSystem::GetState/SetState/GetCapabilities call
// RefreshDevices() on every call, which clears and rebuilds the devices_
// vector (DeviceInfo holds two std::strings) with no lock. Xenia serializes
// these calls (xam_input.cc takes input_system->lock()); ReXGlue dropped that.
// Borderlands polls XInput from more than one guest thread (e.g. during the
// Prelude movie), so two threads can free the same strings -> heap corruption.
//
// Fix: the exe defines its own __imp__XamInputGetCapabilities/GetState/SetState.
// These shadow the SDK's DLL exports at link time (the generated code binds
// them by symbol; REX_EXTERN is plain extern "C", not dllimport), take one
// process-wide mutex, and forward to the SDK's unchanged *_entry functions.
// Remove this file once the SDK serializes InputSystem itself.

#include <atomic>
#include <mutex>

#include <rex/hook.h>
#include <rex/input/input.h>
#include <rex/logging.h>
#include <rex/types.h>

namespace rex::kernel::xam {
// Exported from rexruntime (see xam_input.cpp in the SDK source).
u32 XamInputGetCapabilities_entry(u32 user_index, u32 flags,
                                  ppc_ptr_t<rex::input::X_INPUT_CAPABILITIES> caps);
u32 XamInputGetState_entry(u32 user_index, u32 flags,
                           ppc_ptr_t<rex::input::X_INPUT_STATE> input_state);
u32 XamInputSetState_entry(u32 user_index, u32 unk,
                           ppc_ptr_t<rex::input::X_INPUT_VIBRATION> vibration);
}  // namespace rex::kernel::xam

namespace {

std::recursive_mutex& InputLock() {
  static std::recursive_mutex m;
  return m;
}

void NoteActive() {
  static std::atomic<bool> logged{false};
  if (!logged.exchange(true)) {
    REXKRNL_INFO("[borderlands] XamInput serialization hook active (input race fix)");
  }
}

}  // namespace

REX_HOOK_RAW(__imp__XamInputGetCapabilities) {
  NoteActive();
  std::lock_guard<std::recursive_mutex> lock(InputLock());
  rex::ppc::HostToGuestFunction<rex::kernel::xam::XamInputGetCapabilities_entry>(ctx, base);
}

REX_HOOK_RAW(__imp__XamInputGetState) {
  NoteActive();
  std::lock_guard<std::recursive_mutex> lock(InputLock());
  rex::ppc::HostToGuestFunction<rex::kernel::xam::XamInputGetState_entry>(ctx, base);
}

REX_HOOK_RAW(__imp__XamInputSetState) {
  NoteActive();
  std::lock_guard<std::recursive_mutex> lock(InputLock());
  rex::ppc::HostToGuestFunction<rex::kernel::xam::XamInputSetState_entry>(ctx, base);
}
