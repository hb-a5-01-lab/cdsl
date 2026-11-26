#pragma once

#include <string_view>

namespace cdsl::core {

/// Assigns a value to a CDSL variable, replacing any existing value.
void set_variable(std::string_view key, float value);

/// Reports whether a CDSL variable is defined.
bool has_variable(std::string_view name);

/// Returns the value of a CDSL variable, or 0.0f if undefined.
float get_variable(std::string_view name);

/// Prints all defined CDSL variables and their values.
void display_variables();

/// Clears all defined CDSL variables (primarily for testing).
void clear_variables();

}  // namespace cdsl::core
