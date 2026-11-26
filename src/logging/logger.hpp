#pragma once

#include <chrono>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

#include "custom_types/types.hpp"

namespace cdsl::logging {

/// Structured representation of a single CDSL log entry.
struct Log {
    std::chrono::system_clock::time_point timestamp;
    bool success = false;
    std::string instruction_string;
    std::string message;
};

/// Returns the user's home directory, mirroring Go's os.UserHomeDir on Unix.
std::expected<std::filesystem::path, std::string> user_home_dir();

/// Creates ~/.local/share/cdsl and opens ~/.local/share/cdsl/cdsl.log.
std::expected<void, std::string> init();

/// Initializes logging to an explicit log file path (useful for testing).
std::expected<void, std::string> init_at(const std::filesystem::path& log_path);

/// Closes the active log file if open.
std::expected<void, std::string> close();

/// Formats a log entry as: [timestamp][instruction][SUCCESS/FAILURE][message].
std::string format_entry(const Log& entry);

/// Writes a timestamped log entry to the initialized log file.
std::expected<void, std::string> log_it(bool success, std::string_view message,
                                        const custom_types::Instruction& instruction);

}  // namespace cdsl::logging
