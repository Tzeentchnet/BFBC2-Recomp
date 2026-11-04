#include "bfbc2_regpu_settings.h"

#include <cstdio>
#include <string>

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

}  // namespace

int main() {
  using bfbc2::GpuSystem;
  using bfbc2::GpuSystemRequest;

  CHECK(bfbc2::ParseGpuSystem("rexglue") == GpuSystem::kReXGlue);
  CHECK(bfbc2::ParseGpuSystem("regpu") == GpuSystem::kReGpu);
  CHECK(!bfbc2::ParseGpuSystem(""));
  CHECK(!bfbc2::ParseGpuSystem("ReGPU"));
  CHECK(std::string(bfbc2::GpuSystemName(GpuSystem::kReGpu)) == "regpu");

  std::string error;

  // The default stays ReXGlue on every backend, with or without ReGPU built.
  for (const bool compiled : {false, true}) {
    for (const char* backend : {"auto", "d3d12", "vulkan"}) {
      error.clear();
      CHECK(bfbc2::ResolveGpuSystem({"rexglue", backend, "diagnostic", compiled}, error) ==
            GpuSystem::kReXGlue);
      CHECK(error.empty());
    }
  }

  CHECK(!bfbc2::ResolveGpuSystem({"vulkan", "auto", "off", true}, error));
  CHECK(error.find("Unknown bfbc2_gpu_system") != std::string::npos);

  error.clear();
  CHECK(!bfbc2::ResolveGpuSystem({"regpu", "auto", "off", false}, error));
  CHECK(error.find("BFBC2_ENABLE_REGPU") != std::string::npos);

  CHECK(bfbc2::ResolveGpuSystem({"regpu", "auto", "off", true}, error) == GpuSystem::kReGpu);
  CHECK(bfbc2::ResolveGpuSystem({"regpu", "d3d12", "", true}, error) == GpuSystem::kReGpu);

  error.clear();
  CHECK(!bfbc2::ResolveGpuSystem({"regpu", "vulkan", "off", true}, error));
  CHECK(error.find("Direct3D 12") != std::string::npos);

  error.clear();
  CHECK(!bfbc2::ResolveGpuSystem({"regpu", "d3d12", "overlay", true}, error));
  CHECK(error.find("native renderer") != std::string::npos);

  std::puts("bfbc2_regpu_settings_test passed");
  return 0;
}
