#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace bfbc2 {

enum class SaveImport {
  // Nothing to import, or the profile already has files of the game.
  kNotNeeded,
  kImported,
  kFailed,
};

// Copies the game's saved data from one profile folder to another below
// user_root (<XUID>/<title ID>). The builds on the older SDK store it under
// another profile ID than the official SDK, which has a fixed one. Never
// changes or removes the old files, and never writes into a profile that has
// data of the game. A copy that fails leaves the new profile without any.
// Uses no SDK.
SaveImport ImportSavedData(const std::filesystem::path& user_root,
                           uint64_t from_xuid, uint64_t to_xuid,
                           uint32_t title_id, std::string& error);

}  // namespace bfbc2
