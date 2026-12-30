#pragma once

#include <filesystem>
#include <string>
#include <string_view>

// The text of the XenonGameSettings.cfg that the game is given. Uses no SDK,
// so that every build of the game can share it.
namespace bfbc2 {

inline constexpr std::string_view kSettingsFileName = "XenonGameSettings.cfg";

// Reads the player's own XenonGameSettings.cfg. A game folder without one
// gives an empty text.
bool ReadGameSettings(const std::filesystem::path& game_data_root,
                      std::string& source, std::string& error);

bool BuildNormalFrontendSettings(std::string_view source, std::string& settings,
                                 std::string& error);

bool BuildDirectCampaignSettings(std::string_view source,
                                 std::string_view campaign_level,
                                 std::string& settings, std::string& error);

}  // namespace bfbc2
