#pragma once

#include <string_view>

namespace cdsl::ui {

inline constexpr std::string_view kRed = "\033[31m";
inline constexpr std::string_view kGreen = "\033[32m";
inline constexpr std::string_view kYellow = "\033[33m";
inline constexpr std::string_view kWhite = "\033[37m";
inline constexpr std::string_view kReset = "\033[0m";

}  // namespace cdsl::ui
