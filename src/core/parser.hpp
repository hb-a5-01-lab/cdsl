#pragma once

#include <string_view>

#include "custom_types/types.hpp"

namespace cdsl::core {

/// Splits an instruction line into whitespace-delimited tokens, stopping at
/// "//".
custom_types::Instruction tokenize(std::string_view line);

}  // namespace cdsl::core
