#include "instructions/set.hpp"

#include <format>

#include "core/diagnostics.hpp"
#include "core/expression.hpp"
#include "core/validation.hpp"
#include "core/variables.hpp"

namespace cdsl::instructions {

void process_set(const custom_types::Instruction& instruction) {
    if (instruction.size() != 3) {
        core::diagnostics_error("Invalid number of arguments. Example: `SET VARIABLE VALUE`",
                                instruction);
        return;
    }

    const std::string_view variable_key = instruction[1];
    if (!core::is_valid_variable_name(variable_key)) {
        core::diagnostics_error(std::format("Invalid variable name: {}", variable_key),
                                instruction);
        return;
    }

    const std::string_view value_token = instruction[2];
    float variable_value = 0.0f;

    if (value_token.starts_with("#[")) {
        auto result = core::evaluate_bracket_expression(value_token);
        if (!result) {
            core::diagnostics_error(result.error(), instruction);
            return;
        }
        variable_value = *result;
    } else if (value_token.starts_with('$')) {
        const std::string_view var_name = value_token.substr(1);
        if (!core::has_variable(var_name)) {
            core::diagnostics_error(std::format("Unknown variable: {}", var_name), instruction);
            return;
        }
        variable_value = core::get_variable(var_name);
    } else {
        auto result = core::is_valid_float_value(value_token);
        if (!result) {
            core::diagnostics_error(result.error(), instruction);
            return;
        }
        variable_value = *result;
    }

    core::set_variable(variable_key, variable_value);
    core::diagnostics_success(
        std::format("Variable {} set to {}", variable_key, core::format_float(variable_value)),
        instruction);
}

}  // namespace cdsl::instructions
