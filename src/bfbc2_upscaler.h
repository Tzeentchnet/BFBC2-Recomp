// bfbc2_recomp - ReXGlue Recompiled Project

#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

#include <rex/ui/window_listener.h>

namespace rex {
class Runtime;
namespace graphics {
class SceneUpscaler;
}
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
  uint32_t width() const { return uint32_t(size_.load(std::memory_order_relaxed) >> 32); }
  uint32_t height() const { return uint32_t(size_.load(std::memory_order_relaxed)); }

  void OnResize(rex::ui::UISetupEvent& e) override;

 private:
  std::atomic<uint64_t> size_{0};
};

// Upscales the game's 3D scene with AMD FSR 3.1 or FSR 4 (the setting
// bfbc2_upscaler), leaving the HUD sharp at the size of the window.
class Upscaler final {
 public:
  Upscaler();
  ~Upscaler();

  // On the UI thread, before the graphics system presents anything.
  void Start(rex::Runtime& runtime, rex::ui::Window& window);
  void Shutdown();

  // What is being used now, or why it can't be used, for the settings menu.
  // Empty if upscaling is off.
  static std::string GetStatus();

 private:
  rex::ui::Window* window_ = nullptr;
  WindowSize window_size_;
  std::unique_ptr<rex::graphics::SceneUpscaler> scene_upscaler_;
};

// Null if this build or platform has no FSR runtime. The window size must
// outlive the upscaler.
std::unique_ptr<rex::graphics::SceneUpscaler> CreateFsrUpscaler(const WindowSize& window_size);

void SetUpscalerStatus(std::string status);

// The size of the output image: the largest one of the scene's shape in the
// window, but not smaller than the scene and not larger than 3 times its size,
// which is the most that FSR is made for.
struct UpscaleSize {
  uint32_t width = 0;
  uint32_t height = 0;
  bool operator==(const UpscaleSize&) const = default;
};
UpscaleSize GetUpscaleSize(uint32_t render_width, uint32_t render_height, uint32_t window_width,
                           uint32_t window_height);

}  // namespace bfbc2
