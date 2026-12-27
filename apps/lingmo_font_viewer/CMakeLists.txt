# SPDX-FileCopyrightText: 2026 LingmoOS Contributors
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.16)

project(lingmo-font-viewer VERSION 1.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(GNUInstallDirs)
include(CTest)

find_package(LingmoSDK REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FREETYPE REQUIRED IMPORTED_TARGET freetype2)
pkg_check_modules(FONTCONFIG REQUIRED IMPORTED_TARGET fontconfig)

# The font backend: loading a font file, its metadata and glyph rasterisation.
# Kept free of the UI so the file manager's preview can reuse it and so it can
# be unit tested without a window.
add_library(font-core STATIC
    src/font_file.cpp
    src/font_install.cpp
    src/font_library.cpp
)
target_include_directories(font-core PUBLIC src)
target_link_libraries(font-core PUBLIC Lingmo::SDKBase PkgConfig::FREETYPE PkgConfig::FONTCONFIG)

add_library(font-ui STATIC
    src/fontwindow.cpp
    src/globalmenu.cpp
)
target_include_directories(font-ui PUBLIC src)
target_link_libraries(font-ui PUBLIC font-core Lingmo::SDK)

add_executable(${PROJECT_NAME} src/main.cpp)
target_compile_definitions(${PROJECT_NAME} PRIVATE FONT_VIEWER_VERSION="${PROJECT_VERSION}")
target_link_libraries(${PROJECT_NAME} PRIVATE font-ui)

install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

lingmo_add_translations(lingmo-font-viewer SOURCES src DESKTOP_FILES lingmo-font-viewer.desktop)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lingmo-font-viewer.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
