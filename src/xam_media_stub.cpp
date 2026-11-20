// borderlands - project-side deterministic stubs for XamMediaVerification*
// (xam_misc.cpp bare REX_EXPORT_STUBs: log and return WITHOUT touching r3,
// so guest reads garbage status and loops Verify -> stall). Return
// X_ERROR_SUCCESS (0) deterministically. Remove when SDK gives real impl.
#include <atomic>
#include <cstdint>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/types.h>

#include "borderlands_cvars.h"
#include "hook_utils.h"

namespace {

template <auto Symbol>
void NoteActive(const PPCContext& ctx, const char* symbol) {
  static std::atomic<bool> logged{false};
  if (!logged.exchange(true)) {
    REXKRNL_INFO(
        "[borderlands] {} hook active (success={}); first hit r3={:08X} r4={:08X} r5={:08X} "
        "r6={:08X}",
        symbol, REXCVAR_GET(bl_media_verify_success) ? 1 : 0,
        static_cast<uint32_t>(ctx.r3.u64), static_cast<uint32_t>(ctx.r4.u64),
        static_cast<uint32_t>(ctx.r5.u64), static_cast<uint32_t>(ctx.r6.u64));
  }
}

u32 MediaGuarded(u32 a0, u32 a1, u32 a2, u32 a3) {
  (void)a0;
  (void)a1;
  (void)a2;
  (void)a3;
  return 0;
}

u32 CreateGuarded(u32 level) {
  (void)level;
  return 0;
}

u32 FailedBlocksGuarded(mapped_u32 buf, u32 a1, u32 a2, u32 a3) {
  (void)a1;
  (void)a2;
  (void)a3;
  // Guest wrapper fallback sets *(buf+20)=1 on missing export; caller
  // treats 1 as completion (clears 0x10000000 armed bit, exits 0.5s
  // poll), 0 keeps polling. Mimic fallback to exit poll.
  if (buf && borderlands::hooks::IsReadableGuestRange(buf.guest_address(), 24)) {
    buf.Zero(24);
    *(buf + 5) = rex::be_u32(1);
  }
  return 0;
}

}  // namespace

REX_HOOK_RAW(__imp__XamMediaVerificationCreate) {
  NoteActive<&__imp__XamMediaVerificationCreate>(ctx, "__imp__XamMediaVerificationCreate");
  if (REXCVAR_GET(bl_media_verify_success)) {
    rex::ppc::HostToGuestFunction<CreateGuarded>(ctx, base);
  }
}

REX_HOOK_RAW(__imp__XamMediaVerificationClose) {
  NoteActive<&__imp__XamMediaVerificationClose>(ctx, "__imp__XamMediaVerificationClose");
  if (REXCVAR_GET(bl_media_verify_success)) {
    rex::ppc::HostToGuestFunction<MediaGuarded>(ctx, base);
  }
}

REX_HOOK_RAW(__imp__XamMediaVerificationVerify) {
  NoteActive<&__imp__XamMediaVerificationVerify>(ctx, "__imp__XamMediaVerificationVerify");
  if (REXCVAR_GET(bl_media_verify_success)) {
    rex::ppc::HostToGuestFunction<MediaGuarded>(ctx, base);
  }
}

REX_HOOK_RAW(__imp__XamMediaVerificationFailedBlocks) {
  NoteActive<&__imp__XamMediaVerificationFailedBlocks>(ctx,
                                                       "__imp__XamMediaVerificationFailedBlocks");
  if (REXCVAR_GET(bl_media_verify_success)) {
    rex::ppc::HostToGuestFunction<FailedBlocksGuarded>(ctx, base);
  }
}

REX_HOOK_RAW(__imp__XamMediaVerificationInject) {
  NoteActive<&__imp__XamMediaVerificationInject>(ctx, "__imp__XamMediaVerificationInject");
  if (REXCVAR_GET(bl_media_verify_success)) {
    rex::ppc::HostToGuestFunction<MediaGuarded>(ctx, base);
  }
}
