# SPDX-FileCopyrightText: 2026 LingmoOS Contributors
# SPDX-License-Identifier: GPL-3.0-or-later

add_executable(lingmo-graphics-demo main.cpp)
target_link_libraries(lingmo-graphics-demo PRIVATE Lingmo::GraphicsReference)
target_compile_definitions(lingmo-graphics-demo
    PRIVATE LINGMO_GRAPHICS_DEMO_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

install(TARGETS lingmo-graphics-demo RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES theme.css DESTINATION ${CMAKE_INSTALL_DATADIR}/lingmo-graphics)
