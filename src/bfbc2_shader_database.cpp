// bfbc2_recomp - ReXGlue Recompiled Project

#include "bfbc2_shader_database.h"

#include <algorithm>
#include <limits>
#include <unordered_set>

namespace bfbc2 {
namespace {

constexpr uint32_t kSupportedVersion = 120;
constexpr size_t kProgramSize = 0x30;
constexpr size_t kProgramReferenceOffset = 0x20;
constexpr size_t kProgramKeySize = 0x58;
constexpr size_t kVertexLayoutSize = 0x59;
constexpr size_t kTextureFieldSize = 0x80;

class Reader {
public:
  explicit Reader(std::span<const uint8_t> input) : input_(input) {}

  bool U8(uint8_t &value) {
    if (Remaining() < 1) {
      return false;
    }
    value = input_[cursor_++];
    return true;
  }

  bool U16(uint16_t &value) {
    if (Remaining() < 2) {
      return false;
    }
    value = (uint16_t(input_[cursor_]) << 8) |
            uint16_t(input_[cursor_ + 1]);
    cursor_ += 2;
    return true;
  }

  bool U32(uint32_t &value) {
    if (Remaining() < 4) {
      return false;
    }
    value = (uint32_t(input_[cursor_]) << 24) |
            (uint32_t(input_[cursor_ + 1]) << 16) |
            (uint32_t(input_[cursor_ + 2]) << 8) |
            uint32_t(input_[cursor_ + 3]);
    cursor_ += 4;
    return true;
  }

  bool Bytes(size_t size, std::span<const uint8_t> &bytes) {
    if (size > Remaining()) {
      return false;
    }
    bytes = input_.subspan(cursor_, size);
    cursor_ += size;
    return true;
  }

  bool Skip(size_t size) {
    std::span<const uint8_t> unused;
    return Bytes(size, unused);
  }

  bool CString(size_t maximum_size, std::string &value) {
    const size_t limit = std::min(Remaining(), maximum_size + 1);
    size_t length = 0;
    while (length < limit && input_[cursor_ + length] != 0) {
      ++length;
    }
    if (length == limit) {
      return false;
    }
    value.assign(
        reinterpret_cast<const char *>(input_.data() + cursor_), length);
    cursor_ += length + 1;
    return true;
  }

