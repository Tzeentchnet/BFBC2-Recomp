#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <span>

#include "bfbc2_xenos_camera.h"

namespace {

bool Check(bool condition, const char *expression, int line) {
  if (!condition) {
    std::fprintf(stderr, "line %d: %s\n", line, expression);
  }
  return condition;
}

#define CHECK(expression)                                                      \
  do {                                                                         \
    if (!Check(bool(expression), #expression, __LINE__)) {                     \
      return false;                                                            \
    }                                                                          \
  } while (false)

using Matrix4 = std::array<float, 16>;

void StoreMatrix(std::array<uint32_t, 2048> &constants,
                 uint32_t first_constant, const Matrix4 &matrix) {
  for (size_t component = 0; component < matrix.size(); ++component) {
    constants[first_constant * 4 + component] =
        std::bit_cast<uint32_t>(matrix[component]);
  }
}

Matrix4 Transpose(const Matrix4 &matrix) {
  Matrix4 result{};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      result[row * 4 + column] = matrix[column * 4 + row];
    }
  }
  return result;
}

bool NearlyEqual(float left, float right) {
  return std::abs(left - right) < 0.0001f;
}

bool Run() {
  constexpr Matrix4 kCameraToWorld = {
      1.0f, 0.0f, 0.0f, 0.0f,
      0.0f, 1.0f, 0.0f, 0.0f,
      0.0f, 0.0f, 1.0f, 0.0f,
      10.0f, 20.0f, 30.0f, 1.0f,
  };
  constexpr Matrix4 kProjection = {
      1.2f, 0.0f, 0.0f, 0.0f,
      0.0f, 2.1f, 0.0f, 0.0f,
      0.0f, 0.0f, 1.01f, 1.0f,
      0.0f, 0.0f, -0.1f, 0.0f,
  };
  Matrix4 view_projection = kProjection;
  view_projection[12] = -12.0f;
  view_projection[13] = -42.0f;
  view_projection[14] = -30.4f;
  view_projection[15] = -30.0f;

  std::array<uint32_t, 2048> constants{};
  CHECK(!bfbc2::DecodeXenosCameraConstants(
      std::span<const uint32_t>(constants).first(16)));
  StoreMatrix(constants, 188, view_projection);
  StoreMatrix(constants, 192, kCameraToWorld);
  auto candidate = bfbc2::DecodeXenosCameraConstants(constants);
  CHECK(candidate.has_value());
  CHECK(NearlyEqual(candidate->camera_to_world[12], 10.0f));
  CHECK(NearlyEqual(candidate->camera.view[12], -10.0f));
  CHECK(NearlyEqual(candidate->camera.projection[0], kProjection[0]));
  CHECK(NearlyEqual(candidate->camera.projection[5], kProjection[5]));

  constants.fill(0);
  StoreMatrix(constants, 188, Transpose(view_projection));
  StoreMatrix(constants, 192, Transpose(kCameraToWorld));
  candidate = bfbc2::DecodeXenosCameraConstants(constants);
  CHECK(candidate.has_value());
  CHECK(NearlyEqual(candidate->camera_to_world[13], 20.0f));
  CHECK(NearlyEqual(candidate->camera.view_projection[12],
                    view_projection[12]));

  constants.fill(0);
  StoreMatrix(constants, 192, kCameraToWorld);
  CHECK(!bfbc2::DecodeXenosCameraConstants(constants));
  return true;
}

Matrix4 Multiply(const Matrix4 &left, const Matrix4 &right) {
  Matrix4 result{};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      for (size_t inner = 0; inner < 4; ++inner) {
        result[row * 4 + column] +=
            left[row * 4 + inner] * right[inner * 4 + column];
      }
    }
  }
  return result;
}

std::array<float, 4> Apply(const Matrix4 &columns,
                           const std::array<float, 4> &point) {
  std::array<float, 4> result{};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t inner = 0; inner < 4; ++inner) {
      result[row] += columns[row * 4 + inner] * point[inner];
    }
  }
  return result;
}

struct ObjectLayout {
  Matrix4 world;
  Matrix4 view;
  Matrix4 projection;
  std::array<float, 3> eye;
};

