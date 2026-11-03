#include "bfbc2_launcher_config.h"

#include <chrono>
#include <cstdio>
#include <fstream>

#include <toml++/toml.hpp>

namespace {

bool Check(bool condition, const char* expression, int line) {
  if (!condition) {
    std::fprintf(stderr, "line %d: %s\n", line, expression);
  }
  return condition;
}

#define CHECK(expression)                             \
  do {                                                \
    if (!Check((expression), #expression, __LINE__)) \
      return 1;                                       \
  } while (false)

class TemporaryDirectory {
 public:
  TemporaryDirectory() {
    const auto suffix =
        std::chrono::steady_clock::now().time_since_epoch().count();
    path_ = std::filesystem::temp_directory_path() /
            ("bfbc2-launcher-config-test-" + std::to_string(suffix));
    std::filesystem::create_directories(path_);
  }

  ~TemporaryDirectory() {
    std::error_code error;
    std::filesystem::remove_all(path_, error);
  }

  const std::filesystem::path& path() const { return path_; }

 private:
  std::filesystem::path path_;
};

}  // namespace

int main() {
  TemporaryDirectory temporary;
  const auto game_directory = temporary.path() / "game";
  std::filesystem::create_directories(game_directory);
  {
    std::ofstream default_xex(game_directory / "Default.xex");
    default_xex << "test";
  }

  const auto config_path = temporary.path() / "bfbc2_recomp.toml";
  const auto game_executable = temporary.path() / "game files" / "bfbc2_recomp.exe";
  CHECK(bfbc2::BuildGameLaunchCommandLine(game_executable) ==
        L"\"" + game_executable.wstring() +
            L"\" --normal_frontend_settings=true --readback_resolve=fast"
            L" --log_file=bfbc2_recomp.log --log_flush_interval=1");
  {
    std::ofstream config(config_path);
    config << "unrelated_setting = \"preserve-me\"\n";
  }

  bfbc2::LauncherSettings settings;
  settings.game_data_root = game_directory;
  settings.gpu_backend = "vulkan";
  settings.resolution = "1080p";
  settings.resolution_scale = 3;
  settings.fullscreen = false;
  settings.monitor = 2;
  settings.vsync = true;
  settings.input_backend = "sdl";
  settings.audio_device_sample_frames = 1024;
  settings.mnk_mode = true;
  settings.mnk_capture_mouse = true;

  std::string error;
  CHECK(bfbc2::ValidateLauncherSettings(settings, true, error));
  CHECK(bfbc2::SaveLauncherSettings(config_path, settings, error));

  const auto parsed = toml::parse_file(config_path.string());
  CHECK(parsed["unrelated_setting"].value<std::string>() == "preserve-me");
  CHECK(parsed["draw_resolution_scale_x"].value<int64_t>() == 3);
  CHECK(parsed["draw_resolution_scale_y"].value<int64_t>() == 3);

  bfbc2::LauncherSettings loaded;
  CHECK(bfbc2::LoadLauncherSettings(
      config_path, bfbc2::LauncherSettings{}, loaded, error));
  CHECK(loaded.game_data_root == game_directory);
  CHECK(loaded.gpu_backend == "vulkan");
  CHECK(loaded.resolution == "1080p");
  CHECK(loaded.resolution_scale == 3);
  CHECK(!loaded.fullscreen);
  CHECK(loaded.monitor == 2);
  CHECK(loaded.vsync);
  CHECK(loaded.input_backend == "sdl");
  CHECK(loaded.audio_device_sample_frames == 1024);
  CHECK(loaded.mnk_mode);
  CHECK(loaded.mnk_capture_mouse);

  loaded.gpu_backend = "invalid";
  CHECK(!bfbc2::ValidateLauncherSettings(loaded, true, error));
  CHECK(!error.empty());

  loaded = settings;
  loaded.mnk_mode = false;
  loaded.mnk_capture_mouse = true;
  CHECK(!bfbc2::ValidateLauncherSettings(loaded, true, error));

  {
    std::ofstream malformed(config_path, std::ios::trunc);
    malformed << "gpu_backend = [\n";
  }
  CHECK(!bfbc2::LoadLauncherSettings(
      config_path, bfbc2::LauncherSettings{}, loaded, error));
  CHECK(!bfbc2::SaveLauncherSettings(config_path, settings, error));

  return 0;
}
