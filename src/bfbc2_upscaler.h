// bfbc2_recomp - ReXGlue Recompiled Project

#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

#include <rex/ui/presenter.h>
#include <rex/ui/window_listener.h>

#include "bfbc2_scene_frame.h"

namespace rex {
class Runtime;
namespace ui {
class Window;
}
}  // namespace rex

namespace bfbc2 {

// The size of the game window, for the graphics thread.
class WindowSize final : public rex::ui::WindowListener {
 public:
  void Set(uint32_t width, uint32_t height) {
    size_.store((uint64_t(width) << 32) | height, std::memory_order_relaxed);
  }
  UpscaleSize Get() const {
    const uint64_t size = size_.load(std::memory_order_relaxed);
    return {uint32_t(size >> 32), uint32_t(size)};
  }

  void OnResize(rex::ui::UISetupEvent& e) override;

 private:
  std::atomic<uint64_t> size_{0};
};

// Upscaling to the size of the window (the setting bfbc2_upscaler):
//  - FSR 3.1 and FSR 4 upscale the 3D scene, and leave the HUD sharp.
//  - FSR 1 upscales the finished image. It's also used for images without a 3D
//    scene, such as menus and films, and wherever the others can't be used.
class Upscaler final {
 public:
  Upscaler();
  ~Upscaler();

  // On the UI thread, before the graphics system presents anything.
  void Start(rex::Runtime& runtime, rex::ui::Window& window);
  void Shutdown();

  // What is being used now, or why something else is used than what was chosen,
  // for the settings menu. Empty if nothing is known yet.
  static std::string GetStatus();

 private:
  void ConfigurePresenter();

  rex::ui::Presenter* presenter_ = nullptr;
  // The presenter's own settings, for when upscaling is off.
  rex::ui::Presenter::GuestOutputPaintConfig default_config_;
  rex::ui::Window* window_ = nullptr;
  WindowSize window_size_;
  std::unique_ptr<rex::graphics::SceneUpscaler> scene_upscaler_;
};

// In builds with BFBC2_HAS_FSR. The window size must outlive the upscaler.
std::unique_ptr<rex::graphics::SceneUpscaler> CreateFsrUpscalerD3D12(
    const WindowSize& window_size);
std::unique_ptr<rex::graphics::SceneUpscaler> CreateFsrUpscalerVulkan(
    const WindowSize& window_size);

// The status of the FSR upscaler of the 3D scene.
void SetUpscalerStatus(std::string status);

}  // namespace bfbc2
