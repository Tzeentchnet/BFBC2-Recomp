// bfbc2_recomp - ReXGlue Recompiled Project

#include "bfbc2_scene_frame.h"

#include <bit>
#include <cmath>

namespace bfbc2 {
namespace {

using rex::graphics::SceneColorCopy;
using rex::graphics::SceneDrawRole;

// RB_SURFACE_INFO: the pitch in pixels and the sample count (0 is 1x).
constexpr uint32_t kPitchMask = 0x3FFF;
constexpr uint32_t kSamplesShift = 16;
constexpr uint32_t kSamplesMask = 0x3;

// RB_COLOR_INFO and RB_DEPTH_INFO of the game's targets.
constexpr uint32_t kSceneColorInfo = 0x000C0000;
constexpr uint32_t kSceneDepthInfo = 0x000102D0;
constexpr uint32_t kHalfSceneColorInfo = 0x000505A0;
constexpr uint32_t kHalfSceneDepthInfo = 0x00010710;
constexpr uint32_t kOutputColorInfo = 0x00000000;
constexpr uint32_t kOutputDepthInfo = 0x000002D0;
constexpr uint32_t kScenePitch = 1280;
constexpr uint32_t kSceneHeight = 720;

// RB_MODECONTROL.
constexpr uint32_t kEdramModeMask = 0x7;
constexpr uint32_t kEdramModeColorDepth = 4;
constexpr uint32_t kEdramModeDepthOnly = 5;

// RB_COPY_CONTROL: 0-3 is a color target, 4 is depth.
constexpr uint32_t kCopySourceMask = 0x7;
constexpr uint32_t kCopySourceDepth = 4;

constexpr uint32_t kDepthControlStencilEnable = 0x1;
constexpr uint32_t kDepthControlDepthWrite = 0x4;

// The first word of a texture fetch constant has the type in the lowest bits;
// the second has the address in 4 KB pages from bit 12.
constexpr uint32_t kFetchConstantCount = 32;
constexpr uint32_t kFetchTypeTexture = 2;

constexpr uint32_t kAddressMask = 0x1FFFF000;

uint32_t FetchAddress(const uint32_t* fetch) { return fetch[1] & kAddressMask; }

// The game's textures of the scene are bound at the size of the screen.
bool IsSceneSized(const uint32_t* fetch) {
  return (fetch[2] & 0x1FFF) + 1 == kScenePitch && ((fetch[2] >> 13) & 0x1FFF) + 1 == kSceneHeight;
}

bool ReadsTexture(const uint32_t* fetches, uint32_t address, uint32_t& index_out) {
  if (!fetches || !address) {
    return false;
  }
  for (uint32_t i = 0; i < kFetchConstantCount; ++i) {
    const uint32_t* fetch = fetches + i * 6;
    if ((fetch[0] & 0x3) == kFetchTypeTexture && FetchAddress(fetch) == address &&
        IsSceneSized(fetch)) {
      index_out = i;
      return true;
    }
  }
  return false;
}

using Vector = std::array<float, 3>;

float Dot(const Vector& a, const Vector& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

std::optional<SceneCameraView> DecodeRows(std::span<const uint32_t> rows,
                                          std::span<const uint32_t> eye_words,
                                          float viewport_z_scale, float viewport_z_offset) {
  std::array<Vector, 4> axes;
  std::array<float, 4> offsets;
  for (size_t i = 0; i < 4; ++i) {
    for (size_t j = 0; j < 3; ++j) {
      axes[i][j] = std::bit_cast<float>(rows[i * 4 + j]);
    }
    offsets[i] = std::bit_cast<float>(rows[i * 4 + 3]);
  }
  SceneCameraView view;
  for (size_t i = 0; i < 3; ++i) {
    view.eye[i] = std::bit_cast<float>(eye_words[i]);
    if (!std::isfinite(view.eye[i])) {
      return std::nullopt;
    }
  }

  // The rows of a rigid view and a symmetric projection.
  view.scale_x = std::sqrt(Dot(axes[0], axes[0]));
  view.scale_y = std::sqrt(Dot(axes[1], axes[1]));
  if (!(std::abs(Dot(axes[3], axes[3]) - 1.0f) < 1.0e-3f) || !(view.scale_x > 0.1f) ||
      !(view.scale_y > 0.1f) || !(view.scale_x < 100.0f) || !(view.scale_y < 100.0f)) {
    return std::nullopt;
  }
  for (size_t i = 0; i < 3; ++i) {
    view.right[i] = axes[0][i] / view.scale_x;
    view.up[i] = axes[1][i] / view.scale_y;
    view.forward[i] = axes[3][i];
  }
  if (!(std::abs(Dot(view.right, view.up)) < 1.0e-3f) ||
      !(std::abs(Dot(view.right, view.forward)) < 1.0e-3f) ||
      !(std::abs(Dot(view.up, view.forward)) < 1.0e-3f)) {
    return std::nullopt;
  }
  // The eye is where x, y and w are 0. An object's own transform before the
  // camera would place it elsewhere.
  const float tolerance =
      1.0e-3f + 1.0e-5f * (std::abs(view.eye[0]) + std::abs(view.eye[1]) + std::abs(view.eye[2]));
  for (size_t i : {size_t(0), size_t(1), size_t(3)}) {
    if (!(std::abs(Dot(axes[i], view.eye) + offsets[i]) < tolerance * 4.0f)) {
      return std::nullopt;
    }
  }

  // z = a * w + b, and the viewport maps z / w to depth.
  const float a = Dot(axes[2], view.forward);
  const float b = offsets[2] - a * offsets[3];
  view.depth_offset = viewport_z_scale * a + viewport_z_offset;
  view.depth_scale = viewport_z_scale * b;
  if (!(view.depth_scale > 1.0e-4f) || !(view.depth_offset < 0.0f) ||
      !(view.far_plane() > 10.0f) || !std::isfinite(view.far_plane())) {
    return std::nullopt;
  }
  return view;
}

}  // namespace

std::optional<SceneCameraView> DecodeSceneCamera(std::span<const uint32_t> constants,
                                                 std::span<const uint32_t, 6> viewport) {
  if (constants.size() < 10 * 4) {
    return std::nullopt;
  }
  const float z_scale = std::bit_cast<float>(viewport[4]);
  const float z_offset = std::bit_cast<float>(viewport[5]);
  if (auto view =
          DecodeRows(constants.subspan(0, 16), constants.subspan(16, 4), z_scale, z_offset)) {
    return view;
  }
  return DecodeRows(constants.subspan(16, 16), constants.subspan(36, 4), z_scale, z_offset);
}

UpscaleSize GetUpscaleSize(const UpscaleSize& render, const UpscaleSize& window) {
  if (window.width <= render.width || window.height <= render.height) {
    return render;
  }
  if (window.width >= render.width * 3 && window.height >= render.height * 3) {
    return {render.width * 3, render.height * 3};
  }
  const auto scale = [](uint32_t value, uint32_t to, uint32_t from) {
    return uint32_t((uint64_t(value) * to + from / 2) / from);
  };
  if (uint64_t(window.width) * render.height > uint64_t(window.height) * render.width) {
    return {scale(window.height, render.width, render.height), window.height};
  }
  return {window.width, scale(window.width, render.height, render.width)};
}

rex::graphics::SceneCameraChange GetCameraChange(const SceneCameraView& previous,
                                                 const SceneCameraView& current) {
  // The current x, y and w are along these axes from the current eye.
  Vector right, up, eye_delta;
  for (size_t i = 0; i < 3; ++i) {
    right[i] = current.right[i] / current.scale_x;
    up[i] = current.up[i] / current.scale_y;
    eye_delta[i] = current.eye[i] - previous.eye[i];
  }
  const auto row = [&](const Vector& axis, float scale) {
    return std::array<float, 4>{scale * Dot(axis, right), scale * Dot(axis, up),
                                scale * Dot(axis, current.forward), scale * Dot(axis, eye_delta)};
  };
  return {row(previous.right, previous.scale_x), row(previous.up, previous.scale_y),
          row(previous.forward, 1.0f)};
}

bool IsCameraCut(const SceneCameraView& previous, const SceneCameraView& current) {
  Vector moved;
  for (size_t i = 0; i < 3; ++i) {
    moved[i] = current.eye[i] - previous.eye[i];
  }
  // 5 m is 540 km/h at 30 frames per second.
  return Dot(moved, moved) > 5.0f * 5.0f || Dot(previous.forward, current.forward) < 0.5f ||
         std::abs(current.scale_y / previous.scale_y - 1.0f) > 0.5f;
}

SceneDrawRole SceneFrameTracker::OnDraw(const rex::graphics::GuestDrawObservation& draw) {
  const uint32_t pitch = draw.rb_surface_info & kPitchMask;
  const uint32_t samples = (draw.rb_surface_info >> kSamplesShift) & kSamplesMask;
  const uint32_t color_info = draw.rb_color_info[0];
  const uint32_t edram_mode = draw.rb_modecontrol & kEdramModeMask;

  const bool full_scene = pitch == kScenePitch && color_info == kSceneColorInfo &&
                          draw.rb_depth_info == kSceneDepthInfo;
  const bool half_scene = pitch == kScenePitch / 2 && color_info == kHalfSceneColorInfo &&
                          draw.rb_depth_info == kHalfSceneDepthInfo;
  if (samples == 0 && (full_scene || half_scene)) {
    const float z_scale = std::bit_cast<float>(draw.viewport[4]);
    const float z_offset = std::bit_cast<float>(draw.viewport[5]);
    if (!depth_fetch_ && depth_address_) {
      uint32_t index;
      if (ReadsTexture(draw.fetch_constants, depth_address_, index)) {
        auto& fetch = depth_fetch_.emplace();
        std::copy_n(draw.fetch_constants + index * 6, fetch.size(), fetch.begin());
      }
    }
    // Full-screen passes don't use the scene's inverted depth.
    if (!(z_scale < 0.0f)) {
      return SceneDrawRole::kNone;
    }
    // The first-person weapon has a camera of its own, but only in the nearest
    // depth range, whose offset is 1.
    if (!camera_ && full_scene && z_offset < 0.5f && draw.shader_float_constants) {
      camera_ = DecodeSceneCamera(
          std::span(draw.shader_float_constants, size_t(draw.shader_float_constant_count) * 4),
          draw.viewport);
    }
    color_copy_ = SceneColorCopy::kNone;
    if (full_scene) {
      const bool writes_depth = (draw.rb_depthcontrol & kDepthControlDepthWrite) != 0;
      if (z_scale == -1.0f && z_offset == 1.0f) {
        stage_ = Stage::kFog;
      } else if (stage_ == Stage::kFog && !writes_depth) {
        stage_ = Stage::kEffects;
        color_copy_ = SceneColorCopy::kBeforeEffects;
      } else if (stage_ == Stage::kFog) {
        stage_ = Stage::kWeapon;
      } else if (stage_ == Stage::kEffects && writes_depth) {
        stage_ = Stage::kWeapon;
        color_copy_ = SceneColorCopy::kAfterEffects;
      }
    }
    return SceneDrawRole::kScene;
  }

  if (draw.rb_depth_info != kOutputDepthInfo || color_info != kOutputColorInfo) {
    return SceneDrawRole::kNone;
  }
  if (composite_seen_ && edram_mode == kEdramModeDepthOnly) {
    // Cleared as a multisampled target of the same size in memory.
    return SceneDrawRole::kOverlayClear;
  }
  if (pitch != kScenePitch || samples != 0 || edram_mode != kEdramModeColorDepth) {
    return SceneDrawRole::kNone;
  }
  const bool writes_color = (draw.rb_color_mask & 0xF) != 0;
  if (!composite_seen_) {
    if (writes_color && ReadsTexture(draw.fetch_constants, color_address_, color_fetch_index_)) {
      composite_seen_ = true;
      return SceneDrawRole::kComposite;
    }
    return SceneDrawRole::kNone;
  }
  return writes_color || (draw.rb_depthcontrol & kDepthControlStencilEnable)
             ? SceneDrawRole::kOverlay
             : SceneDrawRole::kNone;
}

bool SceneFrameTracker::OnResolve(const rex::graphics::GuestResolveObservation& resolve) {
  if ((resolve.rb_surface_info & kPitchMask) != kScenePitch) {
    return false;
  }
  const bool is_depth = (resolve.rb_copy_control & kCopySourceMask) == kCopySourceDepth;
  const uint32_t address = resolve.rb_copy_dest_base & kAddressMask;
  if (is_depth) {
    if (resolve.rb_depth_info == kSceneDepthInfo) {
      if (address != depth_address_) {
        depth_fetch_.reset();
      }
      depth_address_ = address;
    }
    return false;
  }
  if ((resolve.rb_copy_control & kCopySourceMask) != 0) {
    return false;
  }
  if (resolve.rb_color_info0 == kSceneColorInfo) {
    color_address_ = address;
    return false;
  }
  return composite_seen_ && resolve.rb_color_info0 == kOutputColorInfo;
}

void SceneFrameTracker::EndFrame() { *this = SceneFrameTracker(); }

}  // namespace bfbc2
