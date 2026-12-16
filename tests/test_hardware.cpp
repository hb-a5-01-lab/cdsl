#include <gtest/gtest.h>
#include <termios.h>
#include <unistd.h>

#include <chrono>
#include <fstream>
#include <limits>
#include <ostream>
#include <string>
#include <thread>

#include "core/config.hpp"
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

struct InvalidValueCase {
    const char* name;
    float value;
    const char* expected_substring;
};

void PrintTo(const InvalidValueCase& c, std::ostream* os) {
    *os << c.name << " (" << c.value << ")";
}

struct BadBaudCase {
    const char* name;
    int baud_rate;
};

void PrintTo(const BadBaudCase& c, std::ostream* os) {
    *os << c.name << " (" << c.baud_rate << ")";
}

struct ProtocolErrorCase {
    const char* name;
    const char* reply;
    const char* expected_error;
};

void PrintTo(const ProtocolErrorCase& c, std::ostream* os) {
    *os << c.name;
}

template <typename Param>
std::string ParamName(const ::testing::TestParamInfo<Param>& info) {
    return info.param.name;
}

class InvalidValueParamTest : public ::testing::TestWithParam<InvalidValueCase> {};

TEST_P(InvalidValueParamTest, RejectsNonFiniteOrOutOfRangeValues) {
    const auto& param = GetParam();
    const auto cfg = make_cfg("/dev/nonexistent_cdsl_serial_port");
    auto res = cdsl::hardware::send_command_with_delay(cfg, "BASE", param.value,
                                                       std::chrono::milliseconds(0));
    ASSERT_FALSE(res.has_value());
    EXPECT_NE(res.error().find(param.expected_substring), std::string::npos) << res.error();
}

INSTANTIATE_TEST_SUITE_P(
    HardwareArduino, InvalidValueParamTest,
    ::testing::Values(
        InvalidValueCase{"QuietNaN", std::numeric_limits<float>::quiet_NaN(), "invalid value: NaN"},
        InvalidValueCase{"PosInf", std::numeric_limits<float>::infinity(), "invalid value: +Inf"},
        InvalidValueCase{"NegInf", -std::numeric_limits<float>::infinity(), "invalid value: -Inf"},
        InvalidValueCase{"BelowMin", -0.001f, "value must be between 0 and 180:"},
        InvalidValueCase{"AboveMax", 180.001f, "value must be between 0 and 180:"}),
    ParamName<InvalidValueCase>);

class UnsupportedBaudRateParamTest : public ::testing::TestWithParam<BadBaudCase> {};

TEST_P(UnsupportedBaudRateParamTest, RejectsUnsupportedBaudRate) {
    const auto cfg = make_cfg("/dev/nonexistent", GetParam().baud_rate);
    auto res =
        cdsl::hardware::send_command_with_delay(cfg, "BASE", 0.0f, std::chrono::milliseconds(0));
    ASSERT_FALSE(res.has_value());
    EXPECT_NE(res.error().find("unsupported baud rate:"), std::string::npos) << res.error();
}

INSTANTIATE_TEST_SUITE_P(HardwareArduino, UnsupportedBaudRateParamTest,
                         ::testing::Values(BadBaudCase{"Zero", 0}, BadBaudCase{"Negative", -9600},
                                           BadBaudCase{"Baud4800", 4800},
                                           BadBaudCase{"Arbitrary", 123456}),
                         ParamName<BadBaudCase>);

