// bfbc2_recomp - ReXGlue Recompiled Project

#include "bfbc2_package_manifest.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <rex/cvar.h>
#include <rex/filesystem/devices/host_path_device.h>
#include <rex/filesystem/vfs.h>
#include <rex/logging.h>
#include <rex/runtime.h>

#include "bfbc2_gzip.h"

REXCVAR_DEFINE_STRING(package_overlay_level, "levels/sp_01", "BFBC2/Debug",
                      "Logical level directory whose package deltas are merged with common data");

namespace bfbc2 {
namespace {

constexpr std::string_view kManifestSignature =
    "Signature 29027138e34e0c8752d198bf245a99e7d9fd0c41";
constexpr std::string_view kManifestAuthority = "Authorative";
constexpr std::string_view kSourcePrefix = "BundleSource ";
constexpr std::string_view kTargetPrefix = "BundleTarget ";
constexpr uintmax_t kMaximumManifestSize = 1024 * 1024;
constexpr size_t kExpectedSourceCount = 330;
constexpr size_t kExpectedTargetCount = 429;
constexpr uint32_t kFbrbVersion = 2;
constexpr size_t kMaximumCompressedMetadataSize = 16 * 1024 * 1024;
constexpr size_t kMaximumMetadataSize = 64 * 1024 * 1024;
constexpr uint32_t kMaximumFbrbEntryCount = 1024 * 1024;
constexpr uint32_t kFbrbActiveEntry = 0x00010000;
constexpr std::string_view kPackageCacheDirectory = "bfbc2_package_overlays_v1";
constexpr std::string_view kPackageCacheDevice = "\\Device\\Bfbc2PackageCache";

struct PackagePath {
  std::string manifest_path;
  std::string relative_path;
};

struct BundleGroup {
  PackagePath source;
  std::vector<PackagePath> targets;
};

struct PackageAlias {
  std::string source;
  std::string target;
};

struct FbrbEntry {
  std::string path;
  uint32_t active = 0;
  uint32_t payload_offset = 0;
  uint32_t payload_size = 0;
  uint32_t alternate_size = 0;
  std::string resource_type;
  uint32_t payload_base = 0;
};

struct FbrbArchive {
  std::filesystem::path path;
  std::vector<FbrbEntry> entries;
  uint32_t uncompressed_payload_size = 0;
  uint64_t stored_payload_offset = 0;
  uint64_t stored_payload_size = 0;
  uint64_t file_size = 0;
  int64_t last_write_time = 0;
};

struct PackageOverlay {
  std::vector<uint8_t> compressed_metadata;
  std::vector<FbrbArchive> archives;
  std::string cache_filename;
};

std::string FoldAsciiCase(std::string_view value) {
  std::string result(value);
  std::transform(result.begin(), result.end(), result.begin(), [](unsigned char character) {
    return static_cast<char>(std::tolower(character));
  });
  return result;
}

bool ParsePackagePath(std::string_view value, PackagePath& result, std::string& error) {
  constexpr std::string_view kGamePrefix = "game:";
  if (!value.starts_with(kGamePrefix)) {
    error = "package path does not start with 'game:'";
    return false;
  }

  std::string_view relative = value.substr(kGamePrefix.size());
  if (relative.empty() || relative.front() == '/' || relative.front() == '\\') {
    error = "package path is not relative to 'game:'";
    return false;
  }

  std::string normalized;
  size_t segment_start = 0;
  while (segment_start < relative.size()) {
    const size_t separator = relative.find_first_of("/\\", segment_start);
    const size_t segment_end = separator == std::string_view::npos ? relative.size() : separator;
    const std::string_view segment = relative.substr(segment_start, segment_end - segment_start);
    if (segment.empty() || segment == "." || segment == ".." ||
        segment.find(':') != std::string_view::npos) {
      error = "package path contains an invalid segment";
      return false;
    }

    if (!normalized.empty()) {
      normalized.push_back('/');
    }
    normalized.append(segment);

    if (separator == std::string_view::npos) {
      break;
    }
    segment_start = separator + 1;
  }

  result.manifest_path = std::string(value);
  result.relative_path = std::move(normalized);
  return true;
}

bool ReadManifestLine(std::ifstream& input, std::string& line) {
  if (!std::getline(input, line)) {
    return false;
  }
  if (!line.empty() && line.back() == '\r') {
    line.pop_back();
  }
  return true;
}

bool ParseManifest(const std::filesystem::path& manifest_path, std::vector<BundleGroup>& groups,
                   std::string& error) {
  std::error_code filesystem_error;
  const uintmax_t manifest_size = std::filesystem::file_size(manifest_path, filesystem_error);
  if (filesystem_error) {
    error = "cannot inspect package manifest: " + filesystem_error.message();
    return false;
  }
  if (manifest_size == 0 || manifest_size > kMaximumManifestSize) {
    error = "package manifest size is outside the supported range";
    return false;
  }

  std::ifstream input(manifest_path, std::ios::binary);
  if (!input) {
    error = "cannot open package manifest";
    return false;
  }

  size_t line_number = 1;
  std::string line;
  if (!ReadManifestLine(input, line) || line != kManifestSignature) {
    error = "line 1 does not contain the supported package signature";
    return false;
  }
  ++line_number;
  if (!ReadManifestLine(input, line) || line != kManifestAuthority) {
    error = "line 2 does not contain the supported authority marker";
    return false;
  }

  std::unordered_set<std::string> sources;
  BundleGroup* current_group = nullptr;
  size_t target_count = 0;
  while (ReadManifestLine(input, line)) {
    ++line_number;
    if (line.empty()) {
      continue;
    }

    if (line.starts_with(kSourcePrefix)) {
      if (current_group && current_group->targets.empty()) {
        error = "line " + std::to_string(line_number) +
                " starts a new bundle before the prior source has a target";
        return false;
      }

      PackagePath source;
      std::string path_error;
      if (!ParsePackagePath(std::string_view(line).substr(kSourcePrefix.size()), source,
                            path_error)) {
        error = "line " + std::to_string(line_number) + ": " + path_error;
        return false;
      }
      if (!sources.insert(FoldAsciiCase(source.manifest_path)).second) {
        error = "line " + std::to_string(line_number) + " repeats a bundle source";
        return false;
      }

      groups.push_back({std::move(source), {}});
      current_group = &groups.back();
      continue;
    }

    if (line.starts_with(kTargetPrefix)) {
      if (!current_group) {
        error = "line " + std::to_string(line_number) + " declares a target before a source";
        return false;
      }

      PackagePath target;
      std::string path_error;
      if (!ParsePackagePath(std::string_view(line).substr(kTargetPrefix.size()), target,
                            path_error)) {
        error = "line " + std::to_string(line_number) + ": " + path_error;
        return false;
      }
      const std::string target_key = FoldAsciiCase(target.manifest_path);
      if (std::any_of(current_group->targets.begin(), current_group->targets.end(),
                      [&](const PackagePath& existing) {
                        return FoldAsciiCase(existing.manifest_path) == target_key;
                      })) {
        error = "line " + std::to_string(line_number) + " repeats a target for the current source";
        return false;
      }

      current_group->targets.push_back(std::move(target));
      ++target_count;
      continue;
    }

    error = "line " + std::to_string(line_number) + " contains an unsupported manifest record";
    return false;
  }

  if (!input.eof()) {
    error = "failed while reading package manifest";
    return false;
  }
  if (current_group && current_group->targets.empty()) {
    error = "the final bundle source does not have a target";
    return false;
  }
  if (groups.size() != kExpectedSourceCount || target_count != kExpectedTargetCount) {
    error = "package manifest contains " + std::to_string(groups.size()) + " sources and " +
            std::to_string(target_count) + " targets; expected " +
            std::to_string(kExpectedSourceCount) + " and " + std::to_string(kExpectedTargetCount);
    return false;
  }

  return true;
}

std::filesystem::path HostPackagePath(const std::filesystem::path& game_data_root,
                                      std::string_view relative_path) {
  std::filesystem::path result = game_data_root / "dist" / "xenon";
  size_t segment_start = 0;
  while (segment_start < relative_path.size()) {
    const size_t separator = relative_path.find('/', segment_start);
    const size_t segment_end =
        separator == std::string_view::npos ? relative_path.size() : separator;
    result /= std::string(relative_path.substr(segment_start, segment_end - segment_start));
    if (separator == std::string_view::npos) {
      break;
    }
    segment_start = separator + 1;
  }
  return result;
}

std::string GuestPackagePath(std::string_view relative_path) {
  std::string result = "game:\\dist\\xenon\\";
  result.append(relative_path);
  std::replace(result.begin(), result.end(), '/', '\\');
  return result;
}

bool IsRegularFile(const std::filesystem::path& path, bool& is_regular, std::string& error) {
  std::error_code filesystem_error;
  const bool exists = std::filesystem::exists(path, filesystem_error);
  if (filesystem_error) {
    error = "cannot inspect '" + path.string() + "': " + filesystem_error.message();
    return false;
  }
  if (!exists) {
    is_regular = false;
    return true;
  }

  is_regular = std::filesystem::is_regular_file(path, filesystem_error);
  if (filesystem_error) {
    error = "cannot inspect '" + path.string() + "': " + filesystem_error.message();
    return false;
  }
  if (!is_regular) {
    error = "package path exists but is not a file: " + path.string();
    return false;
  }
  return true;
}

uint32_t LoadU32BigEndian(std::span<const uint8_t> input, size_t offset) {
  return (uint32_t(input[offset]) << 24) | (uint32_t(input[offset + 1]) << 16) |
         (uint32_t(input[offset + 2]) << 8) | uint32_t(input[offset + 3]);
}

void AppendU32BigEndian(std::vector<uint8_t>& output, uint32_t value) {
  output.push_back(static_cast<uint8_t>(value >> 24));
  output.push_back(static_cast<uint8_t>(value >> 16));
  output.push_back(static_cast<uint8_t>(value >> 8));
  output.push_back(static_cast<uint8_t>(value));
}

bool ReadFbrbString(std::span<const uint8_t> table, uint32_t offset, std::string& result,
                    std::string& error) {
  if (offset >= table.size()) {
    error = "FbRB string offset is outside the string table";
    return false;
  }
  const auto terminator = std::find(table.begin() + offset, table.end(), uint8_t{0});
  if (terminator == table.end()) {
    error = "FbRB string is not terminated";
    return false;
  }
  result.assign(reinterpret_cast<const char*>(table.data() + offset),
                static_cast<size_t>(terminator - table.begin() - offset));
  return true;
}

bool ParseFbrbArchive(const std::filesystem::path& path, FbrbArchive& archive, std::string& error) {
  std::error_code filesystem_error;
  const uintmax_t file_size = std::filesystem::file_size(path, filesystem_error);
  if (filesystem_error) {
    error = "cannot inspect FbRB archive '" + path.string() + "': " + filesystem_error.message();
    return false;
  }
  if (file_size < 12 || file_size > std::numeric_limits<uint64_t>::max()) {
    error = "FbRB archive size is outside the supported range: " + path.string();
    return false;
  }

  std::ifstream input(path, std::ios::binary);
  if (!input) {
    error = "cannot open FbRB archive: " + path.string();
    return false;
  }

  std::array<uint8_t, 8> header{};
  input.read(reinterpret_cast<char*>(header.data()), header.size());
  if (!input || std::string_view(reinterpret_cast<const char*>(header.data()), 4) != "FbRB") {
    error = "FbRB archive has an invalid header: " + path.string();
    return false;
  }

  const uint32_t compressed_metadata_size = LoadU32BigEndian(header, 4);
  if (compressed_metadata_size == 0 || compressed_metadata_size > kMaximumCompressedMetadataSize ||
      uint64_t(compressed_metadata_size) + header.size() >= file_size) {
    error = "FbRB compressed metadata size is invalid: " + path.string();
    return false;
  }

  std::vector<uint8_t> compressed_metadata(compressed_metadata_size);
  input.read(reinterpret_cast<char*>(compressed_metadata.data()), compressed_metadata.size());
  if (!input) {
    error = "FbRB compressed metadata is truncated: " + path.string();
    return false;
  }

  std::vector<uint8_t> metadata;
  std::string gzip_error;
  if (!DecompressGzip(compressed_metadata, kMaximumMetadataSize, metadata, gzip_error)) {
    error = "cannot decompress FbRB metadata in '" + path.string() + "': " + gzip_error;
    return false;
  }

  size_t cursor = 0;
  auto read_u32 = [&](uint32_t& value) {
    if (cursor > metadata.size() || metadata.size() - cursor < 4) {
      return false;
    }
    value = LoadU32BigEndian(metadata, cursor);
    cursor += 4;
    return true;
  };

  uint32_t version = 0;
  uint32_t string_table_size = 0;
  if (!read_u32(version) || version != kFbrbVersion || !read_u32(string_table_size) ||
      string_table_size > metadata.size() - cursor) {
    error = "FbRB metadata header is invalid: " + path.string();
    return false;
  }

  const std::span<const uint8_t> string_table(metadata.data() + cursor, string_table_size);
  cursor += string_table_size;

  uint32_t entry_count = 0;
  if (!read_u32(entry_count) || entry_count > kMaximumFbrbEntryCount ||
      uint64_t(entry_count) * 24 > metadata.size() - cursor) {
    error = "FbRB entry table is invalid: " + path.string();
    return false;
  }

  archive = {};
  archive.path = path;
  archive.entries.reserve(entry_count);
  for (uint32_t index = 0; index < entry_count; ++index) {
    const uint32_t path_offset = LoadU32BigEndian(metadata, cursor);
    const uint32_t active = LoadU32BigEndian(metadata, cursor + 4);
    const uint32_t payload_offset = LoadU32BigEndian(metadata, cursor + 8);
    const uint32_t payload_size = LoadU32BigEndian(metadata, cursor + 12);
    const uint32_t alternate_size = LoadU32BigEndian(metadata, cursor + 16);
    const uint32_t resource_type_offset = LoadU32BigEndian(metadata, cursor + 20);
    cursor += 24;

    if (active != 0 && active != kFbrbActiveEntry) {
      error = "FbRB entry has an unsupported active flag: " + path.string();
      return false;
    }

    FbrbEntry entry;
    entry.active = active;
    entry.payload_offset = payload_offset;
    entry.payload_size = payload_size;
    entry.alternate_size = alternate_size;
    if (!ReadFbrbString(string_table, path_offset, entry.path, error) ||
        !ReadFbrbString(string_table, resource_type_offset, entry.resource_type, error)) {
      error += ": " + path.string();
      return false;
    }
    archive.entries.push_back(std::move(entry));
  }

  if (metadata.size() - cursor != 5 || metadata[cursor] != 1) {
    error = "FbRB payload is not a supported gzip stream: " + path.string();
    return false;
  }
  archive.uncompressed_payload_size = LoadU32BigEndian(metadata, cursor + 1);
  for (const FbrbEntry& entry : archive.entries) {
    if (entry.active &&
        uint64_t(entry.payload_offset) + entry.payload_size > archive.uncompressed_payload_size) {
      error = "FbRB entry exceeds its payload: " + path.string();
      return false;
    }
  }

  archive.stored_payload_offset = uint64_t(header.size()) + compressed_metadata_size;
  archive.stored_payload_size = uint64_t(file_size) - archive.stored_payload_offset;
  archive.file_size = static_cast<uint64_t>(file_size);
  const auto write_time = std::filesystem::last_write_time(path, filesystem_error);
  if (filesystem_error) {
    error = "cannot inspect FbRB modification time '" + path.string() +
            "': " + filesystem_error.message();
    return false;
  }
  archive.last_write_time = static_cast<int64_t>(write_time.time_since_epoch().count());
  return true;
}

void HashBytes(uint64_t& hash, std::span<const uint8_t> bytes) {
  constexpr uint64_t kFnvPrime = 1099511628211ULL;
  for (const uint8_t byte : bytes) {
    hash ^= byte;
    hash *= kFnvPrime;
  }
}

void HashString(uint64_t& hash, std::string_view value) {
  HashBytes(hash, std::span(reinterpret_cast<const uint8_t*>(value.data()), value.size()));
}

void HashU64(uint64_t& hash, uint64_t value) {
  std::array<uint8_t, 8> bytes{};
  for (size_t index = 0; index < bytes.size(); ++index) {
    bytes[index] = static_cast<uint8_t>(value >> (index * 8));
  }
  HashBytes(hash, bytes);
}

bool BuildOverlayPlan(const std::filesystem::path& game_data_root, const BundleGroup& group,
                      PackageOverlay& overlay, std::string& error) {
  if (group.targets.size() < 2 || FoldAsciiCase(group.targets.front().relative_path) !=
                                      FoldAsciiCase(group.source.relative_path)) {
    error = "package overlay '" + group.source.manifest_path +
            "' does not begin with its level-specific delta";
    return false;
  }

  overlay = {};
  std::vector<FbrbEntry> merged_entries;
  std::unordered_map<std::string, size_t> merged_entry_indices;
  uint64_t payload_base = 0;
  for (auto target = group.targets.rbegin(); target != group.targets.rend(); ++target) {
    FbrbArchive archive;
    if (!ParseFbrbArchive(HostPackagePath(game_data_root, target->relative_path), archive, error)) {
      return false;
    }
    if (payload_base + archive.uncompressed_payload_size > std::numeric_limits<uint32_t>::max()) {
      error = "package overlay payload exceeds 4 GiB: " + group.source.manifest_path;
      return false;
    }

    for (FbrbEntry entry : archive.entries) {
      const std::string key = FoldAsciiCase(entry.path);
      const auto existing = merged_entry_indices.find(key);
      if (!entry.active) {
        if (existing != merged_entry_indices.end()) {
          merged_entries[existing->second].active = 0;
          merged_entry_indices.erase(existing);
        }
        continue;
      }
      entry.payload_base = static_cast<uint32_t>(payload_base);
      if (existing != merged_entry_indices.end()) {
        merged_entries[existing->second] = std::move(entry);
      } else {
        merged_entry_indices.emplace(key, merged_entries.size());
        merged_entries.push_back(std::move(entry));
      }
    }

    payload_base += archive.uncompressed_payload_size;
    overlay.archives.push_back(std::move(archive));
  }

  std::vector<uint8_t> string_table;
  std::unordered_map<std::string, uint32_t> string_offsets;
  auto add_string = [&](const std::string& value, uint32_t& offset) {
    const auto existing = string_offsets.find(value);
    if (existing != string_offsets.end()) {
      offset = existing->second;
      return true;
    }
    if (string_table.size() + value.size() + 1 > std::numeric_limits<uint32_t>::max()) {
      return false;
    }
    offset = static_cast<uint32_t>(string_table.size());
    string_table.insert(string_table.end(), value.begin(), value.end());
    string_table.push_back(0);
    string_offsets.emplace(value, offset);
    return true;
  };

  struct EncodedEntry {
    uint32_t path_offset;
    uint32_t active;
    uint32_t payload_offset;
    uint32_t payload_size;
    uint32_t alternate_size;
    uint32_t resource_type_offset;
  };
  std::vector<EncodedEntry> encoded_entries;
  encoded_entries.reserve(merged_entry_indices.size());
  for (const FbrbEntry& entry : merged_entries) {
    if (!entry.active) {
      continue;
    }
    EncodedEntry encoded{};
    if (!add_string(entry.path, encoded.path_offset) ||
        !add_string(entry.resource_type, encoded.resource_type_offset)) {
      error = "package overlay string table exceeds 4 GiB: " + group.source.manifest_path;
      return false;
    }
    if (uint64_t(entry.payload_base) + entry.payload_offset >
        std::numeric_limits<uint32_t>::max()) {
      error = "package overlay entry offset exceeds 4 GiB: " + group.source.manifest_path;
      return false;
    }
    encoded.active = entry.active;
    encoded.payload_offset = entry.payload_base + entry.payload_offset;
    encoded.payload_size = entry.payload_size;
    encoded.alternate_size = entry.alternate_size;
    encoded_entries.push_back(encoded);
  }

  if (encoded_entries.size() > std::numeric_limits<uint32_t>::max()) {
    error = "package overlay has too many entries: " + group.source.manifest_path;
    return false;
  }

  std::vector<uint8_t> metadata;
  const uint64_t metadata_size = 8 + string_table.size() + 4 + encoded_entries.size() * 24 + 5;
  if (metadata_size > kMaximumMetadataSize) {
    error = "package overlay metadata exceeds the supported size: " + group.source.manifest_path;
    return false;
  }
  metadata.reserve(static_cast<size_t>(metadata_size));
  AppendU32BigEndian(metadata, kFbrbVersion);
  AppendU32BigEndian(metadata, static_cast<uint32_t>(string_table.size()));
  metadata.insert(metadata.end(), string_table.begin(), string_table.end());
  AppendU32BigEndian(metadata, static_cast<uint32_t>(encoded_entries.size()));
  for (const EncodedEntry& entry : encoded_entries) {
    AppendU32BigEndian(metadata, entry.path_offset);
    AppendU32BigEndian(metadata, entry.active);
    AppendU32BigEndian(metadata, entry.payload_offset);
    AppendU32BigEndian(metadata, entry.payload_size);
    AppendU32BigEndian(metadata, entry.alternate_size);
    AppendU32BigEndian(metadata, entry.resource_type_offset);
  }
  metadata.push_back(1);
  AppendU32BigEndian(metadata, static_cast<uint32_t>(payload_base));

  std::string gzip_error;
  if (!CompressGzip(metadata, overlay.compressed_metadata, gzip_error)) {
    error = "cannot compress package overlay metadata for '" + group.source.manifest_path +
            "': " + gzip_error;
    return false;
  }

  uint64_t fingerprint = 14695981039346656037ULL;
  HashString(fingerprint, "bfbc2-package-overlay-v1");
  HashString(fingerprint, FoldAsciiCase(group.source.relative_path));
  HashBytes(fingerprint, overlay.compressed_metadata);
  for (const FbrbArchive& archive : overlay.archives) {
    HashString(fingerprint, FoldAsciiCase(archive.path.generic_string()));
    HashU64(fingerprint, archive.file_size);
    HashU64(fingerprint, static_cast<uint64_t>(archive.last_write_time));
  }
  std::ostringstream filename;
  filename << "overlay-" << std::hex << std::setw(16) << std::setfill('0') << fingerprint
           << ".fbrb";
  overlay.cache_filename = filename.str();
  return true;
}

bool CacheMatches(const std::filesystem::path& path, const PackageOverlay& overlay, bool& matches,
                  std::string& error) {
  matches = false;
  bool is_regular = false;
  if (!IsRegularFile(path, is_regular, error) || !is_regular) {
    return error.empty();
  }

  uint64_t expected_size = 8 + overlay.compressed_metadata.size();
  for (const FbrbArchive& archive : overlay.archives) {
    if (archive.stored_payload_size > std::numeric_limits<uint64_t>::max() - expected_size) {
      error = "package overlay cache size overflows";
      return false;
    }
    expected_size += archive.stored_payload_size;
  }

  std::error_code filesystem_error;
  const uintmax_t actual_size = std::filesystem::file_size(path, filesystem_error);
  if (filesystem_error) {
    error = "cannot inspect package overlay cache '" + path.string() +
            "': " + filesystem_error.message();
    return false;
  }
  if (actual_size != expected_size) {
    return true;
  }

  std::ifstream input(path, std::ios::binary);
  if (!input) {
    error = "cannot open package overlay cache: " + path.string();
    return false;
  }
  std::vector<uint8_t> prefix(8 + overlay.compressed_metadata.size());
  input.read(reinterpret_cast<char*>(prefix.data()), prefix.size());
  if (!input || std::string_view(reinterpret_cast<const char*>(prefix.data()), 4) != "FbRB" ||
      LoadU32BigEndian(prefix, 4) != overlay.compressed_metadata.size() ||
      !std::equal(overlay.compressed_metadata.begin(), overlay.compressed_metadata.end(),
                  prefix.begin() + 8)) {
    return true;
  }

  matches = true;
  return true;
}

bool CopyStoredPayload(std::ofstream& output, const FbrbArchive& archive, std::string& error) {
  std::ifstream input(archive.path, std::ios::binary);
  if (!input) {
    error = "cannot reopen FbRB archive: " + archive.path.string();
    return false;
  }
  if (archive.stored_payload_offset >
      static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max())) {
    error = "FbRB payload offset exceeds host stream limits: " + archive.path.string();
    return false;
  }
  input.seekg(static_cast<std::streamoff>(archive.stored_payload_offset));
  if (!input) {
    error = "cannot seek to FbRB payload: " + archive.path.string();
    return false;
  }

