# SPDX-FileCopyrightText: 2026 LingmoOS Contributors
# SPDX-License-Identifier: GPL-3.0-or-later

add_executable(lingmo-disk-manager-capture capture.cpp)
target_include_directories(lingmo-disk-manager-capture PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(lingmo-disk-manager-capture PRIVATE disk-ui Lingmo::SDK Lingmo::Files)

add_test(NAME disk-manager-preview
         COMMAND lingmo-disk-manager-capture ${CMAKE_CURRENT_BINARY_DIR}/preview)
