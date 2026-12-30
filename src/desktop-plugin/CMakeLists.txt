# Zirah's desktop plugin for Wayfire: zoom, inverted colours, hot corners,
# apps that stop answering, what a window opened just this once may not
# hand out, and whole-size apps at the next whole size (C++, no Qt).
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYFIRE REQUIRED IMPORTED_TARGET wayfire)
pkg_get_variable(WAYFIRE_PLUGIN_DIR wayfire plugindir)
pkg_get_variable(WAYFIRE_METADATA_DIR wayfire metadatadir)

# frozen.cpp asks apps with xdg-shell's ping: wlroots' header for that needs the
# protocol's own, made here from wayland-protocols
pkg_get_variable(FXDESKTOP_PROTOCOLS wayland-protocols pkgdatadir)
pkg_get_variable(FXDESKTOP_SCANNER wayland-scanner wayland_scanner)
if(NOT FXDESKTOP_SCANNER)
    find_program(FXDESKTOP_SCANNER wayland-scanner REQUIRED)
endif()
set(FXDESKTOP_GEN ${CMAKE_CURRENT_BINARY_DIR}/protocol)
file(MAKE_DIRECTORY ${FXDESKTOP_GEN})
add_custom_command(OUTPUT ${FXDESKTOP_GEN}/xdg-shell-protocol.h
    COMMAND ${FXDESKTOP_SCANNER} server-header ${FXDESKTOP_PROTOCOLS}/stable/xdg-shell/xdg-shell.xml ${FXDESKTOP_GEN}/xdg-shell-protocol.h
    DEPENDS ${FXDESKTOP_PROTOCOLS}/stable/xdg-shell/xdg-shell.xml
    COMMENT "wayland-scanner xdg-shell")

add_library(zirah-desktop MODULE desktop.cpp frozen.cpp frozen.hpp copyout.cpp copyout.hpp wholescale.cpp wholescale.hpp
    ../decoration/once.hpp ../once/onceclient.hpp ${FXDESKTOP_GEN}/xdg-shell-protocol.h)
set_target_properties(zirah-desktop PROPERTIES AUTOMOC OFF PREFIX "lib")
target_compile_definitions(zirah-desktop PRIVATE WLR_USE_UNSTABLE WAYFIRE_PLUGIN)
target_include_directories(zirah-desktop PRIVATE ${FXDESKTOP_GEN})
target_link_libraries(zirah-desktop PRIVATE PkgConfig::WAYFIRE)

install(TARGETS zirah-desktop LIBRARY DESTINATION ${WAYFIRE_PLUGIN_DIR})
install(FILES zirah-desktop.xml DESTINATION ${WAYFIRE_METADATA_DIR})
