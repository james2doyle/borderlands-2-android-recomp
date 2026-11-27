// borderlands - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::ReXApp.

#pragma once

#include <rex/rex_app.h>

#include "hook_registry.h"
#include "thread_affinity.h"

#if defined(BL_PGO)
namespace borderlands {
namespace pgo {
void StartProfileWriter();
}  // namespace pgo
}  // namespace borderlands
#endif

class BorderlandsApp : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
#if defined(BL_PGO)
  borderlands::pgo::StartProfileWriter();
#endif
    return std::unique_ptr<BorderlandsApp>(new BorderlandsApp(ctx, "borderlands",
        PPCImageConfig));
  }

  // Registry overrides must run after logging is live and after the SDK's
  // static registrars have populated the PPC function registry.
  void OnPostInitLogging() override {
    borderlands::hooks::RegisterPPCOverrides();
    borderlands::ApplyThreadAffinity();
  }

  // Override virtual hooks for customization:
  // void OnPostInitLogging() override {}
  // void OnPreSetup(rex::RuntimeConfig& config) override {}
  // void OnLoadXexImage(std::string& xex_image) override {}
  // void OnPostLoadXexImage() override {}
  // void OnPostSetup() override {}
  // void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {}
  // std::unique_ptr<rex::ui::ImGuiDialog> CreateAchievementsOverlay() override;
  // std::unique_ptr<rex::ui::AchievementNotificationDialog>
  // CreateAchievementNotificationDialog() override;
  // void OnShutdown() override {}
  // void OnConfigurePaths(rex::PathConfig& paths) override {}
};
