#include <array>
#include <cstdint>
#include <cstdio>
#include <span>
#include <string>
#include <vector>

#include "bfbc2_mesh_data.h"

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

void AppendU16(std::vector<uint8_t> &bytes, uint16_t value) {
  bytes.push_back(static_cast<uint8_t>(value >> 8));
  bytes.push_back(static_cast<uint8_t>(value));
}

void AppendU32(std::vector<uint8_t> &bytes, uint32_t value) {
  bytes.push_back(static_cast<uint8_t>(value >> 24));
  bytes.push_back(static_cast<uint8_t>(value >> 16));
  bytes.push_back(static_cast<uint8_t>(value >> 8));
  bytes.push_back(static_cast<uint8_t>(value));
}

struct MeshOptions {
  bool wide_indices = false;
  bool float_position = false;
  // Vertices before the triangle's own ones, and the first index.
  uint16_t first_vertex = 0;
  uint8_t stride = 8;
};

constexpr uint8_t kFillerByte = 0x7C; // Reads as infinity in a half float.

// One triangle with positions (1,0,0), (0,1,0), and (0,0,1). Every UV set
// holds its own byte offset divided by 4, and other bytes are filler.
std::vector<uint8_t> MakeMesh(const MeshOptions &options,
                              std::span<const uint8_t> texcoord_offsets = {}) {
  std::vector<uint8_t> bytes;
  AppendU32(bytes, 0);
  bytes.push_back(options.wide_indices ? 1 : 0);
  bytes.push_back(0);
  bytes.push_back(1);
  const std::string name = "opaque";
  bytes.insert(bytes.end(), name.begin(), name.end());
  bytes.push_back(0);
  AppendU32(bytes, 1);
  AppendU32(bytes, 3);
  AppendU32(bytes, 0);
  AppendU32(bytes, 0);
  bytes.push_back(options.stride);
  bytes.push_back(3);
  bytes.push_back(0);
  bytes.push_back(0);
  AppendU16(bytes, 0);
  AppendU32(bytes, 1);
  bytes.push_back(0);
  AppendU32(bytes, 0);
  AppendU32(bytes, 0);
  AppendU32(bytes, 0);
  AppendU32(bytes, uint32_t(options.stride) * (options.first_vertex + 3u));
  AppendU32(bytes, options.wide_indices ? 12 : 6);
  AppendU32(bytes, options.wide_indices ? 1 : 0);
  bytes.insert(bytes.end(), size_t(options.stride) * options.first_vertex,
               kFillerByte);
  for (size_t vertex = 0; vertex < 3; ++vertex) {
    std::vector<uint8_t> data;
    for (size_t axis = 0; axis < 3; ++axis) {
      if (options.float_position) {
        AppendU32(data, axis == vertex ? 0x3F800000 : 0);
      } else {
        AppendU16(data, axis == vertex ? 0x3C00 : 0);
      }
    }
    data.resize(options.stride, kFillerByte);
    for (const uint8_t offset : texcoord_offsets) {
      // 4.0 to 7.0 in steps of 1, which is offset / 4 for 16 to 28.
      const uint16_t value = uint16_t(0x4400 + (offset / 4 - 4) * 0x100);
      data[offset] = data[offset + 2] = uint8_t(value >> 8);
      data[offset + 1] = data[offset + 3] = uint8_t(value);
    }
    bytes.insert(bytes.end(), data.begin(), data.end());
  }
  for (uint16_t index = 0; index < 3; ++index) {
    if (options.wide_indices) {
      AppendU32(bytes, options.first_vertex + index);
    } else {
      AppendU16(bytes, uint16_t(options.first_vertex + index));
    }
  }
  return bytes;
}

using Element = bfbc2::MeshVertexElement;

// The BuildingBlocks layout: position, normal, tangent, and four UV sets.
const bfbc2::MeshVertexLayout kFourTexcoords{
    32,
    {Element{7, 1, 0, 0}, Element{5, 7, 6, 0}, Element{43, 4, 8, 0},
     Element{43, 5, 12, 0}, Element{6, 0, 16, 0}, Element{6, 0, 20, 0},
     Element{6, 0, 24, 0}, Element{6, 0, 28, 0}}};
// The same stride with four halves before the normal and two UV sets.
const bfbc2::MeshVertexLayout kTwoTexcoords{
    32,
    {Element{7, 1, 0, 0}, Element{5, 7, 6, 0}, Element{8, 0, 8, 0},
     Element{43, 4, 16, 0}, Element{43, 5, 20, 0}, Element{6, 0, 24, 0},
     Element{6, 0, 28, 0}}};

