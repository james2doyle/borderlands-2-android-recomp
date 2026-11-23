// borderlands - field layouts for the Borderlands 2 guest classes the Android
// hooks inspect.
//
// Reference: https://github.com/DemonRem/UnrealEngine3 (2011 branch, Engine/GFxUI)
// Source: GitHub 2217936322/Borderlands2 & mellw0101/BL2_Classes ("Borderlands2
// 1.0.228.55487" SDK, KK UE3 SDK Generator v1.7.3.0, x86, #pragma pack(4)).
// The guest is 32-bit big-endian, so 4-byte-packed offsets carry over unchanged.
//
// Guest-image checks (artifacts/gaps/default_image.pe, flat base 0x82000000):
//   82A29D14  lwz r10,0x94(r3)   UGearboxGlobals::TheAIFactory
//   82DBF6F4  lwz r10,0x308(r3)  AWillowHUD::HUDMovie
//   82DBF70C  lwz r10,0x30C(r3)  AWillowHUD::WeaponScopeMovie
//   82C1C838  lwz r4,0xBC(r3)    UWillowActionSequencePawn::MyWillowPawn
//   82C1C8D8  stw r30,0x124(r31) UWillowActionSequencePawn::LastYawCheck
// 0x82A29D08 is execGetGearboxAIFactory; it also advances FFrame.Code
// (82A29D0C addi r11,r11,1 / 82A29D10 stw r11,0x18(r4)). VALIDATION.md
// (2026-11-20 late) saw obj=42644000 field=424951E0 from [obj+0x94].
//
// Unmarked offsets are SDK-derived only: the SDK is the PC 1.0.228.55487 build
// while Android runs default.xex, so confirm with a capped dump before mutating
// state. UObject (Outer 0x28, Name 0x2C, Class 0x34) matches
// ue3_sdk_helpers.h. This header is inspection-only and never writes guest
// memory; every read is range-checked through hook_utils.h.
//
// The AWillowPlayerController / AWillowPlayerReplicationInfo / GFx offsets below
// come from the same 1.0.228.55487 SDK (mellw0101/BL2_Classes class layouts) and
// are NOT guest-verified yet. Enable bl_reflect_probe to print the live
// UProperty offsets (engine_state_probe.cpp) before trusting them.
//
// Field types matter: Willow shield values are int32_t (not float) and
// inventory ItemLocation/Mark are single bytes. Reading them with the wrong
// helper silently produces plausible-looking garbage.
#pragma once

#include <cstdint>
#include <cstring>

#include "hook_utils.h"
#include "ue3_sdk_helpers.h"

