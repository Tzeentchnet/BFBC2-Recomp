// BFBC2 Recomp on the official ReXGlue SDK.

#include <cstring>
#include <string>

#include <rex/app/title_app.h>
#include <rex/kernel/guest_memory.h>
#include <rex/kernel/title_runtime.h>
#include <rex/logging/log_category.h>
#include <rex/path_settings.h>

#include "bfbc2_save_import.h"
#include "game_files.h"
#include "generated/default/bfbc2_recomp_init.h"
#include "settings.h"

namespace {

constexpr u32 kTitleId = 0x454108A8;
// The profile of the older builds, and the only one the official SDK has.
constexpr u64 kOldProfile = 0xB13E07DFF9AB6772;
constexpr u64 kProfile = 0xB13EBABEBABEBABE;

// Makes Default.xex load Game.xex itself instead of Splash.xex.
rex::Result<void> SkipSplash(rex::kernel::TitleRuntime& title) {
  constexpr u32 kModulePath = 0x82000670;
  constexpr char kSplash[] = "GAME:\\splash";
  constexpr char kGame[] = "GAME:\\game";
  auto& memory = title.GetGuestMemory();
  REX_TRY_VOID(
      memory.Protect(kModulePath, sizeof(kSplash), rex::kernel::GuestProtect::kReadWrite));
  REX_TRY(auto path, memory.GetWritableSpan(kModulePath, sizeof(kSplash)));
  if (std::memcmp(path.data(), kSplash, sizeof(kSplash)) != 0) {
    return std::unexpected(rex::Error{rex::ErrorCategory::kRuntime,
                                      "Default.xex is not the supported version of the game."});
  }
  std::memset(path.data(), 0, sizeof(kSplash));
  std::memcpy(path.data(), kGame, sizeof(kGame));
  return rex::Ok();
}

class Bfbc2App final : public rex::app::TitleApp {
 public:
  Bfbc2App() : TitleApp("bfbc2_recomp", GetRecompiledModule()) {}

 protected:
  rex::Result<void> OnConfigure(rex::SettingsRegistry& settings) override {
    REX_TRY_VOID(TitleApp::OnConfigure(settings));
    return settings_.Configure(settings);
  }

  rex::Result<void> OnInit() override {
    REX_TRY_VOID(TitleApp::OnInit());
    std::string error;
    switch (bfbc2::ImportSavedData(REX_PATHS().user_root.Get(), kOldProfile, kProfile, kTitleId,
                                   error)) {
      case bfbc2::SaveImport::kNotNeeded:
        break;
      case bfbc2::SaveImport::kImported:
        REXLOG_INFO("Copied the saved game of the older version; the original is unchanged");
        break;
      case bfbc2::SaveImport::kFailed:
        // Playing on would create a new save, and the old one would then never
        // be imported.
        return std::unexpected(rex::Error{
            rex::ErrorCategory::kIO, "The saved game could not be copied: " + error});
    }
    return rex::Ok();
  }

  rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& title) override {
    const std::string level = settings_.level.Get();
    const bool skip_splash = settings_.skip_splash.Get() || !level.empty();
    REX_TRY_VOID(bfbc2::AddGameFiles(title, level, !skip_splash));
    if (skip_splash) {
      REX_TRY_VOID(SkipSplash(title));
    }
    return rex::Ok();
  }

 private:
  bfbc2::Settings settings_;
};

}  // namespace

REX_TITLE_APP(Bfbc2App)
