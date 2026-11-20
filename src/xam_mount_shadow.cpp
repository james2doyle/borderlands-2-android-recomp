// borderlands - project-side deterministic stubs for package mount.
//
// XamContentMountPackage / XamContentCreateAndMountPackage
// (src/kernel/xam/xam_content.cpp) are bare REX_EXPORT_STUBs: they log and
// return WITHOUT touching ctx.r3, so the guest reads back its own first
// argument as the status. A mount call would get non-deterministic garbage
// instead of a clean failure.
//
// BL2's CookedXbox360/*.xxx content is already loose on disk, so there is
// nothing to mount: answer "no package" deterministically so UE3 continues
// without DLC instead of hanging on a bogus mount handle. Only argument
// registers are read; guest state is otherwise untouched.
// Remove this file once the SDK gives these real behavior.
#include <atomic>
#include <cstdint>

#include <rex/hook.h>
#include <rex/kernel/xboxkrnl/threading.h>
#include <rex/logging.h>
#include <rex/ppc/func.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xevent.h>
#include <rex/system/xthread.h>
#include <rex/types.h>

#include "borderlands_cvars.h"
#include "hook_utils.h"
#include "sdk_internal_decls.h"

namespace {

constexpr uint32_t kGateEvent = 0x8394D078;
constexpr uint32_t kWorkQueueEvent = 0x400088CC;
// Return address of __imp__KeWaitForSingleObject in sub_82E6F1B8
// (generated/default/borderlands_recomp.21.cpp).
constexpr uint32_t kWorkQueueWaitCaller = 0x82E6F254;

void LogFirstHit(const char* symbol, const PPCContext& ctx) {
  REXKRNL_INFO(
      "[borderlands] {} hook active (stub={}); first hit r3={:08X} r4={:08X} r5={:08X} "
      "r6={:08X}",
      symbol, REXCVAR_GET(bl_package_mount_stub) ? 1 : 0, static_cast<uint32_t>(ctx.r3.u64),
      static_cast<uint32_t>(ctx.r4.u64), static_cast<uint32_t>(ctx.r5.u64),
      static_cast<uint32_t>(ctx.r6.u64));
}

// Each export gets its own first-hit note. All of these remain generic stubs
// until a guest caller proves a different out-parameter/success contract.
template <auto Symbol>
void MountStub(PPCContext& ctx, const char* symbol) {
  static std::atomic<bool> logged{false};
  if (!logged.exchange(true)) {
    LogFirstHit(symbol, ctx);
  }
  if (REXCVAR_GET(bl_package_mount_stub)) {
    // Win32 ERROR_FILE_NOT_FOUND; the SDK's X_ERROR_FILE_NOT_FOUND is the same value.
    ctx.r3.u64 = 2;
  }
}

// The guest mount gate sub_8319EF60 XamTaskSchedules callback 0x8319ED28, then
// KeWaitForSingleObject (no timeout) on event 0x8394D078. The callback's own
// KeSetEvent (issued after it stores message+16) is the correct release. The
// optional pre-signal below is off by default: firing it on the scheduling
// thread raced the callback and let the gate read stale mount status.
constexpr uint32_t kMountCallback = 0x8319ED28;

u32 XamTaskSchedule_guarded(mapped_void callback,
                            ppc_ptr_t<rex::kernel::xam::XTASK_MESSAGE> message,
                            mapped_u32 unknown, mapped_u32 handle_ptr) {
  u32 r = rex::kernel::xam::XamTaskSchedule_entry(callback, message, unknown, handle_ptr);
  if (XSUCCEEDED(r) && callback.guest_address() == kMountCallback &&
      REXCVAR_GET(bl_mount_presignal)) {
    if (auto* event = borderlands::hooks::GuestPtr<rex::system::X_KEVENT>(kGateEvent)) {
      if (event->header.type == 0 || event->header.type == 1) {
        rex::kernel::xboxkrnl::xeKeSetEvent(event, 1, 0);
        static borderlands::hooks::CappedLog log("mount gate pre-signal 0x8394D078");
        if (log()) {
          REXKRNL_INFO("[borderlands] XamTaskSchedule {:08X}: pre-signaled gate event {:08X}",
                       kMountCallback, kGateEvent);
        }
      }
    }
  }
  return r;
}

bool IsExpectedEvent(uint32_t guest_address) {
  auto* event = borderlands::hooks::GuestPtr<rex::system::X_KEVENT>(guest_address);
  return event && (event->header.type == 0 || event->header.type == 1);
}

uint32_t CurrentGuestReturnAddress() {
  auto* thread = rex::system::XThread::GetCurrentThread();
  if (!thread || !thread->thread_state() || !thread->thread_state()->context()) {
    return 0;
  }
  return static_cast<uint32_t>(thread->thread_state()->context()->lr);
}

u32 KeWaitForSingleObject_guarded(mapped_void object_ptr, u32 wait_reason,
                                  u32 processor_mode, u32 alertable,
                                  mapped_u64 timeout_ptr) {
  // TID11 work-queue park (sub_82E6F1B8 on ctx+60 = 0x400088CC): the producer
  // DPC path never fires; kick so the bounded wait returns and the consumer
  // loop can proceed. TID11 re-waits in a 30ms poll loop and the guest
  // KeResetEvent re-arms after each wake, so a once-only kick is insufficient.
  // The address alone is not enough: require the known caller and an event
  // object so a shifted allocation cannot assert/corrupt another wait.
  const uint32_t guest = object_ptr.guest_address();
  if (guest == kWorkQueueEvent && REXCVAR_GET(bl_workqueue_kick)) {
    const uint32_t caller = CurrentGuestReturnAddress();
    if (caller == kWorkQueueWaitCaller && IsExpectedEvent(guest)) {
      static std::atomic<bool> logged{false};
      if (!logged.exchange(true)) {
        REXKRNL_INFO("[borderlands] work-queue park kick: signal {:08X} from caller {:08X}",
                     kWorkQueueEvent, caller);
      }
      rex::kernel::xboxkrnl::xeKeSetEvent(
          borderlands::hooks::GuestPtr<rex::system::X_KEVENT>(guest), 1, 0);
    } else {
      static borderlands::hooks::CappedLog mismatch("work-queue kick skipped");
      if (mismatch()) {
        REXKRNL_INFO(
            "[borderlands] work-queue wait {:08X} not kicked: caller={:08X} "
            "event_type_valid={}",
            kWorkQueueEvent, caller, IsExpectedEvent(guest) ? 1 : 0);
      }
    }
  }

  const bool is_gate = guest == kGateEvent;
  if (is_gate) {
    static borderlands::hooks::CappedLog enter("mount gate KeWait enter");
    if (enter()) {
      REXKRNL_INFO("[borderlands][probe] KeWait enter obj={:08X} reason={} alertable={}", kGateEvent,
                   wait_reason, alertable);
    }
  }
  u32 result = rex::kernel::xboxkrnl::KeWaitForSingleObject_entry(
      object_ptr, wait_reason, processor_mode, alertable, timeout_ptr);
  if (is_gate) {
    static borderlands::hooks::CappedLog exit("mount gate KeWait return");
    if (exit()) {
      REXKRNL_INFO("[borderlands][probe] KeWait return obj={:08X} status={:#010x}", kGateEvent,
                   result);
    }
  }
  return result;
}

}  // namespace

