#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>

namespace cdsl::core {

struct ArduinoConfig {
    std::string port;
    int baud_rate = 0;
};

struct ComponentConfig {
    std::uint8_t id = 0;
    std::int64_t min = 0;
    std::int64_t max = 0;
    std::int64_t default_value = 0;
};

struct Config {
    ArduinoConfig arduino;
    std::unordered_map<std::string, ComponentConfig> components;
};

/// Loads ~/.config/cdsl/config.xml.
std::expected<Config, std::string> load_config();

/// Loads a CDSL XML configuration from the specified path.
std::expected<Config, std::string> load_config_from_file(const std::filesystem::path& config_path);

/// Reports whether the specified component exists in the configuration.
std::expected<bool, std::string> component_exists(const Config& config,
                                                  std::string_view component_name);

/// Returns the configured 8-bit ID of the specified component.
std::expected<std::uint8_t, std::string> component_id(const Config& config,
                                                      std::string_view component_name);

/// Reports whether value falls within the configured inclusive [min, max]
/// limits.
std::expected<bool, std::string> value_within_limits(const Config& config,
                                                     std::string_view component_name, float value);

/// Returns the configured default value for the specified component.
std::expected<float, std::string> component_default(const Config& config,
                                                    std::string_view component_name);

/// Returns the configured serial port for the Arduino.
std::expected<std::string, std::string> arduino_port(const Config& config);

/// Returns the configured baud rate for the Arduino.
std::expected<int, std::string> arduino_baud_rate(const Config& config);

}  // namespace cdsl::core
