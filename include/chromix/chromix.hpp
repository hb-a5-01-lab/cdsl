// https://github.com/kalexion/chromix

#ifndef CHROMIX_HPP
#define CHROMIX_HPP

#include <unistd.h>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace chromix {

// Configuration

enum class ColorMode { AUTO, NONE, ANSI16, ANSI256, TRUECOLOR };

namespace detail {

inline ColorMode configured_mode = ColorMode::AUTO;

inline void set_color_mode(ColorMode mode) {
    configured_mode = mode;
}

inline ColorMode detect_color_mode(std::ostream& os) {
    if (configured_mode != ColorMode::AUTO) {
        return configured_mode;
    }

    // NO_COLOR convention
    const char* no_color = std::getenv("NO_COLOR");

    if (no_color && *no_color != '\0') {
        return ColorMode::NONE;
    }

    // TERM detection
    const char* term = std::getenv("TERM");

    if (term && std::string_view(term) == "dumb") {
        return ColorMode::NONE;
    }

    // Check whether output is connected to a terminal.
    if (&os == &std::cout && !isatty(STDOUT_FILENO)) {
        return ColorMode::NONE;
    }

    if (&os == &std::cerr && !isatty(STDERR_FILENO)) {
        return ColorMode::NONE;
    }

    // True color detection
    const char* colorterm = std::getenv("COLORTERM");

    if (colorterm) {
        std::string_view value(colorterm);

        if (value == "truecolor" || value == "24bit") {
            return ColorMode::TRUECOLOR;
        }
    }

    // 256-color detection
    if (term && std::string_view(term).find("256color") != std::string_view::npos) {
        return ColorMode::ANSI256;
    }

    return ColorMode::ANSI16;
}

// Find nearest ANSI 16-color equivalent.
inline int nearest_ansi16(unsigned char r, unsigned char g, unsigned char b) {
    constexpr int palette[16][3] = {{0, 0, 0},       {128, 0, 0},   {0, 128, 0},   {128, 128, 0},
                                    {0, 0, 128},     {128, 0, 128}, {0, 128, 128}, {192, 192, 192},
                                    {128, 128, 128}, {255, 0, 0},   {0, 255, 0},   {255, 255, 0},
                                    {0, 0, 255},     {255, 0, 255}, {0, 255, 255}, {255, 255, 255}};

    int best = 0;
    int min_distance = 2147483647;

    for (int i = 0; i < 16; ++i) {
        int dr = static_cast<int>(r) - palette[i][0];
        int dg = static_cast<int>(g) - palette[i][1];
        int db = static_cast<int>(b) - palette[i][2];

        int distance = dr * dr + dg * dg + db * db;

        if (distance < min_distance) {
            min_distance = distance;
            best = i;
        }
    }

    return best;
}

// Find nearest ANSI 256-color equivalent.
inline int nearest_ansi256(unsigned char r, unsigned char g, unsigned char b) {
    constexpr int levels[] = {0, 95, 135, 175, 215, 255};

    int best = 16;
    int min_distance = 2147483647;

    // Search the 6x6x6 RGB color cube.
    for (int ri = 0; ri < 6; ++ri) {
        for (int gi = 0; gi < 6; ++gi) {
            for (int bi = 0; bi < 6; ++bi) {
                int dr = static_cast<int>(r) - levels[ri];
                int dg = static_cast<int>(g) - levels[gi];
                int db = static_cast<int>(b) - levels[bi];

                int distance = dr * dr + dg * dg + db * db;

                if (distance < min_distance) {
                    min_distance = distance;
                    best = 16 + 36 * ri + 6 * gi + bi;
                }
            }
        }
    }

    // Search the grayscale ramp.
    for (int i = 0; i < 24; ++i) {
        int gray = 8 + i * 10;

        int dr = static_cast<int>(r) - gray;
        int dg = static_cast<int>(g) - gray;
        int db = static_cast<int>(b) - gray;

        int distance = dr * dr + dg * dg + db * db;

        if (distance < min_distance) {
            min_distance = distance;
            best = 232 + i;
        }
    }

    return best;
}

}  // namespace detail

