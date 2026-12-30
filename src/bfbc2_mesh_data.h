// bfbc2_recomp - ReXGlue Recompiled Project

#ifndef BFBC2_MESH_DATA_H_
#define BFBC2_MESH_DATA_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace bfbc2 {

struct MeshDataLimits {
  size_t maximum_subsets = 255;
  size_t maximum_subset_name_size = 1024;
  uint64_t maximum_vertices = 16 * 1024 * 1024;
  uint64_t maximum_indices = 48 * 1024 * 1024;
};

struct MeshDataSubset {
  std::string name;
  uint32_t primitive_count = 0;
  uint32_t vertex_count = 0;
  uint32_t index_offset = 0;
  uint32_t vertex_offset = 0;
  uint8_t vertex_stride = 0;
  uint8_t primitive_type = 0;
  uint8_t bones_per_vertex = 0;
  uint8_t bone_count = 0;
  std::vector<uint16_t> bone_ids;
  size_t vertex_data_offset = 0;
  size_t index_data_offset = 0;
};

// MeshDataDocument::mesh_type of a mesh without bones or moving parts.
inline constexpr uint32_t kMeshTypeRigid = 0;
inline constexpr size_t kMeshDrawListCount = 4;

struct MeshDataDocument {
  uint32_t mesh_type = 0;
  // Indices are 32-bit instead of 16-bit.
  bool wide_indices = false;
  // Subset indices per draw list. The last list holds the depth-only subsets.
  std::array<std::vector<uint8_t>, kMeshDrawListCount> draw_lists;
  size_t data_offset = 0;
  size_t vertex_data_size = 0;
  size_t index_data_size = 0;
  std::vector<MeshDataSubset> subsets;

  size_t index_size() const { return wide_indices ? 4 : 2; }
};

// Element formats and usages of a layout record that the decoder reads; see
// "Vertex layouts" in docs/FileFormats.md.
inline constexpr uint8_t kMeshVertexFormatFloat3 = 3;
inline constexpr uint8_t kMeshVertexFormatHalf2 = 6;
inline constexpr uint8_t kMeshVertexFormatHalf3 = 7;
inline constexpr uint8_t kMeshVertexFormatHalf4 = 8;
inline constexpr uint8_t kMeshVertexUsageGeneric = 0;
inline constexpr uint8_t kMeshVertexUsagePosition = 1;
inline constexpr uint8_t kMeshVertexUsageBinormalSign = 7;

struct MeshVertexElement {
  uint8_t format = 0;
  uint8_t usage = 0;
  uint8_t offset = 0;
  uint8_t stream = 0;
};

// The vertex layout of one mesh subset. A MeshData resource does not contain
// it; the shader database of the level declares it. The vertex shaders read
// the elements as TEXCOORD0, TEXCOORD1, and so on, in the order of the list. A
// binormal sign has no number of its own, because it is read as the fourth
// component of the position.
struct MeshVertexLayout {
  // Stride of stream 0, which holds the vertices of the mesh.
  uint8_t stride = 0;
  std::vector<MeshVertexElement> elements;
};

// Where the vertices of a rigid subset hold the values the decoder reads.
struct StaticMeshLayout {
  uint8_t stride = 0;
  uint8_t position_offset = 0;
  // Positions are three 32-bit floats instead of half floats.
  bool float_position = false;
  std::optional<uint8_t> texcoord_offset;
  std::optional<uint8_t> texcoord1_offset;

  bool operator==(const StaticMeshLayout &) const = default;
};

enum class MeshDataParseStatus {
  kSuccess,
  kMalformed,
  kUnsupported,
};

struct StaticMeshVertex {
  std::array<float, 3> position{};
  // The last FLOAT16_2 of the vertex: BFBC2's tiling texture coordinates.
  std::array<float, 2> texcoord{};
  // The FLOAT16_2 with TEXCOORD usage index 4, which BuildingBlocks materials
  // sample their occlusion map with. Zero in layouts without one.
  std::array<float, 2> texcoord1{};
};

struct StaticMeshSubset {
  std::string name;
  bool has_texcoords = false;
  bool has_texcoord1 = false;
  std::vector<StaticMeshVertex> vertices;
  std::vector<uint16_t> indices;
};

struct StaticMesh {
  std::vector<StaticMeshSubset> subsets;
};

struct MeshCoordinatePolicy {
  std::array<uint8_t, 3> source_axis{0, 1, 2};
  std::array<float, 3> axis_sign{1.0f, 1.0f, 1.0f};
  bool reverse_winding = false;
  bool flip_texture_v = false;
};

enum class StaticMeshDecodeStatus {
  kSuccess,
  kMalformed,
  kUnsupported,
};

bool ParseXenonMeshData(std::span<const uint8_t> input,
                        MeshDataDocument &document, std::string &error,
                        const MeshDataLimits &limits = {},
                        MeshDataParseStatus *status = nullptr);
// Returns nothing for a layout without a position the decoder can read.
std::optional<StaticMeshLayout>
ResolveStaticMeshLayout(const MeshVertexLayout &layout);
// Decodes a rigid mesh. `layouts` has one entry per subset. The indices of
// each decoded subset start at its own first vertex, so they fit 16 bits also
// where the resource stores 32-bit ones.
bool DecodeXenonStaticMesh(std::span<const uint8_t> input,
                           const MeshDataDocument &document,
                           std::span<const StaticMeshLayout> layouts,
                           StaticMesh &mesh, std::string &error,
                           StaticMeshDecodeStatus *status = nullptr,
                           const MeshCoordinatePolicy &coordinate_policy = {});

} // namespace bfbc2

#endif // BFBC2_MESH_DATA_H_
