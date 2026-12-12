#include "instructions/wait.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <expected>
#include <format>
#include <thread>

#include "core/diagnostics.hpp"
#include "core/expression.hpp"
#include "core/validation.hpp"
#include "core/variables.hpp"

namespace cdsl::instructions {
namespace {

void wait_function(std::int64_t delay_ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
}

std::expected<std::int64_t, std::string> float_to_delay_ms(float value) {
    // 2^63 (9223372036854775808.0f) is exact in IEEE-754 float32; values >=
    // 2^63 or < -2^63 or NaN/Inf trigger undefined behavior when cast to
    // int64_t.
    constexpr float kTwoPow63 = 9223372036854775808.0f;
    if (std::isnan(value) || std::isinf(value) || value < -kTwoPow63 || value >= kTwoPow63) {
        return std::unexpected(std::format("Invalid delay value: {}", core::format_float(value)));
    }
    return static_cast<std::int64_t>(value);
}

}  // namespace

void process_wait(const custom_types::Instruction& instruction) {
    if (instruction.size() != 2) {
        core::diagnostics_error("Invalid number of arguments. Example: `WAIT DURATION_MS`",
                                instruction);
        return;
    }

    const std::string_view value_token = instruction[1];
    std::int64_t delay = 0;

    if (value_token.starts_with("#[")) {
        auto result = core::evaluate_bracket_expression(value_token);
        if (!result) {
            core::diagnostics_error(result.error(), instruction);
            return;
        }
        auto converted = float_to_delay_ms(*result);
        if (!converted) {
            core::diagnostics_error(converted.error(), instruction);
            return;
        }
        delay = *converted;
    } else if (value_token.starts_with('$')) {
        const std::string_view var_name = value_token.substr(1);
        if (!core::has_variable(var_name)) {
            core::diagnostics_error(std::format("Unknown variable: {}", var_name), instruction);
            return;
        }
        auto converted = float_to_delay_ms(core::get_variable(var_name));
        if (!converted) {
            core::diagnostics_error(converted.error(), instruction);
            return;
        }
        delay = *converted;
    } else {
        auto result = core::is_valid_int_value(value_token);
        if (!result) {
            core::diagnostics_error(result.error(), instruction);
            return;
        }
        delay = *result;
    }

    if (delay < 0) {
        core::diagnostics_error(std::format("Delay cannot be negative: {}", delay), instruction);
        return;
    }

    core::diagnostics_success(std::format("Waiting for {} milliseconds", delay), instruction);

    wait_function(delay);
}

}  // namespace cdsl::instructions
