#pragma once

#include <algorithm>
#include <array>
#include <string_view>

namespace bfbc2 {

// The single-player levels of the disc, by folder name, in campaign order.
inline constexpr std::array<std::string_view, 13> kCampaignLevels = {
    "SP_01",    "SP_02",  "SP_03",  "SP_04",    "SP_005", "SP_005_B", "SP_006",
    "SP_007",   "SP_004_B", "SP_003_B", "SP_008", "SP_008_B", "SP_009"};

// The level's position in kCampaignLevels, or -1 for any other name.
constexpr int CampaignLevelIndex(std::string_view name) {
  const auto found =
      std::find(kCampaignLevels.begin(), kCampaignLevels.end(), name);
  return found == kCampaignLevels.end()
             ? -1
             : static_cast<int>(found - kCampaignLevels.begin());
}

constexpr bool IsCampaignLevel(std::string_view name) {
  return CampaignLevelIndex(name) >= 0;
}

}  // namespace bfbc2
