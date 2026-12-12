#include <gtest/gtest.h>

#include <cfloat>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "core/parser.hpp"
#include "core/validation.hpp"
#include "core/variables.hpp"

namespace {

TEST(ParserTest, EmptyAndWhitespaceOnly) {
    EXPECT_TRUE(cdsl::core::tokenize("").empty());
    EXPECT_TRUE(cdsl::core::tokenize("   \t\n\r\v\f  ").empty());
}

TEST(ParserTest, CommentsAndMixedTokens) {
    EXPECT_TRUE(cdsl::core::tokenize("// full line comment").empty());
    EXPECT_TRUE(cdsl::core::tokenize("   //attached comment").empty());
    EXPECT_TRUE(cdsl::core::tokenize("  \t// a b c // d").empty());

    // '//' inside a token does not start a comment (matches Go
    // strings.HasPrefix(token, "//"))
    const auto mid = cdsl::core::tokenize("set a//b 10 // trailing");
    ASSERT_EQ(mid.size(), 3u);
    EXPECT_EQ(mid[0], "set");
    EXPECT_EQ(mid[1], "a//b");
    EXPECT_EQ(mid[2], "10");

    const auto multi = cdsl::core::tokenize("  set\tspeed\n100\r\v#[10+20]  // ignore rest ");
    ASSERT_EQ(multi.size(), 4u);
    EXPECT_EQ(multi[0], "set");
    EXPECT_EQ(multi[1], "speed");
    EXPECT_EQ(multi[2], "100");
    EXPECT_EQ(multi[3], "#[10+20]");
}

TEST(ParserTest, VeryLongLineWithManyTokens) {
    std::string line;
    for (int i = 0; i < 2000; ++i) {
        line += "tok" + std::to_string(i) + " ";
    }
    line += "// stop";
    const auto tokens = cdsl::core::tokenize(line);
    ASSERT_EQ(tokens.size(), 2000u);
    EXPECT_EQ(tokens.front(), "tok0");
    EXPECT_EQ(tokens.back(), "tok1999");
}

TEST(ValidationTest, ValidFloatCases) {
    struct Case {
        const char* input;
        float expected;
    };
    const std::vector<Case> cases = {
        {"0", 0.0f},         {"-0", -0.0f},       {"+0", 0.0f},     {"121", 121.0f},
        {"+10.5", 10.5f},    {"-45.25", -45.25f}, {".5", 0.5f},     {"5.", 5.0f},
        {"+.25", 0.25f},     {"-.25", -0.25f},    {"1e3", 1000.0f}, {"1E-5", 1e-5f},
        {"+2.5e+2", 250.0f}, {"1e-40", 1e-40f},  // subnormal float32
    };
    for (const auto& c : cases) {
        auto res = cdsl::core::is_valid_float_value(c.input);
        ASSERT_TRUE(res.has_value()) << "input=" << c.input << " err=" << res.error();
        EXPECT_FLOAT_EQ(*res, c.expected) << "input=" << c.input;
    }

    EXPECT_TRUE(std::isnan(*cdsl::core::is_valid_float_value("NaN")));
    EXPECT_TRUE(std::isnan(*cdsl::core::is_valid_float_value("nan")));
    EXPECT_TRUE(std::isinf(*cdsl::core::is_valid_float_value("Inf")));
    EXPECT_TRUE(std::isinf(*cdsl::core::is_valid_float_value("+Inf")));
    EXPECT_LT(*cdsl::core::is_valid_float_value("-Inf"), 0.0f);
    EXPECT_TRUE(std::isinf(*cdsl::core::is_valid_float_value("infinity")));
}

TEST(ValidationTest, InvalidAndOverflowFloatCases) {
    const std::vector<const char*> invalid = {
        "",   " ", " 10", "10 ", "\t1.5", "abc",  "12abc", "12.0.1", ".",  "+.",
        "-.", "+", "-",   "++1", "+-1",   "+NaN", "+nan",  "1e+",    "1e",
    };
    for (const char* s : invalid) {
        auto res = cdsl::core::is_valid_float_value(s);
        ASSERT_FALSE(res.has_value()) << "expected invalid for '" << s << "'";
        EXPECT_EQ(res.error(), std::string("invalid value: ") + s);
    }

    for (const char* s : {"1e50", "-1e50", "3.5e38"}) {
        auto res = cdsl::core::is_valid_float_value(s);
        ASSERT_FALSE(res.has_value()) << "expected range error for '" << s << "'";
        EXPECT_EQ(res.error(), "value out of range");
    }
}

TEST(ValidationTest, IntValuesAndBoundaries) {
    EXPECT_EQ(*cdsl::core::is_valid_int_value("0"), 0);
    EXPECT_EQ(*cdsl::core::is_valid_int_value("-0"), 0);
    EXPECT_EQ(*cdsl::core::is_valid_int_value("+0"), 0);
    EXPECT_EQ(*cdsl::core::is_valid_int_value("500"), 500);
    EXPECT_EQ(*cdsl::core::is_valid_int_value("+42"), 42);
    EXPECT_EQ(*cdsl::core::is_valid_int_value("-500"), -500);
    EXPECT_EQ(*cdsl::core::is_valid_int_value("9223372036854775807"),
              std::numeric_limits<std::int64_t>::max());
    EXPECT_EQ(*cdsl::core::is_valid_int_value("-9223372036854775808"),
              std::numeric_limits<std::int64_t>::min());

    for (const char* s :
         {"", " ", " 10", "10 ", "abc", "12.5", "12abc", "+", "-", "++1", "+-1", "1e3"}) {
        auto res = cdsl::core::is_valid_int_value(s);
        ASSERT_FALSE(res.has_value()) << "expected invalid for '" << s << "'";
        EXPECT_EQ(res.error(), std::string("invalid value: ") + s);
    }

    for (const char* s :
         {"9223372036854775808", "-9223372036854775809", "99999999999999999999999"}) {
        auto res = cdsl::core::is_valid_int_value(s);
        ASSERT_FALSE(res.has_value());
        EXPECT_EQ(res.error(), "value out of range");
    }
}

TEST(ValidationTest, VariableNamesAndLongNames) {
    EXPECT_TRUE(cdsl::core::is_valid_variable_name("a"));
    EXPECT_TRUE(cdsl::core::is_valid_variable_name("_"));
    EXPECT_TRUE(cdsl::core::is_valid_variable_name("_1"));
    EXPECT_TRUE(cdsl::core::is_valid_variable_name("motor_angle_1"));
    EXPECT_TRUE(cdsl::core::is_valid_variable_name(std::string(1024, 'x')));

    for (const char* s :
         {"", " ", "1", "123value", "motor-angle", "motor.angle", "a b", "$a", "@C", "a+b"}) {
        EXPECT_FALSE(cdsl::core::is_valid_variable_name(s)) << "name=" << s;
    }
}

TEST(ValidationTest, FormatFloatMatchesGo) {
    EXPECT_EQ(cdsl::core::format_float(0.0f), "0");
    EXPECT_EQ(cdsl::core::format_float(10.0f), "10");
    EXPECT_EQ(cdsl::core::format_float(-12.25f), "-12.25");
    EXPECT_EQ(cdsl::core::format_float(85.5f), "85.5");
    EXPECT_EQ(cdsl::core::format_float(0.0001f), "0.0001");
    EXPECT_EQ(cdsl::core::format_float(1e-5f), "1e-05");
    EXPECT_EQ(cdsl::core::format_float(123456.0f), "123456");
    EXPECT_EQ(cdsl::core::format_float(1234567.0f), "1.234567e+06");
    EXPECT_EQ(cdsl::core::format_float(std::numeric_limits<float>::quiet_NaN()), "NaN");
    EXPECT_EQ(cdsl::core::format_float(std::numeric_limits<float>::infinity()), "+Inf");
    EXPECT_EQ(cdsl::core::format_float(-std::numeric_limits<float>::infinity()), "-Inf");
}

TEST(VariablesTest, StoreLifecycleAndDisplay) {
    cdsl::core::clear_variables();
    EXPECT_FALSE(cdsl::core::has_variable("A"));
    EXPECT_FLOAT_EQ(cdsl::core::get_variable("A"), 0.0f);

    testing::internal::CaptureStdout();
    cdsl::core::display_variables();
    EXPECT_EQ(testing::internal::GetCapturedStdout(), "");

    cdsl::core::set_variable("A", 12.5f);
    EXPECT_TRUE(cdsl::core::has_variable("A"));
    EXPECT_FLOAT_EQ(cdsl::core::get_variable("A"), 12.5f);

    cdsl::core::set_variable("A", 99.0f);
    EXPECT_FLOAT_EQ(cdsl::core::get_variable("A"), 99.0f);

    for (int i = 0; i < 500; ++i) {
        cdsl::core::set_variable("v_" + std::to_string(i), static_cast<float>(i));
    }
    EXPECT_TRUE(cdsl::core::has_variable("v_499"));
    EXPECT_FLOAT_EQ(cdsl::core::get_variable("v_499"), 499.0f);

    testing::internal::CaptureStdout();
    cdsl::core::display_variables();
    const std::string out = testing::internal::GetCapturedStdout();
    EXPECT_NE(out.find("A : 99.000000\n"), std::string::npos);
    EXPECT_NE(out.find("v_499 : 499.000000\n"), std::string::npos);

    cdsl::core::clear_variables();
    EXPECT_FALSE(cdsl::core::has_variable("A"));
    EXPECT_FALSE(cdsl::core::has_variable("v_499"));
}

}  // namespace