  std::vector<char> buffer(1024 * 1024);
  uint64_t remaining = archive.stored_payload_size;
  while (remaining != 0) {
    const size_t chunk = static_cast<size_t>(std::min<uint64_t>(remaining, buffer.size()));
    input.read(buffer.data(), chunk);
    if (input.gcount() != static_cast<std::streamsize>(chunk)) {
      error = "FbRB payload is truncated while copying: " + archive.path.string();
      return false;
    }
    output.write(buffer.data(), chunk);
    if (!output) {
      error = "cannot write package overlay payload";
      return false;
    }
    remaining -= chunk;
  }
  return true;
}

bool MaterializeOverlay(const std::filesystem::path& cache_directory, const PackageOverlay& overlay,
                        std::string& error) {
  std::error_code filesystem_error;
  std::filesystem::create_directories(cache_directory, filesystem_error);
  if (filesystem_error) {
    error = "cannot create package overlay cache '" + cache_directory.string() +
            "': " + filesystem_error.message();
    return false;
  }

  const std::filesystem::path output_path = cache_directory / overlay.cache_filename;
  bool cache_matches = false;
  if (!CacheMatches(output_path, overlay, cache_matches, error)) {
    return false;
  }
  if (cache_matches) {
    return true;
  }

  const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
  const std::filesystem::path temporary_path =
      output_path.string() + ".tmp-" + std::to_string(nonce);
  std::ofstream output(temporary_path, std::ios::binary | std::ios::trunc);
  if (!output) {
    error = "cannot create package overlay cache: " + temporary_path.string();
    return false;
  }

  const std::array<uint8_t, 4> magic = {'F', 'b', 'R', 'B'};
  output.write(reinterpret_cast<const char*>(magic.data()), magic.size());
  std::array<uint8_t, 4> metadata_size = {
      static_cast<uint8_t>(overlay.compressed_metadata.size() >> 24),
      static_cast<uint8_t>(overlay.compressed_metadata.size() >> 16),
      static_cast<uint8_t>(overlay.compressed_metadata.size() >> 8),
      static_cast<uint8_t>(overlay.compressed_metadata.size())};
  output.write(reinterpret_cast<const char*>(metadata_size.data()), metadata_size.size());
  output.write(reinterpret_cast<const char*>(overlay.compressed_metadata.data()),
               overlay.compressed_metadata.size());
  if (!output) {
    error = "cannot write package overlay metadata";
  }
  for (const FbrbArchive& archive : overlay.archives) {
    if (!error.empty() || !CopyStoredPayload(output, archive, error)) {
      break;
    }
  }
  output.close();
  if (!error.empty() || !output) {
    std::error_code cleanup_error;
    std::filesystem::remove(temporary_path, cleanup_error);
    if (error.empty()) {
      error = "cannot finalize package overlay cache: " + temporary_path.string();
    }
    return false;
  }

  std::filesystem::rename(temporary_path, output_path, filesystem_error);
  if (!filesystem_error) {
    return true;
  }

  if (!CacheMatches(output_path, overlay, cache_matches, error)) {
    std::error_code cleanup_error;
    std::filesystem::remove(temporary_path, cleanup_error);
    return false;
  }
  if (cache_matches) {
    filesystem_error.clear();
    std::filesystem::remove(temporary_path, filesystem_error);
    if (filesystem_error) {
      error = "cannot remove redundant temporary package overlay '" + temporary_path.string() +
              "': " + filesystem_error.message();
      return false;
    }
    return true;
  }

  std::filesystem::remove(output_path, filesystem_error);
  if (filesystem_error) {
    std::error_code cleanup_error;
    std::filesystem::remove(temporary_path, cleanup_error);
    error = "cannot replace package overlay cache '" + output_path.string() +
            "': " + filesystem_error.message();
    return false;
  }
  std::filesystem::rename(temporary_path, output_path, filesystem_error);
  if (filesystem_error) {
    std::error_code cleanup_error;
    std::filesystem::remove(temporary_path, cleanup_error);
    error = "cannot install package overlay cache '" + output_path.string() +
            "': " + filesystem_error.message();
    return false;
  }
  return true;
}

bool PlanAliases(const std::filesystem::path& game_data_root,
                 const std::vector<BundleGroup>& groups, std::vector<PackageAlias>& aliases,
                 const std::filesystem::path& cache_directory, size_t& physical_source_count,
                 size_t& overlay_count, std::string& error) {
  physical_source_count = 0;
  overlay_count = 0;

  std::string selected_level = REXCVAR_GET(package_overlay_level);
  std::replace(selected_level.begin(), selected_level.end(), '\\', '/');
  while (!selected_level.empty() && selected_level.back() == '/') {
    selected_level.pop_back();
  }
  PackagePath selected_level_path;
  if (selected_level.empty() ||
      !ParsePackagePath("game:" + selected_level, selected_level_path, error)) {
    error = "invalid --package_overlay_level: " + error;
    return false;
  }
  const std::string overlay_prefix = FoldAsciiCase(selected_level_path.relative_path) + "/";

  for (const BundleGroup& group : groups) {
    bool source_exists = false;
    if (!IsRegularFile(HostPackagePath(game_data_root, group.source.relative_path), source_exists,
                       error)) {
      return false;
    }

    for (const PackagePath& target : group.targets) {
      bool target_exists = false;
      const std::filesystem::path target_path =
          HostPackagePath(game_data_root, target.relative_path);
      if (!IsRegularFile(target_path, target_exists, error)) {
        return false;
      }
      if (!target_exists) {
        error = "package target is missing: " + target_path.string();
        return false;
      }
    }

    if (source_exists) {
      const std::string source_key = FoldAsciiCase(group.source.relative_path);
      if (group.targets.size() > 1 && source_key.starts_with(overlay_prefix)) {
        PackageOverlay overlay;
        if (!BuildOverlayPlan(game_data_root, group, overlay, error) ||
            !MaterializeOverlay(cache_directory, overlay, error)) {
          return false;
        }
        aliases.push_back({GuestPackagePath(group.source.relative_path),
                           std::string(kPackageCacheDevice) + "\\" + overlay.cache_filename});
        ++overlay_count;
        continue;
      }
      ++physical_source_count;
      continue;
    }
    if (group.targets.size() != 1) {
      error = "absent package source '" + group.source.manifest_path + "' has " +
              std::to_string(group.targets.size()) +
              " physical targets and cannot be represented by a file alias";
      return false;
    }

    const PackagePath& target = group.targets.front();
    aliases.push_back(
        {GuestPackagePath(group.source.relative_path), GuestPackagePath(target.relative_path)});
  }
  return true;
}

}  // namespace

