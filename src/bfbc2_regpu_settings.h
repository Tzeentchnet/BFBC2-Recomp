#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace bfbc2 {

// Startup selector for the graphics system (bfbc2_gpu_system). ReXGlue is the
// default and the oracle; ReGPU is the experimental backend from
// docs/Implementation/ReGPUPlan.md.
enum class GpuSystem {
  kReXGlue,
  kReGpu,
};

std::optional<GpuSystem> ParseGpuSystem(std::string_view value);
const char* GpuSystemName(GpuSystem system);

// The inputs that decide whether a selection can start.
struct GpuSystemRequest {
  std::string_view gpu_system;          // bfbc2_gpu_system
  std::string_view gpu_backend;         // gpu_backend
  std::string_view native_render_mode;  // bfbc2_native_render_mode
  bool regpu_compiled = false;          // built with BFBC2_ENABLE_REGPU
};

// Rejects ReGPU when it is not compiled, with the Vulkan backend, or with the
// BFBC2 native renderer (which hooks ReXGlue's command processor). On failure
// returns nullopt and sets error.
std::optional<GpuSystem> ResolveGpuSystem(const GpuSystemRequest& request,
                                          std::string& error);

}  // namespace bfbc2
