#pragma once

#include "custom_types/types.hpp"

namespace cdsl::instructions {

/// Processes a CDSL PRINT instruction.
void process_print(const custom_types::Instruction& instruction);

}  // namespace cdsl::instructions
