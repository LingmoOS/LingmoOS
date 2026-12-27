# SPDX-FileCopyrightText: 2026 LingmoOS Contributors
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.16)

project(lingmo-reminders VERSION 1.3.2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
include(CTest)

find_package(LingmoSDK REQUIRED)

add_library(reminders-core STATIC
    src/notice.cpp
    src/reminderstore.cpp
)
target_include_directories(reminders-core PUBLIC src)
target_link_libraries(reminders-core PUBLIC Lingmo::SDKBase)

add_library(reminders-ui STATIC
    src/duetext.cpp
    src/globalmenu.cpp
    src/glyphs.cpp
    src/noticeservice.cpp
    src/reminderswindow.cpp
)
target_include_directories(reminders-ui PUBLIC src)
target_link_libraries(reminders-ui PUBLIC reminders-core Lingmo::SDK)

add_executable(${PROJECT_NAME} src/main.cpp)
target_compile_definitions(${PROJECT_NAME} PRIVATE REMINDERS_VERSION="${PROJECT_VERSION}")
target_link_libraries(${PROJECT_NAME} PRIVATE reminders-ui)
lingmo_add_translations(${PROJECT_NAME} SOURCES src
    DESKTOP_FILES lingmo-reminders.desktop lingmo-reminders-background.desktop)

install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
# The one the translations were merged into, not the template beside it.
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lingmo-reminders.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
# The windowless copy, started with the session: it is what makes a reminder
# arrive when the app has never been opened.
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lingmo-reminders-background.desktop
        DESTINATION ${CMAKE_INSTALL_FULL_SYSCONFDIR}/xdg/autostart)

if(BUILD_TESTING)
    find_package(GTest REQUIRED)
    add_executable(reminders-core-test tests/reminder_store_test.cpp)
    target_link_libraries(reminders-core-test PRIVATE reminders-core GTest::gtest_main)
    add_test(NAME reminders-core COMMAND reminders-core-test)

    add_executable(lingmo-reminders-capture tests/capture.cpp)
    target_link_libraries(lingmo-reminders-capture PRIVATE reminders-ui Lingmo::SDKBase)
    # The catalogs this build wrote, so the preview can show a translated page
    # without the package being installed. gettext wants them as
    # <dir>/<language>/LC_MESSAGES/<domain>.mo, while the build writes them flat.
    set(REMINDERS_TEST_LOCALE_DIR ${CMAKE_CURRENT_BINARY_DIR}/test-locale)
    file(GLOB REMINDERS_PO_FILES ${CMAKE_CURRENT_SOURCE_DIR}/po/*.po)
    add_dependencies(lingmo-reminders-capture lingmo-reminders-translations)
    foreach(po_file ${REMINDERS_PO_FILES})
        get_filename_component(language ${po_file} NAME_WE)
        add_custom_command(TARGET lingmo-reminders-capture POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory
                    ${REMINDERS_TEST_LOCALE_DIR}/${language}/LC_MESSAGES
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    ${CMAKE_CURRENT_BINARY_DIR}/locale/${language}/lingmo-reminders.mo
                    ${REMINDERS_TEST_LOCALE_DIR}/${language}/LC_MESSAGES/lingmo-reminders.mo
            VERBATIM)
    endforeach()
    target_compile_definitions(lingmo-reminders-capture PRIVATE
                               REMINDERS_LOCALE_DIR="${REMINDERS_TEST_LOCALE_DIR}")
    add_test(NAME reminders-ui-preview COMMAND lingmo-reminders-capture ${CMAKE_CURRENT_BINARY_DIR}/preview)

    # The exported menu and the title bar's fallback, over a private registrar.
    find_program(DBUS_RUN_SESSION dbus-run-session REQUIRED)
    add_executable(reminders-global-menu-test tests/global_menu_test.cpp)
    target_link_libraries(reminders-global-menu-test PRIVATE reminders-ui Lingmo::SDKBase)
    add_test(NAME reminders-global-menu
             COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:reminders-global-menu-test>)
    set_tests_properties(reminders-global-menu PROPERTIES
                         PASS_REGULAR_EXPRESSION "Reminders global menu integration passed")
endif()
