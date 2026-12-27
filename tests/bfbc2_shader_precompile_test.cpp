#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "bfbc2_fbrb.h"
#include "bfbc2_gzip.h"
#include "bfbc2_shader_precompile.h"

#include <rex/hash.h>

namespace {

using bfbc2::PipelineRecord;
using bfbc2::ShaderPrepareStatus;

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

constexpr uint32_t kFloat2 = 0x2C23A5;
constexpr uint32_t kFloat3 = 0x2A23B9;
constexpr uint32_t kHalf4 = 0x1A2360;
constexpr uint32_t kFirst = 1u << 20;
constexpr uint32_t kLast = 1u << 21;

void AppendU32(std::vector<uint8_t> &bytes, uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8) {
    bytes.push_back(uint8_t(value >> shift));
  }
}

struct TestDirectory {
  std::filesystem::path path =
      std::filesystem::temp_directory_path() /
      ("bfbc2-shader-precompile-test-" +
       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

  TestDirectory() { std::filesystem::create_directories(path); }
  ~TestDirectory() {
    std::error_code error;
    std::filesystem::remove_all(path, error);
  }
};

uint32_t Input(uint32_t instruction, uint32_t usage, uint32_t usage_index, uint32_t flags) {
  return instruction | usage << 12 | usage_index << 16 | flags;
}

// An unbound fetch as the shader compiler writes it: vertex index in r0.x.
std::array<uint32_t, 3> Fetch(uint32_t destination, uint32_t swizzle) {
  return {95u / 3 << 20 | 95u % 3 << 25 | destination << 12, swizzle, 0};
}

struct DecodedFetch {
  uint32_t destination, constant, prefetch, swizzle, format, stride, offset;
  bool is_signed, is_integer, is_mini;
};

DecodedFetch Decode(const std::vector<uint32_t> &ucode, size_t instruction) {
  const uint32_t *dwords = &ucode[instruction * 3];
  return {dwords[0] >> 12 & 63,
          (dwords[0] >> 20 & 31) * 3 + (dwords[0] >> 25 & 3),
          dwords[0] >> 27 & 7,
          dwords[1] & 0xFFF,
          dwords[1] >> 16 & 63,
          dwords[2] & 0xFF,
          dwords[2] >> 8 & 0x7FFFFF,
          (dwords[1] >> 12 & 1) != 0,
          (dwords[1] >> 13 & 1) != 0,
          (dwords[1] >> 30 & 1) != 0};
}

std::vector<uint32_t> MakeFetches(const std::vector<std::array<uint32_t, 3>> &fetches) {
  std::vector<uint32_t> ucode = {0x1003, 0x1200, 0xC2000000};
  for (const auto &fetch : fetches) {
    ucode.insert(ucode.end(), fetch.begin(), fetch.end());
  }
  return ucode;
}

bool TestSortsAndPrefetches() {
  // The texture coordinate is fetched first, but is later in the vertex.
  std::vector<uint32_t> ucode = MakeFetches({Fetch(1, 07710), Fetch(2, 05210)});
  const std::vector<bfbc2::XenonVertexElement> elements = {
      {0, 0, kHalf4, 0, 5, 0}, {0, 8, kFloat2, 0, 5, 1}, {0, 16, kFloat2, 0, 5, 2}};
  const std::array inputs = {Input(1, 5, 1, kFirst), Input(2, 5, 0, kLast)};
  CHECK(bfbc2::BindVertexFetches(inputs, elements, ucode));

  const DecodedFetch position = Decode(ucode, 1);
  CHECK(position.destination == 2 && !position.is_mini);
  CHECK(position.constant == 95 && position.offset == 0 && position.stride == 6);
  // Dwords 0 to 3 are read, so three more than the first.
  CHECK(position.prefetch == 3);
  // The 8-in-16 swap exchanges x with y and z with w; the constant stays.
  CHECK(position.swizzle == 05301);
  CHECK(position.format == 32 && position.is_signed && position.is_integer);

  const DecodedFetch coordinate = Decode(ucode, 2);
  CHECK(coordinate.destination == 1 && coordinate.is_mini);
  CHECK(coordinate.prefetch == 0 && coordinate.offset == 2 && coordinate.stride == 6);
  CHECK(coordinate.swizzle == 07710 && coordinate.format == 37);
  // The control flow is not a fetch and stays as it is.
  CHECK(ucode[0] == 0x1003 && ucode[1] == 0x1200 && ucode[2] == 0xC2000000);
  return true;
}

bool TestPrefetchWindow() {
  // The third element ends in the ninth dword, past what one fetch can hold.
  std::vector<uint32_t> ucode = MakeFetches({Fetch(1, 05210), Fetch(2, 07710), Fetch(3, 07710)});
  const std::vector<bfbc2::XenonVertexElement> elements = {
      {0, 0, kFloat3, 0, 5, 0}, {0, 24, kFloat2, 0, 5, 1}, {0, 32, kFloat2, 0, 5, 2}};
  const std::array inputs = {Input(1, 5, 0, kFirst), Input(2, 5, 1, 0), Input(3, 5, 2, kLast)};
  CHECK(bfbc2::BindVertexFetches(inputs, elements, ucode));
  CHECK(!Decode(ucode, 1).is_mini && Decode(ucode, 1).prefetch == 7);
  CHECK(Decode(ucode, 2).is_mini && Decode(ucode, 2).offset == 6);
  CHECK(!Decode(ucode, 3).is_mini && Decode(ucode, 3).prefetch == 0);
  CHECK(Decode(ucode, 3).offset == 8 && Decode(ucode, 3).stride == 10);
  return true;
}

bool TestStreamsAndGroups() {
  // Stream 1 is a group of its own and stays before stream 0.
  std::vector<uint32_t> ucode = MakeFetches({Fetch(4, 07710), Fetch(5, 07710)});
  const std::vector<bfbc2::XenonVertexElement> elements = {{0, 0, kFloat2, 0, 5, 0},
                                                           {1, 0, kFloat2, 0, 5, 1}};
  const std::array groups = {Input(1, 5, 1, kFirst | kLast), Input(2, 5, 0, kFirst | kLast)};
  std::vector<uint32_t> separate = ucode;
  CHECK(bfbc2::BindVertexFetches(groups, elements, separate));
  CHECK(Decode(separate, 1).destination == 4 && Decode(separate, 1).constant == 94);
  CHECK(Decode(separate, 2).destination == 5 && Decode(separate, 2).constant == 95);
  CHECK(!Decode(separate, 1).is_mini && !Decode(separate, 2).is_mini);

  // In one group they are sorted by stream.
  const std::array together = {Input(1, 5, 1, kFirst), Input(2, 5, 0, kLast)};
  CHECK(bfbc2::BindVertexFetches(together, elements, ucode));
  CHECK(Decode(ucode, 1).destination == 5 && Decode(ucode, 1).constant == 95);
  CHECK(Decode(ucode, 2).destination == 4 && Decode(ucode, 2).constant == 94);
  return true;
}

bool TestRejectsUnknownDeclarations() {
  const std::vector<uint32_t> original = MakeFetches({Fetch(1, 07710)});
  std::vector<uint32_t> ucode = original;
  const std::array inputs = {Input(1, 5, 0, kFirst | kLast)};
  const std::vector<bfbc2::XenonVertexElement> other_usage = {{0, 0, kFloat2, 0, 5, 3}};
  CHECK(!bfbc2::BindVertexFetches(inputs, other_usage, ucode));
  const std::vector<bfbc2::XenonVertexElement> other_format = {{0, 0, 0x2C2380, 0, 5, 0}};
  CHECK(!bfbc2::BindVertexFetches(inputs, other_format, ucode));
  const std::vector<bfbc2::XenonVertexElement> elements = {{0, 0, kFloat2, 0, 5, 0}};
  const std::array outside = {Input(2, 5, 0, kFirst | kLast)};
  CHECK(!bfbc2::BindVertexFetches(outside, elements, ucode));
  CHECK(ucode == original);
  return true;
}

std::vector<uint8_t> GuestBytes(const std::vector<uint32_t> &ucode) {
  std::vector<uint8_t> bytes;
  for (uint32_t dword : ucode) {
    AppendU32(bytes, dword);
  }
  return bytes;
}

std::vector<uint8_t> MakeContainer(bool pixel, const std::vector<uint32_t> &ucode,
                                   const std::vector<uint32_t> &inputs) {
  constexpr uint32_t kTableField = 28;
  constexpr uint32_t kInfo = kTableField + 4 + 0x1C;
  const uint32_t data = kInfo + 0x28 + uint32_t(inputs.size()) * 4;
  std::vector<uint8_t> bytes;
  AppendU32(bytes, pixel ? 0x102A1100 : 0x102A1101);
  AppendU32(bytes, data);
  AppendU32(bytes, uint32_t(ucode.size()) * 4);
  AppendU32(bytes, 0);
  AppendU32(bytes, kTableField);
  AppendU32(bytes, 0);
  AppendU32(bytes, kInfo);
  // An empty constant table.
  AppendU32(bytes, 0x1C);
  AppendU32(bytes, 0x1C);
  for (int index = 0; index < 6; ++index) {
    AppendU32(bytes, 0);
  }
  AppendU32(bytes, 0);
  AppendU32(bytes, uint32_t(ucode.size()) * 4);
  bytes.insert(bytes.end(), 0x1C - 8, 0);
  AppendU32(bytes, uint32_t(inputs.size()));
  bytes.insert(bytes.end(), 8, 0);
  for (uint32_t input : inputs) {
    AppendU32(bytes, input);
  }
  const std::vector<uint8_t> code = GuestBytes(ucode);
  bytes.insert(bytes.end(), code.begin(), code.end());
  return bytes;
}

bool WritePackage(const std::filesystem::path &path,
                  const std::vector<std::pair<std::string, std::vector<uint8_t>>> &entries) {
  std::vector<uint8_t> strings = {'R', 'e', 's', 0};
  std::vector<uint8_t> table;
  std::vector<uint8_t> payload;
  for (const auto &[name, bytes] : entries) {
    AppendU32(table, uint32_t(strings.size()));
    AppendU32(table, bfbc2::kFbrbActiveEntry);
    AppendU32(table, uint32_t(payload.size()));
    AppendU32(table, uint32_t(bytes.size()));
    AppendU32(table, uint32_t(bytes.size()));
    AppendU32(table, 0);
    strings.insert(strings.end(), name.begin(), name.end());
    strings.push_back(0);
    payload.insert(payload.end(), bytes.begin(), bytes.end());
  }
  std::vector<uint8_t> metadata;
  AppendU32(metadata, bfbc2::kFbrbVersion);
  AppendU32(metadata, uint32_t(strings.size()));
  metadata.insert(metadata.end(), strings.begin(), strings.end());
  AppendU32(metadata, uint32_t(entries.size()));
  metadata.insert(metadata.end(), table.begin(), table.end());
  metadata.push_back(0);
  AppendU32(metadata, uint32_t(payload.size()));
  std::vector<uint8_t> compressed;
  std::string error;
  CHECK(bfbc2::CompressGzip(metadata, compressed, error));
  std::vector<uint8_t> file = {'F', 'b', 'R', 'B'};
  AppendU32(file, uint32_t(compressed.size()));
  file.insert(file.end(), compressed.begin(), compressed.end());
  file.insert(file.end(), payload.begin(), payload.end());
  std::filesystem::create_directories(path.parent_path());
  CHECK(bfbc2::WriteBinaryFile(path, file, error));
  return true;
}

PipelineRecord MakePipeline(uint64_t vertex_hash, uint64_t pixel_hash, uint8_t state) {
  PipelineRecord record;
  std::memcpy(record.bytes.data() + 8, &vertex_hash, 8);
  std::memcpy(record.bytes.data() + 24, &pixel_hash, 8);
  record.bytes[40] = state;
  const uint64_t hash = XXH3_64bits(record.bytes.data() + 8, PipelineRecord::kSize - 8);
  std::memcpy(record.bytes.data(), &hash, 8);
  return record;
}

bfbc2::PipelineList MakeList(std::vector<PipelineRecord> pipelines) {
  bfbc2::PipelineList list;
  list.shader_header = {'X', 'E', 'S', 'H', 1, 2, 3, 4};
  list.pipeline_header = {'X', 'E', 'P', 'S', 'D', 'X', 'R', 'T', 5, 6, 7, 8};
  list.pipelines = std::move(pipelines);
  return list;
}

bool TestPipelineListFormat() {
  const bfbc2::PipelineList list = MakeList({MakePipeline(1, 2, 3), MakePipeline(4, 0, 5)});
  const std::vector<uint8_t> bytes = bfbc2::SerializePipelineList(list);
  bfbc2::PipelineList parsed;
  std::string error;
  CHECK(bfbc2::ParsePipelineList(bytes, parsed, error));
  CHECK(parsed.shader_header == list.shader_header);
  CHECK(parsed.pipeline_header == list.pipeline_header);
  CHECK(parsed.pipelines.size() == 2);
  CHECK(parsed.pipelines[0].vertex_shader_hash() == 1);
  CHECK(parsed.pipelines[0].pixel_shader_hash() == 2);
  CHECK(parsed.pipelines[1].bytes == list.pipelines[1].bytes);

  std::vector<uint8_t> damaged = bytes;
  damaged[60] ^= 1;
  CHECK(!bfbc2::ParsePipelineList(damaged, parsed, error) && !error.empty());
  damaged = bytes;
  damaged.pop_back();
  CHECK(!bfbc2::ParsePipelineList(damaged, parsed, error));
  CHECK(!bfbc2::ParsePipelineList({}, parsed, error));
  return true;
}

struct Fixture {
  TestDirectory directory;
  bfbc2::ShaderPrepareOptions options;
  std::vector<uint32_t> pixel_ucode = {0x1001, 0x1200, 0xC4000000, 0xAABBCCDD, 1, 2};
  std::vector<uint32_t> vertex_ucode;
  uint64_t pixel_hash = 0;
  uint64_t vertex_hash = 0;
  std::filesystem::path storage;

