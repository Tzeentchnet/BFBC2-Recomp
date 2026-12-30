#include "bfbc2_settings_dialog.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

#include <imgui.h>
#include <rex/cvar.h>

#include "bfbc2_live_settings.h"
#include "bfbc2_upscaler.h"
#include "bfbc2_view_options.h"

namespace bfbc2 {
namespace {

struct KeybindSpec {
  const char* cvar;
  const char* label;
};

constexpr std::array<KeybindSpec, RuntimeSettingsDialog::kKeybindCount>
    kKeybinds = {{
        {"keybind_lstick_up", "Move forward"},
        {"keybind_lstick_down", "Move backward"},
        {"keybind_lstick_left", "Move left"},
        {"keybind_lstick_right", "Move right"},
        {"keybind_lstick_press", "Sprint / left-stick click"},
        {"keybind_right_trigger", "Fire / right trigger"},
        {"keybind_left_trigger", "Aim / left trigger"},
        {"keybind_a", "A button"},
        {"keybind_b", "B button"},
        {"keybind_x", "X button"},
        {"keybind_y", "Y button"},
        {"keybind_left_shoulder", "Left shoulder"},
        {"keybind_right_shoulder", "Right shoulder"},
        {"keybind_rstick_press", "Melee / right-stick click"},
        {"keybind_dpad_up", "D-pad up"},
        {"keybind_dpad_down", "D-pad down"},
        {"keybind_dpad_left", "D-pad left"},
        {"keybind_dpad_right", "D-pad right"},
        {"keybind_back", "Back / scoreboard"},
    }};

constexpr std::array<const char*, 7> kAnisotropyLabels = {
    "Game default", "Off", "1x", "2x", "4x", "8x", "16x"};
constexpr std::array<const char*, 6> kFrameRateLabels = {
    "60 FPS", "90 FPS", "120 FPS", "144 FPS", "165 FPS", "240 FPS"};
constexpr std::array<double, 6> kFrameRates = {
    60.0, 90.0, 120.0, 144.0, 165.0, 240.0};

int ClosestFrameRateIndex(double value) {
  int closest = 0;
  double closest_distance = std::abs(value - kFrameRates[0]);
  for (size_t i = 1; i < kFrameRates.size(); ++i) {
    const double distance = std::abs(value - kFrameRates[i]);
    if (distance < closest_distance) {
      closest = static_cast<int>(i);
      closest_distance = distance;
    }
  }
  return closest;
}

}  // namespace

RuntimeSettingsDialog::RuntimeSettingsDialog(
    rex::ui::ImGuiDrawer* drawer, std::filesystem::path config_path)
    : ImGuiDialog(drawer), config_path_(std::move(config_path)) {
  ReloadKeybinds();
  SetDrawActive(false);
}

RuntimeSettingsDialog::~RuntimeSettingsDialog() = default;

void RuntimeSettingsDialog::Show() {
  visible_ = true;
  just_shown_ = true;
  status_.clear();
  ReloadKeybinds();
  SetDrawActive(true);
}

void RuntimeSettingsDialog::Hide() {
  visible_ = false;
  SetDrawActive(false);
}

void RuntimeSettingsDialog::Toggle() {
  if (visible_) {
    Hide();
  } else {
    Show();
  }
}

void RuntimeSettingsDialog::ReloadKeybinds() {
  for (size_t i = 0; i < kKeybinds.size(); ++i) {
    const std::string value =
        rex::cvar::GetFlagByName(kKeybinds[i].cvar);
    std::snprintf(keybind_values_[i].data(), keybind_values_[i].size(), "%s",
                  value.c_str());
  }
}

bool RuntimeSettingsDialog::Apply(std::string_view name,
                                  std::string_view value) {
  std::string error;
  if (!SetLiveSetting(config_path_, name, value, error)) {
    status_ = std::move(error);
    return false;
  }
  status_ = "Saved " + std::string(name) + ".";
  return true;
}

bool RuntimeSettingsDialog::DrawBool(std::string_view name, const char* label,
                                     const char* description) {
  if (!IsLiveSetting(name)) {
    return false;
  }
  bool value = rex::cvar::Query<bool>(name);
  if (ImGui::Checkbox(label, &value)) {
    Apply(name, value ? "true" : "false");
  }
  if (description && ImGui::IsItemHovered()) {
    ImGui::SetTooltip("%s", description);
  }
  return true;
}

bool RuntimeSettingsDialog::DrawChoices(std::string_view name,
                                        const char* label,
                                        std::span<const int> choices,
                                        int default_value, const char* unit,
                                        const char* description) {
  if (!IsLiveSetting(name)) {
    return false;
  }
  const auto text = [&](int value) {
    return std::to_string(value) + unit +
           (value == default_value ? " (game default)" : "");
  };
  const int current = rex::cvar::Query<int32_t>(name);
  const bool open = ImGui::BeginCombo(label, text(current).c_str());
  if (!open && ImGui::IsItemHovered()) {
    ImGui::SetTooltip("%s", description);
  }
  if (open) {
    for (const int value : choices) {
      if (ImGui::Selectable(text(value).c_str(), value == current) &&
          value != current) {
        Apply(name, std::to_string(value));
      }
    }
    ImGui::EndCombo();
  }
  return true;
}

void RuntimeSettingsDialog::DrawUpscaler() {
  constexpr std::string_view kSetting = "bfbc2_upscaler";
  constexpr std::string_view kSharpness = "bfbc2_upscaler_sharpness";
  if (!IsLiveSetting(kSetting) || !IsLiveSetting(kSharpness)) {
    return;
  }
  const std::string current = rex::cvar::Query<std::string>(kSetting);
  const char* current_label = current.c_str();
  for (const UpscalerChoice& choice : kUpscalerChoices) {
    if (current == choice.value) {
      current_label = choice.label;
    }
  }
  const bool open = ImGui::BeginCombo("Upscaling", current_label);
  if (!open && ImGui::IsItemHovered()) {
    ImGui::SetTooltip(
        "AMD FSR fits the picture to your screen with sharper edges.\n"
        "FSR 3.1 and 4 also remove jagged and flickering edges. They need "
        "Direct3D 12.\n"
        "Automatic uses FSR 4 if your graphics card supports it, else FSR 3.1.");
  }
  if (open) {
    for (const UpscalerChoice& choice : kUpscalerChoices) {
      if (ImGui::Selectable(choice.label, current == choice.value) &&
          current != choice.value) {
        Apply(kSetting, choice.value);
      }
    }
    ImGui::EndCombo();
  }
  if (current == "off") {
    return;
  }
  int sharpness = rex::cvar::Query<int32_t>(kSharpness);
  if (ImGui::SliderInt("Upscaling sharpness", &sharpness, 0, 100, "%d%%",
                       ImGuiSliderFlags_AlwaysClamp)) {
    Apply(kSharpness, std::to_string(sharpness));
  }
  const std::string status = Upscaler::GetStatus();
  if (!status.empty()) {
    ImGui::TextDisabled("Now: %s", status.c_str());
  }
}

// The game reads the language once while it starts, so that a change can be
// saved at any time but only the next start uses it.
void RuntimeSettingsDialog::DrawLanguage() {
  constexpr std::string_view kSetting = "user_language";
  if (languages_.empty() || !IsLiveSetting(kSetting)) {
    return;
  }
  const GameLanguage* current =
      FindGameLanguage(static_cast<int>(rex::cvar::Query<uint32_t>(kSetting)));
  if (!current) {
    current = &kEnglish;
  }
  if (ImGui::BeginCombo("Language", current->name)) {
    for (const GameLanguage* language : languages_) {
      if (ImGui::Selectable(language->name, language == current) &&
          language != current &&
          Apply(kSetting, std::to_string(language->id))) {
        status_ = std::string("Saved. The game uses ") + language->name +
                  " after you restart it.";
      }
    }
    ImGui::EndCombo();
  }
  ImGui::TextDisabled(
      "Texts and speech. The game loads them when it starts, so a new language "
      "needs a restart.");
}

void RuntimeSettingsDialog::OnDraw(ImGuiIO& io) {
  if (!visible_) {
    return;
  }

  if (just_shown_) {
    just_shown_ = false;
  } else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
    Hide();
    return;
  }

