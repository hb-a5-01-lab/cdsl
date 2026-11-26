#include "logging/logger.hpp"

#include <pwd.h>
#include <unistd.h>

#include <cstdlib>
#include <ctime>
#include <format>
#include <fstream>
#include <mutex>
#include <system_error>

namespace cdsl::logging {
namespace {

std::mutex g_log_mutex;
std::ofstream g_log_file;

std::string join_instruction(const custom_types::Instruction& instruction) {
    std::string joined;
    for (std::size_t i = 0; i < instruction.size(); ++i) {
        if (i > 0) {
            joined.push_back(' ');
        }
        joined += instruction[i];
    }
    return joined;
}

}  // namespace

std::expected<std::filesystem::path, std::string> user_home_dir() {
    if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
        return std::filesystem::path(home);
    }

    if (const struct passwd* pw = getpwuid(getuid()); pw != nullptr && pw->pw_dir != nullptr) {
        return std::filesystem::path(pw->pw_dir);
    }

    return std::unexpected("failed to determine home directory");
}

std::expected<void, std::string> init() {
    {
        std::lock_guard lock(g_log_mutex);
        if (g_log_file.is_open()) {
            return {};
        }
    }

    auto home = user_home_dir();
    if (!home) {
        return std::unexpected(std::format("get home directory: {}", home.error()));
    }

    const auto log_path = *home / ".local" / "share" / "cdsl" / "cdsl.log";
    return init_at(log_path);
}

std::expected<void, std::string> init_at(const std::filesystem::path& log_path) {
    std::lock_guard lock(g_log_mutex);
    if (g_log_file.is_open()) {
        return {};
    }

    std::error_code ec;
    const auto log_dir = log_path.parent_path();
    if (!log_dir.empty()) {
        std::filesystem::create_directories(log_dir, ec);
        if (ec) {
            return std::unexpected(std::format("create log directory: {}", ec.message()));
        }
    }

    g_log_file.open(log_path, std::ios::out | std::ios::app);
    if (!g_log_file.is_open()) {
        return std::unexpected(std::format("open log file: {}", log_path.string()));
    }

    return {};
}

std::expected<void, std::string> close() {
    std::lock_guard lock(g_log_mutex);
    if (!g_log_file.is_open()) {
        return {};
    }

    g_log_file.close();
    if (g_log_file.fail()) {
        g_log_file.clear();
        return std::unexpected("failed to close log file");
    }

    return {};
}

std::string format_entry(const Log& entry) {
    const auto total_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(entry.timestamp.time_since_epoch());
    auto secs = std::chrono::duration_cast<std::chrono::seconds>(total_ms);
    auto ms = (total_ms - secs).count();
    if (ms < 0) {
        secs -= std::chrono::seconds(1);
        ms += 1000;
    }

    const std::time_t raw_time = static_cast<std::time_t>(secs.count());
    std::tm local_tm{};
    localtime_r(&raw_time, &local_tm);

    const long offset_sec = local_tm.tm_gmtoff;
    const char sign = offset_sec >= 0 ? '+' : '-';
    const long abs_offset = offset_sec >= 0 ? offset_sec : -offset_sec;
    const long offset_hours = abs_offset / 3600;
    const long offset_mins = (abs_offset % 3600) / 60;

    const std::string timestamp_str = std::format(
        "{:04d}-{:02d}-{:02d}T{:02d}:{:02d}:{:02d}.{:03d}{}{:02d}:{:02d}", local_tm.tm_year + 1900,
        local_tm.tm_mon + 1, local_tm.tm_mday, local_tm.tm_hour, local_tm.tm_min, local_tm.tm_sec,
        ms, sign, offset_hours, offset_mins);

    const std::string_view status = entry.success ? "SUCCESS" : "FAILURE";

    return std::format("[{}][{}][{}][{}]", timestamp_str, entry.instruction_string, status,
                       entry.message);
}

std::expected<void, std::string> log_it(bool success, std::string_view message,
                                        const custom_types::Instruction& instruction) {
    std::lock_guard lock(g_log_mutex);
    if (!g_log_file.is_open()) {
        return std::unexpected("logging not initialized: call Init first");
    }

    const Log entry{
        .timestamp = std::chrono::system_clock::now(),
        .success = success,
        .instruction_string = join_instruction(instruction),
        .message = std::string(message),
    };

    g_log_file << format_entry(entry) << '\n';
    g_log_file.flush();
    if (!g_log_file) {
        return std::unexpected("write log entry: stream error");
    }

    return {};
}

}  // namespace cdsl::logging
