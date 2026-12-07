// borderlands - default-preserving UE3 GSystemSettings overrides.
//
// Hooks FSystemSettings::ApplyNewSettings (sub_824ED050). When the caller
// passes the GSystemSettings global base in r3 (0x83A1F12C), any non-default
// bl_ue3_* CVAR override is written into the FSystemSettings struct at
// 0x83A1F130 before the original runs, so ApplyNewSettings snapshots and
// applies the overridden fields. With every CVAR at its sentinel the plan
// is empty and the guest struct is left exactly as the game set it up.
//
// The planning itself is the rex-free helper in ue3_system_settings_logic.h
// (covered by tests/tier_a_tests.cpp); this file only owns the guest writes.
#include <cstdint>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/func.h>
#include <rex/types.h>

#include "borderlands_cvars.h"
#include "hook_utils.h"
#include "ue3_system_settings_logic.h"

// Original entry (always-original body; our REX_HOOK_RAW overrides the weak
// alias at link time).
REX_EXTERN(__imp__sub_824ED050);

REX_HOOK_RAW(sub_824ED050) {
  namespace ue3_settings = borderlands::ue3_system_settings;

  if (ctx.r3.u32 == ue3_settings::kGlobalBase) {
    const int32_t draw_distance_percent = REXCVAR_GET(bl_ue3_draw_distance_scale);
    const int32_t detail_mode = REXCVAR_GET(bl_ue3_detail_mode);
    const int32_t dynamic_shadows = REXCVAR_GET(bl_ue3_dynamic_shadows);
    const int32_t post_processing = REXCVAR_GET(bl_ue3_post_processing);
    const int32_t particle_lod_bias = REXCVAR_GET(bl_ue3_particle_lod_bias);
    const ue3_settings::OverridePlan plan = ue3_settings::PlanOverrides(
        ue3_settings::SettingsValues{draw_distance_percent, detail_mode, dynamic_shadows,
                                     /*scale_foliage=*/true, post_processing,
                                     particle_lod_bias});

    if (!plan.empty()) {
      uint32_t written = 0;
      for (const ue3_settings::GuestWrite& write : plan) {
        // WriteGuestU32 byte-swaps to big-endian guest order (float fields
        // arrive here as IEEE-754 bits) and refuses unmapped ranges.
        if (borderlands::hooks::WriteGuestU32(write.address, write.value)) {
          ++written;
        }
      }
      static borderlands::hooks::CappedLog log("ue3-system-settings");
      if (log()) {
        REXKRNL_INFO(
            "[borderlands][ue3-settings] sub_824ED050 overrides draw_distance_scale={} "
            "detail_mode={} dynamic_shadows={} post_processing={} "
            "particle_lod_bias={} writes={}/{}",
            draw_distance_percent, detail_mode, dynamic_shadows, post_processing,
            particle_lod_bias, written, static_cast<uint32_t>(plan.size));
      }
    }
  }

  __imp__sub_824ED050(ctx, base);
}
