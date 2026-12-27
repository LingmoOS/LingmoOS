# SPDX-FileCopyrightText: 2026 LingmoOS Contributors
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.16)

project(lingmo-disk-manager VERSION 1.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(GNUInstallDirs)
include(CTest)

find_package(LingmoSDK REQUIRED)
find_package(LingmoFiles REQUIRED)

add_library(disk-core STATIC
    src/diskmodel.cpp
)
target_include_directories(disk-core PUBLIC src)
target_link_libraries(disk-core PUBLIC Lingmo::SDKBase Lingmo::Files)

add_library(disk-ui STATIC
    src/diskmanagerwindow.cpp
    src/globalmenu.cpp
)
target_include_directories(disk-ui PUBLIC src)
target_link_libraries(disk-ui PUBLIC disk-core Lingmo::SDK Lingmo::Files)

add_executable(${PROJECT_NAME} src/main.cpp)
target_compile_definitions(${PROJECT_NAME} PRIVATE DISK_MANAGER_VERSION="${PROJECT_VERSION}")
target_link_libraries(${PROJECT_NAME} PRIVATE disk-ui)

install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

lingmo_add_translations(lingmo-disk-manager SOURCES src DESKTOP_FILES lingmo-disk-manager.desktop)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lingmo-disk-manager.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
