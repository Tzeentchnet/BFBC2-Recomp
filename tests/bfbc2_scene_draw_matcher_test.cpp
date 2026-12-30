#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include <rex/graphics/scene_draw_matcher.h>

#include "bfbc2_scene_frame.h"

namespace {

using bfbc2::SceneCameraView;
using rex::graphics::SceneCameraChange;
using rex::graphics::SceneDrawMatcher;

constexpr uint32_t kNone = SceneDrawMatcher::kNone;
constexpr uint32_t kAllConstants = 0xFFFFFFFF;

bool Check(bool condition, const char* expression, int line) {
  if (!condition) {
    std::fprintf(stderr, "line %d: %s\n", line, expression);
  }
  return condition;
}

#define CHECK(expression)                                  \
  do {                                                     \
    if (!Check(bool(expression), #expression, __LINE__)) { \
      return false;                                        \
    }                                                      \
  } while (false)

using Vector = std::array<float, 3>;
using Constants = std::array<float, SceneDrawMatcher::kConstantCount * 4>;

float Dot(const Vector& a, const Vector& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

SceneCameraView Camera(const Vector& eye, float yaw) {
  SceneCameraView view;
  view.eye = eye;
  view.right = {std::cos(yaw), 0.0f, -std::sin(yaw)};
  view.up = {0.0f, 1.0f, 0.0f};
  view.forward = {-std::sin(yaw), 0.0f, -std::cos(yaw)};
  view.scale_x = 1.3547f;
  view.scale_y = 2.4083f;
  view.depth_offset = -2.22e-5f;
  view.depth_scale = 0.1f;
  return view;
}

// The constants of a draw of an object that is only moved to a position: its
// rows to the clip space, and to the world if they are wanted.
Constants Object(const SceneCameraView& camera, const Vector& position, size_t clip_row,
                 float leftover) {
  Constants constants;
  constants.fill(leftover);
  const Vector offset = {position[0] - camera.eye[0], position[1] - camera.eye[1],
                         position[2] - camera.eye[2]};
  const auto store = [&](size_t row, const Vector& axis, float scale, float w) {
    for (size_t i = 0; i < 3; ++i) {
      constants[row * 4 + i] = axis[i] * scale;
    }
    constants[row * 4 + 3] = w;
  };
  store(clip_row, camera.right, camera.scale_x, Dot(camera.right, offset) * camera.scale_x);
  store(clip_row + 1, camera.up, camera.scale_y, Dot(camera.up, offset) * camera.scale_y);
  store(clip_row + 2, camera.forward, 1.001f, Dot(camera.forward, offset) * 1.001f - 0.1f);
  store(clip_row + 3, camera.forward, 1.0f, Dot(camera.forward, offset));
  const size_t world_row = clip_row ? 0 : 4;
  store(world_row, {1.0f, 0.0f, 0.0f}, 1.0f, position[0]);
  store(world_row + 1, {0.0f, 1.0f, 0.0f}, 1.0f, position[1]);
  store(world_row + 2, {0.0f, 0.0f, 1.0f}, 1.0f, position[2]);
  if (!clip_row) {
    return constants;
  }
  store(3, {}, 0.0f, 1.0f);
  return constants;
}

bool TestCameraChangeFindsPreviousPosition() {
  const SceneCameraView previous = Camera({10.0f, 2.0f, 30.0f}, 0.3f);
  const SceneCameraView current = Camera({10.4f, 2.1f, 29.0f}, 0.35f);
  const SceneCameraChange change = bfbc2::GetCameraChange(previous, current);
  const Vector point = {-4.0f, 5.0f, -20.0f};
  const auto project = [&](const SceneCameraView& view) {
    const Vector offset = {point[0] - view.eye[0], point[1] - view.eye[1], point[2] - view.eye[2]};
    return Vector{Dot(view.right, offset) * view.scale_x, Dot(view.up, offset) * view.scale_y,
                  Dot(view.forward, offset)};
  };
  const Vector now = project(current);
  const Vector before = project(previous);
  for (size_t i = 0; i < 3; ++i) {
    const float found =
        change[i][0] * now[0] + change[i][1] * now[1] + change[i][2] * now[2] + change[i][3];
    CHECK(std::abs(found - before[i]) < 1.0e-3f);
  }
  return true;
}

bool TestNewAndRemovedDraws() {
  SceneDrawMatcher matcher;
  Constants constants{};
  matcher.Add(1, kAllConstants, false, constants);
  matcher.Add(2, kAllConstants, false, constants);
  CHECK((matcher.Match(nullptr) == std::vector<uint32_t>{kNone, kNone}));
  matcher.EndFrame();
  matcher.Add(3, kAllConstants, false, constants);
  matcher.Add(2, kAllConstants, false, constants);
  matcher.Add(2, kAllConstants, false, constants);
  CHECK((matcher.Match(nullptr) == std::vector<uint32_t>{kNone, 1, kNone}));
  matcher.Reset();
  matcher.Add(3, kAllConstants, false, constants);
  CHECK((matcher.Match(nullptr) == std::vector<uint32_t>{kNone}));
  return true;
}

// Posts 0.5 m apart, with the camera moving along them by 0.5 m, so that each
// one is on the screen where its neighbor was.
bool TestRowOfEqualObjects() {
  for (const size_t clip_row : {size_t(0), size_t(4)}) {
    // Whether the shader has nothing but the rows to the clip space.
    for (const uint32_t used : {kAllConstants, uint32_t(0xF) << clip_row}) {
      const SceneCameraView previous = Camera({0.0f, 2.0f, 0.0f}, 0.0f);
      const SceneCameraView current = Camera({0.5f, 2.0f, 0.0f}, 0.0f);
      const auto post = [](int i) { return Vector{float(i) * 0.5f, 0.0f, -8.0f}; };
      SceneDrawMatcher matcher;
      for (int i = 0; i < 6; ++i) {
        matcher.Add(7, used, false, Object(previous, post(i), clip_row, 0.0f));
      }
      matcher.EndFrame();
      // Drawn in another order.
      for (int i = 5; i >= 0; --i) {
        matcher.Add(7, used, false, Object(current, post(i), clip_row, 0.0f));
      }
      const SceneCameraChange change = bfbc2::GetCameraChange(previous, current);
      CHECK((matcher.Match(&change) == std::vector<uint32_t>{5, 4, 3, 2, 1, 0}));
    }
  }
  return true;
}

bool TestMovingObjects() {
  const SceneCameraView previous = Camera({0.0f, 2.0f, 0.0f}, 0.0f);
  const SceneCameraView current = Camera({0.2f, 2.0f, -0.3f}, 0.1f);
  SceneDrawMatcher matcher;
  matcher.Add(7, kAllConstants, false, Object(previous, {0.0f, 0.0f, -10.0f}, 0, 0.0f));
  matcher.Add(7, kAllConstants, false, Object(previous, {3.0f, 0.0f, -10.0f}, 0, 0.0f));
  matcher.EndFrame();
  matcher.Add(7, kAllConstants, false, Object(current, {3.4f, 0.0f, -10.5f}, 0, 0.0f));
  matcher.Add(7, kAllConstants, false, Object(current, {0.5f, 0.0f, -10.0f}, 0, 0.0f));
  const SceneCameraChange change = bfbc2::GetCameraChange(previous, current);
  CHECK((matcher.Match(&change) == std::vector<uint32_t>{1, 0}));
  return true;
}

// A shader that indexes its constants counts as reading all of them, also those
// that other draws have left behind.
bool TestLeftoversOfOtherDraws() {
  const SceneCameraView previous = Camera({0.0f, 2.0f, 0.0f}, 0.0f);
  const SceneCameraView current = Camera({0.1f, 2.0f, 0.0f}, 0.0f);
  const Vector first = {0.0f, 0.0f, -10.0f};
  const Vector second = {2.0f, 0.0f, -10.0f};
  for (const size_t clip_row : {size_t(0), size_t(4)}) {
    SceneDrawMatcher matcher;
    matcher.Add(7, kAllConstants, true, Object(previous, first, clip_row, 50.0f));
    matcher.Add(7, kAllConstants, true, Object(previous, second, clip_row, -30.0f));
    matcher.EndFrame();
    matcher.Add(7, kAllConstants, true, Object(current, second, clip_row, 50.0f));
    matcher.Add(7, kAllConstants, true, Object(current, first, clip_row, NAN));
    const SceneCameraChange change = bfbc2::GetCameraChange(previous, current);
    CHECK((matcher.Match(&change) == std::vector<uint32_t>{1, 0}));
  }
  return true;
}

}  // namespace

int main() {
  const bool passed = TestCameraChangeFindsPreviousPosition() && TestNewAndRemovedDraws() &&
                      TestRowOfEqualObjects() && TestMovingObjects() && TestLeftoversOfOtherDraws();
  if (!passed) {
    return 1;
  }
  std::puts("scene draw matcher tests passed");
  return 0;
}
