#include "core/parser.hpp"

#include <cctype>

namespace cdsl::core {

custom_types::Instruction tokenize(std::string_view line) {
    custom_types::Instruction tokens;
    std::size_t i = 0;
    const std::size_t n = line.size();

    while (i < n) {
        while (i < n && std::isspace(static_cast<unsigned char>(line[i])) != 0) {
            ++i;
        }
        if (i >= n) {
            break;
        }

        const std::size_t start = i;
        while (i < n && std::isspace(static_cast<unsigned char>(line[i])) == 0) {
            ++i;
        }

        const std::string_view token = line.substr(start, i - start);
        if (token.starts_with("//")) {
            break;
        }

        tokens.emplace_back(token);
    }

    return tokens;
}

}  // namespace cdsl::core
