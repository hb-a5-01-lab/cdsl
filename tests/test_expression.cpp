#include <gtest/gtest.h>

#include <cmath>
#include <ostream>
#include <string>

#include "core/expression.hpp"
#include "core/variables.hpp"

namespace {

struct ExprEvalCase {
    const char* name;
    const char* expression;
    float expected;
};

void PrintTo(const ExprEvalCase& c, std::ostream* os) {
    *os << c.name << " (\"" << c.expression << "\" == " << c.expected << ")";
}

struct ExprErrorCase {
    const char* name;
    const char* expression;
    const char* expected_error;
};

void PrintTo(const ExprErrorCase& c, std::ostream* os) {
    *os << c.name << " (\"" << c.expression << "\")";
}

template <typename Param>
std::string ParamName(const ::testing::TestParamInfo<Param>& info) {
    return info.param.name;
}

class ExpressionFixture : public ::testing::Test {
protected:
    void SetUp() override {
        cdsl::core::clear_variables();
        cdsl::core::set_variable("A", 100.0f);
        cdsl::core::set_variable("B", 50.0f);
        cdsl::core::set_variable("_under_1", 2.5f);
    }

    void TearDown() override {
        cdsl::core::clear_variables();
    }
};

class ValidExpressionParamTest
    : public ExpressionFixture
    , public ::testing::WithParamInterface<ExprEvalCase> {};

TEST_P(ValidExpressionParamTest, EvaluatesWithExpectedPrecedenceAndVariables) {
    const auto& param = GetParam();
    auto res = cdsl::core::evaluate_expression(param.expression);
    ASSERT_TRUE(res.has_value()) << res.error();
    EXPECT_FLOAT_EQ(*res, param.expected);
}

INSTANTIATE_TEST_SUITE_P(
    Expression, ValidExpressionParamTest,
    ::testing::Values(ExprEvalCase{"MulBeforeAdd", "10+20*2", 50.0f},
                      ExprEvalCase{"ParensOverride", "(10+20)*2", 60.0f},
                      ExprEvalCase{"LeftAssocSub", "10-3-2", 5.0f},
                      ExprEvalCase{"LeftAssocDiv", "100/10/2", 5.0f},
                      ExprEvalCase{"DoubleNeg", "--5", 5.0f}, ExprEvalCase{"NegPos", "-+5", -5.0f},
                      ExprEvalCase{"PosNeg", "+-5", -5.0f},
                      ExprEvalCase{"UnaryNegVar", "-$A", -100.0f},
                      ExprEvalCase{"UnaryPosVar", "+$B", 50.0f},
                      ExprEvalCase{"WhitespaceAndDotFloats", " .5 + 5. * $_under_1 ", 13.0f},
                      ExprEvalCase{"NestedVars", "(($A+$B)/2)-($B*$_under_1)", -50.0f}),
    ParamName<ExprEvalCase>);

class ExpressionErrorParamTest
    : public ExpressionFixture
    , public ::testing::WithParamInterface<ExprErrorCase> {};

TEST_P(ExpressionErrorParamTest, ReportsExpectedEvaluationError) {
    const auto& param = GetParam();
    auto res = cdsl::core::evaluate_expression(param.expression);
    ASSERT_FALSE(res.has_value());
    EXPECT_EQ(res.error(), param.expected_error);
}

INSTANTIATE_TEST_SUITE_P(
    Expression, ExpressionErrorParamTest,
    ::testing::Values(ExprErrorCase{"Empty", "", "unexpected end of expression"},
                      ExprErrorCase{"WhitespaceOnly", "   \t ", "unexpected end of expression"},
                      ExprErrorCase{"DivByZeroLiteral", "10/0", "division by zero"},
                      ExprErrorCase{"DivByZeroExpr", "10/(5-5)", "division by zero"},
                      ExprErrorCase{"BareDollar", "$", "expected variable name after '$'"},
                      ExprErrorCase{"DigitAfterDollar", "$1bad",
                                    "expected variable name after '$'"},
                      ExprErrorCase{"UndefinedVar", "$MISSING+1", "undefined variable: $MISSING"},
                      ExprErrorCase{"MissingCloseParen", "(10+20", "expected ')'"},
                      ExprErrorCase{"EmptyParens", "()", "unexpected character: )"},
                      ExprErrorCase{"TrailingOperator", "10+", "unexpected end of expression"},
                      ExprErrorCase{"LeadingMul", "*2", "unexpected character: *"},
                      ExprErrorCase{"UnmatchedCloseParen", "10+20)", "unexpected character: )"},
                      ExprErrorCase{"MissingOperator", "10 20", "unexpected character: 2"},
                      ExprErrorCase{"InvalidChar", "10@2", "unexpected character: @"},
                      ExprErrorCase{"BareDot", ".", "invalid number: ."},
                      ExprErrorCase{"DoubleDot", "12.0.1", "invalid number: 12.0.1"},
                      ExprErrorCase{"HugeNumber", "999999999999999999999999999999999999999999",
                                    "invalid number: 999999999999999999999999999999999999999999"}),
    ParamName<ExprErrorCase>);

class BracketExpressionErrorParamTest
    : public ExpressionFixture
    , public ::testing::WithParamInterface<ExprErrorCase> {};

TEST_P(BracketExpressionErrorParamTest, RejectsMalformedBracketExpression) {
    const auto& param = GetParam();
    auto res = cdsl::core::evaluate_bracket_expression(param.expression);
    ASSERT_FALSE(res.has_value());
    EXPECT_EQ(res.error(), param.expected_error);
}

INSTANTIATE_TEST_SUITE_P(
    Expression, BracketExpressionErrorParamTest,
    ::testing::Values(ExprErrorCase{"Empty", "", "Invalid expression"},
                      ExprErrorCase{"HashOnly", "#", "Invalid expression"},
                      ExprErrorCase{"OpenOnly", "#[", "Invalid expression"},
                      ExprErrorCase{"MissingCloseBracket", "#[10+20", "Invalid expression"},
                      ExprErrorCase{"MissingOpenBracket", "10+20]", "Invalid expression"},
                      ExprErrorCase{"EmptyInner", "#[]", "unexpected end of expression"}),
    ParamName<ExprErrorCase>);

TEST_F(ExpressionFixture, BracketExpressionValid) {
    auto add_res = cdsl::core::evaluate_bracket_expression("#[250+250]");
    ASSERT_TRUE(add_res.has_value()) << add_res.error();
    EXPECT_FLOAT_EQ(*add_res, 500.0f);

    auto var_res = cdsl::core::evaluate_bracket_expression("#[($A+$B)/3]");
    ASSERT_TRUE(var_res.has_value()) << var_res.error();
    EXPECT_FLOAT_EQ(*var_res, 50.0f);
}

TEST_F(ExpressionFixture, DeepNestingDoesNotCrash) {
    const std::string ok_expr = std::string(100, '(') + "42" + std::string(100, ')');
    auto ok = cdsl::core::evaluate_expression(ok_expr);
    ASSERT_TRUE(ok.has_value()) << ok.error();
    EXPECT_FLOAT_EQ(*ok, 42.0f);

    const std::string deep_expr = std::string(20000, '(') + "1" + std::string(20000, ')');
    auto fail = cdsl::core::evaluate_expression(deep_expr);
    EXPECT_FALSE(fail.has_value());

    const std::string deep_unary = std::string(20000, '-') + "1";
    auto fail_unary = cdsl::core::evaluate_expression(deep_unary);
    EXPECT_FALSE(fail_unary.has_value());
}

TEST_F(ExpressionFixture, OverflowProducesInfWithoutCrash) {
    auto res = cdsl::core::evaluate_expression("100000000000000000000*100000000000000000000");
    ASSERT_TRUE(res.has_value()) << res.error();
    EXPECT_TRUE(std::isinf(*res));
}

}  // namespace
