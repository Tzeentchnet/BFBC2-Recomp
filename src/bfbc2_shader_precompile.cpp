// bfbc2_recomp - ReXGlue Recompiled Project

#include "bfbc2_shader_precompile.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string_view>
#include <thread>
#include <tuple>

#include <rex/hash.h>

#include "bfbc2_fbrb.h"

namespace bfbc2 {
namespace {

constexpr std::array<uint8_t, 8> kListMagic = {'B', 'F', 'B', 'C',
                                               '2', 'P', 'L', '1'};
constexpr size_t kListHeaderSize = kListMagic.size() + 4 + 8 + 12;
constexpr size_t kListChecksumSize = 8;
constexpr size_t kMaximumListPipelines = 1024 * 1024;

// A .xsh record: the microcode hash, then its dword count with the shader type
// in the top bit, then the microcode.
constexpr size_t kShaderRecordHeaderSize = 12;
constexpr uint32_t kPixelShaderBit = 0x80000000;

constexpr size_t kMaximumPayloadSize = size_t(1) << 30;
constexpr unsigned kMaximumScanThreads = 4;

// Vertex declaration types of the shared vertex shaders, whose declarations
// are in the executable and not in the packages.
constexpr uint32_t kDeclFloat2 = 0x2C23A5;
constexpr uint32_t kDeclFloat3 = 0x2A23B9;
constexpr uint32_t kDeclFloat4 = 0x1A23A6;
constexpr uint32_t kDeclColor = 0x182886;
constexpr uint32_t kDeclUByte4N = 0x1A2086;
constexpr uint8_t kDeclUsagePosition = 0;
constexpr uint8_t kDeclUsageTexCoord = 5;
constexpr uint8_t kDeclUsageColor = 10;
constexpr size_t kMaximumGuessedInputs = 6;

constexpr uint32_t kFirstVertexFetchConstant = 95;
// A full vertex fetch can prefetch this many dwords for later mini fetches.
constexpr uint32_t kMaximumPrefetchDwords = 8;

template <typename T> T LoadLittle(const uint8_t *bytes) {
  T value;
  std::memcpy(&value, bytes, sizeof(value));
  return value;
}

template <typename T> void AppendLittle(std::vector<uint8_t> &bytes, T value) {
  const auto *data = reinterpret_cast<const uint8_t *>(&value);
  bytes.insert(bytes.end(), data, data + sizeof(value));
}

// The size of a Xenos vertex format in dwords, or 0 for others.
uint32_t VertexFormatDwords(uint32_t type) {
  switch (type & 0x3F) {
  case 6:  // 8_8_8_8
  case 7:  // 2_10_10_10
  case 16: // 10_11_11
  case 17: // 11_11_10
  case 25: // 16_16
  case 31: // 16_16_FLOAT
  case 33: // 32
  case 36: // 32_FLOAT
    return 1;
  case 26: // 16_16_16_16
  case 32: // 16_16_16_16_FLOAT
  case 34: // 32_32
  case 37: // 32_32_FLOAT
    return 2;
  case 57: // 32_32_32_FLOAT
    return 3;
  case 35: // 32_32_32_32
  case 38: // 32_32_32_32_FLOAT
    return 4;
  default:
    return 0;
  }
}

// The destination swizzle of a fetch, read through the swizzle of the vertex
// element. Selectors from 4 up are constants or "keep".
uint32_t BindSwizzle(uint32_t destination, uint32_t type) {
  const uint32_t element = (type >> 10) & 0xFFF;
  const bool swap_halves = ((type >> 6) & 3) == 1; // 8-in-16 endian swap
  uint32_t result = 0;
  for (uint32_t shift = 0; shift < 12; shift += 3) {
    uint32_t selector = (destination >> shift) & 7;
    if (selector < 4) {
      selector = (element >> (3 * selector)) & 7;
      if (selector < 4 && swap_halves) {
        selector ^= 1;
      }
    }
    result |= selector << shift;
  }
  return result;
}

std::vector<uint8_t> ToGuestBytes(std::span<const uint32_t> ucode) {
  std::vector<uint8_t> bytes;
  bytes.reserve(ucode.size() * 4);
  for (uint32_t dword : ucode) {
    bytes.push_back(uint8_t(dword >> 24));
    bytes.push_back(uint8_t(dword >> 16));
    bytes.push_back(uint8_t(dword >> 8));
    bytes.push_back(uint8_t(dword));
  }
  return bytes;
}

std::string FoldCase(std::string_view text) {
  std::string result(text);
  for (char &c : result) {
    if (c >= 'A' && c <= 'Z') {
      c = char(c - 'A' + 'a');
    }
  }
  return result;
}

class ShaderCollector {
public:
  ShaderCollector(const std::unordered_set<uint64_t> &wanted)
      : wanted_(wanted), complete_(wanted.empty()) {}

