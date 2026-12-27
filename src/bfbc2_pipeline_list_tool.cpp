// bfbc2_recomp - ReXGlue Recompiled Project
//
// Builds bfbc2_pipeline_list.bin for a release from the maintainer's own
// Direct3D 12 shader storage. The list holds pipeline descriptions (shader
// hashes and render state) and no shader code. Pipelines whose shaders cannot
// be found in the game files are left out, because a player's first start
// could not prepare them either.

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "bfbc2_shader_precompile.h"

namespace {

constexpr std::string_view kPipelineFileSuffix = ".rtv.d3d12.xpso";

int Fail(const std::string &message) {
  std::fprintf(stderr, "error: %s\n", message.c_str());
  return 1;
}

}  // namespace

int main(int argc, char **argv) {
  std::filesystem::path game_data_root;
  std::filesystem::path output;
  std::vector<std::filesystem::path> storage_folders;
  for (int index = 1; index + 1 < argc; index += 2) {
    const std::string_view name = argv[index];
    if (name == "--game") {
      game_data_root = argv[index + 1];
    } else if (name == "--storage") {
      storage_folders.emplace_back(argv[index + 1]);
    } else if (name == "--output") {
      output = argv[index + 1];
    } else {
      return Fail("unknown option " + std::string(name));
    }
  }
  if (argc % 2 == 0 || game_data_root.empty() || output.empty() ||
      storage_folders.empty()) {
    return Fail("usage: bfbc2_pipeline_list_tool --game <extracted game folder> "
                "--storage <cache/shaders/shareable folder> [--storage ...] "
                "--output <list file>");
  }

  bfbc2::PipelineList list;
  bool has_headers = false;
  std::unordered_set<uint64_t> known;
  for (const std::filesystem::path &folder : storage_folders) {
    std::error_code error;
    std::vector<std::filesystem::path> files;
    for (std::filesystem::directory_iterator it(folder, error), end;
         !error && it != end; it.increment(error)) {
      if (it->path().filename().string().ends_with(kPipelineFileSuffix)) {
        files.push_back(it->path());
      }
    }
    if (error) {
      return Fail("cannot read " + folder.string() + ": " + error.message());
    }
    std::sort(files.begin(), files.end());
    for (const std::filesystem::path &file : files) {
      const std::string name = file.filename().string();
      const std::filesystem::path shader_file =
          folder / (name.substr(0, name.size() - kPipelineFileSuffix.size()) + ".xsh");
      std::vector<uint8_t> bytes;
      bfbc2::ShaderFileHeader shader_header{};
      bfbc2::PipelineFileHeader pipeline_header{};
      bfbc2::GuestShaderMap shaders;
      std::vector<bfbc2::PipelineRecord> pipelines;
      size_t valid_size = 0;
      if (!bfbc2::ReadBinaryFile(shader_file, bytes) ||
          !bfbc2::ParseShaderFile(bytes, shader_header, shaders, valid_size) ||
          !bfbc2::ReadBinaryFile(file, bytes) ||
          !bfbc2::ParsePipelineFile(bytes, pipeline_header, pipelines)) {
        return Fail("cannot read " + file.string());
      }
      if (!has_headers) {
        list.shader_header = shader_header;
        list.pipeline_header = pipeline_header;
        has_headers = true;
      } else if (list.shader_header != shader_header ||
                 list.pipeline_header != pipeline_header) {
        return Fail(file.string() + " is from another ReXGlue version than the files before it");
      }
      size_t added = 0;
      for (const bfbc2::PipelineRecord &record : pipelines) {
        if (known.insert(record.description_hash()).second) {
          list.pipelines.push_back(record);
          ++added;
        }
      }
      std::printf("%s: %zu pipelines, %zu new\n", name.c_str(), pipelines.size(), added);
    }
  }
  if (list.pipelines.empty()) {
    return Fail("no Direct3D 12 pipelines in the storage folders");
  }

  std::unordered_set<uint64_t> wanted;
  for (const bfbc2::PipelineRecord &record : list.pipelines) {
    wanted.insert(record.vertex_shader_hash());
    if (record.pixel_shader_hash()) {
      wanted.insert(record.pixel_shader_hash());
    }
  }
  bfbc2::ShaderPrepareProgress progress;
  std::vector<std::string> warnings;
  const bfbc2::GuestShaderMap found =
      bfbc2::FindGuestShaders(game_data_root, wanted, progress, warnings);
  for (const std::string &warning : warnings) {
    std::fprintf(stderr, "warning: %s\n", warning.c_str());
  }
  const size_t before = list.pipelines.size();
  std::erase_if(list.pipelines, [&](const bfbc2::PipelineRecord &record) {
    return !found.contains(record.vertex_shader_hash()) ||
           (record.pixel_shader_hash() && !found.contains(record.pixel_shader_hash()));
  });
  std::printf("%zu of %zu shaders found in %u of %u packages; left out %zu of %zu pipelines\n",
              found.size(), wanted.size(), progress.packages_done.load(),
              progress.packages_total.load(), before - list.pipelines.size(), before);
  if (list.pipelines.empty()) {
    return Fail("the game files have none of the shaders");
  }

  std::error_code error;
  if (output.has_parent_path()) {
    std::filesystem::create_directories(output.parent_path(), error);
  }
  std::string write_error;
  if (!bfbc2::WriteBinaryFile(output, bfbc2::SerializePipelineList(list), write_error)) {
    return Fail(write_error);
  }
  std::printf("%s: %zu pipelines\n", output.string().c_str(), list.pipelines.size());
  return 0;
}
