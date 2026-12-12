#pragma once

#include "core/config.hpp"

namespace cdsl::instructions {

/// Prints the loaded CDSL configuration in a tabular format sorted by component
/// ID.
void process_printc(const core::Config& config);

}  // namespace cdsl::instructions
