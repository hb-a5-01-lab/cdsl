#include <gtest/gtest.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "chromix/chromix.hpp"
#include "core/diagnostics.hpp"
#include "logging/logger.hpp"
#include "test_helpers.hpp"

namespace {

TEST(LoggingTest, UninitializedAndClosedErrors) {
    (void)cdsl::logging::close();
    EXPECT_TRUE(cdsl::logging::close().has_value());  // idempotent close

    auto res = cdsl::logging::log_it(true, "hello", {"set", "A", "1"});
    ASSERT_FALSE(res.has_value());
    EXPECT_EQ(res.error(), "logging not initialized: call Init first");
}

TEST(LoggingTest, InitAtCreatesDirectoriesAndIsIdempotent) {
    (void)cdsl::logging::close();
    cdsl::test::TempDir tmp;

    const auto first_log = tmp.path() / "a" / "b" / "cdsl.log";
    const auto second_log = tmp.path() / "other.log";
    ASSERT_TRUE(cdsl::logging::init_at(first_log).has_value());
    // Second init_at while open keeps first file (matches Go Init)
    ASSERT_TRUE(cdsl::logging::init_at(second_log).has_value());
    ASSERT_TRUE(cdsl::logging::log_it(true, "msg1", {"print", "$A"}).has_value());
    ASSERT_TRUE(cdsl::logging::close().has_value());

    EXPECT_TRUE(std::filesystem::exists(first_log));
    EXPECT_FALSE(std::filesystem::exists(second_log));

    // Error when parent path is an existing regular file
    const auto file_blocker = tmp.path() / "blocker";
    {
        std::ofstream out(file_blocker);
        out << "x";
    }
    auto err_res = cdsl::logging::init_at(file_blocker / "cdsl.log");
    EXPECT_FALSE(err_res.has_value());
}

TEST(LoggingTest, InitUsesHomeAndFormatEntryIsValid) {
    (void)cdsl::logging::close();
    cdsl::test::TempDir tmp;
    const char* prev_home = std::getenv("HOME");
    std::string saved_home = prev_home ? prev_home : "";
    ::setenv("HOME", tmp.path().c_str(), 1);

    auto init_res = cdsl::logging::init();
    if (prev_home) {
        ::setenv("HOME", saved_home.c_str(), 1);
    } else {
        ::unsetenv("HOME");
    }

    ASSERT_TRUE(init_res.has_value()) << init_res.error();
    ASSERT_TRUE(cdsl::logging::log_it(true, "ok", {}).has_value());
    ASSERT_TRUE(cdsl::logging::log_it(false, "err [x]", {"move", "BASE", "10"}).has_value());
    ASSERT_TRUE(cdsl::logging::close().has_value());

    const auto log_path = tmp.path() / ".local" / "share" / "cdsl" / "cdsl.log";
    ASSERT_TRUE(std::filesystem::exists(log_path));
    std::ifstream in(log_path);
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line)) {
        lines.push_back(line);
    }
    ASSERT_EQ(lines.size(), 2u);

    const std::regex ts_re(
        R"(^\[\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}\.\d{3}[+-]\d{2}:\d{2}\]\[\]\[SUCCESS\]\[ok\]$)");
    EXPECT_TRUE(std::regex_match(lines[0], ts_re)) << lines[0];
    EXPECT_NE(lines[1].find("][move BASE 10][FAILURE][err [x]]"), std::string::npos);

    // Explicit format_entry test with known epoch timestamp
    cdsl::logging::Log entry{
        .timestamp =
            std::chrono::system_clock::time_point(std::chrono::milliseconds(1700000000123)),
        .success = false,
        .instruction_string = "wait -1",
        .message = "bad",
    };
    const std::string formatted = cdsl::logging::format_entry(entry);
    EXPECT_NE(formatted.find(".123"), std::string::npos);
    EXPECT_NE(formatted.find("][wait -1][FAILURE][bad]"), std::string::npos);
}

TEST(LoggingTest, ConcurrentLogWrites) {
    (void)cdsl::logging::close();
    cdsl::test::TempDir tmp;
    const auto log_path = tmp.path() / "concurrent.log";
    ASSERT_TRUE(cdsl::logging::init_at(log_path).has_value());

    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([t]() {
            for (int i = 0; i < 50; ++i) {
                EXPECT_TRUE(cdsl::logging::log_it(true,
                                                  "t" + std::to_string(t) + "_" + std::to_string(i),
                                                  {"set", "A", "1"})
                                .has_value());
            }
        });
    }
    for (auto& th : threads) {
        th.join();
    }
    ASSERT_TRUE(cdsl::logging::close().has_value());

    std::ifstream in(log_path);
    int count = 0;
    std::string line;
    while (std::getline(in, line)) {
        ++count;
    }
    EXPECT_EQ(count, 200);
}

struct ColorModeResetGuard {
    ~ColorModeResetGuard() {
        chromix::set_color_mode(chromix::ColorMode::AUTO);
    }
};

TEST(DiagnosticsTest, FormatsDisplaysAndHandlesLoggingFailure) {
    (void)cdsl::logging::close();
    ColorModeResetGuard color_guard;

    EXPECT_EQ(cdsl::core::format_instruction({}), "[]");
    EXPECT_EQ(cdsl::core::format_instruction({"printc"}), "[printc]");
    EXPECT_EQ(cdsl::core::format_instruction({"set", "A", "1"}), "[set A 1]");

    testing::internal::CaptureStdout();
    cdsl::core::display_instruction({"move", "BASE", "90"});
    EXPECT_EQ(testing::internal::GetCapturedStdout(), "move BASE 90 \n");

    // In ColorMode::AUTO, non-TTY captured streams suppress ANSI color codes.
    chromix::set_color_mode(chromix::ColorMode::AUTO);
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    cdsl::core::diagnostics_success("ok", {"set", "A", "1"});
    cdsl::core::diagnostics_error("fail", {"bad"});
    const std::string auto_out = testing::internal::GetCapturedStdout();
    const std::string auto_err = testing::internal::GetCapturedStderr();

    EXPECT_EQ(auto_out, "[set A 1]: ok\n\n");
    EXPECT_NE(auto_err.find("[bad]: fail\n\n"), std::string::npos);
    EXPECT_EQ(auto_out.find("\033["), std::string::npos);
    EXPECT_EQ(auto_err.find("\033["), std::string::npos);
    EXPECT_NE(auto_err.find("Logging error: logging not initialized: call Init first"),
              std::string::npos);

    // When ANSI16 is forced, chromix emits green/red ANSI sequences and resets.
    chromix::set_color_mode(chromix::ColorMode::ANSI16);
    std::ostringstream expected_ok;
    expected_ok << chromix::green << "[set A 1]: ok" << chromix::reset << "\n\n";
    std::ostringstream expected_err;
    expected_err << chromix::red << "[bad]: fail" << chromix::reset << "\n\n";

    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    cdsl::core::diagnostics_success("ok", {"set", "A", "1"});
    cdsl::core::diagnostics_error("fail", {"bad"});
    const std::string color_out = testing::internal::GetCapturedStdout();
    const std::string color_err = testing::internal::GetCapturedStderr();

    EXPECT_EQ(color_out, expected_ok.str());
    EXPECT_NE(color_out.find("\033[92m"), std::string::npos);
    EXPECT_NE(color_err.find(expected_err.str()), std::string::npos);
    EXPECT_NE(color_err.find("\033[91m"), std::string::npos);
    EXPECT_NE(color_err.find("Logging error: logging not initialized: call Init first"),
              std::string::npos);
}

}  // namespace
