#include "hardware/arduino.hpp"

#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <format>
#include <print>
#include <span>
#include <thread>

#include "core/validation.hpp"

namespace cdsl::hardware {
namespace {

constexpr int kBaud9600 = 9600;
constexpr int kBaud19200 = 19200;
constexpr int kBaud38400 = 38400;
constexpr int kBaud57600 = 57600;
constexpr int kBaud115200 = 115200;

class UniqueFd {
public:
    explicit UniqueFd(int fd) noexcept
        : fd_(fd) {}
    ~UniqueFd() {
        if (fd_ >= 0) {
            ::close(fd_);
        }
    }

    UniqueFd(const UniqueFd&) = delete;
    UniqueFd& operator=(const UniqueFd&) = delete;

    UniqueFd(UniqueFd&& other) noexcept
        : fd_(other.fd_) {
        other.fd_ = -1;
    }
    UniqueFd& operator=(UniqueFd&& other) noexcept {
        if (this != &other) {
            if (fd_ >= 0) {
                ::close(fd_);
            }
            fd_ = other.fd_;
            other.fd_ = -1;
        }
        return *this;
    }

    int get() const noexcept {
        return fd_;
    }
    bool valid() const noexcept {
        return fd_ >= 0;
    }

private:
    int fd_ = -1;
};

std::expected<speed_t, std::string> get_baud_rate(int baud_rate) {
    switch (baud_rate) {
    case kBaud9600:
        return B9600;
    case kBaud19200:
        return B19200;
    case kBaud38400:
        return B38400;
    case kBaud57600:
        return B57600;
    case kBaud115200:
        return B115200;
    default:
        return std::unexpected(std::format("unsupported baud rate: {}", baud_rate));
    }
}

std::expected<void, std::string> configure_serial(int fd, speed_t baud_rate) {
    termios tty{};
    if (::tcgetattr(fd, &tty) != 0) {
        return std::unexpected(std::format("get serial configuration: {}", std::strerror(errno)));
    }

    // Configure raw input.
    tty.c_iflag &= ~static_cast<tcflag_t>(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR |
                                          ICRNL | IXON | IXOFF | IXANY);

    // Disable output processing and terminal line handling.
    tty.c_oflag &= ~static_cast<tcflag_t>(OPOST);

    tty.c_lflag &= ~static_cast<tcflag_t>(ECHO | ECHONL | ICANON | ISIG | IEXTEN);

    // Configure 8-N-1.
    tty.c_cflag &= ~static_cast<tcflag_t>(CSIZE | PARENB | CSTOPB);
    tty.c_cflag |= static_cast<tcflag_t>(CS8 | CREAD | CLOCAL);

    if (::cfsetispeed(&tty, baud_rate) != 0 || ::cfsetospeed(&tty, baud_rate) != 0) {
        return std::unexpected(std::format("set serial baud rate: {}", std::strerror(errno)));
    }

    // Polling controls the timeout.
    tty.c_cc[VMIN] = 1;
    tty.c_cc[VTIME] = 0;

    if (::tcsetattr(fd, TCSANOW, &tty) != 0) {
        return std::unexpected(std::format("set serial configuration: {}", std::strerror(errno)));
    }

    return {};
}

std::expected<void, std::string> write_all(int fd, std::span<const char> data) {
    std::size_t offset = 0;
    while (offset < data.size()) {
        const ssize_t n = ::write(fd, data.data() + offset, data.size() - offset);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return std::unexpected(std::strerror(errno));
        }
        if (n == 0) {
            return std::unexpected("zero bytes written");
        }
        offset += static_cast<std::size_t>(n);
    }
    return {};
}

std::expected<std::string, std::string> read_line(int fd) {
    const auto deadline = std::chrono::steady_clock::now() + kResponseTimeout;
    std::string response;

    while (true) {
        const auto remaining = deadline - std::chrono::steady_clock::now();
        if (remaining <= std::chrono::steady_clock::duration::zero()) {
            return std::unexpected("timed out waiting for Arduino response");
        }

        auto timeout_ms = std::chrono::duration_cast<std::chrono::milliseconds>(remaining).count();
        if (timeout_ms < 1) {
            timeout_ms = 1;
        }

        pollfd pfd{
            .fd = fd,
            .events = POLLIN,
            .revents = 0,
        };

        const int ready = ::poll(&pfd, 1, static_cast<int>(timeout_ms));
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            return std::unexpected(std::format("poll serial port: {}", std::strerror(errno)));
        }
        if (ready == 0) {
            return std::unexpected("timed out waiting for Arduino response");
        }

        if ((pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0 && (pfd.revents & POLLIN) == 0) {
            return std::unexpected(std::format("serial port error: events {:#x}", pfd.revents));
        }

        if ((pfd.revents & POLLIN) == 0) {
            continue;
        }

        char ch = '\0';
        const ssize_t count = ::read(fd, &ch, 1);
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            return std::unexpected(std::format("read serial port: {}", std::strerror(errno)));
        }
        if (count == 0) {
            if ((pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
                return std::unexpected(std::format("serial port error: events {:#x}", pfd.revents));
            }
            return std::unexpected("serial port closed");
        }

        if (ch == '\n') {
            while (!response.empty() && response.back() == '\r') {
                response.pop_back();
            }
            return response;
        }

        constexpr std::size_t kMaxResponseBytes = 1024 * 1024;
        if (response.size() >= kMaxResponseBytes) {
            return std::unexpected("Arduino response exceeded maximum length");
        }

        response.push_back(ch);
    }
}

}  // namespace

