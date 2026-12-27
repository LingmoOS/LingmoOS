# SPDX-FileCopyrightText: 2026 LingmoOS Contributors
# SPDX-License-Identifier: GPL-3.0-or-later

add_executable(lingmo-font-viewer-capture capture.cpp)
target_include_directories(lingmo-font-viewer-capture PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(lingmo-font-viewer-capture PRIVATE font-ui Lingmo::SDK)

add_test(NAME font-viewer-preview
         COMMAND lingmo-font-viewer-capture ${CMAKE_CURRENT_BINARY_DIR}/preview)

add_executable(font-library-test library_test.cpp)
target_link_libraries(font-library-test PRIVATE font-core)
add_test(NAME font-library COMMAND font-library-test)

find_program(DBUS_RUN_SESSION dbus-run-session)
if (DBUS_RUN_SESSION)
    add_executable(font-viewer-global-menu-test global_menu_test.cpp)
    target_link_libraries(font-viewer-global-menu-test PRIVATE font-ui)
    add_test(NAME font-viewer-global-menu
             COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:font-viewer-global-menu-test>)
    set_tests_properties(font-viewer-global-menu PROPERTIES
                         PASS_REGULAR_EXPRESSION "Font viewer global menu integration passed")
endif()
