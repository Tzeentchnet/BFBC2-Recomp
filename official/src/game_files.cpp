// BFBC2 Recomp on the official ReXGlue SDK.

#include "game_files.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <rex/filesystem/file_system.h>
#include <rex/logging/log_category.h>
#include <rex/kernel/title_paths.h>

#include "bfbc2_game_settings.h"
#include "bfbc2_package_plan.h"

namespace bfbc2 {
namespace {

using rex::filesystem::BuildError;
using rex::filesystem::FileAttributes;
using rex::filesystem::FileStat;
using rex::filesystem::FileSystemError;
using rex::filesystem::IFileReader;
using rex::filesystem::IFileSystemProvider;

constexpr std::string_view kGame = "game:";

// The part of a guest path after "game:\".
std::string_view InGame(std::string_view path) {
  return path.substr(kGame.size() + 1);
}

rex::Error Failure(std::string message) {
  return {rex::ErrorCategory::kRuntime, std::move(message)};
}

std::string FoldCase(std::string_view text) {
  std::string result(text);
  std::ranges::transform(result, result.begin(), [](char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
  });
  return result;
}

class TextReader final : public IFileReader {
 public:
  explicit TextReader(std::shared_ptr<const std::string> text) : text_(std::move(text)) {}

  u64 GetSize() const override { return text_->size(); }

  rex::Result<size_t> Read(std::span<u8> buffer, u64 offset) override {
    if (offset >= text_->size()) {
      return size_t{0};
    }
    const size_t count = std::min(buffer.size(), text_->size() - static_cast<size_t>(offset));
    std::memcpy(buffer.data(), text_->data() + offset, count);
    return count;
  }

 private:
  std::shared_ptr<const std::string> text_;
};

class PackageReader final : public IFileReader {
 public:
  explicit PackageReader(std::shared_ptr<const MergedPackage> package)
      : reader_(std::move(package)) {}

  u64 GetSize() const override { return reader_.size(); }

  rex::Result<size_t> Read(std::span<u8> buffer, u64 offset) override {
    size_t bytes_read = 0;
    std::string error;
    if (!reader_.Read(buffer, offset, bytes_read, error)) {
      REXLOG_ERROR("{}", error);
      return std::unexpected(BuildError(FileSystemError::kIO, std::move(error)));
    }
    return bytes_read;
  }

 private:
  MergedPackageReader reader_;
};

// A read only tree of files that are not in the game folder.
class GameOverlay final : public IFileSystemProvider {
 public:
  using OpenFunction = std::function<std::unique_ptr<IFileReader>()>;

  GameOverlay() { nodes_[""] = Node{}; }

  // The path is relative to the game folder, with backslashes.
  void AddFile(std::string_view path, u64 size, OpenFunction open) {
    AddFolderOf(path);
    AddChild(path, Node{{}, size, std::move(open), {}});
  }

  void AddFolderOf(std::string_view path) {
    for (size_t end = path.find('\\'); end != path.npos; end = path.find('\\', end + 1)) {
      AddChild(path.substr(0, end), Node{});
    }
  }

  rex::Result<FileStat> Stat(std::string_view path) override {
    const Node* node = Find(path);
    if (!node) {
      return NotFound(path);
    }
    return Describe(*node);
  }

  rex::Result<std::vector<FileStat>> List(std::string_view path) override {
    const Node* node = Find(path);
    if (!node) {
      return NotFound(path);
    }
    std::vector<FileStat> result;
    for (const std::string& child : node->children) {
      result.push_back(Describe(nodes_.at(child)));
    }
    return result;
  }

  rex::Result<std::unique_ptr<IFileReader>> Open(std::string_view path) override {
    const Node* node = Find(path);
    if (!node || !node->open) {
      return NotFound(path);
    }
    return node->open();
  }

 private:
  struct Node {
    std::string name;
    u64 size = 0;
    OpenFunction open;  // Empty for a folder.
    std::vector<std::string> children;
  };

  static std::unexpected<rex::Error> NotFound(std::string_view path) {
    return std::unexpected(BuildError(FileSystemError::kNotFound,
                                      "'" + std::string(path) + "' is not in the overlay"));
  }

  static FileStat Describe(const Node& node) {
    FileStat stat;
    stat.name = node.name;
    stat.attributes = node.open ? FileAttributes::kNormal : FileAttributes::kDirectory;
    stat.size = node.size;
    return stat;
  }

