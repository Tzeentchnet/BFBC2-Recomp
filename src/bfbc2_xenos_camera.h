// bfbc2_recomp - ReXGlue Recompiled Project

#ifndef BFBC2_XENOS_CAMERA_H_
#define BFBC2_XENOS_CAMERA_H_

#include <array>
#include <cstdint>
#include <optional>
#include <span>

#include "bfbc2_scene_snapshot.h"

namespace bfbc2 {

struct XenosCameraCandidate {
  SceneCamera camera;
  std::array<float, 16> camera_to_world{};
};

// Decodes the c188-c195 view-projection and camera-to-world block. In SP_02
// this block is populated only during the first gameplay frames; afterwards it
// is zero.
std::optional<XenosCameraCandidate>
DecodeXenosCameraConstants(std::span<const uint32_t> constants);

// Near plane of the native projection built by
// DecodeXenosObjectCameraConstants. It matches the guest's near weapon pass.
inline constexpr float kNativeCameraNear = 0.1f;

// Decodes the per-object vertex-shader layout found by the SP_02 constant
// dump: c0-c3 object-to-world, c4-c7 object-to-clip, c8-c11 world-to-view,
// and c12.xyz eye position, each stored as rows applied to column vectors.
// The guest varies its depth mapping between passes and objects, so only the
// view and the x/y projection scales are taken from the guest. The returned
// projection is a native right-handed, infinite-far projection with near
// plane kNativeCameraNear, in the same row-vector convention as
// DecodeXenosCameraConstants.
std::optional<XenosCameraCandidate>
DecodeXenosObjectCameraConstants(std::span<const uint32_t> constants);

} // namespace bfbc2

#endif // BFBC2_XENOS_CAMERA_H_
