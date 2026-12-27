# SPDX-FileCopyrightText: 2026 LingmoOS Contributors
# SPDX-License-Identifier: GPL-3.0-or-later

set(LINGMO_GRAPHICS_SOURCES
    color.cpp
    length.cpp
    value.cpp
    style_node.cpp
    selector.cpp
    parser.cpp
    resolver.cpp
    theme.cpp)

add_library(lingmo-graphics SHARED ${LINGMO_GRAPHICS_SOURCES})
add_library(Lingmo::Graphics ALIAS lingmo-graphics)

target_include_directories(lingmo-graphics
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

target_compile_features(lingmo-graphics PUBLIC cxx_std_20)
set_target_properties(lingmo-graphics PROPERTIES
    EXPORT_NAME Graphics
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR})

install(TARGETS lingmo-graphics
    EXPORT LingmoGraphicsTargets
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})

if (LINGMO_GRAPHICS_BUILD_REFERENCE)
    find_package(Freetype REQUIRED)
    find_package(PNG REQUIRED)

    add_library(lingmo-graphics-reference SHARED
        canvas.cpp
        image.cpp
        text_engine.cpp
        icon.cpp
        style_context.cpp
        widget.cpp
        controls.cpp)
    add_library(Lingmo::GraphicsReference ALIAS lingmo-graphics-reference)

    target_include_directories(lingmo-graphics-reference
        PUBLIC
            $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
            $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

    target_link_libraries(lingmo-graphics-reference
        PUBLIC lingmo-graphics
        PRIVATE Freetype::Freetype PNG::PNG)

    set_target_properties(lingmo-graphics-reference PROPERTIES
        EXPORT_NAME GraphicsReference
        VERSION ${PROJECT_VERSION}
        SOVERSION ${PROJECT_VERSION_MAJOR})

    install(TARGETS lingmo-graphics-reference
        EXPORT LingmoGraphicsTargets
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif ()
