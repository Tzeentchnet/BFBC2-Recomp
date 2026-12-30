#pragma once

#include <array>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <rex/ui/imgui_dialog.h>

#include "bfbc2_language.h"

namespace bfbc2 {

class RuntimeSettingsDialog final : public rex::ui::ImGuiDialog {
 public:
  static constexpr size_t kKeybindCount = 19;

  RuntimeSettingsDialog(rex::ui::ImGuiDrawer* drawer,
                        std::filesystem::path config_path);
  ~RuntimeSettingsDialog();

  void Show();
  void Hide();
  void Toggle();
  bool visible() const { return visible_; }
  // The languages that the player's copy of the game has.
  void SetLanguages(std::vector<const GameLanguage*> languages) {
    languages_ = std::move(languages);
  }

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  void ReloadKeybinds();
  bool Apply(std::string_view name, std::string_view value);
  bool DrawChoices(std::string_view name, const char* label,
                   std::span<const int> choices, int default_value,
                   const char* unit, const char* description);
  void DrawUpscaler();
  void DrawLanguage();
  bool DrawBool(std::string_view name, const char* label,
                const char* description = nullptr);

  std::filesystem::path config_path_;
  bool visible_ = false;
  bool just_shown_ = false;
  std::string status_;
  std::vector<const GameLanguage*> languages_;
  std::array<std::array<char, 64>, kKeybindCount> keybind_values_{};
};

}  // namespace bfbc2