std::expected<void, std::string> send_command(const core::Config& config,
                                              std::string_view component_label, float value) {
    return send_command_with_delay(config, component_label, value, kDefaultInitDelay);
}

std::expected<void, std::string> send_command_with_delay(const core::Config& config,
                                                         std::string_view component_label,
                                                         float value,
                                                         std::chrono::milliseconds init_delay) {
    if (std::isnan(value) || std::isinf(value)) {
        return std::unexpected(std::format("invalid value: {}", core::format_float(value)));
    }

    if (value < 0.0f || value > 180.0f) {
        return std::unexpected(
            std::format("value must be between 0 and 180: {}", core::format_float(value)));
    }

    auto comp_id = core::component_id(config, component_label);
    if (!comp_id) {
        return std::unexpected(
            std::format("get component ID for \"{}\": {}", component_label, comp_id.error()));
    }

    auto configured_baud = core::arduino_baud_rate(config);
    if (!configured_baud) {
        return std::unexpected(std::format("get Arduino baud rate: {}", configured_baud.error()));
    }

    auto baud_rate = get_baud_rate(*configured_baud);
    if (!baud_rate) {
        return std::unexpected(std::format("configure baud rate: {}", baud_rate.error()));
    }

    auto port = core::arduino_port(config);
    if (!port) {
        return std::unexpected(std::format("get Arduino port: {}", port.error()));
    }

    UniqueFd serial(::open(port->c_str(), O_RDWR | O_NOCTTY));
    if (!serial.valid()) {
        return std::unexpected(
            std::format("open serial port \"{}\": {}", *port, std::strerror(errno)));
    }

    if (auto cfg_res = configure_serial(serial.get(), *baud_rate); !cfg_res) {
        return std::unexpected(
            std::format("configure serial port \"{}\": {}", *port, cfg_res.error()));
    }

    // Many Arduino boards reset when a serial connection is opened.
    std::println("Waiting for Arduino to initialize...");
    std::fflush(stdout);
    if (init_delay > std::chrono::milliseconds::zero()) {
        std::this_thread::sleep_for(init_delay);
    }

    // Discard startup messages before sending the command.
    if (::tcflush(serial.get(), TCIFLUSH) != 0) {
        return std::unexpected(std::format("flush serial input: {}", std::strerror(errno)));
    }

    // Format: <component_id> <float_value>\n
    const std::string command = std::format("{} {:.6f}\n", *comp_id, value);
    std::print("Sending: {}", command);
    std::fflush(stdout);

    if (auto wr_res = write_all(serial.get(), command); !wr_res) {
        return std::unexpected(std::format("send command to Arduino: {}", wr_res.error()));
    }

    std::println("Waiting for Arduino response...");
    std::fflush(stdout);

    auto response = read_line(serial.get());
    if (!response) {
        return std::unexpected(std::format("receive Arduino response: {}", response.error()));
    }

    std::println("Received: {}", *response);
    std::fflush(stdout);

    if (*response == "REJECTED") {
        return std::unexpected(
            std::format("arduino rejected component {} with value {:.6f}", *comp_id, value));
    }

    const std::string expected_prefix = std::format("EXECUTED: {} ", *comp_id);
    if (!response->starts_with(expected_prefix)) {
        return std::unexpected(std::format("unexpected Arduino response: \"{}\"", *response));
    }

    std::println("Command acknowledged successfully.");
    std::fflush(stdout);
    return {};
}

}  // namespace cdsl::hardware
