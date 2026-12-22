cmake_minimum_required(VERSION 3.22)
project(core)

set(CMAKE_INCLUDE_CURRENT_DIR ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(PkgConfig REQUIRED)
find_package(LingmoSDK REQUIRED)

include(GNUInstallDirs)
option(BUILD_TESTING "Build Lingmo Core tests" OFF)
if(BUILD_TESTING)
    enable_testing()
endif()
include_directories("${CMAKE_CURRENT_SOURCE_DIR}")

add_subdirectory(common)
add_subdirectory(policy)
add_subdirectory(appruntime)
add_subdirectory(locales)
add_subdirectory(privacy)
add_subdirectory(session)
add_subdirectory(screenrecorder)
add_subdirectory(polkit-agent)
add_subdirectory(lingmo-services)
add_subdirectory(registry)

lingmo_add_translations(lingmo-core SOURCES lingmo-services session polkit-agent registry/ui policy/ui
                          DESKTOP_FILES session/lingmo-wayland.desktop registry/lingmo-registry.desktop
                                        policy/lingmo-policy-ui.desktop)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lingmo-wayland.desktop DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/wayland-sessions/)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lingmo-registry.desktop DESTINATION /system/utils)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lingmo-policy-ui.desktop DESTINATION /vendor/share/applications)
