#include <gtest/gtest.h>
#include <sys/select.h>
#include <unistd.h>

#include <chrono>
#include <limits>
#include <ostream>
#include <string>
#include <thread>
#include <vector>

#include "core/config.hpp"
#include "core/variables.hpp"
#include "custom_types/types.hpp"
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

struct InstructionOutputCase {
    const char* name;
    cdsl::custom_types::Instruction tokens;
    const char* expected_substring;
};

void PrintTo(const InstructionOutputCase& c, std::ostream* os) {
    *os << c.name << " -> \"" << c.expected_substring << "\"";
}

template <typename Param>
std::string ParamName(const ::testing::TestParamInfo<Param>& info) {
    return info.param.name;
}

class InstructionFixture : public ::testing::Test {
protected:
    void SetUp() override {
        cdsl::core::clear_variables();
        (void)cdsl::logging::close();
        ASSERT_TRUE(cdsl::logging::init_at(tmp_.path() / "cdsl.log").has_value());
    }

    void TearDown() override {
        (void)cdsl::logging::close();
        cdsl::core::clear_variables();
    }

    cdsl::test::TempDir tmp_;
};

TEST_F(InstructionFixture, SetWorkflowValidCases) {
    cdsl::test::StreamCapture cap;
    cdsl::instructions::process_set({"set", "A", "121"});
    cdsl::instructions::process_set({"set", "B", "#[10+20*2]"});
    cdsl::instructions::process_set({"set", "C", "$B"});
    cdsl::instructions::process_set({"set", "C", "$C"});  // self-assignment
    cdsl::instructions::process_set({"set", "S", "1e-5"});
    cdsl::instructions::process_set({"set", "N", "NaN"});
    const auto [out, err] = cap.finish();

    EXPECT_TRUE(err.empty());
    EXPECT_NE(out.find("[set A 121]: Variable A set to 121"), std::string::npos);
    EXPECT_NE(out.find("[set B #[10+20*2]]: Variable B set to 50"), std::string::npos);
    EXPECT_NE(out.find("[set C $B]: Variable C set to 50"), std::string::npos);
    EXPECT_NE(out.find("[set C $C]: Variable C set to 50"), std::string::npos);
    EXPECT_NE(out.find("[set S 1e-5]: Variable S set to 1e-05"), std::string::npos);
    EXPECT_NE(out.find("[set N NaN]: Variable N set to NaN"), std::string::npos);
}

class SetErrorParamTest
    : public InstructionFixture
    , public ::testing::WithParamInterface<InstructionOutputCase> {};

TEST_P(SetErrorParamTest, ReportsErrorOnInvalidSetInstruction) {
    const auto& param = GetParam();
    cdsl::test::StreamCapture cap;
    cdsl::instructions::process_set(param.tokens);
    const auto [out, err] = cap.finish();
    EXPECT_TRUE(out.empty());
    EXPECT_NE(err.find(param.expected_substring), std::string::npos) << err;
}

INSTANTIATE_TEST_SUITE_P(
    Instructions, SetErrorParamTest,
    ::testing::Values(
        InstructionOutputCase{"NoArgs", {"set"}, "[set]: Invalid number of arguments."},
        InstructionOutputCase{
            "MissingValue", {"set", "X"}, "[set X]: Invalid number of arguments."},
        InstructionOutputCase{
            "TooManyArgs", {"set", "X", "1", "2"}, "[set X 1 2]: Invalid number of arguments."},
        InstructionOutputCase{
            "DigitStartVar", {"set", "1bad", "10"}, "[set 1bad 10]: Invalid variable name: 1bad"},
        InstructionOutputCase{
            "HyphenVar", {"set", "a-b", "10"}, "[set a-b 10]: Invalid variable name: a-b"},
        InstructionOutputCase{
            "UnknownVar", {"set", "X", "$MISSING"}, "[set X $MISSING]: Unknown variable: MISSING"},
        InstructionOutputCase{"BareDollar", {"set", "X", "$"}, "[set X $]: Unknown variable: "},
        InstructionOutputCase{
            "MalformedExpr", {"set", "X", "#["}, "[set X #[]: Invalid expression"},
        InstructionOutputCase{
            "DivByZeroExpr", {"set", "X", "#[10/0]"}, "[set X #[10/0]]: division by zero"},
        InstructionOutputCase{
            "TrailingAlpha", {"set", "X", "12abc"}, "[set X 12abc]: invalid value: 12abc"},
        InstructionOutputCase{
            "FloatOverflow", {"set", "X", "1e50"}, "[set X 1e50]: value out of range"}),
    ParamName<InstructionOutputCase>);

