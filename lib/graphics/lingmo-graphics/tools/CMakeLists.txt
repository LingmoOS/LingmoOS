# SPDX-FileCopyrightText: 2026 LingmoOS Contributors
# SPDX-License-Identifier: GPL-3.0-or-later

add_executable(lingmo-graphics-validate validate.cpp)
target_link_libraries(lingmo-graphics-validate PRIVATE Lingmo::Graphics)
install(TARGETS lingmo-graphics-validate RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
