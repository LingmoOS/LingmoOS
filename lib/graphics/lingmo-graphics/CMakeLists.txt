# SPDX-FileCopyrightText: 2026 LingmoOS Contributors
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.20)

project(LingmoGraphics
    VERSION 0.5.0
    DESCRIPTION "CSS-style theming engine with reference widgets for LingmoOS"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(LINGMO_GRAPHICS_BUILD_TESTS "Build the test suite" ON)
option(LINGMO_GRAPHICS_BUILD_DEMO "Build the software rendering demo" ON)
option(LINGMO_GRAPHICS_BUILD_TOOLS "Build the theme validation tool" ON)
option(LINGMO_GRAPHICS_BUILD_REFERENCE "Build the reference widgets and software canvas" ON)

if (LINGMO_GRAPHICS_BUILD_DEMO AND NOT LINGMO_GRAPHICS_BUILD_REFERENCE)
    message(FATAL_ERROR "LINGMO_GRAPHICS_BUILD_DEMO requires LINGMO_GRAPHICS_BUILD_REFERENCE")
endif ()

add_subdirectory(src)

if (LINGMO_GRAPHICS_BUILD_TOOLS)
    add_subdirectory(tools)
endif ()

if (LINGMO_GRAPHICS_BUILD_DEMO)
    add_subdirectory(examples/demo)
endif ()

if (LINGMO_GRAPHICS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif ()

install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/lingmo-graphics)
install(DIRECTORY themes/ DESTINATION ${CMAKE_INSTALL_DATADIR}/lingmo-graphics/themes
    FILES_MATCHING PATTERN "*.css")

configure_file(cmake/lingmo-graphics.pc.in ${CMAKE_CURRENT_BINARY_DIR}/lingmo-graphics.pc @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lingmo-graphics.pc DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)

if (LINGMO_GRAPHICS_BUILD_REFERENCE)
    configure_file(cmake/lingmo-graphics-reference.pc.in
        ${CMAKE_CURRENT_BINARY_DIR}/lingmo-graphics-reference.pc @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lingmo-graphics-reference.pc
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
endif ()

set(LINGMO_GRAPHICS_CMAKE_DIR ${CMAKE_INSTALL_LIBDIR}/cmake/LingmoGraphics)

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/LingmoGraphicsConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/LingmoGraphicsConfig.cmake
    INSTALL_DESTINATION ${LINGMO_GRAPHICS_CMAKE_DIR})

write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/LingmoGraphicsConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)

install(EXPORT LingmoGraphicsTargets
    NAMESPACE Lingmo::
    DESTINATION ${LINGMO_GRAPHICS_CMAKE_DIR})

install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/LingmoGraphicsConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/LingmoGraphicsConfigVersion.cmake
    DESTINATION ${LINGMO_GRAPHICS_CMAKE_DIR})
