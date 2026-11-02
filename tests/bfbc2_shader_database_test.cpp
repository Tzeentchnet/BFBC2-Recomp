#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "bfbc2_shader_database.h"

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

void AppendGuid(std::vector<uint8_t> &bytes, uint8_t seed) {
  for (uint8_t index = 0; index < 16; ++index) {
    bytes.push_back(seed + index);
  }
}

void AppendString(std::vector<uint8_t> &bytes, std::string_view value) {
  bytes.insert(bytes.end(), value.begin(), value.end());
  bytes.push_back(0);
}

struct DatabaseFixture {
  std::vector<uint8_t> bytes;
  size_t vertex_parameter_block_offset = 0;
  size_t program_vertex_shader_offset = 0;
};

DatabaseFixture MakeDatabase() {
  constexpr std::string_view texture =
      "Objects/Test/Textures/Test_Diffuse_C";
  DatabaseFixture fixture;
  std::vector<uint8_t> &bytes = fixture.bytes;
  AppendU32(bytes, 120);
  bytes.push_back(0);

  AppendU32(bytes, 1);
  AppendU32(bytes, static_cast<uint32_t>(4 + texture.size() + 1 + 8));
  AppendString(bytes, texture);
  bytes.insert(bytes.end(), 8, 0);

  AppendU32(bytes, 1);
  AppendU16(bytes, 0);
  AppendU16(bytes, 0);

  AppendU32(bytes, 1);
  AppendU32(bytes, 0);

  AppendU32(bytes, 1);
  AppendGuid(bytes, 0x10);
  AppendU32(bytes, 4);
  bytes.insert(bytes.end(), {1, 2, 3, 4});
  fixture.vertex_parameter_block_offset = bytes.size();
  AppendU32(bytes, 0);
  AppendU32(bytes, 0);
  AppendU32(bytes, 0);
  AppendU32(bytes, 1);
  bytes.insert(bytes.end(), 12, 0xA5);
  bytes.insert(bytes.end(), 16, 0x5A);

  AppendU32(bytes, 1);
  AppendGuid(bytes, 0x20);
  AppendU32(bytes, 4);
  bytes.insert(bytes.end(), {5, 6, 7, 8});
  AppendU32(bytes, 0);
  AppendU32(bytes, 0);
  AppendU32(bytes, 0);

  AppendU32(bytes, 1);
  bytes.insert(bytes.end(), 0x20, 0);
  fixture.program_vertex_shader_offset = bytes.size();
  AppendU32(bytes, 0);
  AppendU32(bytes, 0);
  AppendU32(bytes, 0);
  AppendU32(bytes, 0);

  AppendU32(bytes, 1);
  bytes.insert(bytes.end(), 0x58, 0);

  AppendU32(bytes, 1);
  bytes.insert(bytes.end(), 0x59, 0);

  AppendU32(bytes, 1);
  AppendString(bytes, "Objects/Test/Test_Mesh/Objects/Test/Shaders/Opaque");
  AppendGuid(bytes, 0x40);

  AppendU32(bytes, 1);
  AppendString(bytes, "fragment");
  AppendGuid(bytes, 0x50);

  AppendU32(bytes, 1);
  AppendString(bytes, "mesh-part");
  AppendGuid(bytes, 0x60);

  AppendU32(bytes, 1);
  AppendGuid(bytes, 0x40);
  AppendU32(bytes, 1);
  AppendU16(bytes, 0);
  return fixture;
}

