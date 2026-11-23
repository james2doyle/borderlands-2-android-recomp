// borderlands - edge-triggered UE3 engine/HUD readiness probe.
//
// Hooks AWillowHUD::execGetHUDMovie (0x82DBF6E8) and emits a single-line
// "[borderlands][state] hud_ready" marker when both AWillowHUD::HUDMovie
// (+0x308) and AWillowHUD::PawnOwner (+0x238) are non-null. Harnesses can then
// distinguish "engine says the gameplay HUD exists" from screenshot pixel
// heuristics (title/main_menu/class_select/confirm_character/post_confirm).
//
// Why this site instead of UGameEngine::Tick / UGameViewportClient::Draw:
// the exec thunk already receives the AWillowHUD object in r3, so no GEngine
// global VA has to be located or trusted. Verified in
// artifacts/gaps/default_image.pe (flat image, base 0x82000000):
//   0x82DBF6E8  81640018  lwz   r11,0x18(r4)   ; FFrame.Code += 1
//   0x82DBF6EC  396B0001  addi  r11,r11,1
//   0x82DBF6F0  91640018  stw   r11,0x18(r4)
//   0x82DBF6F4  81430308  lwz   r10,0x308(r3)  ; AWillowHUD::HUDMovie
//   0x82DBF6F8  91450000  stw   r10,0(r5)      ; out parms / return slot
//   0x82DBF6FC  4E800020  blr
//   r3 = AWillowHUD*, r4 = FFrame*, r5 = out parms.
// 0x8396775C (and the mirrored 0x8396C1FC) in .data hold 0x82DBF6E8 between
// the AWillowHUD native-table siblings 0x82DBF700 (GetWeaponScopeMovie) and
// 0x82DBF6D8, and the image has no direct bl caller: the game reaches it
// through the UScript native table. That is why it needed an explicit
// manifest registration and why it shows up as a MISSING_FUNC during the
// Confirm Character -> gameplay load (borderlands_851.1.log:44662).
//
// Pure diagnostics: the guest accessor always runs first, every field read is
// range-checked through willow_sdk_layouts.h, the log is transition-only
// (movie/pawn pair) and CappedLog-bounded, so it cannot flood the log.
#include <atomic>
#include <cstdint>

#include <rex/hook.h>
#include <rex/logging.h>

#include "borderlands_cvars.h"
#include "hook_utils.h"
#include "willow_sdk_layouts.h"

// Original entry (always-original body; our REX_HOOK_RAW overrides the weak
// alias at link time).
REX_EXTERN(__imp__sub_82DBF6E8);

namespace {

borderlands::hooks::CappedLog g_state_log("engine_state");
// Packed (PawnOwner, HUDMovie) of the last logged transition; 0 = none yet.
// Re-logging a changed pair makes a second gameplay entry (new pawn/HUD movie)
// visible while a steady frame-by-frame stream stays silent.
std::atomic<uint64_t> g_last_ready_key{0};

}  // namespace

REX_HOOK_RAW(sub_82DBF6E8) {
  const uint32_t hud = static_cast<uint32_t>(ctx.r3.u64);
  // Always run the guest accessor first, even when the probe is disabled: it
  // advances FFrame.Code and writes the UScript return value.
  __imp__sub_82DBF6E8(ctx, base);
  if (!REXCVAR_GET(bl_engine_state_probe) ||
      hud < borderlands::hooks::kMinGuestAddress) {
    return;
  }
  uint32_t movie = 0;
  uint32_t pawn = 0;
  if (!borderlands::willow::TryReadFieldPointer(
          hud, borderlands::willow::willow_hud::kHUDMovie, movie) ||
      !borderlands::willow::TryReadFieldPointer(
          hud, borderlands::willow::willow_hud::kPawnOwner, pawn)) {
    return;
  }
  const uint64_t key = (static_cast<uint64_t>(pawn) << 32) | movie;
  if (g_last_ready_key.exchange(key, std::memory_order_acq_rel) == key) {
    return;
  }
  if (!g_state_log()) {
    return;
  }
  const uint32_t player = borderlands::willow::ReadFieldPointer(
      hud, borderlands::willow::willow_hud::kWPlayerOwner);
  const float hp = borderlands::willow::ReadFieldF32(
      pawn, borderlands::willow::pawn::kHealthVar);
  REXKRNL_INFO(
      "[borderlands][state] hud_ready hud={:08X} movie={:08X} pawn={:08X} "
      "player={:08X} hp={:.1f}",
      hud, movie, pawn, player, hp);
}
