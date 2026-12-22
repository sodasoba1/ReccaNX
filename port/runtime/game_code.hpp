#ifndef RECCA_RUNTIME_GAME_CODE_HPP
#define RECCA_RUNTIME_GAME_CODE_HPP

#include "runtime/machine.hpp"

// The game's own code.  It is not in this repository: the kit makes it from the player's
// ROM.  In the NRO the function sits at the start of a reserved area that the kit fills
// (switch/game_area.s); on a PC the generated files are linked in.
//
// Runs one block at address, with bank mapped there.  false if there is no such block.
extern "C" bool recca_game_run(recca::Machine* machine, unsigned bank, unsigned address);

namespace recca {

// The functions of the port that the game's code calls.
struct GameCodeAccess {
    static void keep();
};

} // namespace recca

#endif // RECCA_RUNTIME_GAME_CODE_HPP
