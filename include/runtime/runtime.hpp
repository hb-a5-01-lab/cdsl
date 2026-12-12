#pragma once

#include "core/config.hpp"
#include "custom_types/types.hpp"

namespace cdsl::runtime {

/// Dispatches and executes a single parsed CDSL instruction.
void process_instruction(const core::Config& config, const custom_types::Instruction& instruction);

/// Starts the CDSL interactive REPL, managing ~/.cdsl_history and logging.
void run_interactive_mode();

}  // namespace cdsl::runtime