TEST_F(InstructionFixture, PrintWorkflowAndErrors) {
    cdsl::core::set_variable("A", 121.0f);
    cdsl::core::set_variable("B", 50.0f);

    cdsl::test::StreamCapture cap;
    cdsl::instructions::process_print({"print", "$A"});
    cdsl::instructions::process_print({"print", "A"});  // bare variable name
    cdsl::instructions::process_print({"print", "#[($A+$B)/2]"});

    cdsl::instructions::process_print({"print"});
    cdsl::instructions::process_print({"print", "$A", "$B"});
    cdsl::instructions::process_print({"print", "$"});
    cdsl::instructions::process_print({"print", "$NO_SUCH_VAR"});
    cdsl::instructions::process_print({"print", "#[10+20"});
    cdsl::instructions::process_print({"print", "#[10/0]"});
    const auto [out, err] = cap.finish();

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

    cdsl::test::StreamCapture cap;
    cdsl::instructions::process_wait({"wait", "0"});
    cdsl::instructions::process_wait({"wait", "1"});
    cdsl::instructions::process_wait({"wait", "$delay"});
    cdsl::instructions::process_wait({"wait", "#[2+3]"});

    // Errors and float-cast-overflow boundaries.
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
    cdsl::instructions::process_wait({"wait", "$nan_v"});
    cdsl::instructions::process_wait({"wait", "$inf_v"});
    cdsl::instructions::process_wait({"wait", "$huge_v"});
    cdsl::instructions::process_wait({"wait", "#[100000000000000000000*100000000000000000000]"});
    const auto [out, err] = cap.finish();

    EXPECT_NE(out.find("[wait 0]: Waiting for 0 milliseconds"), std::string::npos);
    EXPECT_NE(out.find("[wait 1]: Waiting for 1 milliseconds"), std::string::npos);
    EXPECT_NE(out.find("[wait $delay]: Waiting for 2 milliseconds"), std::string::npos);
    EXPECT_NE(out.find("[wait #[2+3]]: Waiting for 5 milliseconds"), std::string::npos);
    EXPECT_NE(out.find("Time left: 0 ms"), std::string::npos);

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

    {
        cdsl::test::StreamCapture cap;
        cdsl::instructions::process_printc(empty_cfg);
        const auto [empty_out, empty_err] = cap.finish();
        EXPECT_NE(empty_out.find("No components configured"), std::string::npos);
        EXPECT_TRUE(empty_err.empty());
    }

    cdsl::core::Config cfg;
    cfg.arduino.port = "/dev/ttyUSBX";
    cfg.arduino.baud_rate = 115200;
    cfg.components["VERY_LONG_COMPONENT_NAME"] = {
        .id = 100, .min = -180, .max = 180, .default_value = -45};
    cfg.components["A"] = {.id = 2, .min = 0, .max = 10, .default_value = 5};

    cdsl::test::StreamCapture cap;
    cdsl::instructions::process_printc(cfg);
    const auto [out, err] = cap.finish();
    EXPECT_TRUE(err.empty());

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

    cdsl::test::StreamCapture cap;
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
    // Valid boundary passes limit check and fails only on opening nonexistent port.
    cdsl::runtime::process_instruction(cfg, {"move", "BASE", "$ok_v"});
    cdsl::runtime::process_instruction(cfg, {"move", "BASE", "#[10+20]"});
    cdsl::runtime::process_instruction(cfg, {"bogus", "1"});
    const auto [out, err] = cap.finish();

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
    {
        cdsl::test::StreamCapture cap;
        cdsl::instructions::process_reset(empty_cfg, {"reset"});
        EXPECT_NE(cap.finish().second.find("No valid components available to reset"),
                  std::string::npos);
    }

    cdsl::core::Config cfg;
    cfg.arduino.port = "/dev/nonexistent_cdsl_port";
    cfg.arduino.baud_rate = 9600;
    cfg.components["SECOND"] = {.id = 5, .min = 0, .max = 180, .default_value = 90};
    cfg.components["FIRST"] = {.id = 1, .min = 0, .max = 180, .default_value = 999};

    const auto start = std::chrono::steady_clock::now();
    cdsl::test::StreamCapture cap;
    cdsl::instructions::process_reset(cfg, {"reset"});
    const auto [out, err] = cap.finish();
    const auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_TRUE(out.empty());
    EXPECT_LT(elapsed, std::chrono::seconds(1));
    EXPECT_NE(err.find("Value out of range for FIRST: 999.000000"), std::string::npos);
}

TEST_F(InstructionFixture, MoveAndResetOverPtySerial) {
    cdsl::test::PtyPair pty;
    ASSERT_TRUE(pty.open());

    cdsl::core::Config cfg;
    cfg.arduino.port = pty.slave_name();
    cfg.arduino.baud_rate = 115200;
    cfg.components["BASE"] = {.id = 2, .min = 0, .max = 180, .default_value = 90};

    bool stop = false;
    std::thread responder([&]() {
        std::string buf;
        char ch = '\0';
        while (!stop) {
            fd_set fds;
            FD_ZERO(&fds);
            FD_SET(pty.master(), &fds);
            timeval tv{.tv_sec = 0, .tv_usec = 50000};
            if (::select(pty.master() + 1, &fds, nullptr, nullptr, &tv) > 0) {
                if (::read(pty.master(), &ch, 1) == 1) {
                    buf.push_back(ch);
                    if (ch == '\n') {
                        const auto sp = buf.find(' ');
                        const std::string id = buf.substr(0, sp);
                        const std::string val = buf.substr(sp + 1);
                        const std::string reply = "EXECUTED: " + id + " " + val;
                        EXPECT_EQ(::write(pty.master(), reply.data(), reply.size()),
                                  static_cast<ssize_t>(reply.size()));
                        buf.clear();
                    }
                }
            }
        }
    });

    cdsl::test::StreamCapture cap;
    cdsl::instructions::process_move(cfg, {"move", "BASE", "45"});
    cdsl::instructions::process_reset(cfg, {"reset"});
    const auto [out, err] = cap.finish();

    stop = true;
    responder.join();

    EXPECT_TRUE(err.empty());
    EXPECT_NE(out.find("[move BASE 45]: Moved BASE by 45"), std::string::npos);
    EXPECT_NE(out.find("[reset]: Moved BASE by 90"), std::string::npos);
    EXPECT_NE(out.find("[reset]: All components reset to their default positions"),
              std::string::npos);
}

}  // namespace
