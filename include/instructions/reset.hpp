#pragma once

#include "core/config.hpp"
#include "custom_types/types.hpp"

namespace cdsl::instructions {

/// Moves all configured components to their default positions ordered by ID.
void process_reset(const core::Config& config, const custom_types::Instruction& instruction);

}  // namespace cdsl::instructions
