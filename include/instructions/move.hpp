#pragma once

#include <string_view>

#include "core/config.hpp"
#include "custom_types/types.hpp"

namespace cdsl::instructions {

/// Validates limits and sends a move command for the given component.
bool execute_move(const core::Config& config, const custom_types::Instruction& instruction,
                  std::string_view component_label, std::string_view value_text, float value);

/// Processes a CDSL MOVE instruction.
void process_move(const core::Config& config, const custom_types::Instruction& instruction);

}  // namespace cdsl::instructions
