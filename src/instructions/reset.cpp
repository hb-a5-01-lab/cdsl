#include "instructions/reset.hpp"

#include <algorithm>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "core/diagnostics.hpp"
#include "instructions/move.hpp"

namespace cdsl::instructions {
namespace {

struct ResetComponentInfo {
    std::string name;
    std::int64_t id = 0;
    std::int64_t default_value = 0;
};

}  // namespace

void process_reset(const core::Config& config, const custom_types::Instruction& instruction) {
    if (config.components.empty()) {
        core::diagnostics_error("No valid components available to reset", instruction);
        return;
    }

    std::vector<ResetComponentInfo> component_list;
    component_list.reserve(config.components.size());

    for (const auto& [name, comp] : config.components) {
        component_list.push_back(ResetComponentInfo{
            .name = name,
            .id = static_cast<std::int64_t>(comp.id),
            .default_value = comp.default_value,
        });
    }

    std::sort(component_list.begin(), component_list.end(),
              [](const auto& a, const auto& b) { return a.id < b.id; });

    for (std::size_t i = 0; i < component_list.size(); ++i) {
        const auto& comp = component_list[i];
        const float value = static_cast<float>(comp.default_value);
        const std::string value_text = std::to_string(comp.default_value);

        if (!execute_move(config, instruction, comp.name, value_text, value)) {
            return;
        }

        if (i + 1 < component_list.size()) {
            std::this_thread::sleep_for(std::chrono::seconds(2));
        }
    }

    core::diagnostics_success("All components reset to their default positions", instruction);
}

}  // namespace cdsl::instructions
