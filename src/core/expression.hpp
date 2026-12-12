#pragma once

#include <expected>
#include <string>
#include <string_view>

namespace cdsl::core {

/// Evaluates an arithmetic expression supporting literals, $variables, (),
/// unary +/-, and +,-,*,/.
std::expected<float, std::string> evaluate_expression(std::string_view expression);

/// Evaluates a bracketed expression token ("#[...]") and returns its value.
std::expected<float, std::string> evaluate_bracket_expression(std::string_view token);

}  // namespace cdsl::core
