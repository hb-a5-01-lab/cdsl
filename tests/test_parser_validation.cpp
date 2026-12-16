#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <ostream>
#include <string>
#include <vector>

#include "core/parser.hpp"
#include "core/validation.hpp"
#include "core/variables.hpp"
#include "test_helpers.hpp"

namespace {

struct ValidFloatCase {
    const char* name;
    const char* input;
    float expected;
};

void PrintTo(const ValidFloatCase& c, std::ostream* os) {
    *os << c.name << " (\"" << c.input << "\" -> " << c.expected << ")";
}

struct ErrorStringCase {
    const char* name;
    const char* input;
    const char* expected_error;
};

void PrintTo(const ErrorStringCase& c, std::ostream* os) {
    *os << c.name << " (\"" << c.input << "\")";
}

struct ValidIntCase {
    const char* name;
    const char* input;
    std::int64_t expected;
};

void PrintTo(const ValidIntCase& c, std::ostream* os) {
    *os << c.name << " (\"" << c.input << "\" -> " << c.expected << ")";
}

struct VariableNameCase {
    const char* name;
    std::string input;
    bool expected_valid;
};

void PrintTo(const VariableNameCase& c, std::ostream* os) {
    *os << c.name << " (expected=" << (c.expected_valid ? "true" : "false") << ")";
}

struct FormatFloatCase {
    const char* name;
    float value;
    const char* expected;
};

void PrintTo(const FormatFloatCase& c, std::ostream* os) {
    *os << c.name << " -> \"" << c.expected << "\"";
}

template <typename Param>
std::string ParamName(const ::testing::TestParamInfo<Param>& info) {
    return info.param.name;
}

TEST(ParserTest, EmptyAndWhitespaceOnly) {
    for (const char* line : {"", "   \t\n\r\v\f  "}) {
        SCOPED_TRACE(::testing::Message() << "line='" << line << "'");
        EXPECT_TRUE(cdsl::core::tokenize(line).empty());
    }
}

TEST(ParserTest, CommentsAndMixedTokens) {
    for (const char* comment_only :
         {"// full line comment", "   //attached comment", "  \t// a b c // d"}) {
        SCOPED_TRACE(::testing::Message() << "comment_only='" << comment_only << "'");
        EXPECT_TRUE(cdsl::core::tokenize(comment_only).empty());
    }

    // '//' inside a token does not start a comment (matches prefix "//" check).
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

class ValidFloatTest : public ::testing::TestWithParam<ValidFloatCase> {};

TEST_P(ValidFloatTest, ParsesExpectedFloatValue) {
    const auto& param = GetParam();
    auto res = cdsl::core::is_valid_float_value(param.input);
    ASSERT_TRUE(res.has_value()) << res.error();
    EXPECT_FLOAT_EQ(*res, param.expected);
}

INSTANTIATE_TEST_SUITE_P(
    Validation, ValidFloatTest,
    ::testing::Values(ValidFloatCase{"Zero", "0", 0.0f}, ValidFloatCase{"NegZero", "-0", -0.0f},
                      ValidFloatCase{"PosZero", "+0", 0.0f},
                      ValidFloatCase{"PositiveInt", "121", 121.0f},
                      ValidFloatCase{"LeadingPlusDecimal", "+10.5", 10.5f},
                      ValidFloatCase{"NegativeDecimal", "-45.25", -45.25f},
                      ValidFloatCase{"LeadingDot", ".5", 0.5f},
                      ValidFloatCase{"TrailingDot", "5.", 5.0f},
                      ValidFloatCase{"PlusLeadingDot", "+.25", 0.25f},
                      ValidFloatCase{"MinusLeadingDot", "-.25", -0.25f},
                      ValidFloatCase{"ScientificLower", "1e3", 1000.0f},
                      ValidFloatCase{"ScientificNegExp", "1E-5", 1e-5f},
                      ValidFloatCase{"ScientificExplicitPlus", "+2.5e+2", 250.0f},
                      ValidFloatCase{"SubnormalFloat32", "1e-40", 1e-40f}),
    ParamName<ValidFloatCase>);

TEST(ValidationTest, SpecialFloatValues) {
    for (const char* nan_str : {"NaN", "nan"}) {
        SCOPED_TRACE(nan_str);
        auto res = cdsl::core::is_valid_float_value(nan_str);
        ASSERT_TRUE(res.has_value()) << res.error();
        EXPECT_TRUE(std::isnan(*res));
    }

    for (const char* pos_inf : {"Inf", "+Inf", "infinity"}) {
        SCOPED_TRACE(pos_inf);
        auto res = cdsl::core::is_valid_float_value(pos_inf);
        ASSERT_TRUE(res.has_value()) << res.error();
        EXPECT_TRUE(std::isinf(*res));
        EXPECT_GT(*res, 0.0f);
    }

    auto neg_inf = cdsl::core::is_valid_float_value("-Inf");
    ASSERT_TRUE(neg_inf.has_value()) << neg_inf.error();
    EXPECT_TRUE(std::isinf(*neg_inf));
    EXPECT_LT(*neg_inf, 0.0f);
}

class InvalidFloatTest : public ::testing::TestWithParam<ErrorStringCase> {};

TEST_P(InvalidFloatTest, RejectsMalformedOrOverflowFloat) {
    const auto& param = GetParam();
    auto res = cdsl::core::is_valid_float_value(param.input);
    ASSERT_FALSE(res.has_value());
    EXPECT_EQ(res.error(), param.expected_error);
}

INSTANTIATE_TEST_SUITE_P(
    Validation, InvalidFloatTest,
    ::testing::Values(ErrorStringCase{"Empty", "", "invalid value: "},
                      ErrorStringCase{"Space", " ", "invalid value:  "},
                      ErrorStringCase{"LeadingSpace", " 10", "invalid value:  10"},
                      ErrorStringCase{"TrailingSpace", "10 ", "invalid value: 10 "},
                      ErrorStringCase{"LeadingTab", "\t1.5", "invalid value: \t1.5"},
                      ErrorStringCase{"Alpha", "abc", "invalid value: abc"},
                      ErrorStringCase{"TrailingAlpha", "12abc", "invalid value: 12abc"},
                      ErrorStringCase{"MultipleDots", "12.0.1", "invalid value: 12.0.1"},
                      ErrorStringCase{"SingleDot", ".", "invalid value: ."},
                      ErrorStringCase{"PlusDot", "+.", "invalid value: +."},
                      ErrorStringCase{"MinusDot", "-.", "invalid value: -."},
                      ErrorStringCase{"BarePlus", "+", "invalid value: +"},
                      ErrorStringCase{"BareMinus", "-", "invalid value: -"},
                      ErrorStringCase{"DoublePlus", "++1", "invalid value: ++1"},
                      ErrorStringCase{"PlusMinus", "+-1", "invalid value: +-1"},
                      ErrorStringCase{"PlusNaN", "+NaN", "invalid value: +NaN"},
                      ErrorStringCase{"PlusLowerNan", "+nan", "invalid value: +nan"},
                      ErrorStringCase{"IncompleteExpPlus", "1e+", "invalid value: 1e+"},
                      ErrorStringCase{"IncompleteExp", "1e", "invalid value: 1e"},
                      ErrorStringCase{"OverflowPos", "1e50", "value out of range"},
                      ErrorStringCase{"OverflowNeg", "-1e50", "value out of range"},
                      ErrorStringCase{"OverflowFloat32Max", "3.5e38", "value out of range"}),
    ParamName<ErrorStringCase>);

class ValidIntTest : public ::testing::TestWithParam<ValidIntCase> {};

TEST_P(ValidIntTest, ParsesExpectedInt64) {
    const auto& param = GetParam();
    auto res = cdsl::core::is_valid_int_value(param.input);
    ASSERT_TRUE(res.has_value()) << res.error();
    EXPECT_EQ(*res, param.expected);
}

INSTANTIATE_TEST_SUITE_P(
    Validation, ValidIntTest,
    ::testing::Values(
        ValidIntCase{"Zero", "0", 0}, ValidIntCase{"NegZero", "-0", 0},
        ValidIntCase{"PosZero", "+0", 0}, ValidIntCase{"Positive", "500", 500},
        ValidIntCase{"LeadingPlus", "+42", 42}, ValidIntCase{"Negative", "-500", -500},
        ValidIntCase{"Int64Max", "9223372036854775807", std::numeric_limits<std::int64_t>::max()},
        ValidIntCase{"Int64Min", "-9223372036854775808", std::numeric_limits<std::int64_t>::min()}),
    ParamName<ValidIntCase>);

class InvalidIntTest : public ::testing::TestWithParam<ErrorStringCase> {};

TEST_P(InvalidIntTest, RejectsMalformedOrOutOfRangeInt) {
    const auto& param = GetParam();
    auto res = cdsl::core::is_valid_int_value(param.input);
    ASSERT_FALSE(res.has_value());
    EXPECT_EQ(res.error(), param.expected_error);
}

INSTANTIATE_TEST_SUITE_P(
    Validation, InvalidIntTest,
    ::testing::Values(ErrorStringCase{"Empty", "", "invalid value: "},
                      ErrorStringCase{"Space", " ", "invalid value:  "},
                      ErrorStringCase{"LeadingSpace", " 10", "invalid value:  10"},
                      ErrorStringCase{"TrailingSpace", "10 ", "invalid value: 10 "},
                      ErrorStringCase{"Alpha", "abc", "invalid value: abc"},
                      ErrorStringCase{"Decimal", "12.5", "invalid value: 12.5"},
                      ErrorStringCase{"TrailingAlpha", "12abc", "invalid value: 12abc"},
                      ErrorStringCase{"BarePlus", "+", "invalid value: +"},
                      ErrorStringCase{"BareMinus", "-", "invalid value: -"},
                      ErrorStringCase{"DoublePlus", "++1", "invalid value: ++1"},
                      ErrorStringCase{"PlusMinus", "+-1", "invalid value: +-1"},
                      ErrorStringCase{"Scientific", "1e3", "invalid value: 1e3"},
                      ErrorStringCase{"AboveInt64Max", "9223372036854775808", "value out of range"},
                      ErrorStringCase{"BelowInt64Min", "-9223372036854775809",
                                      "value out of range"},
                      ErrorStringCase{"Huge", "99999999999999999999999", "value out of range"}),
    ParamName<ErrorStringCase>);

class VariableNameTest : public ::testing::TestWithParam<VariableNameCase> {};

TEST_P(VariableNameTest, ValidatesIdentifierRules) {
    const auto& param = GetParam();
    EXPECT_EQ(cdsl::core::is_valid_variable_name(param.input), param.expected_valid);
}

INSTANTIATE_TEST_SUITE_P(
    Validation, VariableNameTest,
    ::testing::Values(VariableNameCase{"SingleLetter", "a", true},
                      VariableNameCase{"SingleUnderscore", "_", true},
                      VariableNameCase{"UnderscoreDigit", "_1", true},
                      VariableNameCase{"SnakeCase", "motor_angle_1", true},
                      VariableNameCase{"VeryLong", std::string(1024, 'x'), true},
                      VariableNameCase{"Empty", "", false}, VariableNameCase{"Space", " ", false},
                      VariableNameCase{"SingleDigit", "1", false},
                      VariableNameCase{"LeadingDigits", "123value", false},
                      VariableNameCase{"Hyphen", "motor-angle", false},
                      VariableNameCase{"Dot", "motor.angle", false},
                      VariableNameCase{"EmbeddedSpace", "a b", false},
                      VariableNameCase{"DollarPrefix", "$a", false},
                      VariableNameCase{"AtPrefix", "@C", false},
                      VariableNameCase{"PlusOperator", "a+b", false}),
    ParamName<VariableNameCase>);

class FormatFloatTest : public ::testing::TestWithParam<FormatFloatCase> {};

TEST_P(FormatFloatTest, FormatsMatchingGoNotation) {
    const auto& param = GetParam();
    EXPECT_EQ(cdsl::core::format_float(param.value), param.expected);
}

INSTANTIATE_TEST_SUITE_P(
    Validation, FormatFloatTest,
    ::testing::Values(FormatFloatCase{"Zero", 0.0f, "0"}, FormatFloatCase{"Ten", 10.0f, "10"},
                      FormatFloatCase{"NegDecimal", -12.25f, "-12.25"},
                      FormatFloatCase{"Half", 85.5f, "85.5"},
                      FormatFloatCase{"SmallFixed", 0.0001f, "0.0001"},
                      FormatFloatCase{"SmallSci", 1e-5f, "1e-05"},
                      FormatFloatCase{"SixDigits", 123456.0f, "123456"},
                      FormatFloatCase{"SevenDigitsSci", 1234567.0f, "1.234567e+06"},
                      FormatFloatCase{"QuietNaN", std::numeric_limits<float>::quiet_NaN(), "NaN"},
                      FormatFloatCase{"PosInf", std::numeric_limits<float>::infinity(), "+Inf"},
                      FormatFloatCase{"NegInf", -std::numeric_limits<float>::infinity(), "-Inf"}),
    ParamName<FormatFloatCase>);

class VariablesTest : public ::testing::Test {
protected:
    void SetUp() override {
        cdsl::core::clear_variables();
    }

    void TearDown() override {
        cdsl::core::clear_variables();
    }
};

TEST_F(VariablesTest, StoreLifecycleAndDisplay) {
    EXPECT_FALSE(cdsl::core::has_variable("A"));
    EXPECT_FLOAT_EQ(cdsl::core::get_variable("A"), 0.0f);

    {
        cdsl::test::StreamCapture cap;
        cdsl::core::display_variables();
        EXPECT_TRUE(cap.finish().first.empty());
    }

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

    {
        cdsl::test::StreamCapture cap;
        cdsl::core::display_variables();
        const auto [out, err] = cap.finish();
        EXPECT_NE(out.find("A : 99.000000\n"), std::string::npos);
        EXPECT_NE(out.find("v_499 : 499.000000\n"), std::string::npos);
        EXPECT_TRUE(err.empty());
    }

    cdsl::core::clear_variables();
    EXPECT_FALSE(cdsl::core::has_variable("A"));
    EXPECT_FALSE(cdsl::core::has_variable("v_499"));
}

}  // namespace
