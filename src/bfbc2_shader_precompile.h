// bfbc2_recomp - ReXGlue Recompiled Project

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "bfbc2_shader_database.h"

namespace bfbc2 {

// Fills ReXGlue's Direct3D 12 shader storage before the game starts, so the
// pipelines a level needs are built on a loading screen and not during play.
// The pipeline list names the pipelines by shader hash and render state. The
// shaders themselves come from the player's own game files.

// Sets up the vertex fetches of a vertex shader from the game files the way
// the game's Direct3D runtime does when it binds the shader to its vertex
// declaration. The result is the microcode that the GPU, and so the shader
// storage, sees. Fails if the declaration lacks an input or uses a format
// that BFBC2 does not.
bool BindVertexFetches(std::span<const uint32_t> vertex_inputs,
                       std::span<const XenonVertexElement> elements,
                       std::vector<uint32_t> &ucode);

struct GuestShader {
  bool pixel = false;
  // Big-endian microcode, as in guest memory.
  std::vector<uint8_t> ucode;
};

uint64_t HashGuestUcode(std::span<const uint8_t> ucode);

// Shaders by the hash of their microcode.
using GuestShaderMap = std::unordered_map<uint64_t, GuestShader>;

// One record of a ReXGlue .xpso file: the hash of the description, then the
// description, which starts with the vertex shader and names the pixel shader
// (0 for none) at byte 16.
struct PipelineRecord {
  static constexpr size_t kSize = 72;

  std::array<uint8_t, kSize> bytes{};

  uint64_t description_hash() const { return Load(0); }
  uint64_t vertex_shader_hash() const { return Load(8); }
  uint64_t pixel_shader_hash() const { return Load(24); }
  bool IsValid() const;

private:
  uint64_t Load(size_t offset) const;
};

using ShaderFileHeader = std::array<uint8_t, 8>;
using PipelineFileHeader = std::array<uint8_t, 12>;

struct PipelineList {
  // The headers of the storage files the list was made from. ReXGlue discards
  // files of another version, so files with other headers are left alone.
  ShaderFileHeader shader_header{};
  PipelineFileHeader pipeline_header{};
  std::vector<PipelineRecord> pipelines;
};

// The file name of the list, beside the executable.
inline constexpr char kPipelineListFileName[] = "bfbc2_pipeline_list.bin";

bool ParsePipelineList(std::span<const uint8_t> bytes, PipelineList &list,
                       std::string &error);
std::vector<uint8_t> SerializePipelineList(const PipelineList &list);

// The records before the first damaged one, which is where ReXGlue also stops.
// Fails if the header is not complete.
bool ParsePipelineFile(std::span<const uint8_t> bytes,
                       PipelineFileHeader &header,
                       std::vector<PipelineRecord> &pipelines);
bool ParseShaderFile(std::span<const uint8_t> bytes, ShaderFileHeader &header,
                     GuestShaderMap &shaders, size_t &valid_size);

bool ReadBinaryFile(const std::filesystem::path &path,
                    std::vector<uint8_t> &bytes);
// Replaces the file in one step, so a crash cannot leave half of it.
bool WriteBinaryFile(const std::filesystem::path &path,
                     std::span<const uint8_t> bytes, std::string &error);

// Shared with the loading screen.
struct ShaderPrepareProgress {
  std::atomic<uint32_t> packages_total{0};
  std::atomic<uint32_t> packages_done{0};
  std::atomic<bool> stop_requested{false};
  // Optional second stop flag, for the shutdown of the host application.
  const std::atomic<bool> *host_stop = nullptr;

  bool ShouldStop() const {
    return stop_requested.load() || (host_stop && host_stop->load());
  }
};

// Collects the wanted shaders from the game's level packages and the shared
// startup package. Stops once all of them are found.
GuestShaderMap FindGuestShaders(const std::filesystem::path &game_data_root,
                                const std::unordered_set<uint64_t> &wanted,
                                ShaderPrepareProgress &progress,
                                std::vector<std::string> &warnings);

struct ShaderPrepareOptions {
  std::filesystem::path list_path;
  std::filesystem::path game_data_root;
  std::filesystem::path cache_root;
  uint32_t title_id = 0;
  uint32_t scale_x = 1;
  uint32_t scale_y = 1;
};

enum class ShaderPrepareStatus {
  // The shader storage now holds what the list and the game files allow.
  kPrepared,
  // An earlier start already did it for this list and render scale.
  kAlreadyPrepared,
  kNoList,
  // The storage files are from another ReXGlue version than the list.
  kVersionMismatch,
  // A stop was requested; the next start tries again.
  kStopped,
  kFailed,
};

struct ShaderPrepareResult {
  ShaderPrepareStatus status = ShaderPrepareStatus::kFailed;
  size_t listed_pipelines = 0;
  size_t added_pipelines = 0;
  size_t added_shaders = 0;
  // Listed pipelines whose shaders the game files do not have.
  size_t missing_pipelines = 0;
  std::vector<std::string> warnings;
  std::string error;
};

ShaderPrepareResult PrepareShaderStorage(const ShaderPrepareOptions &options,
                                         ShaderPrepareProgress &progress);

} // namespace bfbc2
