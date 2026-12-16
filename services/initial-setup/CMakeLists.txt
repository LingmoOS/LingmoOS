cmake_minimum_required(VERSION 3.22)

project(lingmo-initial-setup VERSION 1.5.4 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
include(CTest)

find_package(LingmoSDK REQUIRED)
find_package(LingmoClients REQUIRED COMPONENTS appearance timedate)

set(INITIAL_SETUP_DATA_DIR ${CMAKE_INSTALL_FULL_DATADIR}/lingmo-initial-setup CACHE PATH
    "Initial setup installed data directory")
add_executable(lingmo-initial-setup
    src/main.cpp
    src/oobewindow.cpp
)
target_include_directories(lingmo-initial-setup PRIVATE src)
target_compile_definitions(lingmo-initial-setup PRIVATE
    OOBE_DATA_DIR="${INITIAL_SETUP_DATA_DIR}")
target_link_libraries(lingmo-initial-setup PRIVATE Lingmo::SDK Lingmo::AppearanceClient Lingmo::TimeDateClient)

install(TARGETS lingmo-initial-setup RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(PROGRAMS data/lingmo-initial-setup-finalize
        DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/lingmo-initial-setup
        RENAME finalize)
install(FILES data/lingmo-initial-setup.service data/lingmo-initial-setup.path
        DESTINATION /usr/lib/systemd/system)
install(FILES data/lingmo-initial-setup-tmpfiles.conf
        DESTINATION /usr/lib/tmpfiles.d)
install(DIRECTORY data/images/
        DESTINATION ${INITIAL_SETUP_DATA_DIR}/images)

lingmo_add_translations(lingmo-initial-setup SOURCES src
        DESKTOP_FILES data/lingmo-initial-setup.desktop data/lingmo-initial-setup-app.desktop)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lingmo-initial-setup.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/wayland-sessions)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lingmo-initial-setup-app.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lingmo-initial-setup-app.desktop
        DESTINATION ${CMAKE_INSTALL_SYSCONFDIR}/xdg/autostart)

if(BUILD_TESTING)
    add_test(NAME initial-setup-state-test
        COMMAND ${CMAKE_COMMAND} -E env
            PYTHONPATH=${CMAKE_CURRENT_SOURCE_DIR}/tests
            python3 ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_state.py)
    add_test(NAME initial-setup-session-test
        COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_session.py)
    add_test(NAME initial-setup-finalize-test
        COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_finalize.py)
endif()
