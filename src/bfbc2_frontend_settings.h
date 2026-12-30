#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#include "bfbc2_game_settings.h"

namespace rex::filesystem {
class VirtualFileSystem;
}

namespace bfbc2 {

// Whether the player's copy of the game has the files of a language.
bool HasGameLanguage(rex::filesystem::VirtualFileSystem& file_system,
                     const GameLanguage& language);

// Each of these gives the game an in-memory copy of XenonGameSettings.cfg. For
// the language, see bfbc2_game_settings.h.
bool MountNormalFrontendSettings(rex::filesystem::VirtualFileSystem& file_system,
                                 const std::filesystem::path& game_data_root,
                                 std::string& error,
                                 const GameLanguage* language = nullptr);

bool MountDirectCampaignSettings(
    rex::filesystem::VirtualFileSystem& file_system,
    const std::filesystem::path& game_data_root,
    std::string_view campaign_level, std::string& error,
    const GameLanguage* language = nullptr);

bool MountLanguageSettings(rex::filesystem::VirtualFileSystem& file_system,
                           const std::filesystem::path& game_data_root,
                           std::string& error, const GameLanguage& language);

}  // namespace bfbc2
