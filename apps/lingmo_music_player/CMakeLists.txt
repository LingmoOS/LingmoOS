# SPDX-FileCopyrightText: 2026 LingmoOS Contributors
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.16)

project(lingmo-music-player VERSION 1.3.4 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(GNUInstallDirs)
include(CTest)

find_package(LingmoSDK REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(MPV REQUIRED IMPORTED_TARGET mpv)

add_library(music-core STATIC
    src/audioplayer.cpp
    src/coverart.cpp
    src/library.cpp
    src/lyrics.cpp
    src/mprisserver.cpp
    src/playback.cpp
    src/settings.cpp
)
target_include_directories(music-core PUBLIC src)
target_link_libraries(music-core PUBLIC Lingmo::SDKBase PkgConfig::MPV)

add_library(music-ui STATIC
    src/icons.cpp
    src/musicwindow.cpp
    src/globalmenu.cpp
    src/widgets/minibar.cpp
    src/widgets/tracklistview.cpp
    src/pages/fullscreenoverlay.cpp
    src/pages/importpage.cpp
    src/pages/librarypage.cpp
    src/pages/nowplayingpage.cpp
    src/pages/page.cpp
    src/pages/playlistspage.cpp
    src/pages/settingspage.cpp
)
target_include_directories(music-ui PUBLIC src)
target_link_libraries(music-ui PUBLIC music-core Lingmo::SDK)

add_executable(${PROJECT_NAME} src/main.cpp)
target_compile_definitions(${PROJECT_NAME} PRIVATE MUSIC_PLAYER_VERSION="${PROJECT_VERSION}")
target_link_libraries(${PROJECT_NAME} PRIVATE music-ui)

install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

lingmo_add_translations(lingmo-music-player SOURCES src DESKTOP_FILES lingmo-music-player.desktop)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lingmo-music-player.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