bool Run() {
  const DatabaseFixture fixture = MakeDatabase();
  const std::vector<uint8_t> &valid = fixture.bytes;
  bfbc2::XenonShaderDatabase database;
  std::string error;
  CHECK(bfbc2::ParseXenonShaderDatabase(valid, database, error));
  CHECK(error.empty());
  CHECK(database.version == 120);
  CHECK(database.parameter_blocks.size() == 1);
  CHECK(database.vertex_shaders.size() == 1);
  CHECK(database.pixel_shaders.size() == 1);
  CHECK(database.programs.size() == 1);
  CHECK(database.entries.size() == 1);
  CHECK(database.groups.size() == 1);

  std::vector<std::string> textures;
  CHECK(bfbc2::FindShaderDatabaseEntryTexturePaths(
            database,
            "objects\\test\\test_mesh/objects/test/shaders/opaque",
            textures) == bfbc2::ShaderDatabaseEntryStatus::kSuccess);
  CHECK(textures.size() == 1);
  if (textures[0] != "Objects/Test/Textures/Test_Diffuse_C") {
    std::fprintf(stderr, "unexpected texture path: '%s'\n",
                 textures[0].c_str());
  }
  CHECK(textures[0] == "Objects/Test/Textures/Test_Diffuse_C");
  CHECK(bfbc2::FindShaderDatabaseEntryTexturePaths(
            database, "missing", textures) ==
        bfbc2::ShaderDatabaseEntryStatus::kNotFound);

  auto truncated = valid;
  truncated.pop_back();
  CHECK(!bfbc2::ParseXenonShaderDatabase(truncated, database, error));
  CHECK(error.find("truncated") != std::string::npos);

  auto trailing = valid;
  trailing.push_back(0);
  CHECK(!bfbc2::ParseXenonShaderDatabase(trailing, database, error));
  CHECK(error.find("trailing") != std::string::npos);

  auto wrong_version = valid;
  wrong_version[3] = 119;
  CHECK(!bfbc2::ParseXenonShaderDatabase(wrong_version, database, error));
  CHECK(error.find("supported Xbox version") != std::string::npos);

  auto oversized_parameter = valid;
  oversized_parameter[9] = 0x7F;
  CHECK(!bfbc2::ParseXenonShaderDatabase(oversized_parameter, database,
                                         error));
  CHECK(error.find("parameter block") != std::string::npos);

  auto invalid_shader_table = valid;
  invalid_shader_table[fixture.vertex_parameter_block_offset + 3] = 1;
  CHECK(!bfbc2::ParseXenonShaderDatabase(invalid_shader_table, database,
                                         error));
  CHECK(error.find("shader record references") != std::string::npos);

  auto invalid_program_shader = valid;
  invalid_program_shader[fixture.program_vertex_shader_offset + 3] = 1;
  CHECK(!bfbc2::ParseXenonShaderDatabase(invalid_program_shader, database,
                                         error));
  CHECK(error.find("program references") != std::string::npos);

  bfbc2::ShaderDatabaseLimits limits;
  limits.maximum_parameter_blocks = 0;
  CHECK(!bfbc2::ParseXenonShaderDatabase(valid, database, error, limits));
  CHECK(error.find("configured limit") != std::string::npos);
  return true;
}

bool RunCorpus(const std::filesystem::path &path) {
  std::error_code filesystem_error;
  const uintmax_t size = std::filesystem::file_size(path, filesystem_error);
  CHECK(!filesystem_error);
  CHECK(size != 0 && size <= 256 * 1024 * 1024);
  std::ifstream input(path, std::ios::binary);
  CHECK(bool(input));
  std::vector<uint8_t> bytes(static_cast<size_t>(size));
  input.read(reinterpret_cast<char *>(bytes.data()),
             static_cast<std::streamsize>(bytes.size()));
  CHECK(bool(input));

  bfbc2::XenonShaderDatabase database;
  std::string error;
  if (!bfbc2::ParseXenonShaderDatabase(bytes, database, error)) {
    std::fprintf(stderr, "%s\n", error.c_str());
    return false;
  }
  std::vector<std::string> textures;
  CHECK(bfbc2::FindShaderDatabaseEntryTexturePaths(
            database,
            "Objects/Objects/BarrierSandbag_1/BarrierSandbag_1_Mesh/"
            "Objects/Objects/BarrierSandbag_1/Shaders/Sandbags_Side",
            textures) == bfbc2::ShaderDatabaseEntryStatus::kSuccess);
  CHECK(std::find(textures.begin(), textures.end(),
                  "Objects/Objects/BarrierSandbag_1/Textures/"
                  "Sandbags_OcRGB") != textures.end());
  std::fprintf(stdout,
               "parsed %zu shader entries, %zu programs, and %zu parameter "
               "blocks\n",
               database.entries.size(), database.programs.size(),
               database.parameter_blocks.size());
  return true;
}

} // namespace

int main(int argc, char **argv) {
  if (argc > 2) {
    std::fprintf(stderr,
                 "usage: bfbc2_shader_database_test [Single.res]\n");
    return 2;
  }
  return Run() && (argc == 1 || RunCorpus(argv[1])) ? 0 : 1;
}