bool RegisterPackageManifestAliases(rex::Runtime& runtime) {
  const std::filesystem::path manifest_path = runtime.game_data_root() / "package.mft";

  std::vector<BundleGroup> groups;
  std::string error;
  if (!ParseManifest(manifest_path, groups, error)) {
    REXLOG_ERROR("Cannot use BFBC2 package manifest '{}': {}", manifest_path.string(), error);
    return false;
  }

  std::vector<PackageAlias> aliases;
  size_t physical_source_count = 0;
  size_t overlay_count = 0;
  const std::filesystem::path cache_directory = runtime.cache_root() / kPackageCacheDirectory;
  if (!PlanAliases(runtime.game_data_root(), groups, aliases, cache_directory,
                   physical_source_count, overlay_count, error)) {
    REXLOG_ERROR("Cannot use BFBC2 package manifest '{}': {}", manifest_path.string(), error);
    return false;
  }

  auto* file_system = runtime.file_system();
  if (!file_system) {
    REXLOG_ERROR("Cannot register BFBC2 package aliases without a VFS");
    return false;
  }
  if (overlay_count != 0) {
    auto cache_device = std::make_unique<rex::filesystem::HostPathDevice>(kPackageCacheDevice,
                                                                          cache_directory, true);
    if (!cache_device->Initialize() || !file_system->RegisterDevice(std::move(cache_device))) {
      REXLOG_ERROR("Cannot mount BFBC2 package overlay cache '{}'", cache_directory.string());
      return false;
    }
  }
  for (const PackageAlias& alias : aliases) {
    if (!file_system->RegisterSymbolicLink(alias.source, alias.target)) {
      REXLOG_ERROR("Cannot register BFBC2 package alias '{}' -> '{}'", alias.source, alias.target);
      return false;
    }
  }

  REXLOG_INFO(
      "Registered {} BFBC2 package aliases from {} sources "
      "({} cached overlays for '{}', {} sources already physical)",
      aliases.size(), groups.size(), overlay_count, REXCVAR_GET(package_overlay_level),
      physical_source_count);
  return true;
}

}  // namespace bfbc2
