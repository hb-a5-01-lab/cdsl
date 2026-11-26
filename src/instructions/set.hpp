#pragma once

#include "custom_types/types.hpp"

namespace cdsl::instructions {

/// Processes a CDSL SET instruction.
void process_set(const custom_types::Instruction& instruction);

}  // namespace cdsl::instructions
