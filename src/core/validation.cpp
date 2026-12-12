#include "core/validation.hpp"

#include <cctype>
#include <charconv>
#include <cmath>
#include <format>

namespace cdsl::core {

std::expected<float, std::string> is_valid_float_value(std::string_view string_value) {
    if (string_value.empty()) {
        return std::unexpected(std::format("invalid value: {}", string_value));
    }

    if (std::isspace(static_cast<unsigned char>(string_value.front())) != 0 ||
        std::isspace(static_cast<unsigned char>(string_value.back())) != 0) {
        return std::unexpected(std::format("invalid value: {}", string_value));
    }

    // std::from_chars does not accept a leading '+'; handle it to match Go's
    // strconv.ParseFloat.
    std::string_view parse_slice = string_value;
    if (parse_slice.front() == '+') {
        parse_slice.remove_prefix(1);
        if (parse_slice.empty() || parse_slice.front() == '+' || parse_slice.front() == '-' ||
            parse_slice.front() == 'n' || parse_slice.front() == 'N') {
            return std::unexpected(std::format("invalid value: {}", string_value));
        }
    }

    float value = 0.0f;
    const char* begin = parse_slice.data();
    const char* end = parse_slice.data() + parse_slice.size();
    auto [ptr, ec] = std::from_chars(begin, end, value);

    if (ec == std::errc::result_out_of_range) {
        return std::unexpected("value out of range");
    }
    if (ec != std::errc{} || ptr != end) {
        return std::unexpected(std::format("invalid value: {}", string_value));
    }

    return value;
}

std::expected<std::int64_t, std::string> is_valid_int_value(std::string_view string_value) {
    if (string_value.empty()) {
        return std::unexpected(std::format("invalid value: {}", string_value));
    }

    std::string_view parse_slice = string_value;
    if (parse_slice.front() == '+') {
        parse_slice.remove_prefix(1);
        if (parse_slice.empty() ||
            std::isdigit(static_cast<unsigned char>(parse_slice.front())) == 0) {
            return std::unexpected(std::format("invalid value: {}", string_value));
        }
    }

    std::int64_t value = 0;
    const char* begin = parse_slice.data();
    const char* end = parse_slice.data() + parse_slice.size();
    auto [ptr, ec] = std::from_chars(begin, end, value);

    if (ec == std::errc::result_out_of_range) {
        return std::unexpected("value out of range");
    }
    if (ec != std::errc{} || ptr != end) {
        return std::unexpected(std::format("invalid value: {}", string_value));
    }

    return value;
}

bool is_valid_variable_name(std::string_view name) {
    if (name.empty()) {
        return false;
    }

    const auto first = static_cast<unsigned char>(name.front());
    if (std::isalpha(first) == 0 && first != '_') {
        return false;
    }

    for (std::size_t i = 1; i < name.size(); ++i) {
        const auto ch = static_cast<unsigned char>(name[i]);
        if (std::isalnum(ch) == 0 && ch != '_') {
            return false;
        }
    }

    return true;
}

std::string format_float(float value) {
    if (std::isnan(value)) {
        return "NaN";
    }
    if (std::isinf(value)) {
        return value < 0.0f ? "-Inf" : "+Inf";
    }

    char buf[64];
    auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), value, std::chars_format::general);
    if (ec != std::errc{}) {
        return std::format("{}", value);
    }
    return std::string(buf, ptr);
}

}  // namespace cdsl::core