bool RunLayouts() {
  const auto four = bfbc2::ResolveStaticMeshLayout(kFourTexcoords);
  CHECK(four.has_value());
  CHECK(four->stride == 32);
  CHECK(!four->float_position);
  CHECK(four->position_offset == 0);
  CHECK(four->texcoord_offset == uint8_t(28));
  CHECK(four->texcoord1_offset == uint8_t(20));
  const auto two = bfbc2::ResolveStaticMeshLayout(kTwoTexcoords);
  CHECK(two.has_value());
  CHECK(two->texcoord_offset == uint8_t(28));
  CHECK(two->texcoord1_offset == uint8_t(24));

  const auto position_only = bfbc2::ResolveStaticMeshLayout(
      {12, {Element{3, 1, 0, 0}, Element{8, 8, 0, 1}}});
  CHECK(position_only.has_value());
  CHECK(position_only->float_position);
  CHECK(!position_only->texcoord_offset);
  CHECK(!position_only->texcoord1_offset);

  // No position, an unknown position format, and an element past the stride.
  CHECK(!bfbc2::ResolveStaticMeshLayout({8, {Element{6, 0, 0, 0}}}));
  CHECK(!bfbc2::ResolveStaticMeshLayout({16, {Element{4, 1, 0, 0}}}));
  CHECK(!bfbc2::ResolveStaticMeshLayout({8, {Element{3, 1, 0, 0}}}));
  return true;
}

bool RunParse() {
  std::string error = "stale";
  bfbc2::MeshDataDocument mesh;
  const auto valid = MakeMesh({});
  CHECK(bfbc2::ParseXenonMeshData(valid, mesh, error));
  CHECK(error.empty());
  CHECK(mesh.mesh_type == bfbc2::kMeshTypeRigid);
  CHECK(!mesh.wide_indices);
  CHECK(mesh.subsets.size() == 1);
  CHECK(mesh.subsets[0].name == "opaque");
  CHECK(mesh.subsets[0].primitive_count == 1);
  CHECK(mesh.subsets[0].vertex_count == 3);
  CHECK(mesh.subsets[0].vertex_stride == 8);
  CHECK(mesh.subsets[0].primitive_type == 3);
  CHECK(mesh.subsets[0].bone_ids.empty());
  CHECK(mesh.draw_lists[0] == std::vector<uint8_t>{0});
  CHECK(mesh.draw_lists[1].empty() && mesh.draw_lists[2].empty() &&
        mesh.draw_lists[3].empty());
  CHECK(mesh.vertex_data_size == 24);
  CHECK(mesh.index_data_size == 6);
  CHECK(mesh.subsets[0].vertex_data_offset == mesh.data_offset);
  CHECK(mesh.subsets[0].index_data_offset == mesh.data_offset + 24);
  CHECK(mesh.data_offset + 30 == valid.size());

  auto truncated_name = valid;
  truncated_name.resize(10);
  CHECK(!bfbc2::ParseXenonMeshData(truncated_name, mesh, error));
  CHECK(error.find("name") != std::string::npos);
  // Every shorter file fails, and so does one with trailing bytes.
  for (size_t size = 0; size < valid.size(); ++size) {
    CHECK(!bfbc2::ParseXenonMeshData(std::span(valid).first(size), mesh,
                                     error));
    CHECK(!error.empty());
  }
  auto trailing = valid;
  trailing.push_back(0);
  CHECK(!bfbc2::ParseXenonMeshData(trailing, mesh, error));
  CHECK(error.find("sizes") != std::string::npos);

  // Offsets from the end of the header: three sizes, then three empty lists,
  // the one subset of the first list, and its count.
  const size_t data = valid.size() - 30;
  auto bad_list = valid;
  bad_list[data - 12 - 12 - 1] = 1;
  CHECK(!bfbc2::ParseXenonMeshData(bad_list, mesh, error));
  CHECK(error.find("draw list") != std::string::npos);
  auto bad_flag = valid;
  bad_flag[data - 1] = 1;
  CHECK(!bfbc2::ParseXenonMeshData(bad_flag, mesh, error));
  CHECK(error.find("flags") != std::string::npos);
  // The same total, but too little vertex data for the subset.
  auto bad_split = valid;
  bad_split[data - 12 + 3] = 22;
  bad_split[data - 8 + 3] = 8;
  CHECK(!bfbc2::ParseXenonMeshData(bad_split, mesh, error));
  CHECK(error.find("subset exceeds") != std::string::npos);

  bfbc2::MeshDataLimits limits;
  limits.maximum_vertices = 2;
  CHECK(!bfbc2::ParseXenonMeshData(valid, mesh, error, limits));
  CHECK(error.find("vertex count") != std::string::npos);
  return true;
}

bool Decode(const std::vector<uint8_t> &bytes,
            const bfbc2::StaticMeshLayout &layout, bfbc2::StaticMesh &decoded,
            std::string &error, bfbc2::StaticMeshDecodeStatus &status,
            const bfbc2::MeshCoordinatePolicy &policy = {}) {
  bfbc2::MeshDataDocument mesh;
  return bfbc2::ParseXenonMeshData(bytes, mesh, error) &&
         bfbc2::DecodeXenonStaticMesh(bytes, mesh, std::span(&layout, 1),
                                      decoded, error, &status, policy);
}

bool IsTriangle(const bfbc2::StaticMesh &mesh) {
  const std::vector<uint16_t> indices{0, 1, 2};
  if (mesh.subsets.size() != 1 || mesh.subsets[0].vertices.size() != 3 ||
      mesh.subsets[0].indices != indices) {
    return false;
  }
  for (size_t vertex = 0; vertex < 3; ++vertex) {
    std::array<float, 3> expected{};
    expected[vertex] = 1.0f;
    if (mesh.subsets[0].vertices[vertex].position != expected) {
      return false;
    }
  }
  return true;
}

