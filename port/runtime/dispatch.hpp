#ifndef RECCA_RUNTIME_DISPATCH_HPP
#define RECCA_RUNTIME_DISPATCH_HPP

#include "runtime/machine.hpp"

namespace recca {

// Runs one generated basic block starting at Machine::pc.  The block updates
// Machine::pc for the next transfer.  An address with no generated block
// calls trap_missing_entry with the mapped bank and PC.
void run_block(Machine& m);

} // namespace recca

#endif // RECCA_RUNTIME_DISPATCH_HPP
