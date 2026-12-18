#pragma once

#include <chrono>
#include <expected>
#include <string>
#include <string_view>

#include "core/config.hpp"

namespace cdsl::hardware {

inline constexpr auto kDefaultInitDelay = std::chrono::seconds(2);
inline constexpr auto kResponseTimeout = std::chrono::seconds(5);

/// Sends a component ID and floating-point value to the Arduino over serial,
/// waits for its text response, and validates acknowledgement.
std::expected<void, std::string> send_command(const core::Config& config,
                                              std::string_view component_label, float value);

/// Same as send_command, with a configurable post-open initialization delay.
std::expected<void, std::string> send_command_with_delay(const core::Config& config,
                                                         std::string_view component_label,
                                                         float value,
                                                         std::chrono::milliseconds init_delay);

}  // namespace cdsl::hardware
