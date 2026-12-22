# SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
# SPDX-License-Identifier: GPL-3.0-or-later

project(lingmo_policy_tests LANGUAGES CXX)
find_package(GTest REQUIRED)

add_executable(lingmo-policy-store-tests
    policystore_test.cpp
)
target_include_directories(lingmo-policy-store-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_definitions(lingmo-policy-store-tests PRIVATE
    LINGMO_SERVICES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../lingmo-services")
target_link_libraries(lingmo-policy-store-tests PRIVATE lingmo-policy-store GTest::gtest_main)
set_target_properties(lingmo-policy-store-tests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
add_test(NAME lingmo-policy-store-tests COMMAND lingmo-policy-store-tests)

add_executable(lingmo-policy-feature-gate-tests
    featuregate_test.cpp
)
target_include_directories(lingmo-policy-feature-gate-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../lib)
target_link_libraries(lingmo-policy-feature-gate-tests PRIVATE lingmo-policy-lib GTest::gtest_main)
set_target_properties(lingmo-policy-feature-gate-tests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
add_test(NAME lingmo-policy-feature-gate-tests COMMAND lingmo-policy-feature-gate-tests)

find_package(PkgConfig REQUIRED)
pkg_check_modules(PolicyTestSystemd REQUIRED IMPORTED_TARGET libsystemd)
find_program(DBUS_RUN_SESSION dbus-run-session REQUIRED)
add_executable(lingmo-policy-service-tests
    policyservice_test.cpp
    ../policystore.cpp
    ../policystore.h
    ../policyservice.cpp
    ../policyservice.h
    ../../common/detached_call.cpp
)
target_include_directories(lingmo-policy-service-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${CMAKE_CURRENT_SOURCE_DIR}/../..)
target_link_libraries(lingmo-policy-service-tests PRIVATE
    Lingmo::SDKBase PkgConfig::PolicyTestSystemd GTest::gtest_main)
set_target_properties(lingmo-policy-service-tests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
add_test(NAME lingmo-policy-service-tests
         COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:lingmo-policy-service-tests>)

add_executable(lingmo-policy-ui-tests
    policyui_test.cpp
    ../ui/globalmenu.cpp
    ../ui/globalmenu.h
    ../ui/policywindow.cpp
    ../ui/policywindow.h
)
target_include_directories(lingmo-policy-ui-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../ui)
target_link_libraries(lingmo-policy-ui-tests PRIVATE Lingmo::SDK GTest::gtest_main)
set_target_properties(lingmo-policy-ui-tests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
add_test(NAME lingmo-policy-ui-tests COMMAND lingmo-policy-ui-tests)