namespace borderlands::willow {

// UObject aliases used when walking outer/class links (the full view lives in
// ue3_sdk_helpers.h; values match kUObjectOuter/Name/Class).
namespace object {
inline constexpr uint32_t kOuter = 0x28, kName = 0x2C, kClass = 0x34;
}  // namespace object

// ---------------------------------------------------------------------------
// UEngine / UGameViewportClient
// Engine_classes.h:4323 UEngine, :4620 UGameEngine, :12192 UGameViewportClient.
// UE3 has no UGameInstance: UEngine.GamePlayers is the local-player list.
// ---------------------------------------------------------------------------
namespace engine {
inline constexpr uint32_t kConsoleClass = 0x00C0, kGameViewportClientClass = 0x00D0;
inline constexpr uint32_t kGamePlayers = 0x048C;   // TArray<ULocalPlayer*>
inline constexpr uint32_t kGameViewport = 0x0498;  // UGameViewportClient*
inline constexpr uint32_t kGPendingLevel = 0x0640; // UGameEngine (:4620)
}  // namespace engine

namespace game_viewport_client {
inline constexpr uint32_t kViewport = 0x0044, kViewportFrame = 0x0048;
inline constexpr uint32_t kUIController = 0x005C, kViewportConsole = 0x0060;
}  // namespace game_viewport_client

// UPlayer (Engine_classes.h:14617) and ULocalPlayer (:14649).
namespace local_player {
inline constexpr uint32_t kActor = 0x0040;       // UPlayer::Actor
inline constexpr uint32_t kControllerId = 0x0064, kViewportClient = 0x0068;
}  // namespace local_player

// ---------------------------------------------------------------------------
// AActor / APawn  (Engine_classes.h:3386, :31230)
// AWillowPawn does not redeclare these; the APawn offsets remain valid.
// ---------------------------------------------------------------------------
namespace actor {
inline constexpr uint32_t kLocation = 0x0060, kRotation = 0x006C;
inline constexpr uint32_t kOwner = 0x00A4, kBase = 0x00A8;
inline constexpr uint32_t kInstigator = 0x00DC, kWorldInfo = 0x00E0;
inline constexpr uint32_t kVelocity = 0x0104, kCollisionComponent = 0x0158;
}  // namespace actor

namespace pawn {
inline constexpr uint32_t kController = 0x01B0;   // AController*
inline constexpr uint32_t kGroundSpeed = 0x02A8;
inline constexpr uint32_t kHealthVar = 0x036C;    // float, replicated
inline constexpr uint32_t kHealthMaxVar = 0x0370; // float, replicated
inline constexpr uint32_t kHealthPool = 0x037C;   // FResourcePoolReference (0x0C)
inline constexpr uint32_t kPlayerReplicationInfo = 0x03EC;
inline constexpr uint32_t kMesh = 0x0430;         // USkeletalMeshComponent*
inline constexpr uint32_t kInventoryManagerClass = 0x0468;
inline constexpr uint32_t kInvManager = 0x046C;   // AInventoryManager*
inline constexpr uint32_t kWeapon = 0x0470, kOffHandWeapon = 0x0474;
}  // namespace pawn

// Health remains APawn.HealthPool/HealthVar above; AWillowPawn adds shields.
namespace willow_pawn {  // WillowGame_classes.h:25083
inline constexpr uint32_t kShieldArmor = 0x0768;          // FResourcePoolReference (0x0C)
// Both are int32_t, NOT float: ReadFieldF32 would reinterpret e.g. 0x0000012C
// as a denormal (2.75e-43). Use ReadFieldI32.
inline constexpr uint32_t kShieldVar = 0x0774;    // int32_t, replicated current shield
inline constexpr uint32_t kShieldMaxVar = 0x0778; // int32_t, replicated max shield
inline constexpr uint32_t kEquippedItems = 0x08C8;        // AWillowEquipAbleItem*[4]
inline constexpr uint32_t kHolsteredWeaponSlots = 0x0920; // AWillowWeapon*[3]
inline constexpr uint32_t kMyActionSkill = 0x0CB8;        // AActionSkill*
}  // namespace willow_pawn

namespace willow_player_pawn {  // WillowGame_classes.h:26421
inline constexpr uint32_t kLastCombatActionTime = 0x1074;
inline constexpr uint32_t kArms = 0x1078;  // UGearboxSkeletalMeshComponent*
}  // namespace willow_player_pawn

namespace willow_ai_pawn {  // WillowGame_classes.h:26011
inline constexpr uint32_t kMyWillowMind = 0x1084, kExpLevel = 0x1094;
inline constexpr uint32_t kInjured = 0x10C1;  // SDK field bInjured (uint8)
inline constexpr uint32_t kPlayerMaster = 0x1108;  // AWillowPlayerController*
}  // namespace willow_ai_pawn

// ---------------------------------------------------------------------------
// Inventory chain
// The SDK class is AWillowInventory (Engine_classes.h:45046); no UWillowInventory
// exists. AWeapon (:45207) derives from AWillowInventory, and AWillowWeapon
// (WillowGame_classes.h:30344) derives from AWeapon.
// ---------------------------------------------------------------------------
namespace willow_inventory {
inline constexpr uint32_t kMonetaryValue = 0x01D0, kQuantity = 0x01D8;
inline constexpr uint32_t kRarityLevel = 0x01DC, kExpLevel = 0x01E0;
// Single bytes, not dwords: read with TryReadFieldU8. Reading kItemLocation as
// a u32 would fold kMark (+0x225) and the padding at +0x226 into the value.
inline constexpr uint32_t kItemLocation = 0x0224;  // uint8 EItemLocation
inline constexpr uint32_t kMark = 0x0225;          // uint8
}  // namespace willow_inventory

namespace willow_weapon {
inline constexpr uint32_t kStoredAmmo = 0x09C4;
inline constexpr uint32_t kAmmoPool = 0x09C8;  // FResourcePoolReference (0x0C)
inline constexpr uint32_t kAmmoNotInClip = 0x09D4;
inline constexpr uint32_t kClipSize = 0x0A08, kReloadCnt = 0x0A28;
inline constexpr uint32_t kThirdPersonMesh = 0x0BCC, kCurrentSlot = 0x0BD0;
}  // namespace willow_weapon

// AWillowHUD (WillowGame_classes.h:22878)
namespace willow_hud {
inline constexpr uint32_t kPawnOwner = 0x0238;
inline constexpr uint32_t kWPlayerOwner = 0x0294;      // AWillowPlayerController*
inline constexpr uint32_t kHUDMovie = 0x0308;          // guest-verified
inline constexpr uint32_t kWeaponScopeMovie = 0x030C;  // guest-verified
}  // namespace willow_hud

// ---------------------------------------------------------------------------
// Player controller / replication / GFx layouts (1.0.228.55487 SDK, unverified
// in the guest image; see bl_reflect_probe).
// ---------------------------------------------------------------------------

// AWillowPlayerController (WillowGame_classes.h). The two back-button screens
// are adjacent one-byte enum fields, so a u32 read at 0xA53 would merge them.
namespace willow_player_controller {
inline constexpr uint32_t kLastActiveStatusMenuScreen = 0x0A53;  // uint8 EBackButtonScreen
inline constexpr uint32_t kQuickAccessScreen = 0x0A54;           // uint8 EBackButtonScreen
inline constexpr uint32_t kMyWillowPawn = 0x0B3C;                // AWillowPawn*
inline constexpr uint32_t kGFxUIManager = 0x11C4;                // UWillowGFxUIManager*
}  // namespace willow_player_controller

// AWillowPlayerReplicationInfo (WillowGame_classes.h:32259 in the reference
// SDK). HealthPool/ShieldArmor are FResourcePoolReference (0x0C) blocks, not
// floats.
namespace willow_player_replication_info {
inline constexpr uint32_t kExpLevel = 0x0258;     // int32_t
inline constexpr uint32_t kHealthPool = 0x03A4;   // FResourcePoolReference (0x0C)
inline constexpr uint32_t kShieldArmor = 0x03B0;  // FResourcePoolReference (0x0C)
inline constexpr uint32_t kBGfxMenuOpen = 0x03D2;  // uint8
}  // namespace willow_player_replication_info

// UWillowGFxUIManager (WillowGame_classes.h): UObject +0x3C, MyDefinition
// +0x3C, PlayerOwner +0x40, PlayerViewOffset +0x44 (FVector, 12), then
// ScreenMesh +0x50, RenderTarget +0x54, ScreenMovies +0x58.
namespace willow_gfx_ui_manager {
inline constexpr uint32_t kScreenMesh = 0x0050;    // UMeshComponent*
inline constexpr uint32_t kRenderTarget = 0x0054;  // UTextureRenderTarget2D*
inline constexpr uint32_t kScreenMovies = 0x0058;  // TArray<UGearboxGFxMovie*>
}  // namespace willow_gfx_ui_manager

// UWillowGFxMovie (WillowGame_classes.h) and its UGFxMoviePlayer base.
namespace willow_gfx_movie {
inline constexpr uint32_t kWPCOwner = 0x0260;  // AWillowPlayerController*
}  // namespace willow_gfx_movie

namespace gfx_movie_player {
inline constexpr uint32_t kRenderTexture = 0x00CC;  // UTextureRenderTarget2D*
}  // namespace gfx_movie_player

// UGearboxGlobals (GearboxFramework_classes.h:2113, base :12577)
namespace gearbox_globals {
inline constexpr uint32_t kSingletonInstance = 0x0048;  // UGearboxEngineGlobals
inline constexpr uint32_t kTheGlobalsDefinition = 0x0084;
inline constexpr uint32_t kTheAIFactory = 0x0094;  // guest-verified
inline constexpr uint32_t kTheBehaviorKernel = 0x00C0, kTheGFxManager = 0x00C8;
}  // namespace gearbox_globals

// ---------------------------------------------------------------------------
// UWillowActionSequencePawn (WillowGame_classes.h:35498)
// 0x82E0A000 (execWaitForPawnToTurn) branches to native 0x82C1C808, which loads
// MyWillowPawn (+0xBC).
// ---------------------------------------------------------------------------
namespace action_sequence {
inline constexpr uint32_t kMyGearboxMind = 0x00A8, kMyGearboxPawn = 0x00AC;
}  // namespace action_sequence

namespace willow_action_sequence_pawn {
inline constexpr uint32_t kWillowAI = 0x00B0, kMyNavHandle = 0x00B4;
inline constexpr uint32_t kMyWillowMind = 0x00B8;
inline constexpr uint32_t kMyWillowPawn = 0x00BC;  // guest-verified
inline constexpr uint32_t kPathData = 0x00C0;      // FPathFindData (0x58)
inline constexpr uint32_t kTarget = 0x0118, kTargetRec = 0x011C;
inline constexpr uint32_t kParentTargetRec = 0x0120;
inline constexpr uint32_t kLastYawCheck = 0x0124;  // guest-verified
}  // namespace willow_action_sequence_pawn

// ---------------------------------------------------------------------------
// Range-checked field readers (big-endian guest order)
// ---------------------------------------------------------------------------
inline constexpr uint32_t kInvalidU32 = 0xFFFFFFFFu;
inline constexpr uint32_t kMaxTArrayCount = 0x0010'0000u;
// Adds a field offset to a validated object base without wrapping.
inline bool FieldAddress(uint32_t base, uint32_t offset, uint32_t& out) {
  if (base < hooks::kMinGuestAddress) {
    return false;
  }
  const uint64_t address = static_cast<uint64_t>(base) + static_cast<uint64_t>(offset);
  if (address > 0xFFFF'FFFFull) {
    return false;
  }
  out = static_cast<uint32_t>(address);
  return true;
}
inline bool TryReadFieldU32(uint32_t base, uint32_t offset, uint32_t& out) {
  uint32_t address = 0;
  return FieldAddress(base, offset, address) && ue3::TryReadGuestU32(address, out);
}

// Returns kInvalidU32 when the base or the field range is not readable.
inline uint32_t ReadFieldU32(uint32_t base, uint32_t offset) {
  uint32_t value = 0;
  return TryReadFieldU32(base, offset, value) ? value : kInvalidU32;
}
inline bool TryReadFieldU8(uint32_t base, uint32_t offset, uint32_t& out) {
  uint32_t address = 0;
  if (!FieldAddress(base, offset, address)) {
    return false;
  }
  const uint32_t value = hooks::ReadGuestU8(address);
  if (value == kInvalidU32) {
    return false;
  }
  out = value;
  return true;
}
inline uint32_t ReadFieldU8(uint32_t base, uint32_t offset) {
  uint32_t value = 0;
  return TryReadFieldU8(base, offset, value) ? value : kInvalidU32;
}

// Reads a pointer field and requires the pointee's first dword to be readable.
// Null and garbage pointers fail instead of becoming 0xFFFFFFFF.
inline bool TryReadFieldPointer(uint32_t base, uint32_t offset, uint32_t& out) {
  uint32_t value = 0;
  if (!TryReadFieldU32(base, offset, value) || value < hooks::kMinGuestAddress ||
      !hooks::IsReadableGuestRange(value, sizeof(uint32_t))) {
    return false;
  }
  out = value;
  return true;
}
inline uint32_t ReadFieldPointer(uint32_t base, uint32_t offset) {
  uint32_t value = 0;
  return TryReadFieldPointer(base, offset, value) ? value : 0;
}
// Signed 32-bit field reader for the integer resources (Willow shields,
// experience, ...). Separate from TryReadFieldU32 so callers cannot silently
// compare a negative shield value as a huge unsigned one.
inline bool TryReadFieldI32(uint32_t base, uint32_t offset, int32_t& out) {
  uint32_t bits = 0;
  if (!TryReadFieldU32(base, offset, bits)) {
    return false;
  }
  std::memcpy(&out, &bits, sizeof(out));
  return true;
}

// Returns 0 on failure; use TryReadFieldI32 when zero is meaningful.
inline int32_t ReadFieldI32(uint32_t base, uint32_t offset) {
  int32_t value = 0;
  return TryReadFieldI32(base, offset, value) ? value : 0;
}
inline bool TryReadFieldF32(uint32_t base, uint32_t offset, float& out) {
  uint32_t bits = 0;
  if (!TryReadFieldU32(base, offset, bits)) {
    return false;
  }
  std::memcpy(&out, &bits, sizeof(out));
  return true;
}

// Returns 0.0f on failure; use TryReadFieldF32 when zero is meaningful.
inline float ReadFieldF32(uint32_t base, uint32_t offset) {
  float value = 0.0f;
  return TryReadFieldF32(base, offset, value) ? value : 0.0f;
}

// TArray header with a bounded count and readable element storage.
struct TArrayView {
  uint32_t data = 0, count = 0, max = 0;
  bool valid = false;
};

inline TArrayView ReadFieldTArray(uint32_t base, uint32_t offset) {
  TArrayView array;
  if (!TryReadFieldU32(base, offset + ue3::kTArrayData, array.data) ||
      !TryReadFieldU32(base, offset + ue3::kTArrayCount, array.count) ||
      !TryReadFieldU32(base, offset + ue3::kTArrayMax, array.max) ||
      array.count > kMaxTArrayCount) {
    return array;
  }
  array.valid = array.count == 0 ||
                (array.data >= hooks::kMinGuestAddress &&
                 hooks::IsReadableGuestRange(array.data, array.count * sizeof(uint32_t)));
  return array;
}

}  // namespace borderlands::willow
