// bfbc2_recomp - ReXGlue Recompiled Project

#pragma once

#include "bfbc2_package_plan.h"

namespace rex {
class Runtime;
}

namespace bfbc2 {

bool RegisterPackageManifestAliases(rex::Runtime &runtime,
                                    EffectivePackageView *effective_view = nullptr);

} // namespace bfbc2