REX_HOOK_RAW(__imp__XamContentMountPackage) {
  MountStub<&__imp__XamContentMountPackage>(ctx, "__imp__XamContentMountPackage");
}

REX_HOOK_RAW(__imp__XamContentCreateAndMountPackage) {
  MountStub<&__imp__XamContentCreateAndMountPackage>(ctx,
                                                     "__imp__XamContentCreateAndMountPackage");
}

REX_HOOK_RAW(__imp__XamContentOpenPackageFile) {
  MountStub<&__imp__XamContentOpenPackageFile>(ctx, "__imp__XamContentOpenPackageFile");
}

REX_HOOK_RAW(__imp__XamContentClosePackageFile) {
  MountStub<&__imp__XamContentClosePackageFile>(ctx, "__imp__XamContentClosePackageFile");
}

REX_HOOK_RAW(__imp__XamContentOpenFileInternal) {
  MountStub<&__imp__XamContentOpenFileInternal>(ctx, "__imp__XamContentOpenFileInternal");
}

REX_HOOK_RAW(__imp__XamContentGetMountedPackageByRootName) {
  MountStub<&__imp__XamContentGetMountedPackageByRootName>(
      ctx, "__imp__XamContentGetMountedPackageByRootName");
}

REX_HOOK_RAW(__imp__XamTaskSchedule) {
  rex::ppc::HostToGuestFunction<XamTaskSchedule_guarded>(ctx, base);
}

REX_HOOK_RAW(__imp__KeWaitForSingleObject) {
  rex::ppc::HostToGuestFunction<KeWaitForSingleObject_guarded>(ctx, base);
}
