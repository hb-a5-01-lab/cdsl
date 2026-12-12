#include "instructions/printc.hpp"

#include <algorithm>
#include <format>
#include <iostream>
#include <string>
#include <vector>

namespace cdsl::instructions {
namespace {

struct ComponentInfo {
    std::string name;
    std::int64_t id = 0;
    std::int64_t min = 0;
    std::int64_t max = 0;
    std::int64_t default_value = 0;
};

}  // namespace

void process_printc(const core::Config& config) {
    if (auto port = core::arduino_port(config); !port) {
        std::cout << "port = error: " << port.error() << '\n';
    } else {
        std::cout << "port = \"" << *port << "\"\n";
    }

    if (auto baud = core::arduino_baud_rate(config); !baud) {
        std::cout << "baud_rate = error: " << baud.error() << '\n';
    } else {
        std::cout << "baud_rate = " << *baud << '\n';
    }

    std::cout << "\nComponents:\n";

    if (config.components.empty()) {
        std::cout << "No components configured\n" << std::flush;
        return;
    }

    std::vector<ComponentInfo> component_list;
    component_list.reserve(config.components.size());

    for (const auto& [name, comp] : config.components) {
        component_list.push_back(ComponentInfo{
            .name = name,
            .id = static_cast<std::int64_t>(comp.id),
            .min = comp.min,
            .max = comp.max,
            .default_value = comp.default_value,
        });
    }

    std::sort(component_list.begin(), component_list.end(),
              [](const auto& a, const auto& b) { return a.id < b.id; });

    std::size_t id_width = std::string_view("c_id").size();
    std::size_t name_width = std::string_view("c_name").size();
    std::size_t range_width = std::string_view("c_range").size();
    std::size_t default_width = std::string_view("default").size();

    for (const auto& comp : component_list) {
        const std::string range_value = std::format("{}-{}", comp.min, comp.max);
        id_width = std::max(id_width, std::to_string(comp.id).size());
        name_width = std::max(name_width, comp.name.size());
        range_width = std::max(range_width, range_value.size());
        default_width = std::max(default_width, std::to_string(comp.default_value).size());
    }

    std::cout << std::format("{:<{}} | {:<{}} | {:<{}} | {:<{}}\n", "c_id", id_width, "c_name",
                             name_width, "c_range", range_width, "default", default_width);

    const std::size_t table_width = id_width + 3 + name_width + 3 + range_width + 3 + default_width;
    std::cout << std::string(table_width, '-') << '\n';

    for (const auto& comp : component_list) {
        const std::string range_value = std::format("{}-{}", comp.min, comp.max);
        std::cout << std::format("{:<{}} | {:<{}} | {:<{}} | {:<{}}\n", comp.id, id_width,
                                 comp.name, name_width, range_value, range_width,
                                 comp.default_value, default_width);
    }

    std::cout << '\n' << std::flush;
}

}  // namespace cdsl::instructions
