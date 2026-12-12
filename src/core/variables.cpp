#include "core/variables.hpp"

#include <format>
#include <iostream>
#include <string>
#include <unordered_map>

namespace cdsl::core {
namespace {

struct StringHash {
    using is_transparent = void;
    std::size_t operator()(std::string_view sv) const noexcept {
        return std::hash<std::string_view>{}(sv);
    }
};

std::unordered_map<std::string, float, StringHash, std::equal_to<>>& variable_store() {
    static std::unordered_map<std::string, float, StringHash, std::equal_to<>> variables;
    return variables;
}

}  // namespace

void set_variable(std::string_view key, float value) {
    auto& vars = variable_store();
    if (auto it = vars.find(key); it != vars.end()) {
        it->second = value;
    } else {
        vars.emplace(std::string(key), value);
    }
}

bool has_variable(std::string_view name) {
    return variable_store().contains(name);
}

float get_variable(std::string_view name) {
    const auto& vars = variable_store();
    if (const auto it = vars.find(name); it != vars.end()) {
        return it->second;
    }
    return 0.0f;
}

void display_variables() {
    for (const auto& [key, value] : variable_store()) {
        std::cout << std::format("{} : {:.6f}\n", key, value);
    }
    std::cout << std::flush;
}

void clear_variables() {
    variable_store().clear();
}

}  // namespace cdsl::core
