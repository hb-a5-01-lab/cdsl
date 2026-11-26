#include "core/diagnostics.hpp"

#include <cstdio>
#include <print>

#include "logging/logger.hpp"
#include "ui/color.hpp"

namespace cdsl::core {

std::string format_instruction(const custom_types::Instruction& instruction) {
    std::string out = "[";
    for (std::size_t i = 0; i < instruction.size(); ++i) {
        if (i > 0) {
            out.push_back(' ');
        }
        out += instruction[i];
    }
    out.push_back(']');
    return out;
}

void display_instruction(const custom_types::Instruction& instruction) {
    for (const auto& token : instruction) {
        std::print("{} ", token);
    }
    std::println("");
    std::fflush(stdout);
}

void diagnostics_error(std::string_view message, const custom_types::Instruction& instruction) {
    std::println(stderr, "{}{}: {}{}\n", ui::kRed, format_instruction(instruction), message,
                 ui::kReset);
    std::fflush(stderr);

    if (auto res = logging::log_it(false, message, instruction); !res) {
        std::println(stderr, "Logging error: {}", res.error());
        std::fflush(stderr);
    }
}

void diagnostics_success(std::string_view message, const custom_types::Instruction& instruction) {
    std::println(stdout, "{}{}: {}{}\n", ui::kGreen, format_instruction(instruction), message,
                 ui::kReset);
    std::fflush(stdout);

    if (auto res = logging::log_it(true, message, instruction); !res) {
        std::println(stderr, "Logging error: {}", res.error());
        std::fflush(stderr);
    }
}

}  // namespace cdsl::core
