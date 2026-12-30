// BFBC2 Recomp on the official ReXGlue SDK.

#pragma once

#include <string_view>

#include <rex/kernel/title_runtime.h>
#include <rex/result.h>

namespace bfbc2 {

// Adds what the game expects on its disc but the disc does not have as files:
// the package names of package.mft, the merged packages of every level, and a
// XenonGameSettings.cfg that leads to the menu, or to a level when one is
// given. Changes nothing in the game folder. Call after TitleRuntime::Load.
[[nodiscard]] rex::Result<void> AddGameFiles(rex::kernel::TitleRuntime& title,
                                             std::string_view level);

}  // namespace bfbc2
