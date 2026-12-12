#include <gtest/gtest.h>

#include <cmath>
#include <string>

#include "core/expression.hpp"
#include "core/variables.hpp"

namespace {

class ExpressionFixture : public ::testing::Test {
protected:
    void SetUp() override {
        cdsl::core::clear_variables();
        cdsl::core::set_variable("A", 100.0f);
        cdsl::core::set_variable("B", 50.0f);
        cdsl::core::set_variable("_under_1", 2.5f);
    }
};

TEST_F(ExpressionFixture, PrecedenceAssociativityAndUnary) {
    EXPECT_FLOAT_EQ(*cdsl::core::evaluate_expression("10+20*2"), 50.0f);
    EXPECT_FLOAT_EQ(*cdsl::core::evaluate_expression("(10+20)*2"), 60.0f);
    EXPECT_FLOAT_EQ(*cdsl::core::evaluate_expression("10-3-2"), 5.0f);
    EXPECT_FLOAT_EQ(*cdsl::core::evaluate_expression("100/10/2"), 5.0f);
    EXPECT_FLOAT_EQ(*cdsl::core::evaluate_expression("--5"), 5.0f);
    EXPECT_FLOAT_EQ(*cdsl::core::evaluate_expression("-+5"), -5.0f);
    EXPECT_FLOAT_EQ(*cdsl::core::evaluate_expression("+-5"), -5.0f);
    EXPECT_FLOAT_EQ(*cdsl::core::evaluate_expression("-$A"), -100.0f);
    EXPECT_FLOAT_EQ(*cdsl::core::evaluate_expression("+$B"), 50.0f);
    EXPECT_FLOAT_EQ(*cdsl::core::evaluate_expression(" .5 + 5. * $_under_1 "), 13.0f);
    EXPECT_FLOAT_EQ(*cdsl::core::evaluate_expression("(($A+$B)/2)-($B*$_under_1)"), -50.0f);
}

TEST_F(ExpressionFixture, BracketExpressionSyntax) {
    EXPECT_FLOAT_EQ(*cdsl::core::evaluate_bracket_expression("#[250+250]"), 500.0f);
    EXPECT_FLOAT_EQ(*cdsl::core::evaluate_bracket_expression("#[($A+$B)/3]"), 50.0f);

    EXPECT_EQ(cdsl::core::evaluate_bracket_expression("").error(), "Invalid expression");
    EXPECT_EQ(cdsl::core::evaluate_bracket_expression("#").error(), "Invalid expression");
    EXPECT_EQ(cdsl::core::evaluate_bracket_expression("#[").error(), "Invalid expression");
    EXPECT_EQ(cdsl::core::evaluate_bracket_expression("#[10+20").error(), "Invalid expression");
    EXPECT_EQ(cdsl::core::evaluate_bracket_expression("10+20]").error(), "Invalid expression");
    EXPECT_EQ(cdsl::core::evaluate_bracket_expression("#[]").error(),
              "unexpected end of expression");
}

TEST_F(ExpressionFixture, ErrorConditions) {
    EXPECT_EQ(cdsl::core::evaluate_expression("").error(), "unexpected end of expression");
    EXPECT_EQ(cdsl::core::evaluate_expression("   \t ").error(), "unexpected end of expression");
    EXPECT_EQ(cdsl::core::evaluate_expression("10/0").error(), "division by zero");
    EXPECT_EQ(cdsl::core::evaluate_expression("10/(5-5)").error(), "division by zero");
    EXPECT_EQ(cdsl::core::evaluate_expression("$").error(), "expected variable name after '$'");
    EXPECT_EQ(cdsl::core::evaluate_expression("$1bad").error(), "expected variable name after '$'");
    EXPECT_EQ(cdsl::core::evaluate_expression("$MISSING+1").error(),
              "undefined variable: $MISSING");
    EXPECT_EQ(cdsl::core::evaluate_expression("(10+20").error(), "expected ')'");
    EXPECT_EQ(cdsl::core::evaluate_expression("()").error(), "unexpected character: )");
    EXPECT_EQ(cdsl::core::evaluate_expression("10+").error(), "unexpected end of expression");
    EXPECT_EQ(cdsl::core::evaluate_expression("*2").error(), "unexpected character: *");
    EXPECT_EQ(cdsl::core::evaluate_expression("10+20)").error(), "unexpected character: )");
    EXPECT_EQ(cdsl::core::evaluate_expression("10 20").error(), "unexpected character: 2");
    EXPECT_EQ(cdsl::core::evaluate_expression("10@2").error(), "unexpected character: @");
    EXPECT_EQ(cdsl::core::evaluate_expression(".").error(), "invalid number: .");
    EXPECT_EQ(cdsl::core::evaluate_expression("12.0.1").error(), "invalid number: 12.0.1");
    EXPECT_EQ(cdsl::core::evaluate_expression("999999999999999999999999999999999999999999").error(),
              "invalid number: 999999999999999999999999999999999999999999");
}

TEST_F(ExpressionFixture, DeepNestingDoesNotCrash) {
    // Moderate valid nesting (100 levels)
    std::string ok_expr = std::string(100, '(') + "42" + std::string(100, ')');
    auto ok = cdsl::core::evaluate_expression(ok_expr);
    ASSERT_TRUE(ok.has_value()) << ok.error();
    EXPECT_FLOAT_EQ(*ok, 42.0f);

    // Pathological nesting (20000 levels) must return a clean error rather than
    // stack overflow
    std::string deep_expr = std::string(20000, '(') + "1" + std::string(20000, ')');
    auto fail = cdsl::core::evaluate_expression(deep_expr);
    ASSERT_FALSE(fail.has_value());

    std::string deep_unary = std::string(20000, '-') + "1";
    auto fail_unary = cdsl::core::evaluate_expression(deep_unary);
    ASSERT_FALSE(fail_unary.has_value());
}

TEST_F(ExpressionFixture, OverflowProducesInfWithoutCrash) {
    auto res = cdsl::core::evaluate_expression("100000000000000000000*100000000000000000000");
    ASSERT_TRUE(res.has_value()) << res.error();
    EXPECT_TRUE(std::isinf(*res));
}

}  // namespace
