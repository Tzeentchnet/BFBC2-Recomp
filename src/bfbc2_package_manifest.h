// bfbc2_recomp - ReXGlue Recompiled Project

#pragma once

#include "bfbc2_package_plan.h"

namespace rex {
class Runtime;
}

namespace bfbc2 {

// Works out the packages of package.mft. After Splash.xex the game combines the
// packages of a level itself; `splash_runs` then leaves its files alone, because
// merged packages would make it load the shared ones twice. Without Splash.xex
// the game does not know package.mft and needs the names and merged packages.
bool RegisterPackageManifestAliases(rex::Runtime &runtime, bool splash_runs,
                                    EffectivePackageView *effective_view = nullptr);

} // namespace bfbc2
