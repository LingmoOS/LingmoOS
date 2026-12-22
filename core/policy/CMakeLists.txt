project(lingmo-policy)

set(TARGET lingmo-policyd)
set(POLICY_DAEMON "/vendor/lib/lingmo-policy/${TARGET}")

add_library(lingmo-policy-store STATIC
    policystore.cpp
    policystore.h
)
target_link_libraries(lingmo-policy-store PUBLIC Lingmo::SDKBase)
target_include_directories(lingmo-policy-store PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(lingmo-policy-store PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)

add_executable(${TARGET}
    main.cpp
    policyservice.cpp
    policyservice.h
)
target_link_libraries(${TARGET} PRIVATE lingmo-policy-store lingmo-core-common)
target_include_directories(${TARGET} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(${TARGET} PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)

add_library(lingmo-policy-lib SHARED
    lib/feature_gate.cpp
    lib/lingmo-policy/feature_gate.h
)
target_include_directories(lingmo-policy-lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
set_target_properties(lingmo-policy-lib PROPERTIES
    OUTPUT_NAME lingmo-policy
    VERSION 1.0.0
    SOVERSION 1
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
)

add_executable(lingmo-policy policycli.cpp)
target_link_libraries(lingmo-policy PRIVATE Lingmo::SDKBase)
set_target_properties(lingmo-policy PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)

add_executable(lingmo-policy-ui
    ui/globalmenu.cpp
    ui/globalmenu.h
    ui/main.cpp
    ui/policywindow.cpp
    ui/policywindow.h
)
target_include_directories(lingmo-policy-ui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/ui)
target_link_libraries(lingmo-policy-ui PRIVATE Lingmo::SDK)
set_target_properties(lingmo-policy-ui PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)

configure_file(org.lingmo.Policy.service.in org.lingmo.Policy.service @ONLY)
configure_file(lingmo-policyd.service.in lingmo-policyd.service @ONLY)
configure_file(lingmo-policy.pc.in lingmo-policy.pc @ONLY)

install(TARGETS ${TARGET} DESTINATION /vendor/lib/lingmo-policy)
install(TARGETS lingmo-policy lingmo-policy-ui DESTINATION /vendor/bin)
install(TARGETS lingmo-policy-lib LIBRARY DESTINATION /vendor/lib)
install(FILES lib/lingmo-policy/feature_gate.h DESTINATION /vendor/include/lingmo-policy)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lingmo-policy.pc DESTINATION /vendor/lib/pkgconfig)
install(FILES org.lingmo.Policy.conf
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/dbus-1/system.d)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.lingmo.Policy.service
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/dbus-1/system-services)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lingmo-policyd.service DESTINATION lib/systemd/system)
install(FILES org.lingmo.policy.policy DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/polkit-1/actions)
install(FILES org.lingmo.Policy.xml DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/dbus-1/interfaces)
install(FILES lingmo-policy.tmpfiles
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/tmpfiles.d
        RENAME lingmo-policy.conf)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
