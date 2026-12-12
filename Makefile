.PHONY: all clean rebuild check config install uninstall test format

INSTALL_DIR := $(HOME)/.local/bin
CONFIG_DIR := $(HOME)/.config/cdsl
CONFIG_FILE := $(CONFIG_DIR)/config.xml
EXAMPLE_CONFIG := example-config.xml
BUILD_DIR := build
BINARY := cdsl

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
	@command -v c++ >/dev/null 2>&1 || { \
		echo "Error: A C++23 compiler is not installed."; \
		echo "Install it with: sudo apt update && sudo apt install g++"; \
		exit 1; \
	}
	@command -v pkg-config >/dev/null 2>&1 || { \
		echo "Error: pkg-config is not installed."; \
		echo "Install it with: sudo apt update && sudo apt install pkg-config"; \
		exit 1; \
	}

$(BINARY): check
	@echo "Building CDSL (C++23 with Ninja)..."
	cmake -G Ninja -S . -B $(BUILD_DIR) -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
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
	cmake -G Ninja -S . -B $(BUILD_DIR) -DBUILD_TESTING=ON
	cmake --build $(BUILD_DIR)
	ctest --test-dir $(BUILD_DIR) --output-on-failure

format:
	@if command -v clang-format >/dev/null 2>&1; then \
		echo "Formatting C++ files..."; \
		clang-format -i $$(find include src tests -type f \( -name '*.cpp' -o -name '*.hpp' \)); \
	else \
		echo "clang-format not found; skipping formatting."; \
	fi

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
