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

} // namespace

int main() { return Run() ? 0 : 1; }
