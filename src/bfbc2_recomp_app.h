// bfbc2_recomp - ReXGlue Recompiled Project

#pragma once

#include <rex/rex_app.h>

#include "bfbc2_gameplay_test.h"
#include "bfbc2_native_renderer.h"
#include "bfbc2_package_manifest.h"

class Bfbc2RecompApp : public rex::ReXApp {
public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp>
  Create(rex::ui::WindowedAppContext &ctx) {
    return std::unique_ptr<Bfbc2RecompApp>(
        new Bfbc2RecompApp(ctx, "bfbc2_recomp", bfbc2_recomp_PPCImageConfig));
  }

  void OnLoadXexImage(std::string &xex_image) override {
    xex_image = "game:\\Default.xex";
  }

  void OnPostLoadXexImage() override;
  void OnPostLaunchModule(rex::system::XThread *thread) override;
  void OnShutdown() override;

private:
  bfbc2::EffectivePackageView package_view_;
  bfbc2::NativeRenderSystem native_renderer_;
  bfbc2::GameplayTest gameplay_test_;
};
