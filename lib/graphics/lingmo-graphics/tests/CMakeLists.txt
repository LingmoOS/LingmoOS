# SPDX-FileCopyrightText: 2026 LingmoOS Contributors
# SPDX-License-Identifier: GPL-3.0-or-later

find_package(GTest REQUIRED)

add_executable(lingmo-graphics-core-tests core_tests.cpp)
target_link_libraries(lingmo-graphics-core-tests PRIVATE Lingmo::Graphics GTest::gtest_main)
target_compile_definitions(lingmo-graphics-core-tests
    PRIVATE LINGMO_GRAPHICS_THEME_DIR="${PROJECT_SOURCE_DIR}/themes")
add_test(NAME lingmo-graphics-core-tests COMMAND lingmo-graphics-core-tests)

if (LINGMO_GRAPHICS_BUILD_REFERENCE)
    add_executable(lingmo-graphics-reference-tests reference_tests.cpp)
    target_link_libraries(lingmo-graphics-reference-tests PRIVATE Lingmo::GraphicsReference GTest::gtest_main)
    add_test(NAME lingmo-graphics-reference-tests COMMAND lingmo-graphics-reference-tests)
endif ()

option(LINGMO_GRAPHICS_BUILD_FUZZER "Build the parser fuzz target" OFF)
if (LINGMO_GRAPHICS_BUILD_FUZZER)
    add_executable(lingmo-graphics-fuzz-parser fuzz_parser.cpp)
    target_link_libraries(lingmo-graphics-fuzz-parser PRIVATE Lingmo::Graphics)
    target_compile_options(lingmo-graphics-fuzz-parser PRIVATE
        -fsanitize=fuzzer,address,undefined -fno-omit-frame-pointer)
    target_link_options(lingmo-graphics-fuzz-parser PRIVATE
        -fsanitize=fuzzer,address,undefined)
endif ()
