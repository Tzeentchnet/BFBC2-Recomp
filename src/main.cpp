// bfbc2_recomp - ReXGlue Recompiled Project

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <string>
#include <exception>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <crtdbg.h>
#endif

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/filesystem/devices/host_path_device.h>
#include <rex/filesystem/vfs.h>
#include <rex/input/input_system.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/windowed_app_context.h>

#include "generated/default/bfbc2_recomp_init.h"

#include "bfbc2_campaign_levels.h"
#include "bfbc2_frontend_settings.h"
#ifdef _WIN32
#include "bfbc2_host_diagnostics.h"
#endif
#include "bfbc2_package_manifest.h"
#include "bfbc2_recomp_app.h"
#include "bfbc2_regpu_settings.h"
#if BFBC2_HAS_REGPU
#include "bfbc2_regpu_graphics_system.h"
#endif

REXCVAR_DEFINE_STRING(campaign_level, "", "BFBC2/Debug",
                      "Single-player level that the game settings start, e.g. SP_02 "
                      "(selects the matching package overlay)");
REXCVAR_DEFINE_BOOL(skip_splash, false, "BFBC2/Debug",
                    "Skip Splash.xex and load Game.xex directly");
REXCVAR_DEFINE_STRING(gameplay_test_settings_root, "", "BFBC2/Debug",
                      "Directory containing the isolated gameplay-test XenonGameSettings.cfg");
REXCVAR_DEFINE_BOOL(normal_frontend_settings, true, "BFBC2",
                    "Use a menu-enabled in-memory copy of XenonGameSettings.cfg, unless "
                    "another option names the settings");
REXCVAR_DEFINE_STRING(
    direct_campaign_settings_level, "", "BFBC2/Debug",
    "Use an in-memory XenonGameSettings.cfg that loads this single-player level "
    "directly, e.g. SP_02");
REXCVAR_DEFINE_STRING(bfbc2_gpu_system, "rexglue", "BFBC2/Debug",
                      "Graphics system: rexglue (default) or regpu (experimental; needs a "
                      "BFBC2_ENABLE_REGPU build and Direct3D 12)");

