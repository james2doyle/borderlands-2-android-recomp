// borderlands - rex-free override planning for UE3 GSystemSettings.
//
// Extracted so the (address, value) decisions can be tested offline
// (tests/tier_a_tests.cpp) without the SDK or guest memory. The hook in
// ue3_system_settings.cpp owns the guest reads/writes and passes the CVAR
// values in explicitly.
//
// Containing global: FSystemSettings sits at 0x83A1F130u, four bytes into
// the global whose base (the `this` passed to FSystemSettings::
// ApplyNewSettings, sub_824ED050) is 0x83A1F12Cu. All offsets below are from
// 0x83A1F130u and all fields are 4-byte big-endian guest values; float
// fields travel as their IEEE-754 bits in a u32 so the caller can hand them
// straight to WriteGuestU32 (which byte-swaps to big-endian).
#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace borderlands::ue3_system_settings {

// Global base passed in r3 to sub_824ED050 (FSystemSettings::ApplyNewSettings).
inline constexpr uint32_t kGlobalBase = 0x83A1F12Cu;
inline constexpr uint32_t kApplyNewSettingsAddress = 0x824ED050u;

// FSystemSettings fields (offsets from kSettingsAddress).
inline constexpr uint32_t kSettingsAddress = 0x83A1F130u;
inline constexpr uint32_t kDetailModeOffset = 0x000u;
inline constexpr uint32_t kMaxDrawDistanceScaleOffset = 0x004u;
inline constexpr uint32_t kMotionBlurOffset = 52u;          // 0x34
inline constexpr uint32_t kDepthOfFieldOffset = 60u;        // 0x3C
inline constexpr uint32_t kAmbientOcclusionOffset = 64u;    // 0x40
inline constexpr uint32_t kBloomOffset = 68u;               // 0x44
inline constexpr uint32_t kAllowLightShaftsOffset = 72u;    // bAllowLightShafts, 0x48
inline constexpr uint32_t kDistortionOffset = 76u;          // 0x4C
inline constexpr uint32_t kFogVolumesOffset = 96u;          // 0x60
inline constexpr uint32_t kParticleLodBiasOffset = 112u;    // 0x70
inline constexpr uint32_t kFoliageDrawRadiusMultiplierOffset = 0x378u;
inline constexpr uint32_t kDynamicShadowsOffset = 0x3B0u;

inline constexpr uint32_t kDetailModeAddress = kSettingsAddress + kDetailModeOffset;
inline constexpr uint32_t kMaxDrawDistanceScaleAddress =
    kSettingsAddress + kMaxDrawDistanceScaleOffset;
inline constexpr uint32_t kMotionBlurAddress = kSettingsAddress + kMotionBlurOffset;
inline constexpr uint32_t kDepthOfFieldAddress = kSettingsAddress + kDepthOfFieldOffset;
inline constexpr uint32_t kAmbientOcclusionAddress =
    kSettingsAddress + kAmbientOcclusionOffset;
inline constexpr uint32_t kBloomAddress = kSettingsAddress + kBloomOffset;
inline constexpr uint32_t kAllowLightShaftsAddress =
    kSettingsAddress + kAllowLightShaftsOffset;
inline constexpr uint32_t kDistortionAddress = kSettingsAddress + kDistortionOffset;
inline constexpr uint32_t kFogVolumesAddress = kSettingsAddress + kFogVolumesOffset;
inline constexpr uint32_t kParticleLodBiasAddress =
    kSettingsAddress + kParticleLodBiasOffset;
inline constexpr uint32_t kFoliageDrawRadiusMultiplierAddress =
    kSettingsAddress + kFoliageDrawRadiusMultiplierOffset;
inline constexpr uint32_t kDynamicShadowsAddress =
    kSettingsAddress + kDynamicShadowsOffset;

// Default-preserving sentinels: while a CVAR holds its sentinel the game
// default is untouched, so stock visuals are preserved unless the user
// explicitly chooses an override (TOML or the Android Config Overlay).
inline constexpr int32_t kDefaultDrawDistancePercent = 0;
inline constexpr int32_t kDefaultDetailMode = -1;
inline constexpr int32_t kDefaultDynamicShadows = -1;
inline constexpr int32_t kDefaultPostProcessing = -1;
inline constexpr int32_t kDefaultParticleLodBias = -1;

// Draw-distance percent bounds applied to any non-sentinel value.
inline constexpr int32_t kMinDrawDistancePercent = 25;
inline constexpr int32_t kMaxDrawDistancePercent = 150;

// UE3 DetailMode values: 0=Low, 1=Medium, 2=High, 3=Ultra. The Config
// Overlay only exposes up to High; 3 stays accepted for hand-edited TOML.
inline constexpr int32_t kMinDetailMode = 0;
inline constexpr int32_t kMaxDetailMode = 3;

// ParticleLODBias values: 0=High, 1=Medium, 2=Low.
inline constexpr int32_t kMinParticleLodBias = 0;
inline constexpr int32_t kMaxParticleLodBias = 2;

inline int32_t ClampDrawDistancePercent(int32_t percent) {
  return std::clamp(percent, kMinDrawDistancePercent, kMaxDrawDistancePercent);
}

inline uint32_t FloatBits(float value) { return std::bit_cast<uint32_t>(value); }

// One planned big-endian guest write: `value` is the host-order u32 to hand
// to WriteGuestU32 (float fields carry their IEEE-754 bits).
struct GuestWrite {
  uint32_t address = 0;
  uint32_t value = 0;
};

