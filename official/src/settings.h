// BFBC2 Recomp on the official ReXGlue SDK.

#pragma once

#include <string>
#include <string_view>

#include <rex/result.h>
#include <rex/setting.h>
#include <rex/settings_registry.h>

namespace bfbc2 {

class Settings final : public rex::SettingOwner {
 public:
  Settings();

  REX_SETTING(std::string, level, "",
              "Start this level instead of the menu. Empty for the menu",
              rex::Allowed("", "SP_01", "SP_02", "SP_03", "SP_04"),
              rex::kLockedInGame, rex::kNoSave);
  REX_SETTING(bool, skip_splash, false,
              "Skip the videos before the menu. A level start always does",
              rex::kLockedInGame, rex::kNoSave);
  REX_SETTING(bool, skip_intro, false,
              "Skip the opening scene of a level start, in SP_02 and SP_04",
              rex::kLockedInGame, rex::kNoSave);

  REX_SETTING(std::string, test_input, "",
              "For tests: buttons to press for the first player, as seconds after "
              "Game.xex starts and a name, such as \"24:start,34:down,38:a\"",
              rex::kLockedInGame, rex::kNoSave);

  // The launcher and bfbc2_recomp.toml have their own values for these. A
  // value given here is passed on to the setting of the SDK.
  REX_SETTING(std::string, gpu_backend, "auto",
              "Graphics backend: auto, d3d12 or vulkan",
              rex::Allowed("auto", "d3d12", "vulkan"), rex::kInitOnly);
  REX_SETTING(std::string, input_backend, "xinput",
              "Controller input: xinput or sdl",
              rex::Allowed("xinput", "sdl"), rex::kInitOnly);

  // Registers these settings, the names that the older builds used, and the
  // defaults that the game needs. Call in App::OnConfigure.
  [[nodiscard]] rex::Result<void> Configure(rex::SettingsRegistry& settings);

 private:
  rex::ScopeGuard gpu_backend_watch_;
  rex::ScopeGuard input_backend_watch_;
};

}  // namespace bfbc2
