// bfbc2_recomp - ReXGlue Recompiled Project

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <cstring>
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

#include "generated/default/bfbc2_recomp_init.h"

#include "bfbc2_package_manifest.h"
#include "bfbc2_recomp_app.h"

REXCVAR_DEFINE_STRING(campaign_level, "", "BFBC2/Debug",
                      "Start this single-player level instead of SP_01, e.g. SP_02 "
                      "(also selects the matching package overlay)");
REXCVAR_DEFINE_BOOL(skip_splash, false, "BFBC2/Debug",
                    "Skip Splash.xex and load Game.xex directly");

namespace {

constexpr uint32_t kLauncherModulePathAddress = 0x82000670;
constexpr char kSplashModulePath[] = "GAME:\\splash";
constexpr char kGameModulePath[] = "GAME:\\game";

static_assert(sizeof(kGameModulePath) <= sizeof(kSplashModulePath));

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
  const std::string campaign_level = REXCVAR_GET(campaign_level);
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

  if (!bfbc2::RegisterPackageManifestAliases(*runtime())) {
    REX_FATAL("Cannot register BFBC2 package-manifest aliases");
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
  gameplay_test_.Start(runtime(), thread);
}

void Bfbc2RecompApp::OnShutdown() { gameplay_test_.Shutdown(); }

REX_DEFINE_APP(bfbc2_recomp, Bfbc2RecompApp::Create)
