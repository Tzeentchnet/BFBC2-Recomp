// bfbc2_recomp - ReXGlue Recompiled Project

#include "bfbc2_upscaler.h"

#include <algorithm>
#include <mutex>
#include <string_view>
#include <utility>

#include <rex/cvar.h>
#include <rex/graphics/graphics_system.h>
#if BFBC2_HAS_FSR && REX_HAS_D3D12
#include <rex/graphics/d3d12/graphics_system.h>
#endif
#include <rex/graphics/scene_upscaler.h>
#if BFBC2_HAS_FSR && REX_HAS_VULKAN
#include <rex/graphics/vulkan/graphics_system.h>
#endif
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/ui/window.h>
#include <rex/ui/windowed_app_context.h>

REXCVAR_DEFINE_STRING(bfbc2_upscaler, "off", "BFBC2/Graphics",
                      "Upscaling to the window size: off, fsr1 (the finished image), or, on "
                      "Windows, fsr3 (the 3D scene with AMD FSR 3.1) or fsr (the 3D scene with "
                      "the newest AMD FSR that the graphics card supports, up to FSR 4)")
    .allowed({"off", "fsr1", "fsr3", "fsr"});
REXCVAR_DEFINE_INT32(bfbc2_upscaler_sharpness, 20, "BFBC2/Graphics",
                     "Sharpening by the upscaler in percent")
    .range(0, 100);
REXCVAR_DEFINE_BOOL(bfbc2_upscaler_debug_view, false, "BFBC2/Graphics",
                    "Show the debug view of the upscaler and check its input");

namespace bfbc2 {
namespace {

constexpr std::string_view kPresenterSettings[] = {"bfbc2_upscaler", "bfbc2_upscaler_sharpness"};

std::atomic<bool> g_can_upscale_scene = false;
std::mutex g_status_mutex;
std::string g_status;

}  // namespace

void WindowSize::OnResize(rex::ui::UISetupEvent& e) {
  if (const rex::ui::Window* window = static_cast<rex::ui::Window*>(e.target())) {
    Set(window->GetActualPhysicalWidth(), window->GetActualPhysicalHeight());
  }
}

void SetUpscalerStatus(std::string status) {
  std::lock_guard lock(g_status_mutex);
  if (status != g_status) {
    REXLOG_INFO("Upscaler: {}", status);
    g_status = std::move(status);
  }
}

std::string Upscaler::GetStatus() {
  const std::string mode = REXCVAR_GET(bfbc2_upscaler);
  if (mode == "off") {
    return "";
  }
  if (mode == "fsr1") {
    return "FSR 1";
  }
  if (!g_can_upscale_scene) {
    return "FSR 1, because the newer FSR needs Windows";
  }
  std::lock_guard lock(g_status_mutex);
  return g_status;
}

Upscaler::Upscaler() = default;
Upscaler::~Upscaler() {
  Shutdown();
  // The graphics system has been destroyed, and has released its objects.
  rex::graphics::SetSceneUpscaler(nullptr);
}

void Upscaler::Start(rex::Runtime& runtime, rex::ui::Window& window) {
  if (window_ || !runtime.graphics_system() || !runtime.graphics_system()->presenter()) {
    return;
  }
  window_ = &window;
  presenter_ = runtime.graphics_system()->presenter();
  default_config_ = presenter_->GetGuestOutputPaintConfigFromUIThread();
  ConfigurePresenter();
  for (const std::string_view setting : kPresenterSettings) {
    rex::cvar::RegisterChangeCallback(setting, [this](std::string_view, std::string_view) {
      window_->app_context().CallInUIThread([this] { ConfigurePresenter(); });
    });
  }

#if BFBC2_HAS_FSR && REX_HAS_D3D12
  if (dynamic_cast<rex::graphics::d3d12::D3D12GraphicsSystem*>(runtime.graphics_system())) {
    scene_upscaler_ = CreateFsrUpscalerD3D12(window_size_);
  }
#endif
#if BFBC2_HAS_FSR && REX_HAS_VULKAN
  if (dynamic_cast<rex::graphics::vulkan::VulkanGraphicsSystem*>(runtime.graphics_system())) {
    scene_upscaler_ = CreateFsrUpscalerVulkan(window_size_);
  }
#endif
  if (scene_upscaler_) {
    window_size_.Set(window.GetActualPhysicalWidth(), window.GetActualPhysicalHeight());
    window.AddListener(&window_size_);
    rex::graphics::SetSceneUpscaler(scene_upscaler_.get());
    g_can_upscale_scene = true;
  }
}

void Upscaler::Shutdown() {
  if (!window_) {
    return;
  }
  for (const std::string_view setting : kPresenterSettings) {
    rex::cvar::UnregisterChangeCallbacks(setting);
  }
  if (scene_upscaler_) {
    window_->RemoveListener(&window_size_);
  }
  window_ = nullptr;
  presenter_ = nullptr;
}

void Upscaler::ConfigurePresenter() {
  using Config = rex::ui::Presenter::GuestOutputPaintConfig;
  if (!presenter_) {
    return;
  }
  Config config = default_config_;
  if (REXCVAR_GET(bfbc2_upscaler) != "off") {
    // An image that FSR 3.1 or 4 has upscaled has the final size already.
    config.SetEffect(Config::Effect::kFsr);
    config.SetFsrUpsamplingOnly(true);
    // The same scale as in FSR 3.1.
    const float sharpness = float(REXCVAR_GET(bfbc2_upscaler_sharpness)) / 100.0f;
    config.SetFsrSharpnessReduction(Config::kFsrSharpnessReductionMax * (1.0f - sharpness));
  }
  presenter_->SetGuestOutputPaintConfigFromUIThread(config);
}

}  // namespace bfbc2
