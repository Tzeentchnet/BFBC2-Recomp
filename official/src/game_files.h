// BFBC2 Recomp on the official ReXGlue SDK.

#pragma once

#include <string_view>

#include <rex/kernel/title_runtime.h>
#include <rex/result.h>

namespace bfbc2 {

// Adds what the game expects on its disc but the disc does not have as files: a
// XenonGameSettings.cfg that leads to the menu, or to a level when one is given,
// and without Splash.xex the package names of package.mft and the merged packages
// of every level. After Splash.xex the game combines the packages itself, and
// merged ones would make it load the shared packages twice. Changes nothing in
// the game folder. Call after TitleRuntime::Load.
[[nodiscard]] rex::Result<void> AddGameFiles(rex::kernel::TitleRuntime& title,
                                             std::string_view level, bool splash_runs);

}  // namespace bfbc2
