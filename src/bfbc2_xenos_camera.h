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

std::optional<XenosCameraCandidate>
DecodeXenosCameraConstants(std::span<const uint32_t> constants);

} // namespace bfbc2

#endif // BFBC2_XENOS_CAMERA_H_
