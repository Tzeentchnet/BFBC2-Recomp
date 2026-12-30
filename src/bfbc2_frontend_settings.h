#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#include "bfbc2_game_settings.h"

namespace rex::filesystem {
class VirtualFileSystem;
}

namespace bfbc2 {

bool MountNormalFrontendSettings(rex::filesystem::VirtualFileSystem& file_system,
                                 const std::filesystem::path& game_data_root,
                                 std::string& error);

bool MountDirectCampaignSettings(
    rex::filesystem::VirtualFileSystem& file_system,
    const std::filesystem::path& game_data_root,
    std::string_view campaign_level, std::string& error);

}  // namespace bfbc2
