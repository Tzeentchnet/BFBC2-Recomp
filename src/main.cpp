// bfbc2_recomp - ReXGlue Recompiled Project

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <string>
#include <exception>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <crtdbg.h>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#endif

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/filesystem/devices/host_path_device.h>
#include <rex/filesystem/vfs.h>
#include <rex/ui/keybinds.h>

#include "generated/default/bfbc2_recomp_init.h"

#include "bfbc2_frontend_settings.h"
#include "bfbc2_package_manifest.h"
#include "bfbc2_recomp_app.h"

REXCVAR_DEFINE_STRING(campaign_level, "", "BFBC2/Debug",
                      "Start this single-player level instead of SP_01, e.g. SP_02 "
                      "(also selects the matching package overlay)");
REXCVAR_DEFINE_BOOL(skip_splash, false, "BFBC2/Debug",
                    "Skip Splash.xex and load Game.xex directly");
REXCVAR_DEFINE_STRING(gameplay_test_settings_root, "", "BFBC2/Debug",
                      "Directory containing the isolated gameplay-test XenonGameSettings.cfg");
REXCVAR_DEFINE_BOOL(normal_frontend_settings, false, "BFBC2",
                    "Use a menu-enabled in-memory copy of XenonGameSettings.cfg");
REXCVAR_DEFINE_STRING(
    direct_campaign_settings_level, "", "BFBC2/Debug",
    "Use an in-memory XenonGameSettings.cfg that loads SP_01 through SP_04 directly");

namespace {

constexpr uint32_t kLauncherModulePathAddress = 0x82000670;
constexpr char kSplashModulePath[] = "GAME:\\splash";
constexpr char kGameModulePath[] = "GAME:\\game";
constexpr char kGameplayTestSettingsDevice[] = "\\Device\\Bfbc2GameplayTestSettings";
constexpr char kGameSettingsPath[] = "\\Device\\Harddisk0\\Partition1\\XenonGameSettings.cfg";
constexpr char kTestSettingsPath[] =
    "\\Device\\Bfbc2GameplayTestSettings\\XenonGameSettings.cfg";

static_assert(sizeof(kGameModulePath) <= sizeof(kSplashModulePath));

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

#ifdef _WIN32
// Diagnostics for silent exit code 3 (std::abort / CRT assert / terminate).
// Writes directly to a file because the ReXGlue logger may be unavailable or
// rotated at the point of failure.
void WriteAbortReport(const char *reason, const char *detail) {
  FILE *file = nullptr;
  if (fopen_s(&file, "bfbc2_abort_report.txt", "a") != 0 || !file) {
    return;
  }
  std::fprintf(file, "=== %s ===\n%s\n", reason, detail ? detail : "");
  void *frames[48] = {};
  USHORT count = CaptureStackBackTrace(0, 48, frames, nullptr);
  HANDLE process = GetCurrentProcess();
  SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
  SymInitialize(process, nullptr, TRUE);
  alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 256] = {};
  auto *symbol = reinterpret_cast<SYMBOL_INFO *>(buffer);
  symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
  symbol->MaxNameLen = 255;
  for (USHORT i = 0; i < count; ++i) {
    DWORD64 displacement = 0;
    const char *name = SymFromAddr(process, reinterpret_cast<DWORD64>(frames[i]),
                                   &displacement, symbol)
                           ? symbol->Name
                           : "?";
    std::fprintf(file, "  #%02u %p %s+0x%llx\n", i, frames[i], name,
                 static_cast<unsigned long long>(displacement));
  }
  std::fclose(file);
}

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
#endif

} // namespace

