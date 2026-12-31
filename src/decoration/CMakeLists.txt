# Zirah window frames: a Wayfire plugin (C++, no Qt).
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYFIRE REQUIRED IMPORTED_TARGET wayfire)
pkg_get_variable(WAYFIRE_PLUGIN_DIR wayfire plugindir)
pkg_get_variable(WAYFIRE_METADATA_DIR wayfire metadatadir)

# deco-subsurface.cpp asks where a window begins on its surface: wlroots' header for
# that needs the protocol's own (as in src/desktop-plugin)
pkg_get_variable(FXDECO_PROTOCOLS wayland-protocols pkgdatadir)
pkg_get_variable(FXDECO_SCANNER wayland-scanner wayland_scanner)
if(NOT FXDECO_SCANNER)
    find_program(FXDECO_SCANNER wayland-scanner REQUIRED)
endif()
set(FXDECO_GEN ${CMAKE_CURRENT_BINARY_DIR}/protocol)
file(MAKE_DIRECTORY ${FXDECO_GEN})
add_custom_command(OUTPUT ${FXDECO_GEN}/xdg-shell-protocol.h
    COMMAND ${FXDECO_SCANNER} server-header ${FXDECO_PROTOCOLS}/stable/xdg-shell/xdg-shell.xml ${FXDECO_GEN}/xdg-shell-protocol.h
    DEPENDS ${FXDECO_PROTOCOLS}/stable/xdg-shell/xdg-shell.xml
    COMMENT "wayland-scanner xdg-shell")

add_library(zirah-decoration MODULE
    decoration.cpp
    deco-subsurface.cpp deco-subsurface.hpp
    deco-layout.cpp deco-layout.hpp
    deco-button.cpp deco-button.hpp
    deco-theme.cpp deco-theme.hpp
    deco-once.cpp deco-once.hpp once.hpp arrange.hpp ../once/onceclient.hpp ${FXDECO_GEN}/xdg-shell-protocol.h
)
set_target_properties(zirah-decoration PROPERTIES AUTOMOC OFF PREFIX "lib")
target_compile_definitions(zirah-decoration PRIVATE WLR_USE_UNSTABLE WAYFIRE_PLUGIN)
target_include_directories(zirah-decoration PRIVATE ${FXDECO_GEN})
target_link_libraries(zirah-decoration PRIVATE PkgConfig::WAYFIRE)

install(TARGETS zirah-decoration LIBRARY DESTINATION ${WAYFIRE_PLUGIN_DIR})
install(FILES zirah-decoration.xml DESTINATION ${WAYFIRE_METADATA_DIR})