namespace {

#if BFBC2_HAS_REGPU
constexpr bool kReGpuCompiled = true;
#else
constexpr bool kReGpuCompiled = false;
#endif

constexpr uint32_t kLauncherModulePathAddress = 0x82000670;
constexpr char kSplashModulePath[] = "GAME:\\splash";
constexpr char kGameModulePath[] = "GAME:\\game";
constexpr char kGameplayTestSettingsDevice[] = "\\Device\\Bfbc2GameplayTestSettings";
constexpr char kGameSettingsPath[] = "\\Device\\Harddisk0\\Partition1\\XenonGameSettings.cfg";
constexpr char kTestSettingsPath[] =
    "\\Device\\Bfbc2GameplayTestSettings\\XenonGameSettings.cfg";

static_assert(sizeof(kGameModulePath) <= sizeof(kSplashModulePath));

// Replaces defaults of ReXGlue, so that Steam and other programs can start the
// game without any options. This runs before the command line and the config
// file are read, which can still choose something else.
const bool g_game_defaults = [] {
  // Missions are almost black without it.
  return rex::cvar::SetFlagByName("readback_resolve", "fast") &&
         // Keeps the last lines of the log if the game crashes.
         rex::cvar::SetFlagByName("log_flush_interval", "1");
}();

bool RegisterGameplayTestSettings(rex::Runtime& runtime) {
  const std::string settings_root = REXCVAR_GET(gameplay_test_settings_root);
  if (settings_root.empty()) {
    return true;
  }

  const std::filesystem::path directory(settings_root);
  const auto settings_path = directory / "XenonGameSettings.cfg";
  std::error_code error;
  if (!std::filesystem::is_regular_file(settings_path, error)) {
    REXLOG_ERROR("Cannot use gameplay-test settings '{}': {}", settings_path.string(),
                 error ? error.message() : "not a regular file");
    return false;
  }

  auto* file_system = runtime.file_system();
  if (!file_system) {
    REXLOG_ERROR("Cannot mount gameplay-test settings without a VFS");
    return false;
  }
  auto device = std::make_unique<rex::filesystem::HostPathDevice>(
      kGameplayTestSettingsDevice, directory, true);
  if (!device->Initialize() || !file_system->RegisterDevice(std::move(device)) ||
      !file_system->RegisterSymbolicLink(kGameSettingsPath, kTestSettingsPath)) {
    REXLOG_ERROR("Cannot mount gameplay-test settings '{}'", settings_path.string());
    return false;
  }

  auto* entry = file_system->ResolvePath("game:\\XenonGameSettings.cfg");
  if (!entry || entry->device()->mount_path() != kGameplayTestSettingsDevice) {
    REXLOG_ERROR("Gameplay-test settings alias does not resolve to '{}'", settings_path.string());
    return false;
  }
  REXLOG_INFO("Using isolated gameplay-test settings '{}'", settings_path.string());
  return true;
}

// The language to allow in the game's settings. None if the game's own
// settings already lead to the right one, which is so for English.
const bfbc2::GameLanguage* SelectLanguage(rex::filesystem::VirtualFileSystem& file_system) {
  const uint32_t id = rex::cvar::Query<uint32_t>("user_language");
  const auto* language = bfbc2::FindGameLanguage(static_cast<int>(id));
  if (!language) {
    REXLOG_WARN("The game has no language {} (user_language) and uses English", id);
    return nullptr;
  }
  if (language->id == bfbc2::kEnglish.id) {
    return nullptr;
  }
  if (!bfbc2::HasGameLanguage(file_system, *language)) {
    REXLOG_WARN("This copy of the game has no {} files and uses English", language->name);
    return &bfbc2::kEnglish;
  }
  REXLOG_INFO("Game language: {}", language->name);
  return language;
}

#ifdef _WIN32
using bfbc2::WriteAbortReport;

void AbortSignalHandler(int) {
  WriteAbortReport("SIGABRT", nullptr);
  _exit(3);
}

int CrtReportHook(int type, char *message, int *) {
  if (type == _CRT_ASSERT || type == _CRT_ERROR) {
    WriteAbortReport(type == _CRT_ASSERT ? "CRT assert" : "CRT error", message);
  }
  return FALSE;
}

struct AbortDiagnostics {
  AbortDiagnostics() {
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    std::signal(SIGABRT, AbortSignalHandler);
    std::set_terminate([] {
      WriteAbortReport("std::terminate", nullptr);
      std::abort();
    });
    _CrtSetReportHook(CrtReportHook);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
  }
} g_abort_diagnostics;

// Windows 11 may ignore the timer resolution that ReXGlue requests while the
// window is minimized or covered. Waits then last up to 15.6 ms, and the game
// drops below 30 FPS. Older versions of Windows do not know this option and do
// not need it.
void KeepTimerResolutionInBackground() {
  PROCESS_POWER_THROTTLING_STATE state{};
  state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
  state.ControlMask = PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
  if (!SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state,
                             sizeof(state))) {
    REXLOG_DEBUG("Windows may slow the game while its window is hidden (error {})",
                 GetLastError());
  }
}
#endif

} // namespace

void Bfbc2RecompApp::OnPostInitLogging() {
#ifdef _WIN32
  KeepTimerResolutionInBackground();

  // Keep abort reports beside the runtime log: the --log_file folder, or
  // ReXGlue's default logs folder beside the executable.
  const std::string log_file = rex::cvar::Query<std::string>("log_file");
  std::error_code error;
  const std::filesystem::path report_dir =
      log_file.empty()
          ? rex::filesystem::GetAppRootFolder() / "logs"
          : std::filesystem::absolute(std::filesystem::path(log_file), error).parent_path();
  if (!error && !report_dir.empty()) {
    bfbc2::SetAbortReportDirectory(report_dir);
  }
#endif
}

void Bfbc2RecompApp::OnPreSetup(rex::RuntimeConfig &config) {
  const std::string gpu_system = REXCVAR_GET(bfbc2_gpu_system);
  const std::string gpu_backend = rex::cvar::Query<std::string>("gpu_backend");
  const std::string native_render_mode =
      rex::cvar::Query<std::string>("bfbc2_native_render_mode");
  std::string error;
  const auto system = bfbc2::ResolveGpuSystem(
      {gpu_system, gpu_backend, native_render_mode, kReGpuCompiled}, error);
  if (!system) {
    REX_FATAL("{}", error);
    return;
  }
  gpu_system_ = *system;
  if (gpu_system_ != bfbc2::GpuSystem::kReGpu) {
    return;
  }
#if BFBC2_HAS_REGPU
  config.graphics = std::make_unique<bfbc2::ReGpuGraphicsSystem>();
  REXLOG_INFO("bfbc2_gpu_system=regpu: ReGPU {} replaces the ReXGlue graphics system",
              bfbc2::ReGpuRevision());
#else
  (void)config;
#endif
}

bfbc2::PollGamepad Bfbc2RecompApp::GamepadPoll() {
  return [input = static_cast<rex::input::InputSystem*>(runtime()->input_system())](
             rex::input::X_INPUT_GAMEPAD* gamepad) {
    return input && input->GetUiGamepadState(gamepad);
  };
}

