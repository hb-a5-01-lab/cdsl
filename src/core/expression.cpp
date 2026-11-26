#include "core/expression.hpp"

#include <cctype>
#include <charconv>
#include <format>

#include "core/variables.hpp"

namespace cdsl::core {
namespace {

constexpr int kMaxRecursionDepth = 512;

void skip_whitespace(std::string_view expression, std::size_t& pos) {
    while (pos < expression.size() &&
           std::isspace(static_cast<unsigned char>(expression[pos])) != 0) {
        ++pos;
    }
}

std::expected<float, std::string> parse_expression(std::string_view expression, std::size_t& pos,
                                                   int depth);

std::expected<float, std::string> parse_parenthesized(std::string_view expression, std::size_t& pos,
                                                      int depth) {
    if (depth >= kMaxRecursionDepth) {
        return std::unexpected("expression nesting too deep");
    }

    ++pos;  // Skip '('

    auto value = parse_expression(expression, pos, depth + 1);
    if (!value) {
        return value;
    }

    skip_whitespace(expression, pos);
    if (pos >= expression.size() || expression[pos] != ')') {
        return std::unexpected("expected ')'");
    }

    ++pos;  // Skip ')'
    return *value;
}

std::expected<float, std::string> parse_variable(std::string_view expression, std::size_t& pos) {
    ++pos;  // Skip '$'
    const std::size_t start = pos;

    if (pos >= expression.size() ||
        (std::isalpha(static_cast<unsigned char>(expression[pos])) == 0 &&
         expression[pos] != '_')) {
        return std::unexpected("expected variable name after '$'");
    }

    ++pos;
    while (pos < expression.size() &&
           (std::isalnum(static_cast<unsigned char>(expression[pos])) != 0 ||
            expression[pos] == '_')) {
        ++pos;
    }

    const std::string_view name = expression.substr(start, pos - start);
    if (!has_variable(name)) {
        return std::unexpected(std::format("undefined variable: ${}", name));
    }

    return get_variable(name);
}

std::expected<float, std::string> parse_number(std::string_view expression, std::size_t& pos) {
    const std::size_t start = pos;
    while (pos < expression.size() &&
           ((expression[pos] >= '0' && expression[pos] <= '9') || expression[pos] == '.')) {
        ++pos;
    }

    const std::string_view number = expression.substr(start, pos - start);
    float value = 0.0f;
    const char* begin = number.data();
    const char* end = number.data() + number.size();
    auto [ptr, ec] = std::from_chars(begin, end, value);
    if (ec != std::errc{} || ptr != end) {
        return std::unexpected(std::format("invalid number: {}", number));
    }

    return value;
}

std::expected<float, std::string> parse_primary(std::string_view expression, std::size_t& pos,
                                                int depth) {
    skip_whitespace(expression, pos);
    if (pos >= expression.size()) {
        return std::unexpected("unexpected end of expression");
    }

    const char ch = expression[pos];
    if (ch == '(') {
        return parse_parenthesized(expression, pos, depth);
    }
    if (ch == '$') {
        return parse_variable(expression, pos);
    }
    if (std::isdigit(static_cast<unsigned char>(ch)) != 0 || ch == '.') {
        return parse_number(expression, pos);
    }

    return std::unexpected(std::format("unexpected character: {}", ch));
}

std::expected<float, std::string> parse_factor(std::string_view expression, std::size_t& pos,
                                               int depth) {
    if (depth >= kMaxRecursionDepth) {
        return std::unexpected("expression nesting too deep");
    }

    skip_whitespace(expression, pos);

    if (pos < expression.size() && expression[pos] == '-') {
        ++pos;
        auto value = parse_factor(expression, pos, depth + 1);
        if (!value) {
            return value;
        }
        return -(*value);
    }

    if (pos < expression.size() && expression[pos] == '+') {
        ++pos;
        return parse_factor(expression, pos, depth + 1);
    }

    return parse_primary(expression, pos, depth);
}

std::expected<float, std::string> parse_term(std::string_view expression, std::size_t& pos,
                                             int depth) {
    auto value = parse_factor(expression, pos, depth);
    if (!value) {
        return value;
    }

    float lhs = *value;
    while (true) {
        skip_whitespace(expression, pos);
        if (pos >= expression.size()) {
            break;
        }

        const char operation = expression[pos];
        if (operation != '*' && operation != '/') {
            break;
        }

        ++pos;
        auto rhs = parse_factor(expression, pos, depth);
        if (!rhs) {
            return rhs;
        }

        if (operation == '*') {
            lhs *= *rhs;
        } else {
            if (*rhs == 0.0f) {
                return std::unexpected("division by zero");
            }
            lhs /= *rhs;
        }
    }

    return lhs;
}

std::expected<float, std::string> parse_expression(std::string_view expression, std::size_t& pos,
                                                   int depth) {
    auto value = parse_term(expression, pos, depth);
    if (!value) {
        return value;
    }

    float lhs = *value;
    while (true) {
        skip_whitespace(expression, pos);
        if (pos >= expression.size()) {
            break;
        }

        const char operation = expression[pos];
        if (operation != '+' && operation != '-') {
            break;
        }

        ++pos;
        auto rhs = parse_term(expression, pos, depth);
        if (!rhs) {
            return rhs;
        }

        if (operation == '+') {
            lhs += *rhs;
        } else {
            lhs -= *rhs;
        }
    }

    return lhs;
}

}  // namespace

std::expected<float, std::string> evaluate_expression(std::string_view expression) {
    std::size_t pos = 0;
    auto result = parse_expression(expression, pos, 0);
    if (!result) {
        return result;
    }

    skip_whitespace(expression, pos);
    if (pos != expression.size()) {
        return std::unexpected(std::format("unexpected character: {}", expression[pos]));
    }

    return *result;
}

std::expected<float, std::string> evaluate_bracket_expression(std::string_view token) {
    if (token.size() < 3 || !token.starts_with("#[") || !token.ends_with(']')) {
        return std::unexpected("Invalid expression");
    }

    const std::string_view inner = token.substr(2, token.size() - 3);
    return evaluate_expression(inner);
}

}  // namespace cdsl::core
