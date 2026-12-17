.PHONY: all clean rebuild check config install uninstall test format format-check tidy

ifeq ($(origin CXX),default)
CXX := clang++
endif
INSTALL_DIR := $(HOME)/.local/bin
CONFIG_DIR := $(HOME)/.config/cdsl
CONFIG_FILE := $(CONFIG_DIR)/config.xml
EXAMPLE_CONFIG := example-config.xml
BUILD_DIR := build
BINARY := cdsl
FORMAT_FILES := $$(find include src tests -path include/chromix -prune -o -type f \( -name '*.cpp' -o -name '*.hpp' \) -print)

all: $(BINARY) config

check:
	@command -v cmake >/dev/null 2>&1 || { \
		echo "Error: CMake is not installed."; \
		echo "Install it with: sudo apt update && sudo apt install cmake"; \
		exit 1; \
	}
	@command -v ninja >/dev/null 2>&1 || { \
		echo "Error: Ninja is not installed."; \
		echo "Install it with: sudo apt update && sudo apt install ninja-build"; \
		exit 1; \
	}
	@command -v $(CXX) >/dev/null 2>&1 || { \
		echo "Error: $(CXX) is not installed."; \
		echo "Install it with: sudo apt update && sudo apt install clang"; \
		exit 1; \
	}
	@command -v pkg-config >/dev/null 2>&1 || { \
		echo "Error: pkg-config is not installed."; \
		echo "Install it with: sudo apt update && sudo apt install pkg-config"; \
		exit 1; \
	}

$(BINARY): check
	@echo "Building CDSL (C++23 with $(CXX) + Ninja)..."
	cmake -G Ninja -S . -B $(BUILD_DIR) -DCMAKE_CXX_COMPILER=$(CXX) -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
	cmake --build $(BUILD_DIR)
	ln -sf $(BUILD_DIR)/compile_commands.json compile_commands.json
	cp $(BUILD_DIR)/$(BINARY) $(BINARY)

config:
	@echo "Setting up CDSL configuration..."
	@mkdir -p $(CONFIG_DIR)
	@if [ ! -f $(CONFIG_FILE) ]; then \
		cp $(EXAMPLE_CONFIG) $(CONFIG_FILE); \
		echo "Created $(CONFIG_FILE)"; \
	else \
		echo "$(CONFIG_FILE) already exists; leaving it unchanged."; \
	fi

test: check
	cmake -G Ninja -S . -B $(BUILD_DIR) -DCMAKE_CXX_COMPILER=$(CXX) -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DBUILD_TESTING=ON
	cmake --build $(BUILD_DIR)
	ln -sf $(BUILD_DIR)/compile_commands.json compile_commands.json
	ctest --test-dir $(BUILD_DIR) --output-on-failure --verbose

format:
	@if command -v clang-format >/dev/null 2>&1; then \
		echo "Formatting C++ files..."; \
		clang-format -i $(FORMAT_FILES); \
	else \
		echo "clang-format not found; skipping formatting."; \
	fi

format-check:
	@command -v clang-format >/dev/null 2>&1 || { \
		echo "Error: clang-format is not installed."; \
		exit 1; \
	}
	@echo "Checking C++ formatting..."; \
	clang-format --dry-run --Werror $(FORMAT_FILES)

tidy: check
	@command -v clang-tidy >/dev/null 2>&1 || { \
		echo "Error: clang-tidy is not installed."; \
		exit 1; \
	}
	@if [ ! -f "$(BUILD_DIR)/compile_commands.json" ]; then \
		cmake -G Ninja -S . -B $(BUILD_DIR) -DCMAKE_CXX_COMPILER=$(CXX) -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DBUILD_TESTING=ON; \
	fi
	@echo "Running clang-tidy..."; \
	clang-tidy -p $(BUILD_DIR) $$(find src -type f -name '*.cpp')

clean:
	@echo "Cleaning build files..."
	rm -rf $(BUILD_DIR) $(BINARY) compile_commands.json

rebuild: clean
	$(MAKE)

install: $(BINARY)
	@echo "Installing CDSL to $(INSTALL_DIR)..."
	@mkdir -p $(INSTALL_DIR)
	@install -m 755 $(BINARY) $(INSTALL_DIR)/$(BINARY)

uninstall:
	@echo "Removing CDSL from $(INSTALL_DIR)..."
	@rm -f $(INSTALL_DIR)/$(BINARY)