  size_t cursor() const { return cursor_; }
  size_t Remaining() const { return input_.size() - cursor_; }
  bool AtEnd() const { return cursor_ == input_.size(); }

private:
  std::span<const uint8_t> input_;
  size_t cursor_ = 0;
};

bool ProductFits(size_t count, size_t stride, size_t extra,
                 size_t &result) {
  if (count > (std::numeric_limits<size_t>::max() - extra) / stride) {
    return false;
  }
  result = count * stride + extra;
  return true;
}

bool AddFits(size_t left, size_t right, size_t &result) {
  if (right > std::numeric_limits<size_t>::max() - left) {
    return false;
  }
  result = left + right;
  return true;
}

bool ReadCount(Reader &reader, uint32_t maximum, std::string_view section,
               uint32_t &count, std::string &error) {
  if (!reader.U32(count)) {
    error = std::string(section) + " count is truncated at offset " +
            std::to_string(reader.cursor());
    return false;
  }
  if (count > maximum) {
    error = std::string(section) + " count exceeds the configured limit";
    return false;
  }
  return true;
}

bool ReadShader(Reader &reader, bool vertex,
                const ShaderDatabaseLimits &limits,
                size_t &total_shader_code_bytes,
                ShaderDatabaseShader &shader, std::string &error) {
  std::span<const uint8_t> unused;
  uint32_t code_size = 0;
  if (!reader.Bytes(16, unused) || !reader.U32(code_size)) {
    error = "shader header is truncated at offset " +
            std::to_string(reader.cursor());
    return false;
  }
  if (!AddFits(total_shader_code_bytes, code_size,
               total_shader_code_bytes) ||
      total_shader_code_bytes > limits.maximum_shader_code_bytes) {
    error = "shader code exceeds the configured byte limit";
    return false;
  }
  if (!reader.Skip(code_size) || !reader.U32(shader.parameter_block) ||
      !reader.U32(shader.binding) ||
      !reader.U32(shader.register_table)) {
    error = "shader record is truncated at offset " +
            std::to_string(reader.cursor());
    return false;
  }
  if (!vertex) {
    return true;
  }

  uint32_t element_count = 0;
  if (!reader.U32(element_count)) {
    error = "vertex shader element count is truncated";
    return false;
  }
  if (element_count > limits.maximum_vertex_elements) {
    error = "vertex shader element count exceeds the configured limit";
    return false;
  }
  size_t tail_size = 0;
  if (!ProductFits(element_count, 12, 16, tail_size) ||
      !reader.Skip(tail_size)) {
    error = "Xbox vertex shader declaration tail is truncated";
    return false;
  }
  return true;
}

bool ReadNamedRecords(Reader &reader, uint32_t maximum_count,
                      size_t maximum_string_size, bool keep_entries,
                      std::vector<ShaderDatabaseEntry> &entries,
                      std::string_view section, std::string &error) {
  uint32_t count = 0;
  if (!ReadCount(reader, maximum_count, section, count, error)) {
    return false;
  }
  if (keep_entries) {
    entries.reserve(count);
  }
  for (uint32_t index = 0; index < count; ++index) {
    std::string name;
    std::span<const uint8_t> guid_bytes;
    if (!reader.CString(maximum_string_size, name) ||
        !reader.Bytes(16, guid_bytes)) {
      error = std::string(section) + " record is truncated or has an "
              "unterminated name at offset " +
              std::to_string(reader.cursor());
      return false;
    }
    if (keep_entries) {
      ShaderDatabaseEntry entry;
      entry.name = std::move(name);
      std::copy(guid_bytes.begin(), guid_bytes.end(), entry.group.begin());
      entries.push_back(std::move(entry));
    }
  }
  return true;
}

std::string FoldPath(std::string_view value) {
  std::string result(value);
  std::replace(result.begin(), result.end(), '\\', '/');
  std::transform(result.begin(), result.end(), result.begin(),
                 [](unsigned char character) {
                   if (character >= 'A' && character <= 'Z') {
                     return static_cast<char>(character - 'A' + 'a');
                   }
                   return static_cast<char>(character);
                 });
  return result;
}

bool IsPathCharacter(uint8_t value) {
  return (value >= 'A' && value <= 'Z') ||
         (value >= 'a' && value <= 'z') ||
         (value >= '0' && value <= '9') || value == '_' || value == '-' ||
         value == '.' || value == '/' || value == '\\';
}

bool IsTexturePath(std::string_view path) {
  if (path.empty() || path.size() >= kTextureFieldSize ||
      path.front() == '/' || path.find(':') != std::string_view::npos) {
    return false;
  }
  const std::string folded = FoldPath(path);
  if (!(folded.starts_with("textures/") ||
        folded.find("/textures/") != std::string::npos)) {
    return false;
  }
  size_t segment_start = 0;
  while (segment_start <= folded.size()) {
    const size_t separator = folded.find('/', segment_start);
    const size_t segment_end =
        separator == std::string::npos ? folded.size() : separator;
    const std::string_view segment =
        std::string_view(folded).substr(segment_start,
                                        segment_end - segment_start);
    if (segment.empty() || segment == "." || segment == "..") {
      return false;
    }
    if (separator == std::string::npos) {
      break;
    }
    segment_start = separator + 1;
  }
  return true;
}

void AppendTexturePaths(std::span<const uint8_t> block,
                        std::unordered_set<std::string> &seen,
                        std::vector<std::string> &paths) {
  size_t cursor = 0;
  while (cursor < block.size()) {
    while (cursor < block.size() && !IsPathCharacter(block[cursor])) {
      ++cursor;
    }
    const size_t start = cursor;
    while (cursor < block.size() && IsPathCharacter(block[cursor])) {
      ++cursor;
    }
    if (start == cursor || cursor >= block.size() || block[cursor] != 0) {
      continue;
    }
    std::string path(
        reinterpret_cast<const char *>(block.data() + start),
        cursor - start);
    if (!IsTexturePath(path)) {
      continue;
    }
    std::replace(path.begin(), path.end(), '\\', '/');
    if (seen.insert(FoldPath(path)).second) {
      paths.push_back(std::move(path));
    }
  }
}

} // namespace

bool ParseXenonShaderDatabase(std::span<const uint8_t> input,
                              XenonShaderDatabase &database,
                              std::string &error,
                              const ShaderDatabaseLimits &limits) {
  database = {};
  error.clear();
  Reader reader(input);

  uint8_t flag = 0;
  if (!reader.U32(database.version) || !reader.U8(flag)) {
    error = "shader database header is truncated";
    return false;
  }
  if (database.version != kSupportedVersion || flag != 0) {
    error = "shader database header is not the supported Xbox version";
    return false;
  }

  uint32_t parameter_count = 0;
  if (!ReadCount(reader, limits.maximum_parameter_blocks,
                 "parameter-block", parameter_count, error)) {
    return false;
  }
  database.parameter_blocks.reserve(parameter_count);
  size_t total_parameter_bytes = 0;
  for (uint32_t index = 0; index < parameter_count; ++index) {
    uint32_t record_size = 0;
    if (!reader.U32(record_size) || record_size < 4) {
      error = "parameter block has an invalid inclusive size";
      return false;
    }
    if (!AddFits(total_parameter_bytes, record_size,
                 total_parameter_bytes) ||
        total_parameter_bytes > limits.maximum_parameter_bytes) {
      error = "parameter blocks exceed the configured byte limit";
      return false;
    }
    std::span<const uint8_t> body;
    if (!reader.Bytes(record_size - 4, body)) {
      error = "parameter block is truncated";
      return false;
    }
    std::vector<uint8_t> block;
    block.reserve(record_size);
    block.push_back(static_cast<uint8_t>(record_size >> 24));
    block.push_back(static_cast<uint8_t>(record_size >> 16));
    block.push_back(static_cast<uint8_t>(record_size >> 8));
    block.push_back(static_cast<uint8_t>(record_size));
    block.insert(block.end(), body.begin(), body.end());
    database.parameter_blocks.push_back(std::move(block));
  }

  uint32_t binding_count = 0;
  if (!ReadCount(reader, limits.maximum_bindings, "binding", binding_count,
                 error)) {
    return false;
  }
  for (uint32_t index = 0; index < binding_count; ++index) {
    uint16_t item_count = 0;
    size_t record_size = 0;
    if (!reader.U16(item_count) ||
        !ProductFits(item_count, 4, 2, record_size) ||
        !reader.Skip(record_size)) {
      error = "binding record is truncated";
      return false;
    }
  }

  uint32_t register_table_count = 0;
  if (!ReadCount(reader, limits.maximum_register_tables, "register-table",
                 register_table_count, error)) {
    return false;
  }
  for (uint32_t index = 0; index < register_table_count; ++index) {
    uint32_t item_count = 0;
    size_t record_size = 0;
    if (!reader.U32(item_count) ||
        !ProductFits(item_count, 4, 0, record_size) ||
        !reader.Skip(record_size)) {
      error = "register-table record is truncated";
      return false;
    }
  }

  size_t total_shader_code_bytes = 0;
  uint32_t vertex_shader_count = 0;
  if (!ReadCount(reader, limits.maximum_vertex_shaders, "vertex-shader",
                 vertex_shader_count, error)) {
    return false;
  }
  database.vertex_shaders.reserve(vertex_shader_count);
  for (uint32_t index = 0; index < vertex_shader_count; ++index) {
    ShaderDatabaseShader shader;
    if (!ReadShader(reader, true, limits, total_shader_code_bytes, shader,
                    error)) {
      error = "vertex shader " + std::to_string(index) + ": " + error;
      return false;
    }
    database.vertex_shaders.push_back(shader);
  }

  uint32_t pixel_shader_count = 0;
  if (!ReadCount(reader, limits.maximum_pixel_shaders, "pixel-shader",
                 pixel_shader_count, error)) {
    return false;
  }
  database.pixel_shaders.reserve(pixel_shader_count);
  for (uint32_t index = 0; index < pixel_shader_count; ++index) {
    ShaderDatabaseShader shader;
    if (!ReadShader(reader, false, limits, total_shader_code_bytes, shader,
                    error)) {
      error = "pixel shader " + std::to_string(index) + ": " + error;
      return false;
    }
    database.pixel_shaders.push_back(shader);
  }

  uint32_t program_count = 0;
  if (!ReadCount(reader, limits.maximum_programs, "program", program_count,
                 error)) {
    return false;
  }
  database.programs.reserve(program_count);
  for (uint32_t index = 0; index < program_count; ++index) {
    std::span<const uint8_t> prefix;
    if (!reader.Bytes(kProgramReferenceOffset, prefix)) {
      error = "program record is truncated";
      return false;
    }
    ShaderDatabaseProgram program;
    if (!reader.U32(program.vertex_shader) ||
        !reader.U32(program.pixel_shader) ||
        !reader.U32(program.vertex_parameter_block) ||
        !reader.U32(program.pixel_parameter_block)) {
      error = "program references are truncated";
      return false;
    }
    database.programs.push_back(program);
  }

  uint32_t key_count = 0;
  size_t section_size = 0;
  if (!ReadCount(reader, limits.maximum_programs, "program-key", key_count,
                 error) ||
      key_count != program_count ||
      !ProductFits(key_count, kProgramKeySize, 0, section_size) ||
      !reader.Skip(section_size)) {
    error = key_count != program_count
                ? "program-key count does not match program count"
                : "program-key section is truncated";
    return false;
  }

  uint32_t layout_count = 0;
  if (!ReadCount(reader, limits.maximum_named_records, "vertex-layout",
                 layout_count, error) ||
      !ProductFits(layout_count, kVertexLayoutSize, 0, section_size) ||
      !reader.Skip(section_size)) {
    error = "vertex-layout section is truncated";
    return false;
  }

  if (!ReadNamedRecords(reader, limits.maximum_entries,
                        limits.maximum_string_size, true, database.entries,
                        "entry", error) ||
      !ReadNamedRecords(reader, limits.maximum_named_records,
                        limits.maximum_string_size, false, database.entries,
                        "fragment", error) ||
      !ReadNamedRecords(reader, limits.maximum_named_records,
                        limits.maximum_string_size, false, database.entries,
                        "mesh-part", error)) {
    return false;
  }

  uint32_t group_count = 0;
  if (!ReadCount(reader, limits.maximum_groups, "group", group_count,
                 error)) {
    return false;
  }
  database.groups.reserve(group_count);
  size_t total_group_programs = 0;
  for (uint32_t index = 0; index < group_count; ++index) {
    std::span<const uint8_t> guid_bytes;
    uint32_t group_program_count = 0;
    if (!reader.Bytes(16, guid_bytes) ||
        !reader.U32(group_program_count)) {
      error = "group header is truncated";
      return false;
    }
    if (group_program_count > limits.maximum_group_programs ||
        !AddFits(total_group_programs, group_program_count,
                 total_group_programs) ||
        total_group_programs > limits.maximum_group_program_indices) {
      error = "group program count exceeds the configured limit";
      return false;
    }
    ShaderDatabaseGroup group;
    std::copy(guid_bytes.begin(), guid_bytes.end(), group.guid.begin());
    group.programs.reserve(group_program_count);
    for (uint32_t program_index = 0;
         program_index < group_program_count; ++program_index) {
      uint16_t value = 0;
      if (!reader.U16(value)) {
        error = "group program index list is truncated";
        return false;
      }
      group.programs.push_back(value);
    }
    database.groups.push_back(std::move(group));
  }

  if (!reader.AtEnd()) {
    error = "shader database has trailing bytes at offset " +
            std::to_string(reader.cursor());
    return false;
  }

  const auto valid_shader = [&](const ShaderDatabaseShader &shader) {
    return shader.parameter_block < database.parameter_blocks.size() &&
           shader.binding < binding_count &&
           shader.register_table < register_table_count;
  };
  if (!std::all_of(database.vertex_shaders.begin(),
                   database.vertex_shaders.end(), valid_shader) ||
      !std::all_of(database.pixel_shaders.begin(),
                   database.pixel_shaders.end(), valid_shader)) {
    error = "shader record references a table index outside its section";
    return false;
  }
  for (const ShaderDatabaseProgram &program : database.programs) {
    if (program.vertex_shader >= database.vertex_shaders.size() ||
        program.pixel_shader >= database.pixel_shaders.size() ||
        program.vertex_parameter_block >=
            database.parameter_blocks.size() ||
        program.pixel_parameter_block >=
            database.parameter_blocks.size()) {
      error = "program references a table index outside its section";
      return false;
    }
  }
  for (size_t group_index = 0; group_index < database.groups.size();
       ++group_index) {
    const ShaderDatabaseGroup &group = database.groups[group_index];
    if (!std::all_of(group.programs.begin(), group.programs.end(),
                     [&](uint16_t program) {
                       return program < database.programs.size();
                     })) {
      error = "group references a program outside the program section";
      return false;
    }
    if (std::find_if(database.groups.begin() + group_index + 1,
                     database.groups.end(),
                     [&](const ShaderDatabaseGroup &candidate) {
                       return candidate.guid == group.guid;
                     }) != database.groups.end()) {
      error = "shader database contains a duplicate group GUID";
      return false;
    }
  }
  for (const ShaderDatabaseEntry &entry : database.entries) {
    if (std::none_of(database.groups.begin(), database.groups.end(),
                     [&](const ShaderDatabaseGroup &group) {
                       return group.guid == entry.group;
                     })) {
      error = "shader database entry has no program group";
      return false;
    }
  }
  return true;
}

ShaderDatabaseEntryStatus FindShaderDatabaseEntryTexturePaths(
    const XenonShaderDatabase &database, std::string_view entry_name,
    std::vector<std::string> &texture_paths) {
  texture_paths.clear();
  const std::string folded_name = FoldPath(entry_name);
  const ShaderDatabaseEntry *entry = nullptr;
  for (const ShaderDatabaseEntry &candidate : database.entries) {
    if (FoldPath(candidate.name) != folded_name) {
      continue;
    }
    if (entry) {
      return ShaderDatabaseEntryStatus::kAmbiguous;
    }
    entry = &candidate;
  }
  if (!entry) {
    return ShaderDatabaseEntryStatus::kNotFound;
  }

  const auto group =
      std::find_if(database.groups.begin(), database.groups.end(),
                   [&](const ShaderDatabaseGroup &candidate) {
                     return candidate.guid == entry->group;
                   });
  if (group == database.groups.end()) {
    return ShaderDatabaseEntryStatus::kNotFound;
  }

  std::unordered_set<std::string> seen;
  for (uint16_t program_index : group->programs) {
    const ShaderDatabaseProgram &program = database.programs[program_index];
    const ShaderDatabaseShader &vertex_shader =
        database.vertex_shaders[program.vertex_shader];
    const ShaderDatabaseShader &pixel_shader =
        database.pixel_shaders[program.pixel_shader];
    const std::array<uint32_t, 4> parameter_indices{
        program.vertex_parameter_block,
        program.pixel_parameter_block,
        vertex_shader.parameter_block,
        pixel_shader.parameter_block};
    for (uint32_t parameter_index : parameter_indices) {
      const std::vector<uint8_t> &block =
          database.parameter_blocks[parameter_index];
      AppendTexturePaths(std::span(block).subspan(4), seen, texture_paths);
    }
  }
  return ShaderDatabaseEntryStatus::kSuccess;
}

} // namespace bfbc2
