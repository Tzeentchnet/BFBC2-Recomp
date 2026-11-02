// bfbc2_recomp - ReXGlue Recompiled Project

#ifndef BFBC2_FRAME_CAPTURE_H_
#define BFBC2_FRAME_CAPTURE_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

#include "bfbc2_scene_snapshot.h"
#include "bfbc2_xenos_camera.h"

namespace rex::graphics {
struct GuestDrawObservation;
}

namespace rex {
class Runtime;
}

namespace bfbc2 {

class FrameCapture final {
public:
  FrameCapture() = default;
  ~FrameCapture();

  FrameCapture(const FrameCapture &) = delete;
  FrameCapture &operator=(const FrameCapture &) = delete;

  bool Start(rex::Runtime &runtime);
  bool OnPostLaunchModule();
  void Shutdown();

  SceneCollector &collector() { return collector_; }
  std::shared_ptr<const SceneSnapshot> latest() const {
    return collector_.latest();
  }

private:
  static void FrameBoundaryThunk(void *user_data);
  static void DrawThunk(
      const rex::graphics::GuestDrawObservation &observation,
      void *user_data);
  void OnFrameBoundary();
  void OnGuestDraw(
      const rex::graphics::GuestDrawObservation &observation);

  rex::Runtime *runtime_ = nullptr;
  uint64_t frame_token_ = 0;
  bool started_ = false;
  bool revision_verified_ = false;
  bool first_frame_logged_ = false;
  bool first_complete_frame_logged_ = false;
  bool first_draw_logged_ = false;
  bool first_camera_logged_ = false;
  std::optional<XenosCameraCandidate> cached_camera_;
  std::array<uint32_t, 32> cached_camera_constants_{};
  bool has_cached_camera_constants_ = false;
  SceneCollector collector_;
};

} // namespace bfbc2

#endif // BFBC2_FRAME_CAPTURE_H_
