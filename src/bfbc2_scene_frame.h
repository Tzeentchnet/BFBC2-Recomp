// bfbc2_recomp - ReXGlue Recompiled Project

#ifndef BFBC2_SCENE_FRAME_H_
#define BFBC2_SCENE_FRAME_H_

#include <array>
#include <cstdint>
#include <optional>
#include <span>

#include <rex/graphics/scene_upscaler.h>

namespace bfbc2 {

// A camera of the guest. A world position p is seen at
//   w = forward . (p - eye)
//   x = scale_x * right . (p - eye) / w
//   y = scale_y * up . (p - eye) / w
//   depth = depth_offset + depth_scale / w
struct SceneCameraView {
  std::array<float, 3> eye{};
  std::array<float, 3> right{};
  std::array<float, 3> up{};
  std::array<float, 3> forward{};
  float scale_x = 0.0f;
  float scale_y = 0.0f;
  float depth_offset = 0.0f;
  float depth_scale = 0.0f;

  // Distances of depth 1 and 0. The game's depth is inverted.
  float near_plane() const { return depth_scale / (1.0f - depth_offset); }
  float far_plane() const { return -depth_scale / depth_offset; }
};

// Decodes the vertex constants of a shader that places world positions:
// c0-c3 world-to-clip with the eye in c4, or c4-c7 with the eye in c9. The
// viewport words are PA_CL_VPORT_{X,Y,Z}{SCALE,OFFSET}. Returns nothing for
// constants of any other kind.
std::optional<SceneCameraView> DecodeSceneCamera(
    std::span<const uint32_t> constants, std::span<const uint32_t, 6> viewport);

// Where the points that stand still in the current view were in the previous one.
rex::graphics::SceneCameraChange GetCameraChange(const SceneCameraView& previous,
                                                 const SceneCameraView& current);

// Whether the view between two frames has changed so much that nothing of the
// previous frame should be reused.
bool IsCameraCut(const SceneCameraView& previous, const SceneCameraView& current);

struct UpscaleSize {
  uint32_t width = 0;
  uint32_t height = 0;
  bool operator==(const UpscaleSize&) const = default;
};

// The size of the upscaled scene: the largest one of the scene's shape in the
// window, with the rounding of the presenter so that it isn't stretched again,
// but not smaller than the scene and not larger than 3 times its size, which is
// the most that FSR is made for.
UpscaleSize GetUpscaleSize(const UpscaleSize& render, const UpscaleSize& window);

// Follows how the game builds a frame, from its render target registers:
//  - the scene goes to a 1280-pixel wide HDR target and, for some particles, to
//    a 640-pixel wide one, with depth from 1 (near) to 0 (far) that is split
//    into three viewport depth ranges,
//  - the scene's depth is resolved after everything solid is drawn,
//  - fog is drawn over the whole depth range, then smoke and other effects, and
//    then the first-person weapon, whose depth is there from the start,
//  - the scene's color is resolved after everything is drawn,
//  - one draw reads the scene color, applies bloom and tone mapping, and writes
//    a new 8-bit target,
//  - the HUD is drawn over it, and the target is resolved to the front buffer.
class SceneFrameTracker {
 public:
  rex::graphics::SceneDrawRole OnDraw(const rex::graphics::GuestDrawObservation& draw);
  // Returns whether the output image is copied.
  bool OnResolve(const rex::graphics::GuestResolveObservation& resolve);
  void EndFrame();

  // For the last draw, if it was a kScene one.
  rex::graphics::SceneColorCopy color_copy() const { return color_copy_; }

  // Valid from the kComposite draw to the end of the frame.
  uint32_t color_fetch_index() const { return color_fetch_index_; }
  const std::optional<std::array<uint32_t, 6>>& depth_fetch() const { return depth_fetch_; }
  const std::optional<SceneCameraView>& camera() const { return camera_; }

 private:
  uint32_t depth_address_ = 0;
  uint32_t color_address_ = 0;
  uint32_t color_fetch_index_ = 0;
  bool composite_seen_ = false;
  enum class Stage { kSolid, kFog, kEffects, kWeapon } stage_ = Stage::kSolid;
  rex::graphics::SceneColorCopy color_copy_ = rex::graphics::SceneColorCopy::kNone;
  std::optional<std::array<uint32_t, 6>> depth_fetch_;
  std::optional<SceneCameraView> camera_;
};

}  // namespace bfbc2

#endif  // BFBC2_SCENE_FRAME_H_
