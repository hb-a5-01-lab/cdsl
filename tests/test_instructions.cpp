#include <gtest/gtest.h>
#include <pty.h>
#include <unistd.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "core/config.hpp"
#include "core/variables.hpp"
#include "hardware/arduino.hpp"
#include "instructions/move.hpp"
#include "instructions/print.hpp"
#include "instructions/printc.hpp"
#include "instructions/reset.hpp"
#include "instructions/set.hpp"
#include "instructions/wait.hpp"
#include "logging/logger.hpp"
#include "runtime/runtime.hpp"
#include "test_helpers.hpp"

namespace {

class InstructionFixture : public ::testing::Test {
protected:
    void SetUp() override {
        cdsl::core::clear_variables();
        (void)cdsl::logging::close();
        ASSERT_TRUE(cdsl::logging::init_at(tmp_.path() / "cdsl.log").has_value());
    }

    void TearDown() override {
        (void)cdsl::logging::close();
    }

    cdsl::test::TempDir tmp_;
};

TEST_F(InstructionFixture, SetWorkflowAndErrors) {
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();

    cdsl::instructions::process_set({"set", "A", "121"});
    cdsl::instructions::process_set({"set", "B", "#[10+20*2]"});
    cdsl::instructions::process_set({"set", "C", "$B"});
    cdsl::instructions::process_set({"set", "C", "$C"});  // self-assignment
    cdsl::instructions::process_set({"set", "S", "1e-5"});
    cdsl::instructions::process_set({"set", "N", "NaN"});

    // Errors
    cdsl::instructions::process_set({"set"});
    cdsl::instructions::process_set({"set", "X"});
    cdsl::instructions::process_set({"set", "X", "1", "2"});
    cdsl::instructions::process_set({"set", "1bad", "10"});
    cdsl::instructions::process_set({"set", "a-b", "10"});
    cdsl::instructions::process_set({"set", "X", "$MISSING"});
    cdsl::instructions::process_set({"set", "X", "$"});
    cdsl::instructions::process_set({"set", "X", "#["});
    cdsl::instructions::process_set({"set", "X", "#[10/0]"});
    cdsl::instructions::process_set({"set", "X", "12abc"});
    cdsl::instructions::process_set({"set", "X", "1e50"});

    const std::string out = testing::internal::GetCapturedStdout();
    const std::string err = testing::internal::GetCapturedStderr();

    EXPECT_NE(out.find("[set A 121]: Variable A set to 121"), std::string::npos);
    EXPECT_NE(out.find("[set B #[10+20*2]]: Variable B set to 50"), std::string::npos);
    EXPECT_NE(out.find("[set C $B]: Variable C set to 50"), std::string::npos);
    EXPECT_NE(out.find("[set C $C]: Variable C set to 50"), std::string::npos);
    EXPECT_NE(out.find("[set S 1e-5]: Variable S set to 1e-05"), std::string::npos);
    EXPECT_NE(out.find("[set N NaN]: Variable N set to NaN"), std::string::npos);

    EXPECT_NE(err.find("[set]: Invalid number of arguments."), std::string::npos);
    EXPECT_NE(err.find("[set X]: Invalid number of arguments."), std::string::npos);
    EXPECT_NE(err.find("[set X 1 2]: Invalid number of arguments."), std::string::npos);
    EXPECT_NE(err.find("[set 1bad 10]: Invalid variable name: 1bad"), std::string::npos);
    EXPECT_NE(err.find("[set a-b 10]: Invalid variable name: a-b"), std::string::npos);
    EXPECT_NE(err.find("[set X $MISSING]: Unknown variable: MISSING"), std::string::npos);
    EXPECT_NE(err.find("[set X $]: Unknown variable: "), std::string::npos);
    EXPECT_NE(err.find("[set X #[]: Invalid expression"), std::string::npos);
    EXPECT_NE(err.find("[set X #[10/0]]: division by zero"), std::string::npos);
    EXPECT_NE(err.find("[set X 12abc]: invalid value: 12abc"), std::string::npos);
    EXPECT_NE(err.find("[set X 1e50]: value out of range"), std::string::npos);
}

TEST_F(InstructionFixture, PrintWorkflowAndErrors) {
    cdsl::core::set_variable("A", 121.0f);
    cdsl::core::set_variable("B", 50.0f);

    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();

    cdsl::instructions::process_print({"print", "$A"});
    cdsl::instructions::process_print({"print", "A"});  // bare variable name (TrimPrefix "$")
    cdsl::instructions::process_print({"print", "#[($A+$B)/2]"});

    cdsl::instructions::process_print({"print"});
    cdsl::instructions::process_print({"print", "$A", "$B"});
    cdsl::instructions::process_print({"print", "$"});
    cdsl::instructions::process_print({"print", "$NO_SUCH_VAR"});
    cdsl::instructions::process_print({"print", "#[10+20"});
    cdsl::instructions::process_print({"print", "#[10/0]"});

    const std::string out = testing::internal::GetCapturedStdout();
    const std::string err = testing::internal::GetCapturedStderr();

    EXPECT_NE(out.find("[print $A]: 121"), std::string::npos);
    EXPECT_NE(out.find("[print A]: 121"), std::string::npos);
    EXPECT_NE(out.find("[print #[($A+$B)/2]]: 85.5"), std::string::npos);

    EXPECT_NE(err.find("[print]: Invalid number of arguments."), std::string::npos);
    EXPECT_NE(err.find("[print $A $B]: Invalid number of arguments."), std::string::npos);
    EXPECT_NE(err.find("[print $]: No variable with name "), std::string::npos);
    EXPECT_NE(err.find("[print $NO_SUCH_VAR]: No variable with name NO_SUCH_VAR"),
              std::string::npos);
    EXPECT_NE(err.find("[print #[10+20]: Invalid expression"), std::string::npos);
    EXPECT_NE(err.find("[print #[10/0]]: division by zero"), std::string::npos);
}

TEST_F(InstructionFixture, WaitValidationAndFloatCastSafety) {
    cdsl::core::set_variable("delay", 2.9f);
    cdsl::core::set_variable("neg", -1.0f);
    cdsl::core::set_variable("nan_v", std::numeric_limits<float>::quiet_NaN());
    cdsl::core::set_variable("inf_v", std::numeric_limits<float>::infinity());
    cdsl::core::set_variable("huge_v", 1e25f);

    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();

    cdsl::instructions::process_wait({"wait", "0"});
    cdsl::instructions::process_wait({"wait", "1"});
    cdsl::instructions::process_wait({"wait", "$delay"});
    cdsl::instructions::process_wait({"wait", "#[2+3]"});

    // Errors & UB boundaries
    cdsl::instructions::process_wait({"wait"});
    cdsl::instructions::process_wait({"wait", "1", "2"});
    cdsl::instructions::process_wait({"wait", "-5"});
    cdsl::instructions::process_wait({"wait", "$neg"});
    cdsl::instructions::process_wait({"wait", "#[1-5]"});
    cdsl::instructions::process_wait({"wait", "1.5"});
    cdsl::instructions::process_wait({"wait", "abc"});
    cdsl::instructions::process_wait({"wait", "99999999999999999999999"});
    cdsl::instructions::process_wait({"wait", "$UNDEF"});
    cdsl::instructions::process_wait({"wait", "#["});
    cdsl::instructions::process_wait({"wait", "#[1/0]"});
    // Must not trigger UBSan float-cast-overflow:
    cdsl::instructions::process_wait({"wait", "$nan_v"});
    cdsl::instructions::process_wait({"wait", "$inf_v"});
    cdsl::instructions::process_wait({"wait", "$huge_v"});
    cdsl::instructions::process_wait({"wait", "#[100000000000000000000*100000000000000000000]"});

    const std::string out = testing::internal::GetCapturedStdout();
    const std::string err = testing::internal::GetCapturedStderr();

    EXPECT_NE(out.find("[wait 0]: Waiting for 0 milliseconds"), std::string::npos);
    EXPECT_NE(out.find("[wait 1]: Waiting for 1 milliseconds"), std::string::npos);
    EXPECT_NE(out.find("[wait $delay]: Waiting for 2 milliseconds"), std::string::npos);
    EXPECT_NE(out.find("[wait #[2+3]]: Waiting for 5 milliseconds"), std::string::npos);

    EXPECT_NE(err.find("[wait]: Invalid number of arguments."), std::string::npos);
    EXPECT_NE(err.find("[wait 1 2]: Invalid number of arguments."), std::string::npos);
    EXPECT_NE(err.find("[wait -5]: Delay cannot be negative: -5"), std::string::npos);
    EXPECT_NE(err.find("[wait $neg]: Delay cannot be negative: -1"), std::string::npos);
    EXPECT_NE(err.find("[wait #[1-5]]: Delay cannot be negative: -4"), std::string::npos);
    EXPECT_NE(err.find("[wait 1.5]: invalid value: 1.5"), std::string::npos);
    EXPECT_NE(err.find("[wait abc]: invalid value: abc"), std::string::npos);
    EXPECT_NE(err.find("[wait 99999999999999999999999]: value out of range"), std::string::npos);
    EXPECT_NE(err.find("[wait $UNDEF]: Unknown variable: UNDEF"), std::string::npos);
    EXPECT_NE(err.find("[wait #[]: Invalid expression"), std::string::npos);
    EXPECT_NE(err.find("[wait #[1/0]]: division by zero"), std::string::npos);
    EXPECT_NE(err.find("[wait $nan_v]:"), std::string::npos);
    EXPECT_NE(err.find("[wait $inf_v]:"), std::string::npos);
    EXPECT_NE(err.find("[wait $huge_v]:"), std::string::npos);
}

TEST_F(InstructionFixture, PrintcFormattingWithWideColumnsAndEmpty) {
    cdsl::core::Config empty_cfg;
    empty_cfg.arduino.port = "/dev/ttyS0";
    empty_cfg.arduino.baud_rate = 9600;

    testing::internal::CaptureStdout();
    cdsl::instructions::process_printc(empty_cfg);
    const std::string empty_out = testing::internal::GetCapturedStdout();
    EXPECT_NE(empty_out.find("No components configured"), std::string::npos);

    cdsl::core::Config cfg;
    cfg.arduino.port = "/dev/ttyUSBX";
    cfg.arduino.baud_rate = 115200;
    cfg.components["VERY_LONG_COMPONENT_NAME"] = {
        .id = 100, .min = -180, .max = 180, .default_value = -45};
    cfg.components["A"] = {.id = 2, .min = 0, .max = 10, .default_value = 5};

    testing::internal::CaptureStdout();
    cdsl::instructions::process_printc(cfg);
    const std::string out = testing::internal::GetCapturedStdout();

    const auto pos_a = out.find("2    | A");
    const auto pos_long = out.find("100  | VERY_LONG_COMPONENT_NAME");
    ASSERT_NE(pos_a, std::string::npos);
    ASSERT_NE(pos_long, std::string::npos);
    EXPECT_LT(pos_a, pos_long);
    EXPECT_NE(out.find("-180-180"), std::string::npos);
}

TEST_F(InstructionFixture, MoveValidationAndRuntimeCaseInsensitivity) {
    cdsl::core::Config cfg;
    cfg.arduino.port = "/dev/nonexistent_cdsl_port";
    cfg.arduino.baud_rate = 9600;
    cfg.components["BASE"] = {.id = 0, .min = 10, .max = 170, .default_value = 90};

    cdsl::core::set_variable("nan_v", std::numeric_limits<float>::quiet_NaN());
    cdsl::core::set_variable("ok_v", 90.0f);

    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();

    cdsl::runtime::process_instruction(cfg, {});  // no-op
    cdsl::runtime::process_instruction(cfg, {"SET", "x", "15"});
    cdsl::runtime::process_instruction(cfg, {"Print", "$x"});
    cdsl::runtime::process_instruction(cfg, {"mOvE", "BASE"});
    cdsl::runtime::process_instruction(cfg, {"move", "BASE", "10", "extra"});
    cdsl::runtime::process_instruction(cfg, {"move", "UNKNOWN", "10"});
    cdsl::runtime::process_instruction(cfg, {"move", "BASE", "9.9"});
    cdsl::runtime::process_instruction(cfg, {"move", "BASE", "170.1"});
    cdsl::runtime::process_instruction(cfg, {"move", "BASE", "$nan_v"});
    cdsl::runtime::process_instruction(cfg, {"move", "BASE", "$UNDEF"});
    cdsl::runtime::process_instruction(cfg, {"move", "BASE", "#["});
    cdsl::runtime::process_instruction(cfg, {"move", "BASE", "#[1/0]"});
    cdsl::runtime::process_instruction(cfg, {"move", "BASE", "abc"});
    // Valid boundary passes limit check and fails only on opening nonexistent
    // port
    cdsl::runtime::process_instruction(cfg, {"move", "BASE", "$ok_v"});
    cdsl::runtime::process_instruction(cfg, {"move", "BASE", "#[10+20]"});
    cdsl::runtime::process_instruction(cfg, {"bogus", "1"});

    const std::string out = testing::internal::GetCapturedStdout();
    const std::string err = testing::internal::GetCapturedStderr();

    EXPECT_NE(out.find("[SET x 15]: Variable x set to 15"), std::string::npos);
    EXPECT_NE(out.find("[Print $x]: 15"), std::string::npos);

    EXPECT_NE(err.find("[mOvE BASE]: Invalid number of arguments."), std::string::npos);
    EXPECT_NE(err.find("[move BASE 10 extra]: Invalid number of arguments."), std::string::npos);
    EXPECT_NE(err.find("[move UNKNOWN 10]: Undefined component: UNKNOWN"), std::string::npos);
    EXPECT_NE(err.find("[move BASE 9.9]: Value out of range for BASE: 9.900000"),
              std::string::npos);
    EXPECT_NE(err.find("[move BASE 170.1]: Value out of range for BASE: 170.100006"),
              std::string::npos);
    EXPECT_NE(err.find("[move BASE $nan_v]: Value out of range for BASE:"), std::string::npos);
    EXPECT_NE(err.find("[move BASE $UNDEF]: Unknown variable: UNDEF"), std::string::npos);
    EXPECT_NE(err.find("[move BASE #[]: Invalid expression"), std::string::npos);
    EXPECT_NE(err.find("[move BASE #[1/0]]: division by zero"), std::string::npos);
    EXPECT_NE(err.find("[move BASE abc]: invalid value: abc"), std::string::npos);
    EXPECT_NE(err.find("[move BASE $ok_v]: open serial port"), std::string::npos);
    EXPECT_NE(err.find("[move BASE #[10+20]]: open serial port"), std::string::npos);
    EXPECT_NE(err.find("[bogus 1]: Invalid action: bogus"), std::string::npos);
}

TEST_F(InstructionFixture, ResetAbortsOnFirstFailureAndRespectsOrder) {
    cdsl::core::Config empty_cfg;
    testing::internal::CaptureStderr();
    cdsl::instructions::process_reset(empty_cfg, {"reset"});
    EXPECT_NE(testing::internal::GetCapturedStderr().find("No valid components available to reset"),
              std::string::npos);

    // Multi-component reset aborts cleanly on first component failure without
    // sleeping 2s. FIRST has id=1 (lower than SECOND id=5) and an out-of-range
    // default so it fails immediately.
    cdsl::core::Config cfg;
    cfg.arduino.port = "/dev/nonexistent_cdsl_port";
    cfg.arduino.baud_rate = 9600;
    cfg.components["SECOND"] = {.id = 5, .min = 0, .max = 180, .default_value = 90};
    cfg.components["FIRST"] = {.id = 1, .min = 0, .max = 180, .default_value = 999};

    const auto start = std::chrono::steady_clock::now();
    testing::internal::CaptureStderr();
    cdsl::instructions::process_reset(cfg, {"reset"});
    const std::string err = testing::internal::GetCapturedStderr();
    const auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_LT(elapsed, std::chrono::seconds(1));
    EXPECT_NE(err.find("Value out of range for FIRST: 999.000000"), std::string::npos);
}

TEST_F(InstructionFixture, MoveAndResetOverPtySerial) {
    int master_fd = -1;
    int slave_fd = -1;
    char slave_name[256]{};
    ASSERT_EQ(::openpty(&master_fd, &slave_fd, slave_name, nullptr, nullptr), 0);

    cdsl::core::Config cfg;
    cfg.arduino.port = slave_name;
    cfg.arduino.baud_rate = 115200;
    cfg.components["BASE"] = {.id = 2, .min = 0, .max = 180, .default_value = 90};

    bool stop = false;
    std::thread responder([&]() {
        std::string buf;
        char ch = '\0';
        while (!stop) {
            fd_set fds;
            FD_ZERO(&fds);
            FD_SET(master_fd, &fds);
            timeval tv{.tv_sec = 0, .tv_usec = 50000};
            if (::select(master_fd + 1, &fds, nullptr, nullptr, &tv) > 0) {
                if (::read(master_fd, &ch, 1) == 1) {
                    buf.push_back(ch);
                    if (ch == '\n') {
                        const auto sp = buf.find(' ');
                        const std::string id = buf.substr(0, sp);
                        const std::string val = buf.substr(sp + 1);
                        const std::string reply = "EXECUTED: " + id + " " + val;
                        EXPECT_EQ(::write(master_fd, reply.data(), reply.size()),
                                  static_cast<ssize_t>(reply.size()));
                        buf.clear();
                    }
                }
            }
        }
    });

    testing::internal::CaptureStdout();
    cdsl::instructions::process_move(cfg, {"move", "BASE", "45"});
    cdsl::instructions::process_reset(cfg, {"reset"});
    const std::string out = testing::internal::GetCapturedStdout();

    stop = true;
    responder.join();
    ::close(slave_fd);
    ::close(master_fd);

    EXPECT_NE(out.find("[move BASE 45]: Moved BASE by 45"), std::string::npos);
    EXPECT_NE(out.find("[reset]: Moved BASE by 90"), std::string::npos);
    EXPECT_NE(out.find("[reset]: All components reset to their default positions"),
              std::string::npos);
}

}  // namespace
