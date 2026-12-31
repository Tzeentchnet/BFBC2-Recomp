#pragma once

namespace rex::runtime {
class FunctionDispatcher;
}

namespace bfbc2 {

// Makes the game wait for the right mask before it builds the grass of a piece
// of terrain. Game.xex must be loaded.
bool InstallUndergrowthMaskFix(rex::runtime::FunctionDispatcher& dispatcher);

}  // namespace bfbc2