  bool complete() const { return complete_.load(std::memory_order_acquire); }

  void AddContainer(std::span<const uint8_t> container,
                    const std::vector<XenonVertexElement> *elements) {
    XenonShaderCode code;
    std::string error;
    if (!ParseXenonShaderCode(container, code, error)) {
      return;
    }
    if ((code.magic & 0xFF) == 0) {
      Offer(true, code.ucode);
    } else if (elements || code.vertex_inputs.empty()) {
      AddVertexShader(code, elements ? *elements
                                     : std::vector<XenonVertexElement>{});
    } else {
      GuessVertexDeclaration(code);
    }
  }

  GuestShaderMap Take() { return std::move(found_); }

private:
  bool Offer(bool pixel, const std::vector<uint32_t> &ucode) {
    std::vector<uint8_t> bytes = ToGuestBytes(ucode);
    const uint64_t hash = HashGuestUcode(bytes);
    if (!wanted_.contains(hash)) {
      return false;
    }
    std::lock_guard lock(mutex_);
    found_.try_emplace(hash, GuestShader{pixel, std::move(bytes)});
    if (found_.size() == wanted_.size()) {
      complete_.store(true, std::memory_order_release);
    }
    return true;
  }

  bool AddVertexShader(const XenonShaderCode &code,
                       const std::vector<XenonVertexElement> &elements) {
    std::vector<uint32_t> ucode = code.ucode;
    return BindVertexFetches(code.vertex_inputs, elements, ucode) &&
           Offer(false, ucode);
  }

  // The shared vertex shaders use one packed stream of the usual types, in
  // input order. The hash of the result tells which of them is right.
  void GuessVertexDeclaration(const XenonShaderCode &code) {
    static constexpr std::array kVectors = {kDeclFloat2, kDeclFloat3,
                                            kDeclFloat4};
    static constexpr std::array kColors = {kDeclUByte4N, kDeclColor};
    const size_t count = code.vertex_inputs.size();
    if (count > kMaximumGuessedInputs) {
      return;
    }
    std::vector<XenonVertexElement> elements(count);
    std::vector<std::span<const uint32_t>> types(count);
    size_t combinations = 1;
    for (size_t index = 0; index < count; ++index) {
      const uint32_t input = code.vertex_inputs[index];
      elements[index].usage = uint8_t((input >> 12) & 0xF);
      elements[index].usage_index = uint8_t((input >> 16) & 0xF);
      switch (elements[index].usage) {
      case kDeclUsagePosition:
      case kDeclUsageTexCoord:
        types[index] = kVectors;
        break;
      case kDeclUsageColor:
        types[index] = kColors;
        break;
      default:
        return;
      }
      combinations *= types[index].size();
    }
    for (size_t combination = 0; combination < combinations; ++combination) {
      size_t remaining = combination;
      uint16_t offset = 0;
      for (size_t index = 0; index < count; ++index) {
        elements[index].type = types[index][remaining % types[index].size()];
        remaining /= types[index].size();
        elements[index].offset = offset;
        offset = uint16_t(offset + VertexFormatDwords(elements[index].type) * 4);
      }
      if (AddVertexShader(code, elements)) {
        return;
      }
    }
  }

