#include "bfbc2_game_settings.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <span>
#include <system_error>
#include <utility>

namespace bfbc2 {
namespace {

constexpr std::string_view kUtf8Bom = "\xEF\xBB\xBF";

bool EqualAsciiIgnoreCase(std::string_view left, std::string_view right) {
  if (left.size() != right.size()) {
    return false;
  }
  const auto lower = [](unsigned char ch) {
    return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
  };
  for (size_t i = 0; i < left.size(); ++i) {
    if (lower(static_cast<unsigned char>(left[i])) !=
        lower(static_cast<unsigned char>(right[i]))) {
      return false;
    }
  }
  return true;
}

bool IsFrontendOverride(std::string_view line) {
  const size_t first = line.find_first_not_of(" \t");
  if (first == std::string_view::npos) {
    return false;
  }
  line.remove_prefix(first);
  const size_t end = line.find_first_of(" \t");
  const std::string_view key = line.substr(0, end);
  constexpr std::array<std::string_view, 3> kOverriddenKeys = {
      "Client.LoadMenu", "Client.Level", "Server.Level"};
  return std::any_of(kOverriddenKeys.begin(), kOverriddenKeys.end(),
                     [key](std::string_view candidate) {
                       return EqualAsciiIgnoreCase(key, candidate);
                     });
}

bool IsDirectCampaignLevel(std::string_view campaign_level) {
  constexpr std::array<std::string_view, 4> kCampaignLevels = {
      "SP_01", "SP_02", "SP_03", "SP_04"};
  return std::find(kCampaignLevels.begin(), kCampaignLevels.end(),
                   campaign_level) != kCampaignLevels.end();
}

bool BuildSettingsOverlay(std::string_view source,
                          std::span<const std::string_view> directives,
                          std::string& settings, std::string& error) {
  error.clear();
  if (source.find('\0') != std::string_view::npos) {
    error = "XenonGameSettings.cfg contains null bytes";
    return false;
  }

  std::string result;
  if (source.starts_with(kUtf8Bom)) {
    result.append(kUtf8Bom);
    source.remove_prefix(kUtf8Bom.size());
  }
  while (!source.empty()) {
    const size_t line_end = source.find_first_of("\r\n");
    size_t chunk_end = line_end == std::string_view::npos ? source.size()
                                                          : line_end + 1;
    if (line_end != std::string_view::npos && source[line_end] == '\r' &&
        chunk_end < source.size() && source[chunk_end] == '\n') {
      ++chunk_end;
    }
    if (!IsFrontendOverride(source.substr(0, line_end))) {
      result.append(source.substr(0, chunk_end));
    }
    source.remove_prefix(chunk_end);
  }
  if (!result.empty() && result != kUtf8Bom && result.back() != '\r' &&
      result.back() != '\n') {
    result.append("\r\n");
  }
  for (std::string_view directive : directives) {
    result.append(directive);
    result.append("\r\n");
  }
  settings = std::move(result);
  return true;
}

}  // namespace

bool ReadGameSettings(const std::filesystem::path& game_data_root,
                      std::string& source, std::string& error) {
  std::error_code filesystem_error;
  if (!std::filesystem::is_directory(game_data_root, filesystem_error)) {
    error = "Cannot read game settings from '" + game_data_root.string() +
            "': " + (filesystem_error ? filesystem_error.message()
                                      : "not a directory");
    return false;
  }

  const auto path = game_data_root / kSettingsFileName;
  const bool exists = std::filesystem::exists(path, filesystem_error);
  if (filesystem_error) {
    error = "Cannot inspect '" + path.string() + "': " +
            filesystem_error.message();
    return false;
  }
  if (!exists) {
    source.clear();
    return true;
  }
  if (!std::filesystem::is_regular_file(path, filesystem_error)) {
    error = "Cannot read '" + path.string() + "': " +
            (filesystem_error ? filesystem_error.message()
                              : "not a regular file");
    return false;
  }

  std::ifstream file(path, std::ios::binary);
  if (!file) {
    error = "Cannot open '" + path.string() + "' for reading";
    return false;
  }
  source.clear();
  std::array<char, 4096> buffer{};
  while (file) {
    file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    source.append(buffer.data(), static_cast<size_t>(file.gcount()));
  }
  if (file.bad() || !file.eof()) {
    error = "Cannot finish reading '" + path.string() + "'";
    return false;
  }
  return true;
}

bool BuildNormalFrontendSettings(std::string_view source, std::string& settings,
                                 std::string& error) {
  constexpr std::array<std::string_view, 1> kDirectives = {
      "Client.LoadMenu true"};
  return BuildSettingsOverlay(source, kDirectives, settings, error);
}

bool BuildDirectCampaignSettings(std::string_view source,
                                 std::string_view campaign_level,
                                 std::string& settings, std::string& error) {
  if (!IsDirectCampaignLevel(campaign_level)) {
    error = "Direct campaign level must be SP_01, SP_02, SP_03, or SP_04";
    return false;
  }
  const std::string client_level =
      "Client.Level Levels/" + std::string(campaign_level);
  const std::string server_level =
      "Server.Level Levels/" + std::string(campaign_level);
  const std::array<std::string_view, 3> directives = {
      "Client.LoadMenu false", client_level, server_level};
  return BuildSettingsOverlay(source, directives, settings, error);
}

}  // namespace bfbc2
