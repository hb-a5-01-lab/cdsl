cmake_minimum_required(VERSION 3.20)
project(cdsl LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(PUGIXML REQUIRED IMPORTED_TARGET pugixml)
pkg_check_modules(READLINE REQUIRED IMPORTED_TARGET readline)

add_library(cdsl_lib
    src/logging/logger.cpp
    src/core/config.cpp
    src/core/diagnostics.cpp
    src/core/expression.cpp
    src/core/parser.cpp
    src/core/validation.cpp
    src/core/variables.cpp
    src/hardware/arduino.cpp
    src/instructions/move.cpp
    src/instructions/print.cpp
    src/instructions/printc.cpp
    src/instructions/reset.cpp
    src/instructions/set.cpp
    src/instructions/wait.cpp
    src/runtime/runtime.cpp
)

target_include_directories(cdsl_lib PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(cdsl_lib PUBLIC PkgConfig::PUGIXML PkgConfig::READLINE)
target_compile_options(cdsl_lib PRIVATE -Wall -Wextra -Wpedantic)

add_executable(cdsl src/main.cpp)
target_link_libraries(cdsl PRIVATE cdsl_lib)
target_compile_options(cdsl PRIVATE -Wall -Wextra -Wpedantic)

install(TARGETS cdsl RUNTIME DESTINATION bin)

option(BUILD_TESTING "Build CDSL unit and integration tests" ON)
if(BUILD_TESTING)
    enable_testing()
    find_package(GTest REQUIRED)
    add_executable(cdsl_tests
        tests/test_parser_validation.cpp
        tests/test_expression.cpp
        tests/test_config.cpp
        tests/test_logging_diagnostics.cpp
        tests/test_instructions.cpp
        tests/test_hardware.cpp
        tests/test_cli_e2e.cpp
    )
    target_compile_definitions(cdsl_tests PRIVATE
        CDSL_BINARY_PATH="$<TARGET_FILE:cdsl>"
        CDSL_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    target_link_libraries(cdsl_tests PRIVATE cdsl_lib GTest::gtest_main)
    target_compile_options(cdsl_tests PRIVATE -Wall -Wextra -Wpedantic)
    include(GoogleTest)
    gtest_discover_tests(cdsl_tests)
endif()