  const std::unordered_set<uint64_t> &wanted_;
  std::mutex mutex_;
  GuestShaderMap found_;
  std::atomic<bool> complete_;
};

bool IsShaderContainer(std::span<const uint8_t> bytes) {
  return bytes.size() > 4 && bytes[0] == 0x10 && bytes[1] == 0x2A &&
         bytes[2] == 0x11;
}

bool IsShaderDatabase(std::span<const uint8_t> bytes) {
  constexpr std::array<uint8_t, 5> kStart = {0, 0, 0, 120, 0};
  return bytes.size() > kStart.size() &&
         std::equal(kStart.begin(), kStart.end(), bytes.begin());
}

bool IsShaderEntry(const FbrbEntry &entry) {
  if (!entry.active) {
    return false;
  }
  const std::string path = FoldCase(entry.path);
  return path.ends_with(".res") && path.find("shader") != std::string::npos;
}

bool ScanPackage(const std::filesystem::path &path, ShaderCollector &collector,
                 const ShaderPrepareProgress &progress, std::string &error) {
  FbrbArchive archive;
  if (!ReadFbrbArchiveIndex(path, archive, error)) {
    return false;
  }
  if (std::none_of(archive.entries.begin(), archive.entries.end(),
                   IsShaderEntry)) {
    return true;
  }
  std::vector<uint8_t> payload;
  if (!ReadFbrbPayload(archive, kMaximumPayloadSize, payload, error)) {
    return false;
  }
  for (const FbrbEntry &entry : archive.entries) {
    if (progress.ShouldStop() || collector.complete()) {
      return true;
    }
    if (!IsShaderEntry(entry) || entry.payload_offset > payload.size() ||
        entry.payload_size > payload.size() - entry.payload_offset) {
      continue;
    }
    const std::span<const uint8_t> bytes =
        std::span<const uint8_t>(payload).subspan(entry.payload_offset,
                                                  entry.payload_size);
    if (IsShaderContainer(bytes)) {
      collector.AddContainer(bytes, nullptr);
      continue;
    }
    if (!IsShaderDatabase(bytes)) {
      continue;
    }
    XenonShaderDatabase database;
    if (!ParseXenonShaderDatabase(bytes, database, error)) {
      error = entry.path + ": " + error;
      return false;
    }
    for (const ShaderDatabaseShader &shader : database.vertex_shaders) {
      collector.AddContainer(shader.code, &shader.vertex_elements);
    }
    for (const ShaderDatabaseShader &shader : database.pixel_shaders) {
      collector.AddContainer(shader.code, nullptr);
    }
  }
  return true;
}

// The shared package first, then the campaign, then multiplayer: most likely
// to be needed first, so that the scan can stop early.
std::vector<std::filesystem::path>
FindShaderPackages(const std::filesystem::path &game_data_root) {
  const std::filesystem::path root = game_data_root / "dist" / "xenon";
  std::error_code error;
  std::vector<std::filesystem::path> campaign;
  std::vector<std::filesystem::path> multiplayer;
  for (std::filesystem::directory_iterator it(root / "levels", error), end;
       !error && it != end; it.increment(error)) {
    std::error_code file_error;
    const std::filesystem::path package = it->path() / "level-00.fbrb";
    if (std::filesystem::is_regular_file(package, file_error)) {
      const bool is_campaign =
          FoldCase(it->path().filename().string()).starts_with("sp_");
      (is_campaign ? campaign : multiplayer).push_back(package);
    }
  }
  std::sort(campaign.begin(), campaign.end());
  std::sort(multiplayer.begin(), multiplayer.end());

  std::vector<std::filesystem::path> packages;
  const std::filesystem::path shared = root / "async" / "startup-00.fbrb";
  if (std::filesystem::is_regular_file(shared, error)) {
    packages.push_back(shared);
  }
  packages.insert(packages.end(), campaign.begin(), campaign.end());
  packages.insert(packages.end(), multiplayer.begin(), multiplayer.end());
  return packages;
}

void AppendShaderRecord(std::vector<uint8_t> &bytes, uint64_t hash,
                        const GuestShader &shader) {
  AppendLittle(bytes, hash);
  AppendLittle(bytes, uint32_t(shader.ucode.size() / 4) |
                          (shader.pixel ? kPixelShaderBit : 0));
  bytes.insert(bytes.end(), shader.ucode.begin(), shader.ucode.end());
}

} // namespace

bool BindVertexFetches(std::span<const uint32_t> vertex_inputs,
                       std::span<const XenonVertexElement> elements,
                       std::vector<uint32_t> &ucode) {
  struct Fetch {
    uint32_t stream;
    uint32_t offset; // dwords
    uint32_t instruction;
    uint32_t type;
    uint32_t size; // dwords

    bool operator<(const Fetch &other) const {
      return std::tie(stream, offset, instruction) <
             std::tie(other.stream, other.offset, other.instruction);
    }
  };

  std::unordered_map<uint32_t, uint32_t> strides;
  for (const XenonVertexElement &element : elements) {
    const uint32_t size = VertexFormatDwords(element.type);
    if (!size) {
      return false;
    }
    uint32_t &stride = strides[element.stream];
    stride = std::max(stride, element.offset / 4 + size);
  }

  // The runtime sorts the fetches inside each group of the input table by
  // stream and offset, and keeps the instruction slots.
  std::vector<Fetch> fetches;
  std::vector<uint32_t> slots;
  size_t group_start = 0;
  bool group_open = false;
  const auto close_group = [&] {
    std::sort(fetches.begin() + group_start, fetches.end());
    std::sort(slots.begin() + group_start, slots.end());
    group_start = fetches.size();
    group_open = false;
  };
  for (const uint32_t input : vertex_inputs) {
    const uint32_t instruction = input & 0xFFF;
    const auto element = std::find_if(
        elements.begin(), elements.end(), [&](const XenonVertexElement &e) {
          return e.usage == ((input >> 12) & 0xF) &&
                 e.usage_index == ((input >> 16) & 0xF);
        });
    if (element == elements.end() ||
        element->stream > kFirstVertexFetchConstant ||
        size_t(instruction) * 3 + 3 > ucode.size()) {
      return false;
    }
    const bool starts_group = (input >> 20) & 1;
    if (starts_group || !group_open) {
      close_group();
      group_open = starts_group;
    }
    fetches.push_back({element->stream, element->offset / 4u, instruction,
                       element->type, VertexFormatDwords(element->type)});
    slots.push_back(instruction);
    if ((input >> 21) & 1) {
      close_group();
    }
  }
  close_group();

  const std::vector<uint32_t> source = ucode;
  for (size_t first = 0; first < fetches.size();) {
    // One full fetch, then mini fetches from the dwords that it prefetched.
    const Fetch &full = fetches[first];
    size_t last = first + 1;
    uint32_t end = full.offset + full.size;
    while (last < fetches.size() && fetches[last].stream == full.stream &&
           fetches[last].offset >= full.offset &&
           fetches[last].offset + fetches[last].size - full.offset <=
               kMaximumPrefetchDwords) {
      end = std::max(end, fetches[last].offset + fetches[last].size);
      ++last;
    }
    const uint32_t prefetch =
        last - first > 1 ? end - full.offset - 1 : 0;
    const uint32_t constant = kFirstVertexFetchConstant - full.stream;
    for (size_t index = first; index < last; ++index) {
      const Fetch &fetch = fetches[index];
      const uint32_t *from = &source[size_t(fetch.instruction) * 3];
      uint32_t *to = &ucode[size_t(slots[index]) * 3];
      to[0] = (from[0] & ~0x3FF00000u) | ((constant / 3) << 20) |
              ((constant % 3) << 25) | ((index == first ? prefetch : 0) << 27);
      to[1] = (from[1] & ~0x403F3FFFu) | BindSwizzle(from[1], fetch.type) |
              (((fetch.type >> 8) & 1) << 12) |
              (((fetch.type >> 9) & 1) << 13) | ((fetch.type & 0x3F) << 16) |
              (index == first ? 0u : 1u << 30);
      to[2] = (from[2] & 0x80000000u) | strides[fetch.stream] |
              (fetch.offset << 8);
    }
    first = last;
  }
  return true;
}

uint64_t HashGuestUcode(std::span<const uint8_t> ucode) {
  return XXH3_64bits(ucode.data(), ucode.size());
}

uint64_t PipelineRecord::Load(size_t offset) const {
  return LoadLittle<uint64_t>(bytes.data() + offset);
}

bool PipelineRecord::IsValid() const {
  return XXH3_64bits(bytes.data() + 8, kSize - 8) == description_hash();
}

std::vector<uint8_t> SerializePipelineList(const PipelineList &list) {
  std::vector<uint8_t> bytes(kListMagic.begin(), kListMagic.end());
  AppendLittle(bytes, uint32_t(list.pipelines.size()));
  bytes.insert(bytes.end(), list.shader_header.begin(),
               list.shader_header.end());
  bytes.insert(bytes.end(), list.pipeline_header.begin(),
               list.pipeline_header.end());
  for (const PipelineRecord &record : list.pipelines) {
    bytes.insert(bytes.end(), record.bytes.begin(), record.bytes.end());
  }
  AppendLittle(bytes, uint64_t(XXH3_64bits(bytes.data(), bytes.size())));
  return bytes;
}

bool ParsePipelineList(std::span<const uint8_t> bytes, PipelineList &list,
                       std::string &error) {
  list = {};
  error.clear();
  if (bytes.size() < kListHeaderSize + kListChecksumSize ||
      !std::equal(kListMagic.begin(), kListMagic.end(), bytes.begin())) {
    error = "not a pipeline list";
    return false;
  }
  const size_t count = LoadLittle<uint32_t>(bytes.data() + kListMagic.size());
  if (count > kMaximumListPipelines ||
      bytes.size() != kListHeaderSize + count * PipelineRecord::kSize +
                          kListChecksumSize) {
    error = "the pipeline list has the wrong size";
    return false;
  }
  const size_t body = bytes.size() - kListChecksumSize;
  if (XXH3_64bits(bytes.data(), body) !=
      LoadLittle<uint64_t>(bytes.data() + body)) {
    error = "the pipeline list is damaged";
    return false;
  }
  const uint8_t *cursor = bytes.data() + kListMagic.size() + 4;
  std::memcpy(list.shader_header.data(), cursor, list.shader_header.size());
  cursor += list.shader_header.size();
  std::memcpy(list.pipeline_header.data(), cursor, list.pipeline_header.size());
  cursor += list.pipeline_header.size();
  list.pipelines.resize(count);
  for (PipelineRecord &record : list.pipelines) {
    std::memcpy(record.bytes.data(), cursor, PipelineRecord::kSize);
    cursor += PipelineRecord::kSize;
    if (!record.IsValid()) {
      error = "the pipeline list has a damaged record";
      list = {};
      return false;
    }
  }
  return true;
}

bool ParsePipelineFile(std::span<const uint8_t> bytes,
                       PipelineFileHeader &header,
                       std::vector<PipelineRecord> &pipelines) {
  pipelines.clear();
  if (bytes.size() < header.size()) {
    return false;
  }
  std::memcpy(header.data(), bytes.data(), header.size());
  for (size_t offset = header.size();
       bytes.size() - offset >= PipelineRecord::kSize;
       offset += PipelineRecord::kSize) {
    PipelineRecord record;
    std::memcpy(record.bytes.data(), bytes.data() + offset,
                PipelineRecord::kSize);
    if (!record.IsValid()) {
      break;
    }
    pipelines.push_back(record);
  }
  return true;
}

bool ParseShaderFile(std::span<const uint8_t> bytes, ShaderFileHeader &header,
                     GuestShaderMap &shaders, size_t &valid_size) {
  shaders.clear();
  valid_size = 0;
  if (bytes.size() < header.size()) {
    return false;
  }
  std::memcpy(header.data(), bytes.data(), header.size());
  size_t offset = header.size();
  while (bytes.size() - offset >= kShaderRecordHeaderSize) {
    const uint64_t hash = LoadLittle<uint64_t>(bytes.data() + offset);
    const uint32_t word = LoadLittle<uint32_t>(bytes.data() + offset + 8);
    const size_t size = size_t(word & ~kPixelShaderBit) * 4;
    const size_t start = offset + kShaderRecordHeaderSize;
    if (size > bytes.size() - start ||
        HashGuestUcode(bytes.subspan(start, size)) != hash) {
      break;
    }
    const auto ucode = bytes.subspan(start, size);
    shaders.try_emplace(hash,
                        GuestShader{(word & kPixelShaderBit) != 0,
                                    {ucode.begin(), ucode.end()}});
    offset = start + size;
  }
  valid_size = offset;
  return true;
}

bool ReadBinaryFile(const std::filesystem::path &path,
                    std::vector<uint8_t> &bytes) {
  bytes.clear();
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    return false;
  }
  bytes.assign(std::istreambuf_iterator<char>(input), {});
  return !input.bad();
}

