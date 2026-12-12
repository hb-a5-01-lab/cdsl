#include <gtest/gtest.h>
#include <pty.h>
#include <termios.h>
#include <unistd.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <thread>

#include "core/config.hpp"
#include "core/variables.hpp"
#include "hardware/arduino.hpp"
#include "test_helpers.hpp"

namespace {

cdsl::core::Config make_cfg(const std::string& port, int baud = 115200, std::uint8_t id = 3) {
    cdsl::core::Config cfg;
    cfg.arduino.port = port;
    cfg.arduino.baud_rate = baud;
    cfg.components["BASE"] = {.id = id, .min = 0, .max = 180, .default_value = 90};
    return cfg;
}

TEST(HardwareArduinoTest, InputAndConfigurationValidation) {
    const auto cfg = make_cfg("/dev/nonexistent_cdsl_serial_port");

    auto nan_res = cdsl::hardware::send_command_with_delay(
        cfg, "BASE", std::numeric_limits<float>::quiet_NaN(), std::chrono::milliseconds(0));
    ASSERT_FALSE(nan_res.has_value());
    EXPECT_EQ(nan_res.error(), "invalid value: NaN");

    auto inf_res = cdsl::hardware::send_command_with_delay(
        cfg, "BASE", std::numeric_limits<float>::infinity(), std::chrono::milliseconds(0));
    ASSERT_FALSE(inf_res.has_value());
    EXPECT_EQ(inf_res.error(), "invalid value: +Inf");

    auto ninf_res = cdsl::hardware::send_command_with_delay(
        cfg, "BASE", -std::numeric_limits<float>::infinity(), std::chrono::milliseconds(0));
    ASSERT_FALSE(ninf_res.has_value());
    EXPECT_EQ(ninf_res.error(), "invalid value: -Inf");

    auto low_res =
        cdsl::hardware::send_command_with_delay(cfg, "BASE", -0.001f, std::chrono::milliseconds(0));
    ASSERT_FALSE(low_res.has_value());
    EXPECT_NE(low_res.error().find("value must be between 0 and 180:"), std::string::npos);

    auto high_res = cdsl::hardware::send_command_with_delay(cfg, "BASE", 180.001f,
                                                            std::chrono::milliseconds(0));
    ASSERT_FALSE(high_res.has_value());
    EXPECT_NE(high_res.error().find("value must be between 0 and 180:"), std::string::npos);

    auto bad_comp =
        cdsl::hardware::send_command_with_delay(cfg, "UNKNOWN", 0.0f, std::chrono::milliseconds(0));
    ASSERT_FALSE(bad_comp.has_value());
    EXPECT_NE(bad_comp.error().find("get component ID for \"UNKNOWN\":"), std::string::npos);

    for (int bad_baud : {0, -9600, 4800, 123456}) {
        const auto bad_baud_cfg = make_cfg("/dev/nonexistent", bad_baud);
        auto res = cdsl::hardware::send_command_with_delay(bad_baud_cfg, "BASE", 0.0f,
                                                           std::chrono::milliseconds(0));
        ASSERT_FALSE(res.has_value());
        EXPECT_NE(res.error().find("unsupported baud rate:"), std::string::npos);
    }

    auto bad_port =
        cdsl::hardware::send_command_with_delay(cfg, "BASE", 90.0f, std::chrono::milliseconds(0));
    ASSERT_FALSE(bad_port.has_value());
    EXPECT_NE(bad_port.error().find("open serial port \"/dev/nonexistent_cdsl_serial_port\":"),
              std::string::npos);

    // Regular file is not a tty -> configure_serial fails cleanly
    cdsl::test::TempDir tmp;
    const auto regular_file = tmp.path() / "not_a_tty";
    {
        std::ofstream out(regular_file);
        out << "data";
    }
    const auto reg_cfg = make_cfg(regular_file.string(), 9600);
    auto reg_res = cdsl::hardware::send_command_with_delay(reg_cfg, "BASE", 90.0f,
                                                           std::chrono::milliseconds(0));
    ASSERT_FALSE(reg_res.has_value());
    EXPECT_NE(reg_res.error().find("configure serial port"), std::string::npos);
}

TEST(HardwareArduinoTest, AllBaudRatesStartupFlushAndProtocolResponses) {
    for (int baud : {9600, 19200, 38400, 57600, 115200}) {
        int master_fd = -1;
        int slave_fd = -1;
        char slave_name[256]{};
        ASSERT_EQ(::openpty(&master_fd, &slave_fd, slave_name, nullptr, nullptr), 0);

        // Disable PTY echo before injecting startup noise so master does not
        // read its own noise back.
        termios tty{};
        ASSERT_EQ(::tcgetattr(slave_fd, &tty), 0);
        tty.c_lflag &= ~static_cast<tcflag_t>(ECHO | ICANON);
        ASSERT_EQ(::tcsetattr(slave_fd, TCSANOW, &tty), 0);

        // Send startup noise that should be flushed after init delay
        const char noise[] = "BOOTING...\r\nREADY\r\n";
        ASSERT_EQ(::write(master_fd, noise, sizeof(noise) - 1),
                  static_cast<ssize_t>(sizeof(noise) - 1));

        const auto cfg = make_cfg(slave_name, baud, 7);
        std::thread responder([master_fd]() {
            std::string received;
            char ch = '\0';
            while (::read(master_fd, &ch, 1) == 1) {
                received.push_back(ch);
                if (ch == '\n') {
                    break;
                }
            }
            EXPECT_EQ(received, "7 180.000000\n");
            // CRLF terminated response
            const std::string reply = "EXECUTED: 7 180.000000\r\n";
            EXPECT_EQ(::write(master_fd, reply.data(), reply.size()),
                      static_cast<ssize_t>(reply.size()));
        });

        testing::internal::CaptureStdout();
        auto res = cdsl::hardware::send_command_with_delay(cfg, "BASE", 180.0f,
                                                           std::chrono::milliseconds(30));
        (void)testing::internal::GetCapturedStdout();
        responder.join();
        EXPECT_TRUE(res.has_value()) << "baud=" << baud << " err=" << res.error();

        ::close(slave_fd);
        ::close(master_fd);
    }
}

TEST(HardwareArduinoTest, UnexpectedAndRejectedResponses) {
    int master_fd = -1;
    int slave_fd = -1;
    char slave_name[256]{};
    ASSERT_EQ(::openpty(&master_fd, &slave_fd, slave_name, nullptr, nullptr), 0);

    const auto cfg = make_cfg(slave_name, 115200, 3);

    const auto run_with_reply = [&](const std::string& reply) {
        std::thread responder([master_fd, reply]() {
            char ch = '\0';
            while (::read(master_fd, &ch, 1) == 1) {
                if (ch == '\n') {
                    break;
                }
            }
            EXPECT_EQ(::write(master_fd, reply.data(), reply.size()),
                      static_cast<ssize_t>(reply.size()));
        });
        testing::internal::CaptureStdout();
        auto res = cdsl::hardware::send_command_with_delay(cfg, "BASE", 0.0f,
                                                           std::chrono::milliseconds(10));
        (void)testing::internal::GetCapturedStdout();
        responder.join();
        return res;
    };

    // REJECTED with CRLF
    auto r1 = run_with_reply("REJECTED\r\n");
    ASSERT_FALSE(r1.has_value());
    EXPECT_EQ(r1.error(), "arduino rejected component 3 with value 0.000000");

    // Missing trailing space after ID
    auto r2 = run_with_reply("EXECUTED: 3\n");
    ASSERT_FALSE(r2.has_value());
    EXPECT_EQ(r2.error(), "unexpected Arduino response: \"EXECUTED: 3\"");

    // Wrong component ID
    auto r3 = run_with_reply("EXECUTED: 4 0.000000\n");
    ASSERT_FALSE(r3.has_value());
    EXPECT_EQ(r3.error(), "unexpected Arduino response: \"EXECUTED: 4 0.000000\"");

    // Empty line
    auto r4 = run_with_reply("\n");
    ASSERT_FALSE(r4.has_value());
    EXPECT_EQ(r4.error(), "unexpected Arduino response: \"\"");

    ::close(slave_fd);
    ::close(master_fd);
}

TEST(HardwareArduinoTest, PeerHangupDoesNotBusySpin) {
    int master_fd = -1;
    int slave_fd = -1;
    char slave_name[256]{};
    ASSERT_EQ(::openpty(&master_fd, &slave_fd, slave_name, nullptr, nullptr), 0);

    const auto cfg = make_cfg(slave_name, 115200, 3);
    std::thread killer([&]() {
        char ch = '\0';
        while (::read(master_fd, &ch, 1) == 1) {
            if (ch == '\n') {
                break;
            }
        }
        ::close(master_fd);
    });

    const auto start = std::chrono::steady_clock::now();
    testing::internal::CaptureStdout();
    auto res =
        cdsl::hardware::send_command_with_delay(cfg, "BASE", 45.0f, std::chrono::milliseconds(10));
    (void)testing::internal::GetCapturedStdout();
    const auto elapsed = std::chrono::steady_clock::now() - start;
    killer.join();
    ::close(slave_fd);

    ASSERT_FALSE(res.has_value());
    // Must fail promptly on peer disconnect rather than spinning for the 5s
    // response timeout
    EXPECT_LT(elapsed, std::chrono::seconds(2));
}

TEST(HardwareArduinoTest, ResponseTimeout) {
    int master_fd = -1;
    int slave_fd = -1;
    char slave_name[256]{};
    ASSERT_EQ(::openpty(&master_fd, &slave_fd, slave_name, nullptr, nullptr), 0);

    const auto cfg = make_cfg(slave_name, 115200, 3);
    testing::internal::CaptureStdout();
    auto res =
        cdsl::hardware::send_command_with_delay(cfg, "BASE", 45.0f, std::chrono::milliseconds(10));
    (void)testing::internal::GetCapturedStdout();

    ::close(slave_fd);
    ::close(master_fd);

    ASSERT_FALSE(res.has_value());
    EXPECT_EQ(res.error(), "receive Arduino response: timed out waiting for Arduino response");
}

}  // namespace
