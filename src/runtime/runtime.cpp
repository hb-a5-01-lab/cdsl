#include "runtime/runtime.hpp"

#include <readline/history.h>
#include <readline/readline.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>

#include "chromix/chromix.hpp"
#include "core/config.hpp"
#include "core/diagnostics.hpp"
#include "core/parser.hpp"
#include "instructions/move.hpp"
#include "instructions/print.hpp"
#include "instructions/printc.hpp"
#include "instructions/reset.hpp"
#include "instructions/set.hpp"
#include "instructions/wait.hpp"
#include "logging/logger.hpp"

namespace cdsl::runtime {
namespace {

enum class Opcode {
    Set,
    Print,
    Move,
    Wait,
    Printc,
    Reset,
};

std::string to_lower_ascii(std::string_view input) {
    std::string out(input);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return out;
}

std::string_view trim_whitespace(std::string_view sv) {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front())) != 0) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back())) != 0) {
        sv.remove_suffix(1);
    }
    return sv;
}

volatile std::sig_atomic_t g_sigint_received = 0;
bool g_exit_on_sigint = false;

void handle_sigint(int /*sig*/) {
    g_sigint_received = 1;
}

int cdsl_rl_getc(FILE* stream) {
    auto handle_interrupt = []() -> bool {
        if (rl_end == 0) {
            g_exit_on_sigint = true;
            rl_done = 1;
            return true;
        }
        std::cout << "^C\n" << std::flush;
        rl_replace_line("", 0);
        rl_on_new_line();
        rl_redisplay();
        return false;
    };

    while (true) {
        if (g_sigint_received != 0) {
            g_sigint_received = 0;
            if (handle_interrupt()) {
                return EOF;
            }
            continue;
        }

        unsigned char ch = 0;
        const ssize_t n = ::read(::fileno(stream), &ch, 1);
        if (n == 1) {
            if (ch == 0x03) {  // Ctrl-C when ISIG is disabled in readline raw mode.
                if (handle_interrupt()) {
                    return EOF;
                }
                continue;
            }
            return static_cast<int>(ch);
        }
        if (n == 0) {
            return EOF;
        }
        if (errno == EINTR) {
            continue;
        }
        return EOF;
    }
}

struct ReadlineSignalGuard {
    struct sigaction prev_sigint{};
    rl_getc_func_t* prev_getc = nullptr;
    int prev_catch_signals = 1;

    ReadlineSignalGuard() {
        g_sigint_received = 0;
        g_exit_on_sigint = false;

        prev_catch_signals = rl_catch_signals;
        rl_catch_signals = 0;

        prev_getc = rl_getc_function;
        rl_getc_function = cdsl_rl_getc;

        struct sigaction sa{};
        sa.sa_handler = handle_sigint;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = 0;  // Do not set SA_RESTART so read() interrupts immediately on Ctrl-C.
        ::sigaction(SIGINT, &sa, &prev_sigint);
    }

    ~ReadlineSignalGuard() {
        ::sigaction(SIGINT, &prev_sigint, nullptr);
        rl_getc_function = prev_getc;
        rl_catch_signals = prev_catch_signals;
    }

    ReadlineSignalGuard(const ReadlineSignalGuard&) = delete;
    ReadlineSignalGuard& operator=(const ReadlineSignalGuard&) = delete;
};

struct LoggingSessionGuard {
    ~LoggingSessionGuard() {
        (void)logging::close();
    }
};

void append_history_line(const std::filesystem::path& history_path, std::string_view line) {
    std::ofstream hist(history_path, std::ios::out | std::ios::app);
    if (hist.is_open()) {
        hist << line << '\n';
    }
}

bool handle_repl_line(const core::Config& config, std::string_view raw_line) {
    const std::string_view line = trim_whitespace(raw_line);
    if (line.empty()) {
        return true;
    }

    if (line == "exit") {
        return false;
    }

    if (line == "clear") {
        std::cout << "\033[2J\033[H" << std::flush;
        return true;
    }

    const custom_types::Instruction instruction = core::tokenize(line);
    if (instruction.empty()) {
        return true;
    }

    process_instruction(config, instruction);
    return true;
}

}  // namespace

void process_instruction(const core::Config& config, const custom_types::Instruction& instruction) {
    if (instruction.empty()) {
        return;
    }

    static const std::unordered_map<std::string, Opcode> kOpcodeMap = {
        {"set", Opcode::Set},   {"print", Opcode::Print},   {"move", Opcode::Move},
        {"wait", Opcode::Wait}, {"printc", Opcode::Printc}, {"reset", Opcode::Reset},
    };

    const auto it = kOpcodeMap.find(to_lower_ascii(instruction[0]));
    if (it == kOpcodeMap.end()) {
        core::diagnostics_error("Invalid action: " + instruction[0], instruction);
        return;
    }

    switch (it->second) {
    case Opcode::Set:
        instructions::process_set(instruction);
        break;
    case Opcode::Print:
        instructions::process_print(instruction);
        break;
    case Opcode::Move:
        instructions::process_move(config, instruction);
        break;
    case Opcode::Wait:
        instructions::process_wait(instruction);
        break;
    case Opcode::Printc:
        instructions::process_printc(config);
        break;
    case Opcode::Reset:
        instructions::process_reset(config, instruction);
        break;
    }
}

void run_interactive_mode() {
    auto config = core::load_config();
    if (!config) {
        std::cerr << config.error() << '\n';
        return;
    }

    auto home = logging::user_home_dir();
    if (!home) {
        std::cerr << home.error() << '\n';
        return;
    }

    const std::filesystem::path history_file = *home / ".cdsl_history";

    if (auto log_res = logging::init(); !log_res) {
        std::cerr << log_res.error() << '\n';
        return;
    }
    LoggingSessionGuard log_guard;

    std::cout << chromix::yellow << "CDSL Interactive Mode" << chromix::reset << '\n'
              << "Type `exit` to quit.\n"
              << "Type `clear` to clear screen.\n\n"
              << std::flush;

    if (::isatty(STDIN_FILENO) != 0) {
        using_history();
        read_history(history_file.c_str());

        ReadlineSignalGuard rl_guard;
        std::ostringstream prompt_stream;
        prompt_stream << '\001' << chromix::yellow << '\002' << "cdsl> " << '\001' << chromix::reset
                      << '\002';
        const std::string prompt = prompt_stream.str();

        while (true) {
            char* raw = ::readline(prompt.c_str());
            if (raw == nullptr) {
                if (g_exit_on_sigint) {
                    std::cout << '\n' << std::flush;
                } else {
                    std::cout << "exit\n" << std::flush;
                }
                break;
            }

            std::string raw_line(raw);
            std::free(raw);

            if (!raw_line.empty()) {
                add_history(raw_line.c_str());
                append_history_line(history_file, raw_line);
            }

            if (!handle_repl_line(*config, raw_line)) {
                break;
            }
        }
    } else {
        std::string raw_line;
        while (std::getline(std::cin, raw_line)) {
            if (!raw_line.empty() && raw_line.back() == '\r') {
                raw_line.pop_back();
            }

            if (!raw_line.empty()) {
                append_history_line(history_file, raw_line);
            }

            if (!handle_repl_line(*config, raw_line)) {
                break;
            }
        }
    }
}

}  // namespace cdsl::runtime
