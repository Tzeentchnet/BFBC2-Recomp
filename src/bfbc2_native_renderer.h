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
  // Replaces the guest output with the native scene, or a marker until the
  // scene is ready.
  kDiagnostic,
  // Leaves the emulated output in place and blends the native scene over it
  // at half opacity, so camera and placement errors are visible directly.
  kOverlay,
  // Replaces the guest output with the placements the guest drew in its main
  // pass, only when the frame passes every strict check; otherwise the whole
  // frame yields to emulation with a logged reason.
  kStatic,
};

constexpr std::optional<NativeRenderMode> ParseNativeRenderMode(std::string_view value) {
  if (value == "off") {
    return NativeRenderMode::kOff;
  }
  if (value == "diagnostic") {
    return NativeRenderMode::kDiagnostic;
  }
  if (value == "overlay") {
    return NativeRenderMode::kOverlay;
  }
  if (value == "static") {
    return NativeRenderMode::kStatic;
  }
  return std::nullopt;
}

constexpr std::string_view NativeRenderModeName(NativeRenderMode mode) {
  switch (mode) {
  case NativeRenderMode::kDiagnostic:
    return "diagnostic";
  case NativeRenderMode::kOverlay:
    return "overlay";
  case NativeRenderMode::kStatic:
    return "static";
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
  bool RenderStatic(
      const rex::graphics::NativeGuestOutputRenderContext &context);
  static void OverlayThunk(
      const rex::graphics::NativeGuestOutputRenderContext &context,
      void *user_data);
  void Overlay(const rex::graphics::NativeGuestOutputRenderContext &context);

  std::unique_ptr<Impl> impl_;
  NativeRenderMode mode_ = NativeRenderMode::kOff;
  bool started_ = false;
  bool registered_ = false;
};

} // namespace bfbc2
