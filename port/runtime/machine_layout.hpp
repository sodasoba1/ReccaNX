#ifndef RECCA_RUNTIME_MACHINE_LAYOUT_HPP
#define RECCA_RUNTIME_MACHINE_LAYOUT_HPP

// Where the members of Machine are that the game's code uses directly.  The kit compiles
// that code on the player's PC against kit/include/runtime/machine.hpp, a short version
// of Machine with the same layout.  game_code.cpp checks these numbers against the full
// class, so a build stops when they no longer fit.
namespace recca::layout {

constexpr unsigned long kPc = 6;
constexpr unsigned long kRam = 10;
constexpr unsigned long kPrg = 10250;
constexpr unsigned long kBankSelect = 272394;
constexpr unsigned long kBankRegs = 272395;
constexpr unsigned long kIrqPending = 272409;
constexpr unsigned long kNmiPending = 272414;
constexpr unsigned long kFrame = 280988;
constexpr unsigned long kFrameLimit = 280996;
constexpr unsigned long kExtraCycles = 281004;
constexpr unsigned long kInstructions = 281008;
constexpr unsigned long kNextLineCycle = 281232;
constexpr unsigned long kSize = 281272;

} // namespace recca::layout

#endif // RECCA_RUNTIME_MACHINE_LAYOUT_HPP
