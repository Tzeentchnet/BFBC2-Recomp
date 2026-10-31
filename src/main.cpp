// bfbc2_recomp - ReXGlue Recompiled Project

#include <cstring>

#include <rex/cvar.h>

#include "generated/default/bfbc2_recomp_init.h"

#include "bfbc2_recomp_app.h"

REXCVAR_DEFINE_BOOL(skip_splash, false, "BFBC2/Debug",
                    "Skip Splash.xex and load Game.xex directly");

namespace {

constexpr uint32_t kLauncherModulePathAddress = 0x82000670;
constexpr char kSplashModulePath[] = "GAME:\\splash";
constexpr char kGameModulePath[] = "GAME:\\game";

static_assert(sizeof(kGameModulePath) <= sizeof(kSplashModulePath));

} // namespace

void Bfbc2RecompApp::OnPostLoadXexImage() {
  if (!REXCVAR_GET(skip_splash)) {
    return;
  }

  char *module_path =
      runtime()->memory()->TranslateVirtual<char *>(kLauncherModulePathAddress);
  if (std::memcmp(module_path, kSplashModulePath, sizeof(kSplashModulePath)) !=
      0) {
    REX_FATAL("Cannot apply --skip_splash: launcher path at 0x{:08X} does not "
              "match '{}'",
              kLauncherModulePathAddress, kSplashModulePath);
    return;
  }

  std::memset(module_path, 0, sizeof(kSplashModulePath));
  std::memcpy(module_path, kGameModulePath, sizeof(kGameModulePath));
  REXLOG_INFO("--skip_splash enabled: Default.xex will load Game.xex directly");
}

void Bfbc2RecompApp::OnPostLaunchModule(rex::system::XThread *thread) {
  gameplay_test_.Start(runtime(), thread);
}

void Bfbc2RecompApp::OnShutdown() { gameplay_test_.Shutdown(); }

REX_DEFINE_APP(bfbc2_recomp, Bfbc2RecompApp::Create)
