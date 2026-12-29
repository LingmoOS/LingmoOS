find_package(GTest REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(Systemd REQUIRED IMPORTED_TARGET libsystemd)

add_executable(fprint-client-tests fprint_test.cpp)
set_target_properties(fprint-client-tests PROPERTIES AUTOMOC OFF AUTORCC OFF)
target_link_libraries(fprint-client-tests PRIVATE Lingmo::FprintClient PkgConfig::Systemd GTest::gtest_main)
# Each case owns net.reactivated.Fprint on a private session bus.
add_test(NAME fprint-client-tests COMMAND dbus-run-session -- $<TARGET_FILE:fprint-client-tests>)