bool WriteBinaryFile(const std::filesystem::path &path,
                     std::span<const uint8_t> bytes, std::string &error) {
  std::filesystem::path temporary = path;
  temporary += ".tmp";
  {
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char *>(bytes.data()),
                 std::streamsize(bytes.size()));
    output.close();
    if (!output) {
      error = "cannot write " + temporary.string();
      return false;
    }
  }
  std::error_code filesystem_error;
  std::filesystem::rename(temporary, path, filesystem_error);
  if (filesystem_error) {
    error = "cannot replace " + path.string() + ": " +
            filesystem_error.message();
    std::filesystem::remove(temporary, filesystem_error);
    return false;
  }
  return true;
}

GuestShaderMap FindGuestShaders(const std::filesystem::path &game_data_root,
                                const std::unordered_set<uint64_t> &wanted,
                                ShaderPrepareProgress &progress,
                                std::vector<std::string> &warnings) {
  const std::vector<std::filesystem::path> packages =
      FindShaderPackages(game_data_root);
  if (packages.empty()) {
    warnings.push_back("no level packages under " + game_data_root.string());
  }
  progress.packages_done.store(0, std::memory_order_relaxed);
  progress.packages_total.store(uint32_t(packages.size()),
                                std::memory_order_relaxed);

  ShaderCollector collector(wanted);
  std::atomic<size_t> next{0};
  std::mutex warnings_mutex;
  const auto work = [&] {
    while (!progress.ShouldStop() && !collector.complete()) {
      const size_t index = next.fetch_add(1);
      if (index >= packages.size()) {
        break;
      }
      std::string error;
      if (!ScanPackage(packages[index], collector, progress, error)) {
        std::lock_guard lock(warnings_mutex);
        warnings.push_back(std::move(error));
      }
      progress.packages_done.fetch_add(1, std::memory_order_relaxed);
    }
  };
  const unsigned thread_count =
      std::clamp(std::thread::hardware_concurrency() / 2, 1u,
                 kMaximumScanThreads);
  std::vector<std::thread> threads;
  for (unsigned index = 1; index < thread_count; ++index) {
    threads.emplace_back(work);
  }
  work();
  for (std::thread &thread : threads) {
    thread.join();
  }
  return collector.Take();
}

