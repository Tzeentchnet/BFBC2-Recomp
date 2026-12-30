// bfbc2_recomp - ReXGlue Recompiled Project

#include "bfbc2_upscaler.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <string_view>
#include <utility>

#include <rex/cvar.h>
#include <rex/graphics/scene_upscaler.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/ui/window.h>

REXCVAR_DECLARE(std::string, gpu_backend);

REXCVAR_DEFINE_STRING(bfbc2_upscaler, "off", "BFBC2/Graphics",
                      "Upscaling of the 3D scene to the window size with Direct3D 12: off, fsr "
                      "(the newest AMD FSR that the graphics card supports) or fsr3 (FSR 3.1)")
    .allowed({"off", "fsr", "fsr3"});
REXCVAR_DEFINE_INT32(bfbc2_upscaler_sharpness, 20, "BFBC2/Graphics",
                     "Sharpening by the upscaler in percent")
    .range(0, 100);
REXCVAR_DEFINE_BOOL(bfbc2_upscaler_debug_view, false, "BFBC2/Graphics",
                    "Show the debug view of the upscaler and check its input");

namespace bfbc2 {
namespace {

std::mutex g_status_mutex;
std::string g_status;

}  // namespace

void WindowSize::OnResize(rex::ui::UISetupEvent& e) {
  if (const rex::ui::Window* window = static_cast<rex::ui::Window*>(e.target())) {
    Set(window->GetActualPhysicalWidth(), window->GetActualPhysicalHeight());
  }
}

UpscaleSize GetUpscaleSize(uint32_t render_width, uint32_t render_height, uint32_t window_width,
                           uint32_t window_height) {
  const double scale =
      std::clamp(std::min(double(window_width) / render_width, double(window_height) / render_height),
                 1.0, 3.0);
  // Rounded to even numbers, but never below the render size.
  const auto size = [scale](uint32_t render) {
    return std::max(render, uint32_t(std::lround(render * scale / 2.0)) * 2);
  };
  return {size(render_width), size(render_height)};
}

void SetUpscalerStatus(std::string status) {
  std::lock_guard lock(g_status_mutex);
  if (status != g_status) {
    if (!status.empty()) {
      REXLOG_INFO("Upscaler: {}", status);
    }
    g_status = std::move(status);
  }
}

std::string Upscaler::GetStatus() {
  std::lock_guard lock(g_status_mutex);
  return g_status;
}

Upscaler::Upscaler() = default;
Upscaler::~Upscaler() {
  Shutdown();
  // The graphics system has been destroyed, and has released its objects.
  rex::graphics::SetSceneUpscaler(nullptr);
}

void Upscaler::Start(rex::Runtime&, rex::ui::Window& window) {
  if (scene_upscaler_) {
    return;
  }
  scene_upscaler_ = CreateFsrUpscaler(window_size_);
  if (!scene_upscaler_) {
    return;
  }
  window_ = &window;
  window_size_.Set(window.GetActualPhysicalWidth(), window.GetActualPhysicalHeight());
  window.AddListener(&window_size_);
  rex::graphics::SetSceneUpscaler(scene_upscaler_.get());
}

void Upscaler::Shutdown() {
  if (window_) {
    window_->RemoveListener(&window_size_);
    window_ = nullptr;
  }
}

#if !BFBC2_HAS_FSR
std::unique_ptr<rex::graphics::SceneUpscaler> CreateFsrUpscaler(const WindowSize&) {
  return nullptr;
}
#endif

}  // namespace bfbc2
