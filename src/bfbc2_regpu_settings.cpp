#include "bfbc2_regpu_settings.h"

#include <cstdlib>

namespace bfbc2 {

std::optional<GpuSystem> ParseGpuSystem(std::string_view value) {
  if (value == "rexglue") {
    return GpuSystem::kReXGlue;
  }
  if (value == "regpu") {
    return GpuSystem::kReGpu;
  }
  return std::nullopt;
}

const char* GpuSystemName(GpuSystem system) {
  switch (system) {
    case GpuSystem::kReXGlue:
      return "rexglue";
    case GpuSystem::kReGpu:
      return "regpu";
  }
  return "?";
}

std::optional<GpuSystem> ResolveGpuSystem(const GpuSystemRequest& request,
                                          std::string& error) {
  const auto system = ParseGpuSystem(request.gpu_system);
  if (!system) {
    error = "Unknown bfbc2_gpu_system '" + std::string(request.gpu_system) +
            "' (expected rexglue or regpu)";
    return std::nullopt;
  }
  if (*system == GpuSystem::kReXGlue) {
    return system;
  }
  if (!request.regpu_compiled) {
    error =
        "bfbc2_gpu_system=regpu needs a build configured with "
        "-DBFBC2_ENABLE_REGPU=ON";
    return std::nullopt;
  }
  if (request.gpu_backend != "auto" && request.gpu_backend != "d3d12") {
    error = "bfbc2_gpu_system=regpu runs on Direct3D 12 only (got gpu_backend=" +
            std::string(request.gpu_backend) + ")";
    return std::nullopt;
  }
  if (!request.native_render_mode.empty() && request.native_render_mode != "off") {
    error =
        "bfbc2_gpu_system=regpu cannot run the BFBC2 native renderer (got "
        "bfbc2_native_render_mode=" +
        std::string(request.native_render_mode) + ")";
    return std::nullopt;
  }
  return system;
}

const char* ReGpuTextureGammaDefault(bool has_environment_override) {
  return has_environment_override ? nullptr : "1";
}

bool ApplyReGpuTextureGammaDefault(int& error_code) {
  constexpr char kEnvironment[] = "REGPU_TEXTURE_GAMMA";
  char* current_value = nullptr;
  size_t current_size = 0;
  error_code = _dupenv_s(&current_value, &current_size, kEnvironment);
  if (error_code != 0) {
    return false;
  }
  const char* value = ReGpuTextureGammaDefault(current_value != nullptr);
  std::free(current_value);
  if (!value) {
    return true;
  }
  error_code = _putenv_s(kEnvironment, value);
  return error_code == 0;
}

}  // namespace bfbc2