void Bfbc2RecompApp::ConnectGamepadMenu() {
  auto* input = static_cast<rex::input::InputSystem*>(runtime()->input_system());
  if (!input || !runtime_settings_dialog_) {
    return;
  }
  runtime_settings_dialog_->SetGamepad(GamepadPoll());

  // Both callbacks run on the game's threads.
  input->SetMenuChordCallback([this] {
    // Blocks the game now, so that it does not see the buttons of the chord.
    // The menu itself closes again, see RuntimeSettingsDialog::UpdateGamepad.
    if (menu_blocks_game_input_.exchange(true)) {
      return;
    }
    app_context().CallInUIThreadDeferred([this] {
      if (runtime_settings_dialog_) {
        runtime_settings_dialog_->Show();
      }
    });
  });
  // ReXGlue's own condition, which it has set before, plus the open menu. A
  // menu used with a controller does not capture the mouse or keyboard.
  input->SetActiveCallback([this] {
    if (menu_blocks_game_input_) {
      return false;
    }
    if (!imgui_drawer()->HasDialogs()) {
      return true;
    }
    const ImGuiIO& io = imgui_drawer()->GetIO();
    return !io.WantCaptureMouse && !io.WantCaptureKeyboard;
  });
}

void Bfbc2RecompApp::OnPostLoadXexImage() {
  ConnectGamepadMenu();

  // ReGPU replaces the command processor that reports swap timing.
  session_report_.Start(gpu_system_ == bfbc2::GpuSystem::kReXGlue);

  const std::string settings_root = REXCVAR_GET(gameplay_test_settings_root);
  const std::string direct_campaign =
      REXCVAR_GET(direct_campaign_settings_level);
  if (!settings_root.empty() && !direct_campaign.empty()) {
    REX_FATAL("Gameplay-test and direct-campaign settings overlays are mutually "
              "exclusive");
    return;
  }
  const bool normal_frontend = REXCVAR_GET(normal_frontend_settings) &&
                               settings_root.empty() && direct_campaign.empty();

  if (!RegisterGameplayTestSettings(*runtime())) {
    REX_FATAL("Cannot register isolated gameplay-test settings");
    return;
  }

  auto* file_system = runtime()->file_system();
  const bfbc2::GameLanguage* language = nullptr;
  if (file_system) {
    if (settings_root.empty()) {
      language = SelectLanguage(*file_system);
    }
    if (runtime_settings_dialog_) {
      std::vector<const bfbc2::GameLanguage*> languages;
      for (const auto& candidate : bfbc2::kGameLanguages) {
        if (bfbc2::HasGameLanguage(*file_system, candidate)) {
          languages.push_back(&candidate);
        }
      }
      runtime_settings_dialog_->SetLanguages(std::move(languages));
    }
  }

  if (normal_frontend) {
    std::string error;
    if (!file_system ||
        !bfbc2::MountNormalFrontendSettings(*file_system, runtime()->game_data_root(), error,
                                            language)) {
      REX_FATAL("Cannot use normal frontend settings: {}",
                file_system ? error : "VFS is unavailable");
      return;
    }
    REXLOG_INFO("Using a menu-enabled in-memory copy of XenonGameSettings.cfg");
  } else if (!direct_campaign.empty()) {
    std::string error;
    if (!file_system ||
        !bfbc2::MountDirectCampaignSettings(
            *file_system, runtime()->game_data_root(), direct_campaign, error,
            language)) {
      REX_FATAL("Cannot use direct-campaign settings: {}",
                file_system ? error : "VFS is unavailable");
      return;
    }
    REXLOG_INFO("Using an in-memory XenonGameSettings.cfg for '{}'",
                direct_campaign);
  } else if (language) {
    std::string error;
    if (!bfbc2::MountLanguageSettings(*file_system, runtime()->game_data_root(), error,
                                      *language)) {
      REX_FATAL("Cannot use language settings: {}", error);
      return;
    }
  }

  const std::string campaign_level = REXCVAR_GET(campaign_level);
  if (!direct_campaign.empty() && campaign_level != direct_campaign) {
    REX_FATAL("--campaign_level must match --direct_campaign_settings_level "
              "(got '{}' and '{}')",
              campaign_level, direct_campaign);
    return;
  }
  if (!campaign_level.empty()) {
    if (!bfbc2::IsCampaignLevel(campaign_level)) {
      REX_FATAL("--campaign_level is not a single-player level, e.g. SP_02 (got '{}')",
                campaign_level);
      return;
    }
    std::string overlay = "levels/" + campaign_level;
    for (char &c : overlay) {
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    rex::cvar::SetFlagByName("package_overlay_level", overlay);
  }

  if (!bfbc2::RegisterPackageManifestAliases(*runtime(), !REXCVAR_GET(skip_splash),
                                             &package_view_)) {
    REX_FATAL("Cannot register BFBC2 package-manifest aliases");
    return;
  }
#if BFBC2_HAS_REGPU
  if (gpu_system_ == bfbc2::GpuSystem::kReGpu) {
    bfbc2::ConfigureReGpuStaticShaderScan(
        package_view_, runtime()->game_data_root(),
        rex::cvar::Query<std::string>("package_overlay_level"));
  }
#endif

  if (!measurement_digest_.Start(
          *runtime(), gpu_system_ == bfbc2::GpuSystem::kReXGlue)) {
    REX_FATAL("Cannot initialize BFBC2 measurement digests");
    return;
  }

  if (gpu_system_ == bfbc2::GpuSystem::kReGpu) {
    REXLOG_INFO("ReGPU selected: the BFBC2 native renderer, draw observers, and texture "
                "overrides are not registered; they hook ReXGlue's command processor and "
                "texture cache, which do not run under ReGPU");
  } else if (!native_renderer_.Start(*runtime(), package_view_)) {
    REX_FATAL("Cannot initialize the BFBC2 native renderer");
    return;
  }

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

bool Bfbc2RecompApp::ShouldLoadShaderStorageInBackground() {
  if (!imgui_drawer() ||
      !bfbc2::ShaderLoadingScreen::Supports(runtime()->graphics_system())) {
    return false;
  }
  shader_loading_screen_ =
      std::make_unique<bfbc2::ShaderLoadingScreen>(imgui_drawer(), GamepadPoll());
  return true;
}

void Bfbc2RecompApp::OnPrepareShaderStorage(
    const std::filesystem::path &cache_root, uint32_t title_id) {
  shader_loading_screen_->Prepare(runtime()->graphics_system(),
                                  runtime()->game_data_root(), cache_root,
                                  title_id);
}

void Bfbc2RecompApp::OnShaderStorageLoaded() { shader_loading_screen_.reset(); }

void Bfbc2RecompApp::OnPostLaunchModule(rex::system::XThread *thread) {
  if (!native_renderer_.OnPostLaunchModule()) {
    REX_FATAL("Cannot install BFBC2 native frame capture hooks");
    return;
  }
  gameplay_test_.Start(runtime(), thread);
  view_settings_.Start(runtime());
  upscaler_.Start(*runtime(), *window());
}

void Bfbc2RecompApp::OnCreateDialogs(rex::ui::ImGuiDrawer *drawer) {
  if (drawer) {
    const auto config_path =
        rex::filesystem::GetAppRootFolder() / "bfbc2_recomp.toml";
    runtime_settings_dialog_ =
        std::make_unique<bfbc2::RuntimeSettingsDialog>(
            drawer, config_path, menu_blocks_game_input_);
    rex::ui::RegisterBind(
        "bind_bfbc2_runtime_settings", "Escape",
        "Toggle the BFBC2 runtime settings menu", [this] {
          if (shader_loading_screen_) {
            shader_loading_screen_->Skip();
          } else if (runtime_settings_dialog_) {
            runtime_settings_dialog_->Toggle();
          }
        });
  }
  if (bfbc2::SurveyDialog::Enabled() && drawer) {
    survey_dialog_ = std::make_unique<bfbc2::SurveyDialog>(drawer, native_renderer_);
  }
}

void Bfbc2RecompApp::OnShutdown() {
#if BFBC2_HAS_REGPU
  // Before the window goes away: stop and join ReGPU while its guest runtime,
  // D3D12 device, and swap chain are still valid.
  if (auto *regpu = runtime() ? dynamic_cast<bfbc2::ReGpuGraphicsSystem *>(
                                    runtime()->graphics_system())
                              : nullptr) {
    regpu->BeginShutdown();
  }
#endif
  session_report_.Shutdown();
  measurement_digest_.Shutdown();
  rex::ui::UnregisterBind("bind_bfbc2_runtime_settings");
  shader_loading_screen_.reset();
  runtime_settings_dialog_.reset();
  survey_dialog_.reset();
  native_renderer_.Shutdown();
  gameplay_test_.Shutdown();
  view_settings_.Shutdown();
  upscaler_.Shutdown();
}

REX_DEFINE_APP(bfbc2_recomp, Bfbc2RecompApp::Create)
