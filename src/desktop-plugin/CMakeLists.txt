# Zirah's desktop plugin for Wayfire: zoom, inverted colours, hot corners,
# apps that stop answering, what a window opened just this once may not
# hand out, whole-size apps at the next whole size, windows that keep the
# sizes their apps allow, and apps told while their window is dragged bigger
# or smaller (C++, no Qt).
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

# Zirah's own protocol: what a window that draws its own title bar may ask
# (the Arrange card; arrange.cpp, the apps' side in src/ui)
enable_language(C)   # wayland-scanner writes C
add_custom_command(OUTPUT ${FXDESKTOP_GEN}/zirah-window-v1-protocol.h
    COMMAND ${FXDESKTOP_SCANNER} server-header ${CMAKE_CURRENT_SOURCE_DIR}/zirah-window-v1.xml ${FXDESKTOP_GEN}/zirah-window-v1-protocol.h
    DEPENDS zirah-window-v1.xml
    COMMENT "wayland-scanner zirah-window-v1 (server)")
add_custom_command(OUTPUT ${FXDESKTOP_GEN}/zirah-window-v1-protocol.c
    COMMAND ${FXDESKTOP_SCANNER} private-code ${CMAKE_CURRENT_SOURCE_DIR}/zirah-window-v1.xml ${FXDESKTOP_GEN}/zirah-window-v1-protocol.c
    DEPENDS zirah-window-v1.xml
    COMMENT "wayland-scanner zirah-window-v1 (code)")

add_library(zirah-desktop MODULE desktop.cpp frozen.cpp frozen.hpp copyout.cpp copyout.hpp wholescale.cpp wholescale.hpp
    arrange.cpp arrange.hpp arrangegate.hpp sizes.hpp resizing.cpp resizing.hpp ../decoration/arrange.hpp
    ../decoration/once.hpp ../once/onceclient.hpp ${FXDESKTOP_GEN}/xdg-shell-protocol.h
    ${FXDESKTOP_GEN}/zirah-window-v1-protocol.h ${FXDESKTOP_GEN}/zirah-window-v1-protocol.c)
set_target_properties(zirah-desktop PROPERTIES AUTOMOC OFF PREFIX "lib")
target_compile_definitions(zirah-desktop PRIVATE WLR_USE_UNSTABLE WAYFIRE_PLUGIN)
target_include_directories(zirah-desktop PRIVATE ${FXDESKTOP_GEN})
target_link_libraries(zirah-desktop PRIVATE PkgConfig::WAYFIRE)

install(TARGETS zirah-desktop LIBRARY DESTINATION ${WAYFIRE_PLUGIN_DIR})
install(FILES zirah-desktop.xml DESTINATION ${WAYFIRE_METADATA_DIR})

# Whether an app's request for the Arrange card holds: its own window, the
# person at it, not too often (arrangegate.hpp; make tests APP=arrangegate)
find_package(Qt6 REQUIRED COMPONENTS Core Test)
add_executable(zirah-arrangegate-tests EXCLUDE_FROM_ALL tests/tst_arrangegate.cpp arrangegate.hpp)
set_target_properties(zirah-arrangegate-tests PROPERTIES AUTOMOC ON)
target_include_directories(zirah-arrangegate-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-arrangegate-tests PRIVATE Qt6::Core Qt6::Test)

# Windows keep the sizes their apps allow, and Arrange makes room beside a
# window's neighbours (sizes.hpp; make tests APP=sizes)
add_executable(zirah-sizes-tests EXCLUDE_FROM_ALL tests/tst_sizes.cpp sizes.hpp)
set_target_properties(zirah-sizes-tests PROPERTIES AUTOMOC ON)
target_include_directories(zirah-sizes-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-sizes-tests PRIVATE Qt6::Core Qt6::Test)
