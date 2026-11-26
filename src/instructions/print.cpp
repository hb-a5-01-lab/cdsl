#include "instructions/print.hpp"

#include <format>

#include "core/diagnostics.hpp"
#include "core/expression.hpp"
#include "core/validation.hpp"
#include "core/variables.hpp"

namespace cdsl::instructions {

void process_print(const custom_types::Instruction& instruction) {
    if (instruction.size() != 2) {
        core::diagnostics_error("Invalid number of arguments. Example: `PRINT VALUE`", instruction);
        return;
    }

    const std::string_view argument = instruction[1];

    if (argument.starts_with("#[")) {
        auto result = core::evaluate_bracket_expression(argument);
        if (!result) {
            core::diagnostics_error(result.error(), instruction);
            return;
        }

        core::diagnostics_success(core::format_float(*result), instruction);
        return;
    }

    std::string_view variable_key = argument;
    if (variable_key.starts_with('$')) {
        variable_key.remove_prefix(1);
    }

    if (!core::has_variable(variable_key)) {
        core::diagnostics_error(std::format("No variable with name {}", variable_key), instruction);
        return;
    }

    core::diagnostics_success(core::format_float(core::get_variable(variable_key)), instruction);
}

}  // namespace cdsl::instructions