void Bfbc2RecompApp::OnPostLoadXexImage() {
  const std::string settings_root = REXCVAR_GET(gameplay_test_settings_root);
  const bool normal_frontend = REXCVAR_GET(normal_frontend_settings);
  const std::string direct_campaign =
      REXCVAR_GET(direct_campaign_settings_level);
  const unsigned settings_modes = static_cast<unsigned>(!settings_root.empty()) +
                                  static_cast<unsigned>(normal_frontend) +
                                  static_cast<unsigned>(!direct_campaign.empty());
  if (settings_modes > 1) {
    REX_FATAL("Gameplay-test, normal-frontend, and direct-campaign settings "
              "overlays are mutually exclusive");
    return;
  }

  if (!RegisterGameplayTestSettings(*runtime())) {
    REX_FATAL("Cannot register isolated gameplay-test settings");
    return;
  }

  if (normal_frontend) {
    auto* file_system = runtime()->file_system();
    std::string error;
    if (!file_system ||
        !bfbc2::MountNormalFrontendSettings(*file_system, runtime()->game_data_root(), error)) {
      REX_FATAL("Cannot use normal frontend settings: {}",
                file_system ? error : "VFS is unavailable");
      return;
    }
    REXLOG_INFO("Using a menu-enabled in-memory copy of XenonGameSettings.cfg");
  } else if (!direct_campaign.empty()) {
    auto* file_system = runtime()->file_system();
    std::string error;
    if (!file_system ||
        !bfbc2::MountDirectCampaignSettings(
            *file_system, runtime()->game_data_root(), direct_campaign, error)) {
      REX_FATAL("Cannot use direct-campaign settings: {}",
                file_system ? error : "VFS is unavailable");
      return;
    }
    REXLOG_INFO("Using an in-memory XenonGameSettings.cfg for '{}'",
                direct_campaign);
  }

  const std::string campaign_level = REXCVAR_GET(campaign_level);
  if (!direct_campaign.empty() && campaign_level != direct_campaign) {
    REX_FATAL("--campaign_level must match --direct_campaign_settings_level "
              "(got '{}' and '{}')",
              campaign_level, direct_campaign);
    return;
  }
  if (!campaign_level.empty()) {
    if (campaign_level.size() != 5) {
      REX_FATAL("--campaign_level must look like SP_02 (got '{}')", campaign_level);
      return;
    }
    std::string overlay = "levels/" + campaign_level;
    for (char &c : overlay) {
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    rex::cvar::SetFlagByName("package_overlay_level", overlay);
  }

  if (!bfbc2::RegisterPackageManifestAliases(*runtime(), &package_view_)) {
    REX_FATAL("Cannot register BFBC2 package-manifest aliases");
    return;
  }

  if (!native_renderer_.Start(*runtime(), package_view_)) {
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

void Bfbc2RecompApp::OnPostLaunchModule(rex::system::XThread *thread) {
  if (!native_renderer_.OnPostLaunchModule()) {
    REX_FATAL("Cannot install BFBC2 native frame capture hooks");
    return;
  }
  gameplay_test_.Start(runtime(), thread);
}

void Bfbc2RecompApp::OnCreateDialogs(rex::ui::ImGuiDrawer *drawer) {
  if (drawer) {
    const auto config_path =
        rex::filesystem::GetAppRootFolder() / "bfbc2_recomp.toml";
    runtime_settings_dialog_ =
        std::make_unique<bfbc2::RuntimeSettingsDialog>(drawer, config_path);
    rex::ui::RegisterBind(
        "bind_bfbc2_runtime_settings", "Escape",
        "Toggle the BFBC2 runtime settings menu", [this] {
          if (runtime_settings_dialog_) {
            runtime_settings_dialog_->Toggle();
          }
        });
  }
  if (bfbc2::SurveyDialog::Enabled() && drawer) {
    survey_dialog_ = std::make_unique<bfbc2::SurveyDialog>(drawer, native_renderer_);
  }
}

void Bfbc2RecompApp::OnShutdown() {
  rex::ui::UnregisterBind("bind_bfbc2_runtime_settings");
  runtime_settings_dialog_.reset();
  survey_dialog_.reset();
  native_renderer_.Shutdown();
  gameplay_test_.Shutdown();
}

REX_DEFINE_APP(bfbc2_recomp, Bfbc2RecompApp::Create)
