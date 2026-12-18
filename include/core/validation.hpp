#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace cdsl::core {

/// Parses a string as a 32-bit floating-point value matching Go's
/// strconv.ParseFloat(s, 32).
std::expected<float, std::string> is_valid_float_value(std::string_view string_value);

/// Parses a string as a signed integer matching Go's strconv.Atoi.
std::expected<std::int64_t, std::string> is_valid_int_value(std::string_view string_value);

/// Reports whether name is a valid CDSL variable name (starts with letter/'_',
/// followed by letters/digits/'_').
bool is_valid_variable_name(std::string_view name);

/// Formats a float32 value matching Go's "%v" verb.
std::string format_float(float value);

}  // namespace cdsl::core
