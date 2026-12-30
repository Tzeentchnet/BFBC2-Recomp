// BFBC2 Recomp on the official ReXGlue SDK.

#include "settings.h"

#include <array>
#include <filesystem>
#include <utility>

#include <rex/logging/log_category.h>
#include <rex/path_settings.h>
#include <rex/platform/file.h>

namespace bfbc2 {
namespace {

constexpr std::array<std::pair<std::string_view, std::string_view>, 25> kOldNames = {{
    // The launcher's options for one start.
    {"direct_campaign_settings_level", "bfbc2.level"},
    {"campaign_level", "bfbc2.level"},
    {"skip_splash", "bfbc2.skip_splash"},
    {"auto_skip_mission_intro", "bfbc2.skip_intro"},
    // bfbc2_recomp.toml.
    {"game_data_root", "title.game_root"},
    {"gpu_backend", "bfbc2.gpu_backend"},
    {"input_backend", "bfbc2.input_backend"},
    {"draw_resolution_scale_x", "gpu.resolution_scale_x"},
    {"draw_resolution_scale_y", "gpu.resolution_scale_y"},
    {"vsync", "gpu.vsync"},
    {"anisotropic_override", "gpu.anisotropic_override"},
    {"swap_post_effect", "gpu.xenos.swap_post_effect"},
    {"native_2x_msaa", "gpu.xenos.native_2x_msaa"},
    {"readback_resolve", "gpu.xenos.readback_resolve"},
    {"store_shaders", "gpu.xenos.store_shaders"},
    {"async_shader_compilation", "gpu.xenos.async_shader_compilation"},
    {"mnk_capture_mouse", "hid.mnk_mouse"},
    {"hid_rumble_enabled", "hid.vibration"},
    {"cache_path", "app.cache_root"},
    // Not here yet, or decided by another setting. An empty name makes the SDK
    // say in the log that the value is ignored.
    {"normal_frontend_settings", ""},
    {"auto_start_campaign", ""},
    {"resolution_scale", ""},
    {"texture_overrides", ""},
    {"show_fps_counter", ""},
    {"audio_device_sample_frames", ""},
}};

struct Default {
  std::string_view name;
  std::string_view value;
};

// The values the launcher starts with. The game needs readback_resolve: the
// 3D scene is nearly black without it.
constexpr std::array<Default, 7> kDefaults = {{
    {"gpu.resolution_scale_x", "2"},
    {"gpu.resolution_scale_y", "2"},
    {"gpu.vsync", "false"},
    {"gpu.anisotropic_override", "-1"},
    {"gpu.xenos.readback_resolve", "fast"},
    {"hid.mnk_mode", "true"},
    {"hid.mnk_mouse", "true"},
}};

void PassOn(const rex::SettingBase& from, std::string_view name, std::string_view value) {
  if (auto set = REX_SETTINGS().SetText(from.GetLayer(), name, value); !set) {
    REXLOG_WARN("{} did not change {}: {}", from.GetName(), name, set.error().message);
  }
}

}  // namespace

Settings::Settings() : SettingOwner("bfbc2") {}

rex::Result<void> Settings::Configure(rex::SettingsRegistry& settings) {
  REX_TRY_VOID(settings.Register(*this));
  for (const auto& [old_name, new_name] : kOldNames) {
    settings.AddAlias(old_name, new_name);
  }
  for (const Default& value : kDefaults) {
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, value.name, value.value));
  }

  // Saves are where the older builds keep them. The shader caches of the two
  // SDKs are different formats under the same file names, so they are apart.
  REX_TRY_VOID(REX_PATHS().user_root.Set(rex::platform::GetUserFolder() / "bfbc2_recomp"));
  REX_TRY_VOID(REX_PATHS().cache_root.Set(std::filesystem::path("{app.user_root}/cache/official")));

  gpu_backend_watch_ = gpu_backend.OnChange([this](const std::string& backend) {
    PassOn(gpu_backend, "gpu.driver", backend == "auto" ? "any" : backend);
  });
  // The keyboard and mouse need the SDL3 driver as well.
  REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "hid.drivers", "xinput,sdl3"));
  input_backend_watch_ = input_backend.OnChange([this](const std::string& backend) {
    PassOn(input_backend, "hid.drivers", backend == "sdl" ? "sdl3" : "xinput,sdl3");
  });
  return rex::Ok();
}

}  // namespace bfbc2