TEST(HardwareArduinoTest, UnknownComponentMissingPortAndNonTtyFile) {
    const auto cfg = make_cfg("/dev/nonexistent_cdsl_serial_port");

    auto bad_comp =
        cdsl::hardware::send_command_with_delay(cfg, "UNKNOWN", 0.0f, std::chrono::milliseconds(0));
    ASSERT_FALSE(bad_comp.has_value());
    EXPECT_NE(bad_comp.error().find("get component ID for \"UNKNOWN\":"), std::string::npos);

    auto bad_port =
        cdsl::hardware::send_command_with_delay(cfg, "BASE", 90.0f, std::chrono::milliseconds(0));
    ASSERT_FALSE(bad_port.has_value());
    EXPECT_NE(bad_port.error().find("open serial port \"/dev/nonexistent_cdsl_serial_port\":"),
              std::string::npos);

    // Regular file is not a tty -> configure_serial fails cleanly.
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

class SupportedBaudRatePtyTest : public ::testing::TestWithParam<int> {};

TEST_P(SupportedBaudRatePtyTest, FlushesStartupNoiseAndAcknowledgesCommand) {
    const int baud = GetParam();
    cdsl::test::PtyPair pty;
    ASSERT_TRUE(pty.open());

    termios tty{};
    ASSERT_EQ(::tcgetattr(pty.slave(), &tty), 0);
    tty.c_lflag &= ~static_cast<tcflag_t>(ECHO | ICANON);
    ASSERT_EQ(::tcsetattr(pty.slave(), TCSANOW, &tty), 0);

    const char noise[] = "BOOTING...\r\nREADY\r\n";
    ASSERT_EQ(::write(pty.master(), noise, sizeof(noise) - 1),
              static_cast<ssize_t>(sizeof(noise) - 1));

    const auto cfg = make_cfg(pty.slave_name(), baud, 7);
    std::thread responder([master_fd = pty.master()]() {
        std::string received;
        char ch = '\0';
        while (::read(master_fd, &ch, 1) == 1) {
            received.push_back(ch);
            if (ch == '\n') {
                break;
            }
        }
        EXPECT_EQ(received, "7 180.000000\n");
        const std::string reply = "EXECUTED: 7 180.000000\r\n";
        EXPECT_EQ(::write(master_fd, reply.data(), reply.size()),
                  static_cast<ssize_t>(reply.size()));
    });

    cdsl::test::StreamCapture cap;
    auto res =
        cdsl::hardware::send_command_with_delay(cfg, "BASE", 180.0f, std::chrono::milliseconds(30));
    (void)cap.finish();
    responder.join();
    EXPECT_TRUE(res.has_value()) << "baud=" << baud << " err=" << res.error();
}

INSTANTIATE_TEST_SUITE_P(HardwareArduino, SupportedBaudRatePtyTest,
                         ::testing::Values(9600, 19200, 38400, 57600, 115200),
                         [](const ::testing::TestParamInfo<int>& info) {
                             return "Baud" + std::to_string(info.param);
                         });

class ProtocolErrorResponseParamTest : public ::testing::TestWithParam<ProtocolErrorCase> {};

TEST_P(ProtocolErrorResponseParamTest, FailsOnRejectedOrUnexpectedReply) {
    const auto& param = GetParam();
    cdsl::test::PtyPair pty;
    ASSERT_TRUE(pty.open());

    const auto cfg = make_cfg(pty.slave_name(), 115200, 3);
    std::thread responder([master_fd = pty.master(), reply = std::string(param.reply)]() {
        char ch = '\0';
        while (::read(master_fd, &ch, 1) == 1) {
            if (ch == '\n') {
                break;
            }
        }
        EXPECT_EQ(::write(master_fd, reply.data(), reply.size()),
                  static_cast<ssize_t>(reply.size()));
    });

    cdsl::test::StreamCapture cap;
    auto res =
        cdsl::hardware::send_command_with_delay(cfg, "BASE", 0.0f, std::chrono::milliseconds(10));
    (void)cap.finish();
    responder.join();

    ASSERT_FALSE(res.has_value());
    EXPECT_EQ(res.error(), param.expected_error);
}

INSTANTIATE_TEST_SUITE_P(
    HardwareArduino, ProtocolErrorResponseParamTest,
    ::testing::Values(ProtocolErrorCase{"RejectedCrlf", "REJECTED\r\n",
                                        "arduino rejected component 3 with value 0.000000"},
                      ProtocolErrorCase{"MissingTrailingSpace", "EXECUTED: 3\n",
                                        "unexpected Arduino response: \"EXECUTED: 3\""},
                      ProtocolErrorCase{"WrongComponentId", "EXECUTED: 4 0.000000\n",
                                        "unexpected Arduino response: \"EXECUTED: 4 0.000000\""},
                      ProtocolErrorCase{"EmptyLine", "\n", "unexpected Arduino response: \"\""}),
    ParamName<ProtocolErrorCase>);

TEST(HardwareArduinoTest, PeerHangupDoesNotBusySpin) {
    cdsl::test::PtyPair pty;
    ASSERT_TRUE(pty.open());

    const auto cfg = make_cfg(pty.slave_name(), 115200, 3);
    std::thread killer([&]() {
        char ch = '\0';
        while (::read(pty.master(), &ch, 1) == 1) {
            if (ch == '\n') {
                break;
            }
        }
        pty.close_master();
    });

    const auto start = std::chrono::steady_clock::now();
    cdsl::test::StreamCapture cap;
    auto res =
        cdsl::hardware::send_command_with_delay(cfg, "BASE", 45.0f, std::chrono::milliseconds(10));
    (void)cap.finish();
    const auto elapsed = std::chrono::steady_clock::now() - start;
    killer.join();

    ASSERT_FALSE(res.has_value());
    EXPECT_LT(elapsed, std::chrono::seconds(2));
}

TEST(HardwareArduinoTest, ResponseTimeout) {
    cdsl::test::PtyPair pty;
    ASSERT_TRUE(pty.open());

    const auto cfg = make_cfg(pty.slave_name(), 115200, 3);
    cdsl::test::StreamCapture cap;
    auto res =
        cdsl::hardware::send_command_with_delay(cfg, "BASE", 45.0f, std::chrono::milliseconds(10));
    (void)cap.finish();

    ASSERT_FALSE(res.has_value());
    EXPECT_EQ(res.error(), "receive Arduino response: timed out waiting for Arduino response");
}

}  // namespace
