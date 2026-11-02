// bfbc2_recomp - ReXGlue Recompiled Project

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bfbc2 {

using ShaderDatabaseGuid = std::array<uint8_t, 16>;

struct ShaderDatabaseLimits {
  uint32_t maximum_parameter_blocks = 64 * 1024;
  uint32_t maximum_bindings = 64 * 1024;
  uint32_t maximum_register_tables = 64 * 1024;
  uint32_t maximum_vertex_shaders = 64 * 1024;
  uint32_t maximum_pixel_shaders = 64 * 1024;
  uint32_t maximum_programs = 64 * 1024;
  uint32_t maximum_entries = 64 * 1024;
  uint32_t maximum_named_records = 64 * 1024;
  uint32_t maximum_groups = 64 * 1024;
  uint32_t maximum_vertex_elements = 1024;
  uint32_t maximum_group_programs = 64 * 1024;
  size_t maximum_string_size = 4096;
  size_t maximum_parameter_bytes = 64 * 1024 * 1024;
  size_t maximum_shader_code_bytes = 256 * 1024 * 1024;
  size_t maximum_group_program_indices = 4 * 1024 * 1024;
};

struct ShaderDatabaseShader {
  uint32_t parameter_block = 0;
  uint32_t binding = 0;
  uint32_t register_table = 0;
};

struct ShaderDatabaseProgram {
  uint32_t vertex_shader = 0;
  uint32_t pixel_shader = 0;
  uint32_t vertex_parameter_block = 0;
  uint32_t pixel_parameter_block = 0;
};

struct ShaderDatabaseEntry {
  std::string name;
  ShaderDatabaseGuid group{};
};

struct ShaderDatabaseGroup {
  ShaderDatabaseGuid guid{};
  std::vector<uint16_t> programs;
};

struct XenonShaderDatabase {
  uint32_t version = 0;
  std::vector<std::vector<uint8_t>> parameter_blocks;
  std::vector<ShaderDatabaseShader> vertex_shaders;
  std::vector<ShaderDatabaseShader> pixel_shaders;
  std::vector<ShaderDatabaseProgram> programs;
  std::vector<ShaderDatabaseEntry> entries;
  std::vector<ShaderDatabaseGroup> groups;
};

enum class ShaderDatabaseEntryStatus {
  kSuccess,
  kNotFound,
  kAmbiguous,
};

bool ParseXenonShaderDatabase(
    std::span<const uint8_t> input, XenonShaderDatabase &database,
    std::string &error,
    const ShaderDatabaseLimits &limits = ShaderDatabaseLimits{});

ShaderDatabaseEntryStatus FindShaderDatabaseEntryTexturePaths(
    const XenonShaderDatabase &database, std::string_view entry_name,
    std::vector<std::string> &texture_paths);

} // namespace bfbc2