// Matrices are rows applied to column vectors, as in the guest constants.
ObjectLayout MakeObjectLayout() {
  ObjectLayout layout;
  layout.eye = {243.37f, 175.27f, -148.45f};
  // Yaw of 36 degrees about +Y, then translate the eye to the origin.
  const float c = 0.809017f;
  const float s = 0.587785f;
  layout.view = {
      c, 0.0f, -s, 0.0f,
      0.0f, 1.0f, 0.0f, 0.0f,
      s, 0.0f, c, 0.0f,
      0.0f, 0.0f, 0.0f, 1.0f,
  };
  for (size_t row = 0; row < 3; ++row) {
    layout.view[row * 4 + 3] =
        -(layout.view[row * 4] * layout.eye[0] +
          layout.view[row * 4 + 1] * layout.eye[1] +
          layout.view[row * 4 + 2] * layout.eye[2]);
  }
  // A guest depth range that differs from the native one.
  layout.projection = {
      1.3547f, 0.0f, 0.0f, 0.0f,
      0.0f, 2.4083f, 0.0f, 0.0f,
      0.0f, 0.0f, -1.53959f, -11.51609f,
      0.0f, 0.0f, -1.0f, 0.0f,
  };
  // Non-uniformly scaled, rotated, and translated object.
  layout.world = {
      0.0f, -2.0f, 0.0f, 250.0f,
      1.5f, 0.0f, 0.0f, 170.0f,
      0.0f, 0.0f, 0.5f, -160.0f,
      0.0f, 0.0f, 0.0f, 1.0f,
  };
  return layout;
}

void StoreObjectLayout(std::array<uint32_t, 2048> &constants,
                       const ObjectLayout &layout) {
  constants.fill(0);
  StoreMatrix(constants, 0, layout.world);
  StoreMatrix(constants, 4,
              Multiply(Multiply(layout.projection, layout.view),
                       layout.world));
  StoreMatrix(constants, 8, layout.view);
  for (size_t component = 0; component < 3; ++component) {
    constants[12 * 4 + component] =
        std::bit_cast<uint32_t>(layout.eye[component]);
  }
}

bool RunObjectLayout() {
  const ObjectLayout layout = MakeObjectLayout();
  std::array<uint32_t, 2048> constants{};
  CHECK(!bfbc2::DecodeXenosObjectCameraConstants(constants));
  CHECK(!bfbc2::DecodeXenosObjectCameraConstants(
      std::span<const uint32_t>(constants).first(48)));

  StoreObjectLayout(constants, layout);
  auto candidate = bfbc2::DecodeXenosObjectCameraConstants(constants);
  CHECK(candidate.has_value());
  CHECK(NearlyEqual(candidate->camera_to_world[12], layout.eye[0]));
  CHECK(NearlyEqual(candidate->camera_to_world[13], layout.eye[1]));
  CHECK(NearlyEqual(candidate->camera_to_world[14], layout.eye[2]));
  CHECK(candidate->camera.view == Transpose(layout.view));
  CHECK(NearlyEqual(candidate->camera.projection[0], 1.3547f));
  CHECK(NearlyEqual(candidate->camera.projection[5], 2.4083f));
  CHECK(candidate->camera.projection[10] == -1.0f);
  CHECK(candidate->camera.projection[11] == -1.0f);
  CHECK(candidate->camera.projection[14] == -bfbc2::kNativeCameraNear);

  // The native view-projection keeps the guest's screen position for a world
  // point; only depth differs.
  const std::array<float, 4> world_point = {260.0f, 180.0f, -170.0f, 1.0f};
  const auto guest_clip =
      Apply(Multiply(layout.projection, layout.view), world_point);
  const auto native_clip =
      Apply(Transpose(candidate->camera.view_projection), world_point);
  CHECK(guest_clip[3] > 0.0f);
  CHECK(std::abs(guest_clip[0] / guest_clip[3] -
                 native_clip[0] / native_clip[3]) < 1.0e-4f);
  CHECK(std::abs(guest_clip[1] / guest_clip[3] -
                 native_clip[1] / native_clip[3]) < 1.0e-4f);
  CHECK(std::abs(guest_clip[3] - native_clip[3]) < 1.0e-3f);
  const float native_depth = native_clip[2] / native_clip[3];
  CHECK(native_depth > 0.0f && native_depth < 1.0f);

  ObjectLayout projective_world = layout;
  projective_world.world[14] = 0.25f;
  StoreObjectLayout(constants, projective_world);
  CHECK(!bfbc2::DecodeXenosObjectCameraConstants(constants));

  StoreObjectLayout(constants, layout);
  constants[12 * 4] = std::bit_cast<uint32_t>(layout.eye[0] + 5.0f);
  CHECK(!bfbc2::DecodeXenosObjectCameraConstants(constants));

  ObjectLayout scaled_view = layout;
  scaled_view.view[0] *= 2.0f;
  StoreObjectLayout(constants, scaled_view);
  CHECK(!bfbc2::DecodeXenosObjectCameraConstants(constants));

  ObjectLayout off_axis = layout;
  off_axis.projection[2] = 0.1f;
  StoreObjectLayout(constants, off_axis);
  CHECK(!bfbc2::DecodeXenosObjectCameraConstants(constants));

  ObjectLayout left_handed = layout;
  left_handed.projection[14] = 1.0f;
  StoreObjectLayout(constants, left_handed);
  CHECK(!bfbc2::DecodeXenosObjectCameraConstants(constants));
  return true;
}

} // namespace

int main() { return Run() && RunObjectLayout() ? 0 : 1; }
