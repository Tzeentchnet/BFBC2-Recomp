#pragma once

#include <array>
#include <atomic>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <rex/ui/imgui_dialog.h>

#include "bfbc2_gamepad_menu.h"
#include "bfbc2_language.h"

namespace bfbc2 {

class RuntimeSettingsDialog final : public rex::ui::ImGuiDialog {
 public:
  static constexpr size_t kKeybindCount = 19;

  // Sets blocks_game_input while the game has to ignore its controls.
  RuntimeSettingsDialog(rex::ui::ImGuiDrawer* drawer,
                        std::filesystem::path config_path,
                        std::atomic<bool>& blocks_game_input);
  ~RuntimeSettingsDialog();

  void Show();
  void Hide();
  void Toggle();
  bool visible() const { return visible_; }
  void SetGamepad(PollGamepad poll_gamepad) {
    poll_gamepad_ = std::move(poll_gamepad);
  }
  // The languages that the player's copy of the game has.
  void SetLanguages(std::vector<const GameLanguage*> languages) {
    languages_ = std::move(languages);
  }

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  struct Tab {
    const char* label;
    void (RuntimeSettingsDialog::*draw)();
  };
  static const std::array<Tab, 5> kTabs;

  // Reads the controller for this frame. False if it closed the menu.
  bool UpdateGamepad(ImGuiIO& io);
  // Gives the game its controls back once no button of the menu is down.
  void FinishHiding();
  void ReloadKeybinds();
  bool Apply(std::string_view name, std::string_view value);
  bool DrawChoices(std::string_view name, const char* label,
                   std::span<const int> choices, int default_value,
                   const char* unit, const char* description);
  void DrawUpscaler();
  void DrawVideo();
  void DrawControls();
  void DrawAudio();
  void DrawLanguage();
  void DrawAbout();
  // Explains the last drawn setting while the mouse or controller is on it.
  void Describe(const char* description);
  bool DrawBool(std::string_view name, const char* label,
                const char* description = nullptr);

  std::filesystem::path config_path_;
  bool visible_ = false;
  bool just_shown_ = false;
  std::atomic<bool>& blocks_game_input_;
  PollGamepad poll_gamepad_;
  FreshButtons gamepad_buttons_;
  bool gamepad_connected_ = false;
  int current_tab_ = 0;
  // The tab to change to, or -1.
  int next_tab_ = -1;
  // Whether the controller starts at the first setting of the tab.
  bool focus_first_setting_ = false;
  std::string status_;
  // What the controller is on, for the text below the settings.
  const char* description_ = nullptr;
  std::vector<const GameLanguage*> languages_;
  std::array<std::array<char, 64>, kKeybindCount> keybind_values_{};
};

}  // namespace bfbc2
