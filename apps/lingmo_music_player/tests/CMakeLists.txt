# SPDX-FileCopyrightText: 2026 LingmoOS Contributors
# SPDX-License-Identifier: GPL-3.0-or-later

add_executable(lingmo-music-player-capture capture.cpp)
target_include_directories(lingmo-music-player-capture PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(lingmo-music-player-capture PRIVATE music-ui Lingmo::SDK)

add_test(NAME music-player-preview
         COMMAND lingmo-music-player-capture ${CMAKE_CURRENT_BINARY_DIR}/preview)

add_executable(lingmo-music-lyrics-tests lyrics_test.cpp)
target_include_directories(lingmo-music-lyrics-tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(lingmo-music-lyrics-tests PRIVATE music-core)
add_test(NAME music-lyrics COMMAND lingmo-music-lyrics-tests)

add_executable(lingmo-music-playback-tests playback_test.cpp)
target_include_directories(lingmo-music-playback-tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(lingmo-music-playback-tests PRIVATE music-core)
add_test(NAME music-playback COMMAND lingmo-music-playback-tests)

add_executable(lingmo-music-library-tests library_test.cpp)
target_include_directories(lingmo-music-library-tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(lingmo-music-library-tests PRIVATE music-core)
add_test(NAME music-library COMMAND lingmo-music-library-tests)

add_executable(lingmo-music-menu-entries-tests menu_entries_test.cpp)
target_include_directories(lingmo-music-menu-entries-tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(lingmo-music-menu-entries-tests PRIVATE music-ui Lingmo::SDK)
add_test(NAME music-menu-entries COMMAND lingmo-music-menu-entries-tests)

add_executable(lingmo-music-global-menu-tests global_menu_test.cpp)
target_include_directories(lingmo-music-global-menu-tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(lingmo-music-global-menu-tests PRIVATE music-ui Lingmo::SDK)
find_program(DBUS_RUN_SESSION dbus-run-session)
if(DBUS_RUN_SESSION)
    add_test(NAME music-global-menu COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:lingmo-music-global-menu-tests>)
endif()