inline void set_color_mode(ColorMode mode) {
    detail::set_color_mode(mode);
}

// Color representation

struct Color {
    unsigned char r, g, b;
    bool background;
};

inline Color fg_rgb(unsigned char r, unsigned char g, unsigned char b) {
    return {r, g, b, false};
}

inline Color bg_rgb(unsigned char r, unsigned char g, unsigned char b) {
    return {r, g, b, true};
}

// Hexadecimal parsing

inline int hex_value(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;

    return -1;
}

inline Color parse_hex(std::string_view hex, bool background) {
    if (hex.size() == 7 && hex[0] == '#') {
        hex.remove_prefix(1);
    }

    if (hex.size() != 6) {
        throw std::invalid_argument("chromix: Invalid hex color");
    }

    unsigned char channels[3];

    for (int i = 0; i < 3; ++i) {
        int high = hex_value(hex[i * 2]);
        int low = hex_value(hex[i * 2 + 1]);

        if (high < 0 || low < 0) {
            throw std::invalid_argument("chromix: Invalid hex color");
        }

        channels[i] = static_cast<unsigned char>(high * 16 + low);
    }

    return {channels[0], channels[1], channels[2], background};
}

inline Color fg_hex(std::string_view hex) {
    return parse_hex(hex, false);
}

inline Color bg_hex(std::string_view hex) {
    return parse_hex(hex, true);
}

// Color rendering

inline std::ostream& operator<<(std::ostream& os, Color color) {
    ColorMode mode = detail::detect_color_mode(os);

    if (mode == ColorMode::NONE) {
        return os;
    }

    const char* prefix = color.background ? "48;" : "38;";

    switch (mode) {
    case ColorMode::TRUECOLOR:

        os << "\033[" << prefix << "2;" << static_cast<int>(color.r) << ';'
           << static_cast<int>(color.g) << ';' << static_cast<int>(color.b) << 'm';

        break;

    case ColorMode::ANSI256:

        os << "\033[" << prefix << "5;" << detail::nearest_ansi256(color.r, color.g, color.b)
           << 'm';

        break;

    case ColorMode::ANSI16: {
        int index = detail::nearest_ansi16(color.r, color.g, color.b);

        int code = color.background ? (index < 8 ? 40 + index : 100 + index - 8)
                                    : (index < 8 ? 30 + index : 90 + index - 8);

        os << "\033[" << code << 'm';

        break;
    }

    default:
        break;
    }

    return os;
}

// Standard colors

inline std::ostream& red(std::ostream& os) {
    return os << fg_rgb(255, 0, 0);
}

inline std::ostream& green(std::ostream& os) {
    return os << fg_rgb(0, 255, 0);
}

inline std::ostream& yellow(std::ostream& os) {
    return os << fg_rgb(255, 255, 0);
}

inline std::ostream& blue(std::ostream& os) {
    return os << fg_rgb(0, 0, 255);
}

inline std::ostream& magenta(std::ostream& os) {
    return os << fg_rgb(255, 0, 255);
}

inline std::ostream& cyan(std::ostream& os) {
    return os << fg_rgb(0, 255, 255);
}

inline std::ostream& white(std::ostream& os) {
    return os << fg_rgb(255, 255, 255);
}

// Text formatting

inline std::ostream& reset(std::ostream& os) {
    if (detail::detect_color_mode(os) != ColorMode::NONE) {
        os << "\033[0m";
    }

    return os;
}

inline std::ostream& bold(std::ostream& os) {
    if (detail::detect_color_mode(os) != ColorMode::NONE) {
        os << "\033[1m";
    }

    return os;
}

inline std::ostream& underline(std::ostream& os) {
    if (detail::detect_color_mode(os) != ColorMode::NONE) {
        os << "\033[4m";
    }

    return os;
}

inline std::ostream& italic(std::ostream& os) {
    if (detail::detect_color_mode(os) != ColorMode::NONE) {
        os << "\033[3m";
    }

    return os;
}

}  // namespace chromix

#endif  // CHROMIX_HPP
