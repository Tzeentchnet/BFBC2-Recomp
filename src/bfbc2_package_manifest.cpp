// bfbc2_recomp - ReXGlue Recompiled Project

#include "bfbc2_package_manifest.h"

#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <rex/cvar.h>
#include <rex/filesystem/devices/host_path_device.h>
#include <rex/filesystem/vfs.h>
#include <rex/logging.h>
#include <rex/runtime.h>

#include "bfbc2_read_only_device.h"

REXCVAR_DEFINE_STRING(package_overlay_level, "levels/sp_01", "BFBC2/Debug",
                      "Logical level directory whose merged packages are written to the cache folder");

namespace bfbc2 {
namespace {

constexpr std::string_view kMergedPackageDevice = "\\Device\\Bfbc2MergedPackages";

bool MountMergedPackages(rex::filesystem::VirtualFileSystem& file_system,
                         const std::vector<MergedPackageAlias>& packages) {
  std::vector<ReadOnlyFile> files;
  files.reserve(packages.size());
  for (const MergedPackageAlias& alias : packages) {
    ReadOnlyFile file;
    file.name = "merged-" + std::to_string(files.size()) + ".fbrb";
    file.size = alias.package->size();
    file.open = [package = alias.package] {
      return [reader = std::make_shared<MergedPackageReader>(package)](
                 std::span<uint8_t> buffer, uint64_t offset, size_t& bytes_read,
                 std::string& error) { return reader->Read(buffer, offset, bytes_read, error); };
    };
    files.push_back(std::move(file));
  }
  auto device = std::make_unique<ReadOnlyDevice>(kMergedPackageDevice, "Bfbc2MergedPackages",
                                                 std::move(files));
  if (!device->Initialize() || !file_system.RegisterDevice(std::move(device))) {
    REXLOG_ERROR("Cannot mount the merged BFBC2 level packages");
    return false;
  }
  for (size_t i = 0; i < packages.size(); ++i) {
    const std::string target =
        std::string(kMergedPackageDevice) + "\\merged-" + std::to_string(i) + ".fbrb";
    if (!file_system.RegisterSymbolicLink(packages[i].source, target)) {
      REXLOG_ERROR("Cannot register merged BFBC2 package '{}'", packages[i].source);
      return false;
    }
  }
  return true;
}

}  // namespace

bool RegisterPackageManifestAliases(rex::Runtime& runtime, bool splash_runs,
                                    EffectivePackageView *effective_view) {
  PackagePlan plan;
  std::string error;
  if (!PlanPackages(runtime.game_data_root(), runtime.cache_root(),
                    REXCVAR_GET(package_overlay_level), plan, error)) {
    REXLOG_ERROR("Cannot use BFBC2 package manifest '{}': {}",
                 (runtime.game_data_root() / "package.mft").string(), error);
    return false;
  }

  if (splash_runs) {
    REXLOG_INFO("The game combines its {} BFBC2 packages itself, as on the console",
                plan.source_count);
    if (effective_view) {
      *effective_view = std::move(plan.view);
    }
    return true;
  }

  auto* file_system = runtime.file_system();
  if (!file_system) {
    REXLOG_ERROR("Cannot register BFBC2 package aliases without a VFS");
    return false;
  }
  if (plan.overlay_count != 0) {
    auto cache_device = std::make_unique<rex::filesystem::HostPathDevice>(
        kPackageCacheDevice, plan.cache_directory, true);
    if (!cache_device->Initialize() || !file_system->RegisterDevice(std::move(cache_device))) {
      REXLOG_ERROR("Cannot mount BFBC2 package overlay cache '{}'",
                   plan.cache_directory.string());
      return false;
    }
  }
  for (const std::string& warning : plan.warnings) {
    REXLOG_WARN("A BFBC2 level will not load: {}", warning);
  }
  if (!plan.merged_packages.empty() &&
      !MountMergedPackages(*file_system, plan.merged_packages)) {
    return false;
  }
  for (const PackageAlias& alias : plan.aliases) {
    if (!file_system->RegisterSymbolicLink(alias.source, alias.target)) {
      REXLOG_ERROR("Cannot register BFBC2 package alias '{}' -> '{}'", alias.source, alias.target);
      return false;
    }
  }

  REXLOG_INFO(
      "Registered {} BFBC2 package aliases from {} sources "
      "({} cached overlays for '{}', {} packages of other levels merged in memory)",
      plan.aliases.size(), plan.source_count, plan.overlay_count,
      REXCVAR_GET(package_overlay_level), plan.merged_packages.size());
  if (effective_view) {
    *effective_view = std::move(plan.view);
  }
  return true;
}

}  // namespace bfbc2
