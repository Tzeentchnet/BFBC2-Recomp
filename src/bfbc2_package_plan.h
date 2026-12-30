// bfbc2_recomp - ReXGlue Recompiled Project

#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "bfbc2_merged_package.h"

namespace bfbc2 {

struct EffectivePackageSource {
  std::string logical_path;
  std::filesystem::path host_path;
  uint64_t file_size = 0;
  int64_t last_write_time = 0;
  uint64_t revision = 0;
  bool materialized_overlay = false;
};

struct EffectivePackageView {
  uint64_t revision = 0;
  std::vector<EffectivePackageSource> sources;

  const EffectivePackageSource *Find(std::string_view logical_path) const;
};

// The guest device that the cache directory of a plan has to be mounted at.
inline constexpr std::string_view kPackageCacheDevice =
    "\\Device\\Bfbc2PackageCache";

// Both are guest paths. Opening source has to open target.
struct PackageAlias {
  std::string source;
  std::string target;
};

// Opening the guest path source has to open package.
struct MergedPackageAlias {
  std::string source;
  std::shared_ptr<const MergedPackage> package;
};

struct PackagePlan {
  std::vector<PackageAlias> aliases;
  std::vector<MergedPackageAlias> merged_packages;
  // One line for each package that could not be merged. Its level would fail
  // to load, but the rest of the game is not affected.
  std::vector<std::string> warnings;
  EffectivePackageView view;
  // Holds the overlay files. Only used when overlay_count is not 0.
  std::filesystem::path cache_directory;
  size_t source_count = 0;
  size_t overlay_count = 0;
};

// Reads package.mft and works out which file each package name stands for.
// The game expects the packages of a level to be merged with the data that
// levels share. Every level can follow another one, so all of them are merged
// here: into merged_packages, or for overlay_level (such as "levels/sp_01",
// empty for none) into overlay files under cache_root, for code that needs
// them on disk. The view names the overlay files, and the unmerged ones of
// the other levels. Uses no SDK, so that every build of the game can share it.
bool PlanPackages(const std::filesystem::path &game_data_root,
                  const std::filesystem::path &cache_root,
                  std::string_view overlay_level, PackagePlan &plan,
                  std::string &error);

} // namespace bfbc2