// Fixed-capacity plan (detail + draw distance + 7 post-processing fields +
// particle LOD + foliage + shadows = 12), so the hook needs no allocation
// and the tests can index/iterate it directly.
struct OverridePlan {
  std::array<GuestWrite, 12> writes{};
  std::size_t size = 0;

  [[nodiscard]] bool empty() const { return size == 0; }
  const GuestWrite* begin() const { return writes.data(); }
  const GuestWrite* end() const { return writes.data() + size; }
  const GuestWrite& operator[](std::size_t index) const { return writes[index]; }
};

struct SettingsValues {
  int32_t draw_distance_percent = kDefaultDrawDistancePercent;
  int32_t detail_mode = kDefaultDetailMode;
  int32_t dynamic_shadows = kDefaultDynamicShadows;
  // Scale FoliageDrawRadiusMultiplier alongside MaxDrawDistanceScale so a
  // reduced draw distance does not leave foliage popping at the old radius.
  bool scale_foliage = true;
  int32_t post_processing = kDefaultPostProcessing;
  int32_t particle_lod_bias = kDefaultParticleLodBias;
};

// Computes the exact (address, u32 value) writes for the given CVAR values,
// in ascending-address order. All-default sentinels produce an empty plan.
//
// - draw_distance_percent: 0 = game default (no write); any other value is
//   clamped to 25..150 and written as percent/100 as a BE float to both
//   MaxDrawDistanceScale and (when scale_foliage) FoliageDrawRadiusMultiplier.
// - detail_mode: any negative (the -1 sentinel) = game default; otherwise
//   clamped to 0..3 (Low..Ultra).
// - dynamic_shadows: any negative (the -1 sentinel) = game default;
//   otherwise normalized to a UBOOL (nonzero -> 1).
// - post_processing: any negative (the -1 sentinel) = game default;
//   otherwise normalized to a UBOOL (0 -> 0, nonzero -> 1) and written to
//   all 7 post-processing fields (MotionBlur, DepthOfField,
//   AmbientOcclusion, Bloom, bAllowLightShafts, Distortion, FogVolumes).
// - particle_lod_bias: any negative (the -1 sentinel) = game default;
//   otherwise clamped to 0..2 (0=High, 1=Medium, 2=Low).
inline OverridePlan PlanOverrides(const SettingsValues& values) {
  OverridePlan plan;
  const auto push = [&plan](uint32_t address, uint32_t value) {
    plan.writes[plan.size++] = GuestWrite{address, value};
  };

  if (values.detail_mode >= 0) {
    const int32_t detail_mode =
        std::clamp(values.detail_mode, kMinDetailMode, kMaxDetailMode);
    push(kDetailModeAddress, static_cast<uint32_t>(detail_mode));
  }

  if (values.draw_distance_percent != kDefaultDrawDistancePercent) {
    const int32_t percent = ClampDrawDistancePercent(values.draw_distance_percent);
    const uint32_t bits = FloatBits(static_cast<float>(percent) / 100.0f);
    push(kMaxDrawDistanceScaleAddress, bits);
  }

  if (values.post_processing >= 0) {
    const uint32_t ubool = values.post_processing != 0 ? 1u : 0u;
    push(kMotionBlurAddress, ubool);
    push(kDepthOfFieldAddress, ubool);
    push(kAmbientOcclusionAddress, ubool);
    push(kBloomAddress, ubool);
    push(kAllowLightShaftsAddress, ubool);
    push(kDistortionAddress, ubool);
    push(kFogVolumesAddress, ubool);
  }

  if (values.particle_lod_bias >= 0) {
    const int32_t bias =
        std::clamp(values.particle_lod_bias, kMinParticleLodBias, kMaxParticleLodBias);
    push(kParticleLodBiasAddress, static_cast<uint32_t>(bias));
  }

  // Foliage (0x378) and shadows (0x3B0) follow the post-processing fields
  // above, keeping the plan in ascending-address order.
  if (values.draw_distance_percent != kDefaultDrawDistancePercent && values.scale_foliage) {
    const int32_t percent = ClampDrawDistancePercent(values.draw_distance_percent);
    const uint32_t bits = FloatBits(static_cast<float>(percent) / 100.0f);
    push(kFoliageDrawRadiusMultiplierAddress, bits);
  }

  if (values.dynamic_shadows >= 0) {
    push(kDynamicShadowsAddress, values.dynamic_shadows != 0 ? 1u : 0u);
  }

  return plan;
}

inline OverridePlan PlanOverrides(int32_t draw_distance_percent, int32_t detail_mode,
                                  int32_t dynamic_shadows, bool scale_foliage = true) {
  return PlanOverrides(SettingsValues{draw_distance_percent, detail_mode, dynamic_shadows,
                                      scale_foliage});
}

inline OverridePlan PlanOverrides(int32_t draw_distance_percent, int32_t detail_mode,
                                  int32_t dynamic_shadows, int32_t post_processing,
                                  int32_t particle_lod_bias, bool scale_foliage = true) {
  return PlanOverrides(SettingsValues{draw_distance_percent, detail_mode, dynamic_shadows,
                                      scale_foliage, post_processing, particle_lod_bias});
}

inline std::optional<GuestWrite> FindWrite(const OverridePlan& plan, uint32_t address) {
  for (const GuestWrite& write : plan) {
    if (write.address == address) {
      return write;
    }
  }
  return std::nullopt;
}

}  // namespace borderlands::ue3_system_settings
