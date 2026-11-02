// bfbc2_recomp - ReXGlue Recompiled Project

#pragma once

#include <memory>
#include <optional>
#include <string_view>

#include "bfbc2_package_manifest.h"

namespace rex::graphics {
struct NativeGuestOutputRenderContext;
}
namespace rex {
class Runtime;
}

namespace bfbc2 {

enum class NativeRenderMode {
  kOff,
  kDiagnostic,
};

constexpr std::optional<NativeRenderMode> ParseNativeRenderMode(std::string_view value) {
  if (value == "off") {
    return NativeRenderMode::kOff;
  }
  if (value == "diagnostic") {
    return NativeRenderMode::kDiagnostic;
  }
  return std::nullopt;
}

constexpr std::string_view NativeRenderModeName(NativeRenderMode mode) {
  switch (mode) {
  case NativeRenderMode::kDiagnostic:
    return "diagnostic";
  case NativeRenderMode::kOff:
  default:
    return "off";
  }
}

class NativeRenderSystem final {
public:
  NativeRenderSystem();
  ~NativeRenderSystem();

  NativeRenderSystem(const NativeRenderSystem &) = delete;
  NativeRenderSystem &operator=(const NativeRenderSystem &) = delete;

  bool Start(rex::Runtime &runtime,
             const EffectivePackageView &package_view);
  bool OnPostLaunchModule();
  void Shutdown();

private:
  struct Impl;

  static bool RenderThunk(const rex::graphics::NativeGuestOutputRenderContext &context,
                          void *user_data);
  bool Render(const rex::graphics::NativeGuestOutputRenderContext &context);

  std::unique_ptr<Impl> impl_;
  NativeRenderMode mode_ = NativeRenderMode::kOff;
  bool started_ = false;
  bool registered_ = false;
};

} // namespace bfbc2
