#pragma once

#include <filesystem>
#include <string>

namespace bfbc2 {

struct LauncherSettings {
  std::filesystem::path game_data_root;
  std::string gpu_backend = "auto";
  std::string resolution = "720p";
  int resolution_scale = 2;
  bool fullscreen = true;
  int monitor = 0;
  bool vsync = false;
  std::string input_backend = "xinput";
  int audio_device_sample_frames = 0;
  bool mnk_mode = true;
  bool mnk_capture_mouse = true;
};

LauncherSettings DefaultLauncherSettings(
    const std::filesystem::path& executable_directory);

std::wstring BuildGameLaunchCommandLine(
    const std::filesystem::path& game_executable);

bool LoadLauncherSettings(const std::filesystem::path& config_path,
                          const LauncherSettings& defaults,
                          LauncherSettings& settings, std::string& error);

bool ValidateLauncherSettings(const LauncherSettings& settings,
                              bool require_game_data, std::string& error);

bool SaveLauncherSettings(const std::filesystem::path& config_path,
                          const LauncherSettings& settings, std::string& error);

}  // namespace bfbc2