bool RunDecode() {
  std::string error;
  bfbc2::StaticMesh decoded;
  bfbc2::StaticMeshDecodeStatus status;
  const bfbc2::StaticMeshLayout half{.stride = 8};
  const auto valid = MakeMesh({});
  CHECK(Decode(valid, half, decoded, error, status));
  CHECK(status == bfbc2::StaticMeshDecodeStatus::kSuccess);
  CHECK(IsTriangle(decoded));
  CHECK(!decoded.subsets[0].has_texcoords);
  CHECK(!decoded.subsets[0].has_texcoord1);

  bfbc2::MeshCoordinatePolicy policy;
  policy.source_axis = {0, 2, 1};
  policy.axis_sign = {1.0f, -1.0f, 1.0f};
  policy.reverse_winding = true;
  CHECK(Decode(valid, half, decoded, error, status, policy));
  const std::array<float, 3> transformed_y{0.0f, 0.0f, 1.0f};
  const std::array<float, 3> transformed_z{0.0f, -1.0f, 0.0f};
  CHECK(decoded.subsets[0].vertices[1].position == transformed_y);
  CHECK(decoded.subsets[0].vertices[2].position == transformed_z);
  CHECK(decoded.subsets[0].indices == std::vector<uint16_t>({0, 2, 1}));

  // 32-bit indices, and a subset that uses a later part of the vertex data,
  // both alone and together. The vertices before it are not finite.
  CHECK(Decode(MakeMesh({.wide_indices = true}), half, decoded, error,
               status));
  CHECK(IsTriangle(decoded));
  for (const bool wide : {false, true}) {
    CHECK(Decode(MakeMesh({.wide_indices = wide, .first_vertex = 5}), half,
                 decoded, error, status));
    CHECK(IsTriangle(decoded));
  }

  // Three 32-bit floats in a stride that half-float layouts use too.
  const auto floats = MakeMesh({.float_position = true, .stride = 12});
  CHECK(Decode(floats, {.stride = 12, .float_position = true}, decoded,
               error, status));
  CHECK(IsTriangle(decoded));

  const std::array<uint8_t, 4> four_offsets{16, 20, 24, 28};
  CHECK(Decode(MakeMesh({.stride = 32}, four_offsets),
               *bfbc2::ResolveStaticMeshLayout(kFourTexcoords), decoded,
               error, status));
  CHECK(IsTriangle(decoded));
  CHECK(decoded.subsets[0].has_texcoords);
  CHECK(decoded.subsets[0].has_texcoord1);
  const std::array<float, 2> at_20{5.0f, 5.0f};
  const std::array<float, 2> at_24{6.0f, 6.0f};
  const std::array<float, 2> at_28{7.0f, 7.0f};
  CHECK(decoded.subsets[0].vertices[2].texcoord == at_28);
  CHECK(decoded.subsets[0].vertices[2].texcoord1 == at_20);
  // Offset 20 holds the tangent here, which must not be read as a UV set.
  const std::array<uint8_t, 2> two_offsets{24, 28};
  CHECK(Decode(MakeMesh({.stride = 32}, two_offsets),
               *bfbc2::ResolveStaticMeshLayout(kTwoTexcoords), decoded,
               error, status));
  CHECK(decoded.subsets[0].vertices[2].texcoord == at_28);
  CHECK(decoded.subsets[0].vertices[2].texcoord1 == at_24);

  // An index spread wider than the subset's vertex count.
  auto invalid_index = MakeMesh({.first_vertex = 5});
  invalid_index.back() = 0;
  CHECK(!Decode(invalid_index, half, decoded, error, status));
  CHECK(status == bfbc2::StaticMeshDecodeStatus::kMalformed);
  CHECK(error.find("index") != std::string::npos);
  // A shared range that ends after the vertex data.
  auto past_end = valid;
  past_end[past_end.size() - 5] = 1;
  past_end[past_end.size() - 3] = 2;
  past_end[past_end.size() - 1] = 3;
  CHECK(!Decode(past_end, half, decoded, error, status));
  CHECK(status == bfbc2::StaticMeshDecodeStatus::kMalformed);
  CHECK(error.find("vertex data") != std::string::npos);

  // Without a matching declared layout the mesh is not guessed at.
  CHECK(!Decode(valid, {.stride = 12}, decoded, error, status));
  CHECK(status == bfbc2::StaticMeshDecodeStatus::kUnsupported);
  bfbc2::MeshDataDocument mesh;
  CHECK(bfbc2::ParseXenonMeshData(valid, mesh, error));
  CHECK(!bfbc2::DecodeXenonStaticMesh(valid, mesh, {}, decoded, error,
                                      &status));
  CHECK(status == bfbc2::StaticMeshDecodeStatus::kUnsupported);
  return true;
}

} // namespace

int main() { return RunLayouts() && RunParse() && RunDecode() ? 0 : 1; }
