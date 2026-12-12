#include "core/diagnostics.hpp"

#include <iostream>

#include "chromix/chromix.hpp"
#include "logging/logger.hpp"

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
        std::cout << token << ' ';
    }
    std::cout << '\n' << std::flush;
}

void diagnostics_error(std::string_view message, const custom_types::Instruction& instruction) {
    std::cerr << chromix::red << format_instruction(instruction) << ": " << message
              << chromix::reset << "\n\n"
              << std::flush;

    if (auto res = logging::log_it(false, message, instruction); !res) {
        std::cerr << "Logging error: " << res.error() << '\n' << std::flush;
    }
}

void diagnostics_success(std::string_view message, const custom_types::Instruction& instruction) {
    std::cout << chromix::green << format_instruction(instruction) << ": " << message
              << chromix::reset << "\n\n"
              << std::flush;

    if (auto res = logging::log_it(true, message, instruction); !res) {
        std::cerr << "Logging error: " << res.error() << '\n' << std::flush;
    }
}

}  // namespace cdsl::core
