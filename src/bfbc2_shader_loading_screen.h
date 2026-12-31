// bfbc2_recomp - ReXGlue Recompiled Project

#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>

#include <rex/ui/imgui_dialog.h>

#include "bfbc2_gamepad_menu.h"
#include "bfbc2_shader_precompile.h"

namespace rex::system {
class IGraphicsSystem;
}

namespace bfbc2 {

// Prepares the Direct3D 12 shader storage and shows what the start is waiting
// for: first the game packages, then the pipelines that ReXGlue builds. A
// start that finds everything ready is over before the screen appears.
class ShaderLoadingScreen final : public rex::ui::ImGuiDialog {
 public:
  ShaderLoadingScreen(rex::ui::ImGuiDrawer* drawer, PollGamepad poll_gamepad);
  ~ShaderLoadingScreen();

  // Whether the graphics system can use the pipeline list.
  static bool Supports(rex::system::IGraphicsSystem* graphics_system);

  // On the shader storage thread, before ReXGlue reads the storage.
  void Prepare(rex::system::IGraphicsSystem* graphics_system,
               const std::filesystem::path& game_data_root,
               const std::filesystem::path& cache_root, uint32_t title_id);

  // Starts the game without waiting for the rest.
  void Skip();

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  using Clock = std::chrono::steady_clock;

  PollGamepad poll_gamepad_;
  FreshButtons gamepad_buttons_;
  ShaderPrepareProgress progress_;
  std::atomic<bool> preparing_{true};
  std::atomic<bool> skipped_{false};
  Clock::time_point created_ = Clock::now();
};

}  // namespace bfbc2
