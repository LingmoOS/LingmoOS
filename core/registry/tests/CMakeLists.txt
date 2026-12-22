project(lingmo_registry_store_tests LANGUAGES CXX)
find_package(GTest REQUIRED)

add_executable(lingmo-registry-store-tests
    etcfilestore_test.cpp
    registrycontent_test.cpp
    ../ui/registrycontent.cpp
)
target_include_directories(lingmo-registry-store-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_include_directories(lingmo-registry-store-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../ui)
target_link_libraries(lingmo-registry-store-tests PRIVATE lingmo-registry-store GTest::gtest_main)
set_target_properties(lingmo-registry-store-tests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)

enable_testing()
add_test(NAME lingmo-registry-store-tests COMMAND lingmo-registry-store-tests)

add_executable(lingmo-registry-ui-tests
    registryui_test.cpp
    ../ui/globalmenu.cpp
    ../ui/registrycontent.cpp
    ../ui/registrywindow.cpp
)
target_include_directories(lingmo-registry-ui-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../ui)
target_link_libraries(lingmo-registry-ui-tests PRIVATE Lingmo::SDK GTest::gtest_main)
set_target_properties(lingmo-registry-ui-tests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
add_test(NAME lingmo-registry-ui-tests COMMAND lingmo-registry-ui-tests)

find_package(PkgConfig REQUIRED)
pkg_check_modules(RegistryTestSystemd REQUIRED IMPORTED_TARGET libsystemd)
find_program(DBUS_RUN_SESSION dbus-run-session REQUIRED)
add_executable(lingmo-registry-service-tests
    registryservice_test.cpp
    ../etcfilestore.cpp
    ../etcfilestore.h
    ../registryservice.cpp
    ../registryservice.h
    ../../common/detached_call.cpp
)
target_include_directories(lingmo-registry-service-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${CMAKE_CURRENT_SOURCE_DIR}/../..)
target_link_libraries(lingmo-registry-service-tests PRIVATE Lingmo::SDKBase PkgConfig::RegistryTestSystemd GTest::gtest_main)
set_target_properties(lingmo-registry-service-tests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
add_test(NAME lingmo-registry-service-tests
         COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:lingmo-registry-service-tests>)

add_executable(lingmo-registry-global-menu-tests
    globalmenu_test.cpp
    ../ui/globalmenu.cpp
    ../ui/globalmenu.h
)
target_include_directories(lingmo-registry-global-menu-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../ui)
target_link_libraries(lingmo-registry-global-menu-tests PRIVATE Lingmo::SDK)
set_target_properties(lingmo-registry-global-menu-tests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
add_test(NAME lingmo-registry-global-menu-tests
         COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:lingmo-registry-global-menu-tests>)
set_tests_properties(lingmo-registry-global-menu-tests PROPERTIES
                     PASS_REGULAR_EXPRESSION "Registry global menu integration passed")
