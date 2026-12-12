#pragma once

#include "custom_types/types.hpp"

namespace cdsl::instructions {

/// Processes a CDSL WAIT instruction.
void process_wait(const custom_types::Instruction& instruction);

}  // namespace cdsl::instructions
