// borderlands - edge-triggered UE3 engine/HUD readiness & reflection probe.
// UE3/GFxUI reference: https://github.com/DemonRem/UnrealEngine3 (2011 branch).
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
// Optional bl_reflect_probe (default false) piggybacks on the same site: at most
// once for AWillowHUD and once for the AWillowPlayerController behind
// WPlayerOwner, walk the live UClass PropertyLink/SuperStruct chain and log
//   [borderlands][reflect] <Class>.<Prop> off=0x<hex>
// for the fields the follow-ups need (HUDMovie, PawnOwner, WPlayerOwner,
// GFxUIManager, MyWillowPawn). ue3::WalkClassProperties bounds the walk to 8
// super levels / 64 properties; the CVAR-off path adds no log output.
//
// Pure diagnostics: the guest accessor always runs first, every field read is
// range-checked through willow_sdk_layouts.h, the log is transition-only
// (movie/pawn pair) and CappedLog-bounded, so it cannot flood the log.
#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>

#include <rex/hook.h>
#include <rex/logging.h>

#include "borderlands_cvars.h"
#include "hook_utils.h"
#include "ue3_sdk_helpers.h"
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

// GNames is the TArray<FNameEntry*> that FName::StaticInit builds. Guest VA
// proven for game/default.xex in load_fail_probe.cpp (image base 0x82000000,
// .data RVA 0x1A0CD60; 0x823B02F4 addi r8,r11,-0x32A0). Only used to turn the
// reflect probe's UClass/UProperty FNames into text, so an unreadable table
// degrades to index text instead of aborting the walk.
constexpr uint32_t kUe3GNamesVa = 0x83A0CD60u;

// Reflect probe one-shot flags. Separate per target because WPlayerOwner is
// still null on the first HUD movie; the WPC walk retries until it is set.
std::atomic<bool> g_reflect_hud_done{false};
std::atomic<bool> g_reflect_wpc_done{false};
borderlands::hooks::CappedLog g_reflect_log("reflect");

// Only these offsets are worth a log line; every other property in the bounded
// walk is skipped before formatting its name.
constexpr std::string_view kReflectPropertyNames[] = {
    "HUDMovie", "PawnOwner", "WPlayerOwner", "GFxUIManager", "MyWillowPawn"};

bool IsReflectProperty(std::string_view name) {
  for (const std::string_view key : kReflectPropertyNames) {
    if (name == key) {
      return true;
    }
  }
  return false;
}

void ReflectClassProperties(uint32_t guest_object, const char* target) {
  const borderlands::ue3::UObjectView object = borderlands::ue3::ReadUObject(guest_object);
  if (!object.valid || object.klass < borderlands::hooks::kMinGuestAddress) {
    if (g_reflect_log()) {
      REXKRNL_INFO("[borderlands][reflect] {} obj={:08X} <no UClass>", target, guest_object);
    }
    return;
  }
  const borderlands::ue3::UObjectView class_object =
      borderlands::ue3::ReadUObject(object.klass);
  std::string class_name;
  if (!class_object.valid ||
      !borderlands::ue3::ResolveFNameString(class_object.name, kUe3GNamesVa, class_name) ||
      class_name.empty()) {
    class_name = borderlands::ue3::Hex32(object.klass);
  }
  if (g_reflect_log()) {
    REXKRNL_INFO("[borderlands][reflect] {} obj={:08X} class={}", target, guest_object,
                 class_name);
  }
  const std::size_t visited = borderlands::ue3::WalkClassProperties(
      object.klass, kUe3GNamesVa,
      [&](const borderlands::ue3::UPropertyView& property, uint32_t gnames_tarray_va) {
        std::string name;
        if (!borderlands::ue3::ResolveFNameString(property.name, gnames_tarray_va, name) ||
            !IsReflectProperty(name)) {
          return true;
        }
        if (!g_reflect_log()) {
          return false;
        }
        REXKRNL_INFO("[borderlands][reflect] {}.{} off=0x{:X}", class_name, name,
                     property.offset);
        return true;
      });
  if (visited == borderlands::ue3::kMaxClassProperties && g_reflect_log()) {
    REXKRNL_INFO("[borderlands][reflect] {} class={} property walk truncated at {}", target,
                 class_name, visited);
  }
}

void MaybeReflectProbe(uint32_t hud) {
  if (!REXCVAR_GET(bl_reflect_probe)) {
    return;
  }
  if (!g_reflect_hud_done.exchange(true, std::memory_order_acq_rel)) {
    ReflectClassProperties(hud, "hud");
  }
  // ReadFieldPointer returns 0 for null/unreadable, so a menu-time call leaves
  // the WPC flag unset and the next gameplay-time call retries.
  const uint32_t player = borderlands::willow::ReadFieldPointer(
      hud, borderlands::willow::willow_hud::kWPlayerOwner);
  if (player == 0 || g_reflect_wpc_done.exchange(true, std::memory_order_acq_rel)) {
    return;
  }
  ReflectClassProperties(player, "wpc");
}

}  // namespace

REX_HOOK_RAW(sub_82DBF6E8) {
  const uint32_t hud = static_cast<uint32_t>(ctx.r3.u64);
  // Always run the guest accessor first, even when the probes are disabled: it
  // advances FFrame.Code and writes the UScript return value.
  __imp__sub_82DBF6E8(ctx, base);
  if (hud < borderlands::hooks::kMinGuestAddress) {
    return;
  }
  MaybeReflectProbe(hud);
  if (!REXCVAR_GET(bl_engine_state_probe)) {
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
