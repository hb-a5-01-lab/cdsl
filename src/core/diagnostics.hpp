#pragma once

#include <string>
#include <string_view>

#include "custom_types/types.hpp"

namespace cdsl::core {

/// Formats an instruction slice in Go slice style: "[tok0 tok1 ...]".
std::string format_instruction(const custom_types::Instruction& instruction);

/// Prints an instruction and its tokens to standard output.
void display_instruction(const custom_types::Instruction& instruction);

/// Prints a formatted error message to stderr and logs the failed instruction.
void diagnostics_error(std::string_view message, const custom_types::Instruction& instruction);

/// Prints a formatted success message to stdout and logs the successful
/// instruction.
void diagnostics_success(std::string_view message, const custom_types::Instruction& instruction);

}  // namespace cdsl::core
