#include "instructions/move.hpp"

#include <format>

#include "core/diagnostics.hpp"
#include "core/expression.hpp"
#include "core/validation.hpp"
#include "core/variables.hpp"
#include "hardware/arduino.hpp"

namespace cdsl::instructions {

bool execute_move(const core::Config& config, const custom_types::Instruction& instruction,
                  std::string_view component_label, std::string_view value_text, float value) {
    auto within_limits = core::value_within_limits(config, component_label, value);
    if (!within_limits) {
        core::diagnostics_error(within_limits.error(), instruction);
        return false;
    }

    if (!*within_limits) {
        core::diagnostics_error(
            std::format("Value out of range for {}: {:.6f}", component_label, value), instruction);
        return false;
    }

    if (auto res = hardware::send_command(config, component_label, value); !res) {
        core::diagnostics_error(res.error(), instruction);
        return false;
    }

    core::diagnostics_success(std::format("Moved {} by {}", component_label, value_text),
                              instruction);
    return true;
}

void process_move(const core::Config& config, const custom_types::Instruction& instruction) {
    if (instruction.size() != 3) {
        core::diagnostics_error("Invalid number of arguments. Example: `MOVE COMPONENT_NAME VALUE`",
                                instruction);
        return;
    }

    const std::string_view component_label = instruction[1];
    auto exists = core::component_exists(config, component_label);
    if (!exists) {
        core::diagnostics_error(exists.error(), instruction);
        return;
    }

    if (!*exists) {
        core::diagnostics_error(std::format("Undefined component: {}", component_label),
                                instruction);
        return;
    }

    const std::string_view value_token = instruction[2];

    if (value_token.starts_with("#[")) {
        auto result = core::evaluate_bracket_expression(value_token);
        if (!result) {
            core::diagnostics_error(result.error(), instruction);
            return;
        }
        execute_move(config, instruction, component_label, value_token, *result);
        return;
    }

    if (value_token.starts_with('$')) {
        const std::string_view var_name = value_token.substr(1);
        if (!core::has_variable(var_name)) {
            core::diagnostics_error(std::format("Unknown variable: {}", var_name), instruction);
            return;
        }
        const float result = core::get_variable(var_name);
        execute_move(config, instruction, component_label, value_token, result);
        return;
    }

    auto result = core::is_valid_float_value(value_token);
    if (!result) {
        core::diagnostics_error(result.error(), instruction);
        return;
    }

    execute_move(config, instruction, component_label, value_token, *result);
}

}  // namespace cdsl::instructions