  bool Create() {
    // A shared vertex shader, whose declaration is not in the package.
    const std::vector<uint32_t> unbound = MakeFetches({Fetch(1, 05210), Fetch(0, 07710)});
    const std::vector<uint32_t> inputs = {Input(1, 0, 0, kFirst), Input(2, 5, 0, kLast)};
    vertex_ucode = unbound;
    CHECK(bfbc2::BindVertexFetches(
        inputs,
        std::vector<bfbc2::XenonVertexElement>{{0, 0, kFloat3, 0, 0, 0}, {0, 12, kFloat2, 0, 5, 0}},
        vertex_ucode));
    pixel_hash = bfbc2::HashGuestUcode(GuestBytes(pixel_ucode));
    vertex_hash = bfbc2::HashGuestUcode(GuestBytes(vertex_ucode));

    options.game_data_root = directory.path / "game";
    options.cache_root = directory.path / "cache";
    options.list_path = directory.path / bfbc2::kPipelineListFileName;
    options.title_id = 0x454108A8;
    options.scale_x = 2;
    options.scale_y = 2;
    storage = options.cache_root / "shaders" / "shareable";
    const std::filesystem::path packages = options.game_data_root / "dist" / "xenon";
    CHECK(WritePackage(packages / "async" / "startup-00.fbrb",
                       {{"systems/shader/vs.res", MakeContainer(false, unbound, inputs)},
                        {"systems/other.res", {1, 2, 3}}}));
    CHECK(WritePackage(packages / "levels" / "SP_01" / "level-00.fbrb",
                       {{"levels/shaders/ps.res", MakeContainer(true, pixel_ucode, {})}}));
    return WriteList({MakePipeline(vertex_hash, pixel_hash, 1), MakePipeline(vertex_hash, 0, 2),
                      MakePipeline(vertex_hash, 12345, 3)});
  }

