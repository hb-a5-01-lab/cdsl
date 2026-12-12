#include "core/config.hpp"

#include <cctype>
#include <charconv>
#include <format>
#include <fstream>
#include <limits>
#include <pugixml.hpp>
#include <sstream>
#include <system_error>

#include "logging/logger.hpp"

namespace cdsl::core {
namespace {

std::expected<std::int64_t, std::string> parse_xml_int64(std::string_view text,
                                                         std::string_view field) {
    // Trim leading/trailing ASCII whitespace as Go's xml.Unmarshal does for
    // scalar text.
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\n' ||
                             text.front() == '\r')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\n' ||
                             text.back() == '\r')) {
        text.remove_suffix(1);
    }

    if (text.empty()) {
        return std::unexpected(std::format("failed to parse config: empty integer in <{}>", field));
    }

    std::string_view parse_slice = text;
    if (parse_slice.front() == '+') {
        parse_slice.remove_prefix(1);
        if (parse_slice.empty() ||
            std::isdigit(static_cast<unsigned char>(parse_slice.front())) == 0) {
            return std::unexpected(
                std::format("failed to parse config: invalid integer '{}' in <{}>", text, field));
        }
    }

    std::int64_t value = 0;
    const char* begin = parse_slice.data();
    const char* end = parse_slice.data() + parse_slice.size();
    auto [ptr, ec] = std::from_chars(begin, end, value);
    if (ec != std::errc{} || ptr != end) {
        return std::unexpected(
            std::format("failed to parse config: invalid integer '{}' in <{}>", text, field));
    }

    return value;
}

template <typename T>
std::expected<T, std::string> parse_optional_int_child(const pugi::xml_node& parent,
                                                       const char* child_name, T default_val) {
    const pugi::xml_node child = parent.child(child_name);
    if (!child) {
        return default_val;
    }

    auto parsed = parse_xml_int64(child.text().as_string(), child_name);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }

    if (*parsed < std::numeric_limits<T>::min() || *parsed > std::numeric_limits<T>::max()) {
        return std::unexpected(std::format("failed to parse config: value {} out of range for <{}>",
                                           *parsed, child_name));
    }

    return static_cast<T>(*parsed);
}

}  // namespace

std::expected<Config, std::string> load_config() {
    auto home = logging::user_home_dir();
    if (!home) {
        return std::unexpected(std::format("failed to get home directory: {}", home.error()));
    }

    const auto config_file = *home / ".config" / "cdsl" / "config.xml";
    return load_config_from_file(config_file);
}

std::expected<Config, std::string> load_config_from_file(const std::filesystem::path& config_path) {
    std::error_code ec;
    if (std::filesystem::is_directory(config_path, ec)) {
        return std::unexpected(
            std::format("failed to read config: {} is a directory", config_path.string()));
    }

    std::ifstream in(config_path, std::ios::binary);
    if (!in.is_open()) {
        return std::unexpected(
            std::format("failed to read config: cannot open {}", config_path.string()));
    }

    std::ostringstream buffer;
    buffer << in.rdbuf();
    if (in.bad()) {
        return std::unexpected(
            std::format("failed to read config: I/O error reading {}", config_path.string()));
    }

    const std::string xml_data = buffer.str();
    pugi::xml_document doc;
    const pugi::xml_parse_result result = doc.load_buffer(xml_data.data(), xml_data.size());
    if (!result) {
        return std::unexpected(std::format("failed to parse config: {}", result.description()));
    }

    const pugi::xml_node root = doc.child("config");
    if (!root) {
        return std::unexpected("failed to parse config: expected <config> root element");
    }

    Config config;

    if (const pugi::xml_node arduino = root.child("arduino")) {
        if (const pugi::xml_node port = arduino.child("port")) {
            config.arduino.port = port.text().as_string();
        }
        auto baud = parse_optional_int_child<int>(arduino, "baud_rate", 0);
        if (!baud) {
            return std::unexpected(baud.error());
        }
        config.arduino.baud_rate = *baud;
    }

    if (const pugi::xml_node components_node = root.child("component")) {
        for (const pugi::xml_node comp_node : components_node.children()) {
            if (comp_node.type() != pugi::node_element) {
                continue;
            }

            ComponentConfig comp;
            auto id = parse_optional_int_child<std::uint8_t>(comp_node, "id", 0);
            if (!id) {
                return std::unexpected(id.error());
            }
            comp.id = *id;

            auto min_val = parse_optional_int_child<std::int64_t>(comp_node, "min", 0);
            if (!min_val) {
                return std::unexpected(min_val.error());
            }
            comp.min = *min_val;

            auto max_val = parse_optional_int_child<std::int64_t>(comp_node, "max", 0);
            if (!max_val) {
                return std::unexpected(max_val.error());
            }
            comp.max = *max_val;

            auto def_val = parse_optional_int_child<std::int64_t>(comp_node, "default", 0);
            if (!def_val) {
                return std::unexpected(def_val.error());
            }
            comp.default_value = *def_val;

            config.components[comp_node.name()] = comp;
        }
    }

    return config;
}

std::expected<bool, std::string> component_exists(const Config& config,
                                                  std::string_view component_name) {
    return config.components.contains(std::string(component_name));
}

std::expected<std::uint8_t, std::string> component_id(const Config& config,
                                                      std::string_view component_name) {
    if (config.components.empty()) {
        return std::unexpected("no components configured");
    }

    const auto it = config.components.find(std::string(component_name));
    if (it == config.components.end()) {
        return std::unexpected(std::format("component not configured: {}", component_name));
    }

    return it->second.id;
}

std::expected<bool, std::string> value_within_limits(const Config& config,
                                                     std::string_view component_name, float value) {
    const auto it = config.components.find(std::string(component_name));
    if (it == config.components.end()) {
        return false;
    }

    const float min_val = static_cast<float>(it->second.min);
    const float max_val = static_cast<float>(it->second.max);
    return value >= min_val && value <= max_val;
}

std::expected<float, std::string> component_default(const Config& config,
                                                    std::string_view component_name) {
    if (config.components.empty()) {
        return std::unexpected("no components configured");
    }

    const auto it = config.components.find(std::string(component_name));
    if (it == config.components.end()) {
        return std::unexpected(std::format("component not configured: {}", component_name));
    }

    return static_cast<float>(it->second.default_value);
}

std::expected<std::string, std::string> arduino_port(const Config& config) {
    return config.arduino.port;
}

std::expected<int, std::string> arduino_baud_rate(const Config& config) {
    return config.arduino.baud_rate;
}

}  // namespace cdsl::core
