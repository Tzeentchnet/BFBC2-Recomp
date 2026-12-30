#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#include "bfbc2_language.h"

// The text of the XenonGameSettings.cfg that the game is given. Uses no SDK,
// so that every build of the game can share it.
namespace bfbc2 {

inline constexpr std::string_view kSettingsFileName = "XenonGameSettings.cfg";

// Reads the player's own XenonGameSettings.cfg. A game folder without one
// gives an empty text.
bool ReadGameSettings(const std::filesystem::path& game_data_root,
                      std::string& source, std::string& error);

// A language is one that the game must be allowed to use beside English. The
// disc's own Game.EnabledLanguages has only English and French, and the game
// uses English for any other. No language leaves the setting as it is.
bool BuildNormalFrontendSettings(std::string_view source, std::string& settings,
                                 std::string& error,
                                 const GameLanguage* language = nullptr);

bool BuildDirectCampaignSettings(std::string_view source,
                                 std::string_view campaign_level,
                                 std::string& settings, std::string& error,
                                 const GameLanguage* language = nullptr);

bool BuildLanguageSettings(std::string_view source, std::string& settings,
                           std::string& error, const GameLanguage& language);

}  // namespace bfbc2