  bool WriteList(std::vector<PipelineRecord> pipelines) {
    std::string error;
    return bfbc2::WriteBinaryFile(
        options.list_path, bfbc2::SerializePipelineList(MakeList(std::move(pipelines))), error);
  }

  bfbc2::ShaderPrepareResult Prepare() {
    bfbc2::ShaderPrepareProgress progress;
    return bfbc2::PrepareShaderStorage(options, progress);
  }

  bool ReadStorage(bfbc2::GuestShaderMap &shaders, std::vector<PipelineRecord> &pipelines) {
    std::vector<uint8_t> bytes;
    bfbc2::ShaderFileHeader shader_header;
    bfbc2::PipelineFileHeader pipeline_header;
    size_t valid_size = 0;
    CHECK(bfbc2::ReadBinaryFile(storage / "454108A8.scale2x2.xsh", bytes));
    CHECK(bfbc2::ParseShaderFile(bytes, shader_header, shaders, valid_size));
    CHECK(valid_size == bytes.size());
    CHECK(bfbc2::ReadBinaryFile(storage / "454108A8.scale2x2.rtv.d3d12.xpso", bytes));
    CHECK(bfbc2::ParsePipelineFile(bytes, pipeline_header, pipelines));
    CHECK(bytes.size() == 12 + pipelines.size() * PipelineRecord::kSize);
    const bfbc2::PipelineList list = MakeList({});
    CHECK(shader_header == list.shader_header && pipeline_header == list.pipeline_header);
    return true;
  }
};

bool TestPreparesFromGameFiles() {
  Fixture fixture;
  CHECK(fixture.Create());
  const bfbc2::ShaderPrepareResult result = fixture.Prepare();
  for (const std::string &warning : result.warnings) {
    std::fprintf(stderr, "warning: %s\n", warning.c_str());
  }
  CHECK(result.status == ShaderPrepareStatus::kPrepared);
  CHECK(result.warnings.empty());
  CHECK(result.listed_pipelines == 3 && result.added_pipelines == 2);
  CHECK(result.added_shaders == 2 && result.missing_pipelines == 1);

  bfbc2::GuestShaderMap shaders;
  std::vector<PipelineRecord> pipelines;
  CHECK(fixture.ReadStorage(shaders, pipelines));
  CHECK(shaders.size() == 2 && pipelines.size() == 2);
  CHECK(shaders.at(fixture.pixel_hash).pixel);
  CHECK(shaders.at(fixture.pixel_hash).ucode == GuestBytes(fixture.pixel_ucode));
  CHECK(!shaders.at(fixture.vertex_hash).pixel);
  CHECK(shaders.at(fixture.vertex_hash).ucode == GuestBytes(fixture.vertex_ucode));

  // The next start has nothing to do, until the list or the cache changes.
  CHECK(fixture.Prepare().status == ShaderPrepareStatus::kAlreadyPrepared);
  CHECK(fixture.WriteList({MakePipeline(fixture.vertex_hash, 0, 9)}));
  const bfbc2::ShaderPrepareResult changed = fixture.Prepare();
  CHECK(changed.status == ShaderPrepareStatus::kPrepared);
  CHECK(changed.added_pipelines == 1 && changed.added_shaders == 0);
  CHECK(fixture.ReadStorage(shaders, pipelines));
  CHECK(shaders.size() == 2 && pipelines.size() == 3);
  std::filesystem::remove_all(fixture.options.cache_root);
  CHECK(fixture.Prepare().added_pipelines == 1);
  return true;
}

bool TestKeepsWhatThePlayerHas() {
  Fixture fixture;
  CHECK(fixture.Create());
  // An earlier session saved a pipeline of its own, then lost power while it
  // wrote the next one.
  const bfbc2::PipelineList list = MakeList({});
  const PipelineRecord own = MakePipeline(fixture.vertex_hash, 777, 7);
  std::vector<uint8_t> bytes(list.pipeline_header.begin(), list.pipeline_header.end());
  bytes.insert(bytes.end(), own.bytes.begin(), own.bytes.end());
  bytes.insert(bytes.end(), 30, 0xEE);
  std::string error;
  std::filesystem::create_directories(fixture.storage);
  const auto pipeline_path = fixture.storage / "454108A8.scale2x2.rtv.d3d12.xpso";
  CHECK(bfbc2::WriteBinaryFile(pipeline_path, bytes, error));
  CHECK(fixture.Prepare().status == ShaderPrepareStatus::kPrepared);
  bfbc2::GuestShaderMap shaders;
  std::vector<PipelineRecord> pipelines;
  CHECK(fixture.ReadStorage(shaders, pipelines));
  CHECK(pipelines.size() == 3 && pipelines[0].bytes == own.bytes);

  // Files of another ReXGlue version are not touched.
  std::filesystem::remove_all(fixture.options.cache_root);
  std::filesystem::create_directories(fixture.storage);
  bytes[8] ^= 0xFF;
  CHECK(bfbc2::WriteBinaryFile(pipeline_path, bytes, error));
  CHECK(fixture.Prepare().status == ShaderPrepareStatus::kVersionMismatch);
  std::vector<uint8_t> after;
  CHECK(bfbc2::ReadBinaryFile(pipeline_path, after) && after == bytes);
  return true;
}

bool TestStopsAndFails() {
  Fixture fixture;
  CHECK(fixture.Create());
  for (const bool from_host : {false, true}) {
    bfbc2::ShaderPrepareProgress progress;
    std::atomic<bool> host_stop{true};
    if (from_host) {
      progress.host_stop = &host_stop;
    } else {
      progress.stop_requested = true;
    }
    CHECK(bfbc2::PrepareShaderStorage(fixture.options, progress).status ==
          ShaderPrepareStatus::kStopped);
    CHECK(std::filesystem::is_empty(fixture.storage));
  }
  std::string error;
  CHECK(bfbc2::WriteBinaryFile(fixture.options.list_path, std::vector<uint8_t>(100, 1), error));
  const bfbc2::ShaderPrepareResult failed = fixture.Prepare();
  CHECK(failed.status == ShaderPrepareStatus::kFailed && !failed.error.empty());
  std::filesystem::remove(fixture.options.list_path);
  CHECK(fixture.Prepare().status == ShaderPrepareStatus::kNoList);
  return true;
}

}  // namespace

int main() {
  bool passed = true;
  passed &= TestSortsAndPrefetches();
  passed &= TestPrefetchWindow();
  passed &= TestStreamsAndGroups();
  passed &= TestRejectsUnknownDeclarations();
  passed &= TestPipelineListFormat();
  passed &= TestPreparesFromGameFiles();
  passed &= TestKeepsWhatThePlayerHas();
  passed &= TestStopsAndFails();
  std::puts(passed ? "passed" : "FAILED");
  return passed ? 0 : 1;
}
