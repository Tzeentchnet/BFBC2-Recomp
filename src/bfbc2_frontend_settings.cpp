#include "bfbc2_frontend_settings.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#include <rex/filesystem/entry.h>
#include <rex/filesystem/vfs.h>

#include "bfbc2_read_only_device.h"

namespace bfbc2 {
namespace {

constexpr std::string_view kSettingsDevice = "\\Device\\Bfbc2NormalFrontendSettings";
constexpr std::string_view kGameSettingsPath =
    "\\Device\\Harddisk0\\Partition1\\XenonGameSettings.cfg";
constexpr std::string_view kMountedSettingsPath =
    "\\Device\\Bfbc2NormalFrontendSettings\\XenonGameSettings.cfg";

bool MountSettingsOverlay(rex::filesystem::VirtualFileSystem& file_system,
                          std::string settings, std::string& error) {
  std::string existing_target;
  if (file_system.FindSymbolicLink(kGameSettingsPath, existing_target)) {
    error = "A game-settings VFS alias is already registered";
    return false;
  }

  ReadOnlyFile file;
  file.name = kSettingsFileName;
  file.size = settings.size();
  file.open = [text = std::make_shared<const std::string>(std::move(settings))] {
    return [text](std::span<uint8_t> buffer, uint64_t offset, size_t& bytes_read,
                  std::string&) {
      bytes_read = std::min(buffer.size(), text->size() - static_cast<size_t>(offset));
      std::memcpy(buffer.data(), text->data() + offset, bytes_read);
      return true;
    };
  };
  std::vector<ReadOnlyFile> files;
  files.push_back(std::move(file));
  auto device = std::make_unique<ReadOnlyDevice>(
      kSettingsDevice, "Bfbc2NormalFrontendSettings", std::move(files));
  auto* device_pointer = device.get();
  if (!device->Initialize() || !file_system.RegisterDevice(std::move(device))) {
    error = "Cannot register the in-memory settings device";
    return false;
  }
  if (!file_system.RegisterSymbolicLink(kGameSettingsPath, kMountedSettingsPath)) {
    file_system.UnregisterDevice(kSettingsDevice);
    error = "Cannot register the in-memory settings alias";
    return false;
  }
  const auto* entry = file_system.ResolvePath("game:\\XenonGameSettings.cfg");
  if (!entry || entry->device() != device_pointer) {
    file_system.UnregisterSymbolicLink(kGameSettingsPath);
    file_system.UnregisterDevice(kSettingsDevice);
    error = "The in-memory settings alias did not resolve to its device";
    return false;
  }
  return true;
}

}  // namespace

bool HasGameLanguage(rex::filesystem::VirtualFileSystem& file_system,
                     const GameLanguage& language) {
  return HasLanguageFiles(language, [&](std::string path) {
    std::replace(path.begin(), path.end(), '/', '\\');
    return file_system.ResolvePath("game:\\" + path) != nullptr;
  });
}

bool MountNormalFrontendSettings(rex::filesystem::VirtualFileSystem& file_system,
                                 const std::filesystem::path& game_data_root,
                                 std::string& error,
                                 const GameLanguage* language) {
  error.clear();
  std::string source;
  std::string settings;
  if (!ReadGameSettings(game_data_root, source, error) ||
      !BuildNormalFrontendSettings(source, settings, error, language)) {
    return false;
  }
  return MountSettingsOverlay(file_system, std::move(settings), error);
}

bool MountDirectCampaignSettings(
    rex::filesystem::VirtualFileSystem& file_system,
    const std::filesystem::path& game_data_root,
    std::string_view campaign_level, std::string& error,
    const GameLanguage* language) {
  error.clear();
  std::string source;
  std::string settings;
  if (!ReadGameSettings(game_data_root, source, error) ||
      !BuildDirectCampaignSettings(source, campaign_level, settings, error,
                                   language)) {
    return false;
  }
  return MountSettingsOverlay(file_system, std::move(settings), error);
}

bool MountLanguageSettings(rex::filesystem::VirtualFileSystem& file_system,
                           const std::filesystem::path& game_data_root,
                           std::string& error, const GameLanguage& language) {
  error.clear();
  std::string source;
  std::string settings;
  if (!ReadGameSettings(game_data_root, source, error) ||
      !BuildLanguageSettings(source, settings, error, language)) {
    return false;
  }
  return MountSettingsOverlay(file_system, std::move(settings), error);
}

}  // namespace bfbc2
