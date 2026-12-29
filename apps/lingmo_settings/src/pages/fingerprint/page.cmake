find_package(LingmoClients REQUIRED COMPONENTS fprint)
target_link_libraries(settings-ui PUBLIC Lingmo::FprintClient)

if(BUILD_TESTING)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(Systemd REQUIRED IMPORTED_TARGET libsystemd)
    cmake_language(DEFER CALL target_link_libraries settings-ui-tests PRIVATE PkgConfig::Systemd)
endif()
