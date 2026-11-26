#include <print>
#include <string_view>

#include "runtime/runtime.hpp"

int main(int argc, char* argv[]) {
    if (argc > 1) {
        if (argc == 2 && std::string_view(argv[1]) == "--help") {
            std::println("Usage: cdsl [--help]");
            return 0;
        }

        std::println(stderr, "Error: Unknown option.");
        std::println(stderr, "Usage: cdsl [--help]");
        return 1;
    }

    cdsl::runtime::run_interactive_mode();
    return 0;
}