ShaderPrepareResult PrepareShaderStorage(const ShaderPrepareOptions &options,
                                         ShaderPrepareProgress &progress) {
  ShaderPrepareResult result;
  std::vector<uint8_t> list_bytes;
  if (!ReadBinaryFile(options.list_path, list_bytes)) {
    result.status = ShaderPrepareStatus::kNoList;
    return result;
  }
  PipelineList list;
  if (!ParsePipelineList(list_bytes, list, result.error)) {
    return result;
  }
  result.listed_pipelines = list.pipelines.size();

  // The file names that ReXGlue's Direct3D 12 pipeline cache uses.
  char title[9];
  std::snprintf(title, sizeof(title), "%08X", options.title_id);
  const std::string stem = std::string(title) + ".scale" +
                           std::to_string(options.scale_x) + "x" +
                           std::to_string(options.scale_y);
  const std::filesystem::path directory =
      options.cache_root / "shaders" / "shareable";
  const std::filesystem::path shader_path = directory / (stem + ".xsh");
  const std::filesystem::path pipeline_path =
      directory / (stem + ".rtv.d3d12.xpso");
  // Names the list that the files were prepared from. It is in the cache, so
  // clearing the cache prepares them again.
  const std::filesystem::path marker_path =
      directory / (stem + ".rtv.d3d12.prepared");
  std::error_code filesystem_error;
  std::filesystem::create_directories(directory, filesystem_error);
  if (filesystem_error) {
    result.error = "cannot create " + directory.string() + ": " +
                   filesystem_error.message();
    return result;
  }

  const std::vector<uint8_t> marker(list_bytes.end() - kListChecksumSize,
                                    list_bytes.end());
  std::vector<uint8_t> bytes;
  if (ReadBinaryFile(marker_path, bytes) && bytes == marker &&
      std::filesystem::is_regular_file(shader_path, filesystem_error) &&
      std::filesystem::is_regular_file(pipeline_path, filesystem_error)) {
    result.status = ShaderPrepareStatus::kAlreadyPrepared;
    return result;
  }

  ShaderFileHeader shader_header = list.shader_header;
  GuestShaderMap stored_shaders;
  std::vector<uint8_t> shader_file;
  size_t shader_file_size = 0;
  if (ReadBinaryFile(shader_path, shader_file) &&
      ParseShaderFile(shader_file, shader_header, stored_shaders,
                      shader_file_size)) {
    shader_file.resize(shader_file_size);
  } else {
    shader_file.assign(shader_header.begin(), shader_header.end());
  }
  PipelineFileHeader pipeline_header = list.pipeline_header;
  std::vector<PipelineRecord> stored_pipelines;
  if (ReadBinaryFile(pipeline_path, bytes)) {
    ParsePipelineFile(bytes, pipeline_header, stored_pipelines);
  }
  if (shader_header != list.shader_header ||
      pipeline_header != list.pipeline_header) {
    result.status = ShaderPrepareStatus::kVersionMismatch;
    return result;
  }

  std::unordered_set<uint64_t> known_pipelines;
  for (const PipelineRecord &record : stored_pipelines) {
    known_pipelines.insert(record.description_hash());
  }
  std::unordered_set<uint64_t> wanted;
  for (const PipelineRecord &record : list.pipelines) {
    for (const uint64_t hash :
         {record.vertex_shader_hash(), record.pixel_shader_hash()}) {
      if (hash && !stored_shaders.contains(hash)) {
        wanted.insert(hash);
      }
    }
  }
  GuestShaderMap found;
  if (!wanted.empty()) {
    found = FindGuestShaders(options.game_data_root, wanted, progress,
                             result.warnings);
  }
  if (progress.ShouldStop()) {
    result.status = ShaderPrepareStatus::kStopped;
    return result;
  }

  for (const PipelineRecord &record : list.pipelines) {
    const auto available = [&](uint64_t hash) {
      return !hash || stored_shaders.contains(hash) || found.contains(hash);
    };
    if (!available(record.vertex_shader_hash()) ||
        !available(record.pixel_shader_hash())) {
      ++result.missing_pipelines;
    } else if (known_pipelines.insert(record.description_hash()).second) {
      stored_pipelines.push_back(record);
      ++result.added_pipelines;
    }
  }
  if (result.added_pipelines) {
    // Shaders first: a pipeline without its shaders is skipped.
    if (!found.empty()) {
      for (const auto &[hash, shader] : found) {
        AppendShaderRecord(shader_file, hash, shader);
      }
      if (!WriteBinaryFile(shader_path, shader_file, result.error)) {
        return result;
      }
      result.added_shaders = found.size();
    }
    bytes.assign(pipeline_header.begin(), pipeline_header.end());
    for (const PipelineRecord &record : stored_pipelines) {
      bytes.insert(bytes.end(), record.bytes.begin(), record.bytes.end());
    }
    if (!WriteBinaryFile(pipeline_path, bytes, result.error)) {
      return result;
    }
  }
  if (!WriteBinaryFile(marker_path, marker, result.error)) {
    return result;
  }
  result.status = ShaderPrepareStatus::kPrepared;
  return result;
}

} // namespace bfbc2