  const Node* Find(std::string_view path) const {
    const auto node = nodes_.find(FoldCase(path));
    return node == nodes_.end() ? nullptr : &node->second;
  }

  // The folder of the path must exist.
  void AddChild(std::string_view path, Node node) {
    const size_t separator = path.rfind('\\');
    const bool in_root = separator == path.npos;
    const std::string_view folder = in_root ? std::string_view() : path.substr(0, separator);
    const std::string key = FoldCase(path);
    node.name = in_root ? path : path.substr(separator + 1);
    if (nodes_.try_emplace(key, std::move(node)).second) {
      nodes_.at(FoldCase(folder)).children.push_back(key);
    }
  }

  // By path in lower case.
  std::map<std::string, Node> nodes_;
};

rex::Result<std::string> BuildSettings(const std::filesystem::path& game_root,
                                       std::string_view level) {
  std::string source;
  std::string settings;
  std::string error;
  if (!ReadGameSettings(game_root, source, error) ||
      !(level.empty() ? BuildNormalFrontendSettings(source, settings, error)
                      : BuildDirectCampaignSettings(source, level, settings, error))) {
    return std::unexpected(Failure(std::move(error)));
  }
  return settings;
}

// Opens every package under the name that the game uses, so that a name that
// does not work is found here and not when a level fails to load.
rex::Result<void> CheckPackages(rex::filesystem::IFileSystem& files, const PackagePlan& plan) {
  const auto size_of = [&](const std::string& path) -> rex::Result<u64> {
    REX_TRY(const rex::filesystem::Opened opened, files.Open(path, {.require_file = true}));
    return opened.file->GetInfo().size;
  };
  const auto check = [&](const std::string& path, u64 expected) -> rex::Result<void> {
    REX_TRY(const u64 size, size_of(path));
    if (size != expected) {
      return std::unexpected(Failure("'" + path + "' has " + std::to_string(size) +
                                     " bytes instead of " + std::to_string(expected)));
    }
    return rex::Ok();
  };
  for (const PackageAlias& alias : plan.aliases) {
    REX_TRY(const u64 size, size_of(alias.target));
    REX_TRY_VOID(check(alias.source, size));
  }
  for (const MergedPackageAlias& alias : plan.merged_packages) {
    REX_TRY_VOID(check(alias.source, alias.package->size()));
  }
  return rex::Ok();
}

}  // namespace

rex::Result<void> AddGameFiles(rex::kernel::TitleRuntime& title, std::string_view level,
                               bool splash_runs) {
  const std::filesystem::path game_root = title.GetTitlePaths().game_root.Get();
  std::error_code code;
  if (!std::filesystem::is_directory(game_root, code)) {
    return std::unexpected(Failure(
        "Choose the folder with the extracted game files. Disc images are not supported yet."));
  }

  PackagePlan plan;
  std::string error;
  if (!PlanPackages(game_root, {}, "", plan, error)) {
    return std::unexpected(Failure("Cannot use the game's package.mft: " + error));
  }
  for (const std::string& warning : plan.warnings) {
    REXLOG_WARN("A level will not load: {}", warning);
  }
  if (splash_runs) {
    plan.aliases.clear();
    plan.merged_packages.clear();
  }

  auto overlay = std::make_shared<GameOverlay>();
  for (const MergedPackageAlias& alias : plan.merged_packages) {
    overlay->AddFile(InGame(alias.source), alias.package->size(),
                     [package = alias.package] { return std::make_unique<PackageReader>(package); });
  }
  for (const PackageAlias& alias : plan.aliases) {
    // A link can only be opened when its folder exists, and the disc does not
    // have all of them.
    overlay->AddFolderOf(InGame(alias.source));
  }
  REX_TRY(std::string text, BuildSettings(game_root, level));
  const auto settings = std::make_shared<const std::string>(std::move(text));
  overlay->AddFile(kSettingsFileName, settings->size(),
                   [settings] { return std::make_unique<TextReader>(settings); });

  auto& files = title.GetFileSystem();
  REX_TRY_VOID(files.AddVFSOverlay(kGame, {{}, overlay}));
  for (const PackageAlias& alias : plan.aliases) {
    REX_TRY_VOID(files.Link(alias.source, alias.target));
  }
  REX_TRY_VOID(CheckPackages(files, plan));
  REXLOG_INFO("Added {} package names and {} merged level packages; the game starts with {}",
              plan.aliases.size(), plan.merged_packages.size(),
              level.empty() ? std::string_view("the menu") : level);
  return rex::Ok();
}

}  // namespace bfbc2
