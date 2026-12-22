project(lingmo-registry)

set(TARGET lingmo-registryd)
set(REGISTRY_EXECUTABLE "/system/bin/${TARGET}")

add_library(lingmo-registry-store STATIC
    etcfilestore.cpp
    etcfilestore.h
)
target_link_libraries(lingmo-registry-store PUBLIC Lingmo::SDKBase)
target_include_directories(lingmo-registry-store PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(lingmo-registry-store PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)

add_executable(${TARGET}
    main.cpp
    registryservice.cpp
    registryservice.h
)
target_link_libraries(${TARGET} PRIVATE lingmo-registry-store lingmo-core-common)
target_include_directories(${TARGET} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(${TARGET} PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)

add_executable(lingmo-registry registrycli.cpp)
target_link_libraries(lingmo-registry PRIVATE Lingmo::SDKBase)
set_target_properties(lingmo-registry PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)

add_executable(lingmo-registry-ui
    ui/globalmenu.cpp
    ui/globalmenu.h
    ui/main.cpp
    ui/registrycontent.cpp
    ui/registrycontent.h
    ui/registrywindow.cpp
    ui/registrywindow.h
)
target_include_directories(lingmo-registry-ui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/ui)
target_link_libraries(lingmo-registry-ui PRIVATE Lingmo::SDK)
set_target_properties(lingmo-registry-ui PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)

configure_file(org.lingmo.Registry.service.in org.lingmo.Registry.service @ONLY)
configure_file(lingmo-registry.service.in lingmo-registry.service @ONLY)

install(TARGETS ${TARGET} lingmo-registry lingmo-registry-ui DESTINATION /system/bin)
install(FILES lingmo-registry.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES org.lingmo.Registry.conf
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/dbus-1/system.d)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.lingmo.Registry.service
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/dbus-1/system-services)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lingmo-registry.service DESTINATION lib/systemd/system)
install(FILES org.lingmo.registry.policy DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/polkit-1/actions)
install(FILES org.lingmo.Registry.xml DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/dbus-1/interfaces)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