  // The text grows with the display scaling of Windows.
  const float scale = std::max(1.0f, ImGui::GetStyle().FontScaleDpi);
  const ImVec2 window_size(std::min(760.0f * scale, io.DisplaySize.x),
                           std::min(620.0f * scale, io.DisplaySize.y));
  ImGui::SetNextWindowSize(window_size, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowPos(
      ImVec2((io.DisplaySize.x - window_size.x) * 0.5f,
             (io.DisplaySize.y - window_size.y) * 0.5f),
      ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowBgAlpha(0.96f);

  bool open = true;
  if (!ImGui::Begin("BFBC2 Settings##runtime", &open,
                    ImGuiWindowFlags_NoCollapse)) {
    ImGui::End();
    if (!open) {
      Hide();
    }
    return;
  }

  ImGui::TextUnformatted(
      "Only settings verified safe to change while you play are shown here.");
  ImGui::TextDisabled(
      "Use bfbc2_launcher.exe for renderer, resolution, fullscreen, device, "
      "and audio-buffer changes.");
  ImGui::Separator();

  if (ImGui::BeginTabBar("##settings-tabs")) {
    if (ImGui::BeginTabItem("Video")) {
      DrawBool("vsync", "Vertical sync",
               "Makes the game wait for a 60 Hz signal, as on the console. It "
               "does not follow your screen, so it does not stop tearing.");
      DrawBool("show_fps_counter", "Show FPS counter");

      if (IsLiveSetting("anisotropic_override")) {
        int anisotropy =
            std::clamp(rex::cvar::Query<int32_t>("anisotropic_override"), -1,
                       5);
        int index = anisotropy + 1;
        if (ImGui::Combo("Texture filtering", &index,
                         kAnisotropyLabels.data(),
                         static_cast<int>(kAnisotropyLabels.size()))) {
          Apply("anisotropic_override", std::to_string(index - 1));
        }
      }

      DrawUpscaler();

      DrawChoices("bfbc2_field_of_view", "Field of view", kFieldOfViewChoices,
                  kDefaultFieldOfView, " degrees",
                  "What you see from side to side, for a 16:9 screen. Scopes "
                  "keep their magnification.");
      DrawChoices("bfbc2_shadow_distance", "Shadow distance",
                  kShadowDistanceChoices, kDefaultShadowDistance, " m",
                  "How far away you still see shadows. More distance makes "
                  "near shadows a little softer and needs more GPU time.");

      if (IsLiveSetting("d3d12_present_frame_limiter") &&
          IsLiveSetting("d3d12_present_frame_limiter_fps")) {
        bool limiter =
            rex::cvar::Query<bool>("d3d12_present_frame_limiter");
        if (ImGui::Checkbox("Host frame limiter", &limiter)) {
          Apply("d3d12_present_frame_limiter",
                limiter ? "true" : "false");
        }
        int frame_rate = ClosestFrameRateIndex(
            rex::cvar::Query<double>("d3d12_present_frame_limiter_fps"));
        ImGui::BeginDisabled(!limiter);
        if (ImGui::Combo("Frame limit", &frame_rate, kFrameRateLabels.data(),
                         static_cast<int>(kFrameRateLabels.size()))) {
          Apply("d3d12_present_frame_limiter_fps",
                std::to_string(kFrameRates[frame_rate]));
        }
        ImGui::EndDisabled();
      }
      ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("Controls")) {
      bool mnk_enabled = rex::cvar::Query<bool>("mnk_mode");
      if (IsLiveSetting("mnk_mode") &&
          ImGui::Checkbox("Enable mouse and keyboard", &mnk_enabled)) {
        if (Apply("mnk_mode", mnk_enabled ? "true" : "false") &&
            !mnk_enabled && IsLiveSetting("mnk_capture_mouse")) {
          Apply("mnk_capture_mouse", "false");
        }
      }

      ImGui::BeginDisabled(!mnk_enabled);
      DrawBool("mnk_capture_mouse", "Capture mouse while playing");
      if (IsLiveSetting("mnk_sensitivity")) {
        float sensitivity = static_cast<float>(
            rex::cvar::Query<double>("mnk_sensitivity"));
        if (ImGui::SliderFloat("Mouse sensitivity", &sensitivity, 0.1f, 5.0f,
                               "%.2f",
                               ImGuiSliderFlags_AlwaysClamp)) {
          Apply("mnk_sensitivity", std::to_string(sensitivity));
        }
      }
      ImGui::EndDisabled();

      DrawBool("hid_rumble_enabled", "Controller vibration");

      if (ImGui::CollapsingHeader("Mouse and keyboard bindings")) {
        ImGui::TextDisabled(
            "Use names such as W, Space, LMB, Mouse4, or comma-separated "
            "alternatives.");
        if (ImGui::BeginTable(
                "##keybind-table", 2,
                ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg |
                    ImGuiTableFlags_SizingStretchProp)) {
          ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch,
                                  0.58f);
          ImGui::TableSetupColumn("Binding",
                                  ImGuiTableColumnFlags_WidthStretch, 0.42f);
          for (size_t i = 0; i < kKeybinds.size(); ++i) {
            if (!IsLiveSetting(kKeybinds[i].cvar)) {
              continue;
            }
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(kKeybinds[i].label);
            ImGui::TableSetColumnIndex(1);
            ImGui::SetNextItemWidth(-1.0f);
            const bool submitted = ImGui::InputText(
                "##binding", keybind_values_[i].data(),
                keybind_values_[i].size(),
                ImGuiInputTextFlags_EnterReturnsTrue);
            if (submitted || ImGui::IsItemDeactivatedAfterEdit()) {
              if (!Apply(kKeybinds[i].cvar, keybind_values_[i].data())) {
                const std::string current =
                    rex::cvar::GetFlagByName(kKeybinds[i].cvar);
                std::snprintf(keybind_values_[i].data(),
                              keybind_values_[i].size(), "%s",
                              current.c_str());
              }
            }
            ImGui::PopID();
          }
          ImGui::EndTable();
        }
      }
      ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("Audio")) {
      DrawBool("audio_mute", "Mute audio");
      ImGui::TextDisabled(
          "Audio device and buffer changes require a restart and are available "
          "in the launcher.");
      ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("Language")) {
      DrawLanguage();
      ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("About")) {
      ImGui::TextWrapped(
          "Press Escape to close this menu. Gameplay input is suppressed while "
          "the menu owns keyboard or mouse input, but the game simulation is "
          "not paused.");
      ImGui::Spacing();
      if (ImGui::Button("Close settings")) {
        Hide();
      }
      ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
  }

  ImGui::Separator();
  if (!status_.empty()) {
    ImGui::TextWrapped("%s", status_.c_str());
  } else {
    ImGui::TextDisabled(
        "Changes are saved automatically and, except for the language, apply "
        "immediately.");
  }

  ImGui::End();
  if (!open) {
    Hide();
  }
}

}  // namespace bfbc2
