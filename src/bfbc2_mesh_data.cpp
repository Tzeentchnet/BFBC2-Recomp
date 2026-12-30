// bfbc2_recomp - ReXGlue Recompiled Project

#include "bfbc2_mesh_data.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <string_view>
#include <utility>

namespace bfbc2 {
namespace {

uint16_t LoadU16BigEndian(std::span<const uint8_t> input, size_t offset) {
  return static_cast<uint16_t>(
      (static_cast<uint16_t>(input[offset]) << 8) |
      static_cast<uint16_t>(input[offset + 1]));
}

uint32_t LoadU32BigEndian(std::span<const uint8_t> input, size_t offset) {
  return (static_cast<uint32_t>(input[offset]) << 24) |
         (static_cast<uint32_t>(input[offset + 1]) << 16) |
         (static_cast<uint32_t>(input[offset + 2]) << 8) |
         static_cast<uint32_t>(input[offset + 3]);
}

bool AddProduct(uint64_t base, uint64_t count, uint64_t stride,
                uint64_t &result) {
  if (count != 0 &&
      stride > (std::numeric_limits<uint64_t>::max() - base) / count) {
    return false;
  }
  result = base + count * stride;
  return true;
}

float DecodeHalf(uint16_t value) {
  const uint32_t sign = static_cast<uint32_t>(value & 0x8000) << 16;
  uint32_t exponent = (value >> 10) & 0x1F;
  uint32_t mantissa = value & 0x03FF;
  uint32_t bits = 0;
  if (exponent == 0) {
    if (mantissa == 0) {
      bits = sign;
    } else {
      uint32_t shift = 0;
      while ((mantissa & 0x0400) == 0) {
        mantissa <<= 1;
        ++shift;
      }
      mantissa &= 0x03FF;
      bits = sign | ((113 - shift) << 23) | (mantissa << 13);
    }
  } else if (exponent == 0x1F) {
    bits = sign | 0x7F800000 | (mantissa << 13);
  } else {
    bits = sign | ((exponent + 112) << 23) | (mantissa << 13);
  }
  return std::bit_cast<float>(bits);
}

} // namespace

bool ParseXenonMeshData(std::span<const uint8_t> input,
                        MeshDataDocument &document, std::string &error,
                        const MeshDataLimits &limits,
                        MeshDataParseStatus *status) {
  document = {};
  error.clear();
  if (status) {
    *status = MeshDataParseStatus::kMalformed;
  }
  if (input.size() < 7) {
    error = "MeshData header is truncated";
    return false;
  }

  const auto unsupported = [&](std::string message) {
    if (status) {
      *status = MeshDataParseStatus::kUnsupported;
    }
    error = std::move(message);
    return false;
  };

  document.mesh_type = LoadU32BigEndian(input, 0);
  if (input[4] > 1 || input[5] != 0) {
    return unsupported("MeshData index flag is not an observed value");
  }
  document.wide_indices = input[4] == 1;
  const size_t subset_count = input[6];
  if (subset_count > limits.maximum_subsets) {
    error = "MeshData subset count exceeds the configured limit";
    return false;
  }

  document.subsets.reserve(subset_count);
  size_t cursor = 7;
  uint64_t used_vertex_size = 0;
  uint64_t used_index_size = 0;
  uint64_t total_vertices = 0;
  uint64_t total_indices = 0;
  for (size_t subset_index = 0; subset_index < subset_count;
       ++subset_index) {
    const size_t name_start = cursor;
    const size_t name_limit =
        std::min(input.size(), name_start + limits.maximum_subset_name_size + 1);
    while (cursor < name_limit && input[cursor] != 0) {
      ++cursor;
    }
    if (cursor == name_limit) {
      error = cursor == input.size()
                  ? "MeshData subset name is unterminated"
                  : "MeshData subset name exceeds the configured limit";
      return false;
    }

    MeshDataSubset subset;
    subset.name.assign(
        reinterpret_cast<const char *>(input.data() + name_start),
        cursor - name_start);
    ++cursor;
    if (input.size() - cursor < 22) {
      error = "MeshData subset header is truncated";
      return false;
    }

    subset.primitive_count = LoadU32BigEndian(input, cursor);
    subset.vertex_count = LoadU32BigEndian(input, cursor + 4);
    subset.index_offset = LoadU32BigEndian(input, cursor + 8);
    subset.vertex_offset = LoadU32BigEndian(input, cursor + 12);
    subset.vertex_stride = input[cursor + 16];
    subset.primitive_type = input[cursor + 17];
    subset.bones_per_vertex = input[cursor + 18];
    subset.bone_count = input[cursor + 19];
    if (LoadU16BigEndian(input, cursor + 20) != subset.bone_count) {
      error = "MeshData bone counts disagree";
      return false;
    }
    cursor += 22;

    const size_t bone_bytes = static_cast<size_t>(subset.bone_count) * 2;
    if (bone_bytes > input.size() - cursor) {
      error = "MeshData bone table is truncated";
      return false;
    }
    subset.bone_ids.reserve(subset.bone_count);
    for (size_t bone_index = 0; bone_index < subset.bone_count;
         ++bone_index) {
      subset.bone_ids.push_back(LoadU16BigEndian(input, cursor));
      cursor += 2;
    }

    uint64_t subset_vertex_end = 0;
    if (!AddProduct(subset.vertex_offset, subset.vertex_count,
                    subset.vertex_stride, subset_vertex_end)) {
      error = "MeshData vertex range overflows";
      return false;
    }
    uint64_t subset_index_count = 0;
    switch (subset.primitive_type) {
    case 3:
      subset_index_count =
          static_cast<uint64_t>(subset.primitive_count) * 3;
      break;
    case 5:
      subset_index_count =
          subset.primitive_count == 0
              ? 0
              : static_cast<uint64_t>(subset.primitive_count) + 2;
      break;
    default:
      return unsupported("MeshData uses unsupported primitive type " +
                         std::to_string(subset.primitive_type));
    }
    uint64_t subset_index_end = 0;
    if (!AddProduct(subset.index_offset, subset_index_count, 1,
                    subset_index_end) ||
        !AddProduct(0, subset_index_end, document.index_size(),
                    subset_index_end)) {
      error = "MeshData index range overflows";
      return false;
    }
    if (subset.vertex_count > limits.maximum_vertices - total_vertices) {
      error = "MeshData vertex count exceeds the configured limit";
      return false;
    }
    total_vertices += subset.vertex_count;
    if (subset_index_count > limits.maximum_indices - total_indices) {
      error = "MeshData index count exceeds the configured limit";
      return false;
    }
    total_indices += subset_index_count;
    used_vertex_size = std::max(used_vertex_size, subset_vertex_end);
    used_index_size = std::max(used_index_size, subset_index_end);
    document.subsets.push_back(std::move(subset));
  }

  for (std::vector<uint8_t> &list : document.draw_lists) {
    if (input.size() - cursor < 4) {
      error = "MeshData draw list is truncated";
      return false;
    }
    const uint32_t count = LoadU32BigEndian(input, cursor);
    cursor += 4;
    if (count > input.size() - cursor) {
      error = "MeshData draw list is truncated";
      return false;
    }
    list.assign(input.begin() + cursor, input.begin() + cursor + count);
    cursor += count;
    if (std::any_of(list.begin(), list.end(), [&](uint8_t subset) {
          return subset >= subset_count;
        })) {
      error = "MeshData draw list names a missing subset";
      return false;
    }
  }

  if (input.size() - cursor < 12) {
    error = "MeshData data sizes are truncated";
    return false;
  }
  const uint64_t vertex_data_size = LoadU32BigEndian(input, cursor);
  const uint64_t index_data_size = LoadU32BigEndian(input, cursor + 4);
  if (LoadU32BigEndian(input, cursor + 8) !=
      (document.wide_indices ? 1u : 0u)) {
    error = "MeshData index flags disagree";
    return false;
  }
  cursor += 12;
  if (vertex_data_size + index_data_size != input.size() - cursor) {
    error = "MeshData vertex and index sizes do not match the resource "
            "(header=" +
            std::to_string(cursor) + ", vertices=" +
            std::to_string(vertex_data_size) + ", indices=" +
            std::to_string(index_data_size) + ", resource=" +
            std::to_string(input.size()) + ")";
    return false;
  }
  if (used_vertex_size > vertex_data_size ||
      used_index_size > index_data_size) {
    error = "MeshData subset exceeds the vertex or index data";
    return false;
  }

  document.data_offset = cursor;
  document.vertex_data_size = static_cast<size_t>(vertex_data_size);
  document.index_data_size = static_cast<size_t>(index_data_size);
  for (auto &subset : document.subsets) {
    subset.vertex_data_offset =
        document.data_offset + static_cast<size_t>(subset.vertex_offset);
    subset.index_data_offset =
        document.data_offset + document.vertex_data_size +
        static_cast<size_t>(subset.index_offset) * document.index_size();
  }
  if (status) {
    *status = MeshDataParseStatus::kSuccess;
  }
  return true;
}

std::optional<StaticMeshLayout>
ResolveStaticMeshLayout(const MeshVertexLayout &layout) {
  StaticMeshLayout result;
  result.stride = layout.stride;
  bool has_position = false;
  size_t next_usage_index = 0;
  for (const MeshVertexElement &element : layout.elements) {
    if (element.usage == kMeshVertexUsageBinormalSign) {
      continue;
    }
    const size_t usage_index = next_usage_index++;
    if (element.stream != 0) {
      continue;
    }
    if (element.usage == kMeshVertexUsagePosition) {
      const bool is_float = element.format == kMeshVertexFormatFloat3;
      if (has_position ||
          (!is_float && element.format != kMeshVertexFormatHalf3 &&
           element.format != kMeshVertexFormatHalf4) ||
          element.offset + (is_float ? 12u : 6u) > layout.stride) {
        return std::nullopt;
      }
      has_position = true;
      result.float_position = is_float;
      result.position_offset = element.offset;
    } else if (element.usage == kMeshVertexUsageGeneric &&
               element.format == kMeshVertexFormatHalf2) {
      if (element.offset + 4u > layout.stride) {
        return std::nullopt;
      }
      constexpr size_t kOcclusionUsageIndex = 4;
      if (usage_index == kOcclusionUsageIndex) {
        result.texcoord1_offset = element.offset;
      }
      if (!result.texcoord_offset ||
          element.offset > *result.texcoord_offset) {
        result.texcoord_offset = element.offset;
      }
    }
  }
  return has_position ? std::optional(result) : std::nullopt;
}

bool DecodeXenonStaticMesh(std::span<const uint8_t> input,
                           const MeshDataDocument &document,
                           std::span<const StaticMeshLayout> layouts,
                           StaticMesh &mesh, std::string &error,
                           StaticMeshDecodeStatus *status,
                           const MeshCoordinatePolicy &coordinate_policy) {
  mesh = {};
  error.clear();
  if (status) {
    *status = StaticMeshDecodeStatus::kMalformed;
  }
  const auto unsupported = [&](const char *message) {
    if (status) {
      *status = StaticMeshDecodeStatus::kUnsupported;
    }
    error = message;
    return false;
  };
  if (document.mesh_type != kMeshTypeRigid) {
    return unsupported("MeshData is not a rigid static mesh");
  }
  if (layouts.size() != document.subsets.size()) {
    return unsupported("MeshData has no declared vertex layout");
  }
  std::array<bool, 3> used_axes{};
  for (size_t axis = 0; axis < coordinate_policy.source_axis.size(); ++axis) {
    const uint8_t source_axis = coordinate_policy.source_axis[axis];
    if (source_axis >= used_axes.size() || used_axes[source_axis] ||
        (coordinate_policy.axis_sign[axis] != 1.0f &&
         coordinate_policy.axis_sign[axis] != -1.0f)) {
      error = "MeshData coordinate policy is invalid";
      return false;
    }
    used_axes[source_axis] = true;
  }

  const size_t index_size = document.index_size();
  const size_t vertex_data_end =
      document.data_offset + document.vertex_data_size;
  mesh.subsets.reserve(document.subsets.size());
  for (size_t subset_index = 0; subset_index < document.subsets.size();
       ++subset_index) {
    const MeshDataSubset &source = document.subsets[subset_index];
    const StaticMeshLayout &layout = layouts[subset_index];
    if (source.primitive_type != 3 || source.bones_per_vertex != 0 ||
        source.bone_count != 0) {
      return unsupported(
          "MeshData subset is not an observed rigid triangle list");
    }
    if (layout.stride != source.vertex_stride) {
      return unsupported(
          "MeshData declared vertex layout has a different stride");
    }

    const uint64_t index_count =
        static_cast<uint64_t>(source.primitive_count) * 3;
    if (vertex_data_end > input.size() ||
        source.index_data_offset > input.size() ||
        index_count * index_size > input.size() - source.index_data_offset) {
      error = "MeshData decoded subset range exceeds the resource";
      return false;
    }
    const auto load_index = [&](size_t index) -> uint32_t {
      const size_t offset = source.index_data_offset + index * index_size;
      return document.wide_indices ? LoadU32BigEndian(input, offset)
                                   : LoadU16BigEndian(input, offset);
    };
    uint32_t minimum = std::numeric_limits<uint32_t>::max();
    uint32_t maximum = 0;
    for (size_t index = 0; index < index_count; ++index) {
      const uint32_t value = load_index(index);
      minimum = std::min(minimum, value);
      maximum = std::max(maximum, value);
    }
    // Some subsets share one vertex range from offset 0. Their indices then
    // start at the first vertex of the subset instead of at 0.
    const uint32_t first_vertex =
        index_count != 0 && maximum >= source.vertex_count ? minimum : 0;
    if (index_count != 0 && maximum - first_vertex >= source.vertex_count) {
      error = "MeshData rigid index exceeds its subset vertex count";
      return false;
    }
    if (index_count != 0 &&
        maximum - first_vertex > std::numeric_limits<uint16_t>::max()) {
      return unsupported("MeshData subset needs indices above 65535");
    }
    const uint64_t vertex_begin =
        source.vertex_data_offset +
        static_cast<uint64_t>(first_vertex) * source.vertex_stride;
    const uint64_t vertex_bytes =
        static_cast<uint64_t>(source.vertex_count) * source.vertex_stride;
    if (vertex_begin > vertex_data_end ||
        vertex_bytes > vertex_data_end - vertex_begin) {
      error = "MeshData decoded subset range exceeds the vertex data";
      return false;
    }

    StaticMeshSubset subset;
    subset.name = source.name;
    subset.has_texcoords = layout.texcoord_offset.has_value();
    subset.has_texcoord1 = layout.texcoord1_offset.has_value();
    subset.vertices.reserve(source.vertex_count);
    const auto load_texcoord = [&](size_t offset,
                                   std::array<float, 2> &texcoord) {
      texcoord[0] = DecodeHalf(LoadU16BigEndian(input, offset));
      texcoord[1] = DecodeHalf(LoadU16BigEndian(input, offset + 2));
      if (!std::isfinite(texcoord[0]) || !std::isfinite(texcoord[1])) {
        error = "MeshData contains a non-finite rigid texture coordinate";
        return false;
      }
      if (coordinate_policy.flip_texture_v) {
        texcoord[1] = 1.0f - texcoord[1];
      }
      return true;
    };
    for (size_t vertex_index = 0; vertex_index < source.vertex_count;
         ++vertex_index) {
      const size_t offset = static_cast<size_t>(vertex_begin) +
                            vertex_index * source.vertex_stride;
      StaticMeshVertex vertex;
      std::array<float, 3> source_position{};
      const size_t position = offset + layout.position_offset;
      for (size_t component = 0; component < vertex.position.size();
           ++component) {
        source_position[component] =
            layout.float_position
                ? std::bit_cast<float>(
                      LoadU32BigEndian(input, position + component * 4))
                : DecodeHalf(
                      LoadU16BigEndian(input, position + component * 2));
        if (!std::isfinite(source_position[component])) {
          error = "MeshData contains a non-finite rigid position";
          return false;
        }
      }
      for (size_t component = 0; component < vertex.position.size();
           ++component) {
        vertex.position[component] =
            source_position[coordinate_policy.source_axis[component]] *
            coordinate_policy.axis_sign[component];
      }
      if (layout.texcoord_offset &&
          !load_texcoord(offset + *layout.texcoord_offset, vertex.texcoord)) {
        return false;
      }
      if (layout.texcoord1_offset &&
          !load_texcoord(offset + *layout.texcoord1_offset,
                         vertex.texcoord1)) {
        return false;
      }
      subset.vertices.push_back(vertex);
    }

    subset.indices.reserve(static_cast<size_t>(index_count));
    for (size_t index = 0; index < index_count; ++index) {
      subset.indices.push_back(
          static_cast<uint16_t>(load_index(index) - first_vertex));
    }
    if (coordinate_policy.reverse_winding) {
      for (size_t index = 0; index < subset.indices.size(); index += 3) {
        std::swap(subset.indices[index + 1], subset.indices[index + 2]);
      }
    }
    mesh.subsets.push_back(std::move(subset));
  }

  if (status) {
    *status = StaticMeshDecodeStatus::kSuccess;
  }
  return true;
}

} // namespace bfbc2
