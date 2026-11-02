// bfbc2_recomp - ReXGlue Recompiled Project

#include "bfbc2_xenos_camera.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace bfbc2 {
namespace {

using Matrix4 = std::array<float, 16>;

constexpr uint32_t kViewProjectionConstant = 188;
constexpr uint32_t kCameraToWorldConstant = 192;

Matrix4 LoadMatrix(std::span<const uint32_t> constants,
                   uint32_t first_constant) {
  Matrix4 result{};
  for (size_t component = 0; component < result.size(); ++component) {
    result[component] =
        std::bit_cast<float>(constants[first_constant * 4 + component]);
  }
  return result;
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

Matrix4 Transpose(const Matrix4 &value) {
  Matrix4 result{};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      result[row * 4 + column] = value[column * 4 + row];
    }
  }
  return result;
}

float Length3(const Matrix4 &value, size_t row) {
  const size_t offset = row * 4;
  return std::sqrt(value[offset] * value[offset] +
                   value[offset + 1] * value[offset + 1] +
                   value[offset + 2] * value[offset + 2]);
}

float Dot3(const Matrix4 &value, size_t left_row, size_t right_row) {
  const size_t left = left_row * 4;
  const size_t right = right_row * 4;
  return value[left] * value[right] +
         value[left + 1] * value[right + 1] +
         value[left + 2] * value[right + 2];
}

bool IsFiniteMatrix(const Matrix4 &value) {
  return std::all_of(value.begin(), value.end(), [](float component) {
    return std::isfinite(component) && std::abs(component) < 1.0e8f;
  });
}

bool IsOrthonormalAffine(const Matrix4 &value) {
  constexpr float kLengthTolerance = 0.2f;
  constexpr float kDotTolerance = 0.2f;
  for (size_t row = 0; row < 3; ++row) {
    if (std::abs(Length3(value, row) - 1.0f) > kLengthTolerance) {
      return false;
    }
  }
  return std::abs(Dot3(value, 0, 1)) < kDotTolerance &&
         std::abs(Dot3(value, 0, 2)) < kDotTolerance &&
         std::abs(Dot3(value, 1, 2)) < kDotTolerance &&
         std::abs(value[3]) < 0.01f && std::abs(value[7]) < 0.01f &&
         std::abs(value[11]) < 0.01f &&
         std::abs(value[15] - 1.0f) < 0.01f;
}

bool HasFullRank(Matrix4 value) {
  float scale = 0.0f;
  for (float component : value) {
    scale = std::max(scale, std::abs(component));
  }
  if (scale < 1.0e-6f) {
    return false;
  }
  const float minimum_pivot = scale * 1.0e-6f;
  for (size_t column = 0; column < 4; ++column) {
    size_t pivot_row = column;
    for (size_t row = column + 1; row < 4; ++row) {
      if (std::abs(value[row * 4 + column]) >
          std::abs(value[pivot_row * 4 + column])) {
        pivot_row = row;
      }
    }
    if (std::abs(value[pivot_row * 4 + column]) < minimum_pivot) {
      return false;
    }
    for (size_t entry = 0; entry < 4; ++entry) {
      std::swap(value[column * 4 + entry],
                value[pivot_row * 4 + entry]);
    }
    const float pivot = value[column * 4 + column];
    for (size_t row = column + 1; row < 4; ++row) {
      const float factor = value[row * 4 + column] / pivot;
      for (size_t entry = column; entry < 4; ++entry) {
        value[row * 4 + entry] -=
            factor * value[column * 4 + entry];
      }
    }
  }
  return true;
}

Matrix4 InvertOrthonormalAffine(const Matrix4 &value) {
  Matrix4 result{};
  result[0] = value[0];
  result[1] = value[4];
  result[2] = value[8];
  result[4] = value[1];
  result[5] = value[5];
  result[6] = value[9];
  result[8] = value[2];
  result[9] = value[6];
  result[10] = value[10];
  result[15] = 1.0f;
  for (size_t column = 0; column < 3; ++column) {
    result[12 + column] =
        -(value[12] * result[column] +
          value[13] * result[4 + column] +
          value[14] * result[8 + column]);
  }
  return result;
}

} // namespace

std::optional<XenosCameraCandidate>
DecodeXenosCameraConstants(std::span<const uint32_t> constants) {
  if (constants.size() < (kCameraToWorldConstant + 4) * 4) {
    return std::nullopt;
  }

  Matrix4 view_projection =
      LoadMatrix(constants, kViewProjectionConstant);
  Matrix4 camera_to_world =
      LoadMatrix(constants, kCameraToWorldConstant);
  if (!IsFiniteMatrix(view_projection) ||
      !IsFiniteMatrix(camera_to_world)) {
    return std::nullopt;
  }

  if (!IsOrthonormalAffine(camera_to_world)) {
    camera_to_world = Transpose(camera_to_world);
    view_projection = Transpose(view_projection);
  }
  if (!IsOrthonormalAffine(camera_to_world) ||
      !HasFullRank(view_projection)) {
    return std::nullopt;
  }

  XenosCameraCandidate result;
  result.camera_to_world = camera_to_world;
  result.camera.view = InvertOrthonormalAffine(camera_to_world);
  result.camera.view_projection = view_projection;
  result.camera.projection =
      Multiply(camera_to_world, view_projection);
  if (!IsFiniteMatrix(result.camera.projection) ||
      !HasFullRank(result.camera.projection)) {
    return std::nullopt;
  }
  return result;
}

} // namespace bfbc2
