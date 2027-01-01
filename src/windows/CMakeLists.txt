# Windows apps (CONTRACT.md): Windows programs open, install and run like any
# Zirah app. People never see the runtime underneath (zirah-windows-runtime,
# /usr/lib/zirah/windows; mkosi/wine builds it).
#
#   /usr/bin/zirah-windows                 install, keep, open, run, remove, list, set…
#   /usr/libexec/zirah-windows-wall        an app's walls (namespaces, its C: drive overlay,
#                                           Landlock, seccomp); started by zirah-windows only
#   /usr/libexec/zirah-windows-link        (the same program) links the app opens, from inside
qt_add_executable(zirah-windows
    main.cpp
    regfile.h
    peglue.cpp peglue.h
    parts.h unpack.h
    ${CMAKE_SOURCE_DIR}/common/peinfo.cpp ${CMAKE_SOURCE_DIR}/common/peinfo.h
    ${CMAKE_SOURCE_DIR}/common/packagekind.h ${CMAKE_SOURCE_DIR}/common/windowsdrive.h
)
target_include_directories(zirah-windows PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
target_link_libraries(zirah-windows PRIVATE Qt6::Core Qt6::Gui Qt6::DBus OpenSSL::Crypto)
# Parts of Windows from Microsoft (parts.h) come in Microsoft's cabinets: libarchive
# takes the library out (unpack.h). Without it they can't be had
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(WINDOWS_ARCHIVE QUIET IMPORTED_TARGET libarchive)
endif()
if(WINDOWS_ARCHIVE_FOUND)
    target_link_libraries(zirah-windows PRIVATE PkgConfig::WINDOWS_ARCHIVE)
    target_compile_definitions(zirah-windows PRIVATE ZIRAH_HAVE_ARCHIVE)
endif()
install(TARGETS zirah-windows RUNTIME DESTINATION bin)

# Its only part that goes online: Microsoft's file a part of Windows comes in, on its
# standard output (sealed: zirah-seal "windows-parts", AppArmor zirah.windows-fetch;
# the firewall lets it reach Microsoft Update's server only)
add_executable(zirah-windows-fetch fetch.cpp parts.h ${CMAKE_SOURCE_DIR}/common/seal.h)
target_include_directories(zirah-windows-fetch PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
find_package(Qt6 REQUIRED COMPONENTS Network)
target_link_libraries(zirah-windows-fetch PRIVATE Qt6::Core Qt6::Network)
target_compile_options(zirah-windows-fetch PRIVATE -Wall -Wextra)
install(TARGETS zirah-windows-fetch RUNTIME DESTINATION libexec)

# Plain C++, no Qt: it runs before the app does
add_executable(zirah-windows-wall wall.cpp crash.h)
set_target_properties(zirah-windows-wall PROPERTIES AUTOMOC OFF)
install(TARGETS zirah-windows-wall RUNTIME DESTINATION libexec)
install(CODE "execute_process(COMMAND ${CMAKE_COMMAND} -E create_symlink zirah-windows-wall \$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/libexec/zirah-windows-link)")

# Tests of the text rules (not installed): make tests APP=windows
find_package(Qt6 REQUIRED COMPONENTS Test)
qt_add_executable(zirah-windows-tests EXCLUDE_FROM_ALL tests/tst_windows.cpp regfile.h winrules.h crash.h parts.h unpack.h)
target_include_directories(zirah-windows-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-windows-tests PRIVATE Qt6::Core Qt6::Test)
if(WINDOWS_ARCHIVE_FOUND)
    target_link_libraries(zirah-windows-tests PRIVATE PkgConfig::WINDOWS_ARCHIVE)
    target_compile_definitions(zirah-windows-tests PRIVATE ZIRAH_HAVE_ARCHIVE)
endif()
