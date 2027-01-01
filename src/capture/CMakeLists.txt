# Zirah capture: both sides of Zirah's own screen-capture protocol
# (zirah-capture-v1.xml). Wayfire gives wlr-screencopy to every client and
# can't hide windows, so capture goes through this plugin instead: only
# Zirah's capture programs see it, protected windows come out black, and the
# capture tools' own overlays are left out.
#
#   libzirah-capture.so    Wayfire plugin "zirah-capture" (plugin dir + metadata XML).
#                           It also keeps the other sensitive globals to the programs
#                           that need them (gate.cpp), serves Wayfire's IPC socket to
#                           Zirah's own programs only, in place of Wayfire's ipc
#                           plugin (ipc-server.cpp), and stops IPC changing the
#                           plugin list (guard.cpp, which follows Wayfire's ipc-rules:
#                           MIT, LICENSE.wayfire)
#   zirah-capture-client   static library for zirah-screenshot, the recorder and the portal:
#                             target_link_libraries(x PRIVATE zirah-capture-client)
#                             #include "capture.h"
#   zirah-capture-test     saves a capture as PNG (not installed)
#   zirah-capture-probe    lists the globals an ordinary program sees (not installed)
#   zirah-capture-window   a window or layer surface in known colours to capture (not installed)
enable_language(C)   # wayland-scanner writes C
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client>=1.23)
pkg_get_variable(WAYLAND_SCANNER wayland-scanner wayland_scanner)
if(NOT WAYLAND_SCANNER)
    find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
endif()

# Development builds let the build tree's test client in. Images are built
# without it: the allowlist is compiled in so nothing at run time can widen it.
option(ZIRAH_CAPTURE_DEV "Allow this build tree's zirah-capture-test (development only, never in images)" OFF)

set(CAPTURE_XML ${CMAKE_CURRENT_SOURCE_DIR}/zirah-capture-v1.xml)
set(CAPTURE_GEN ${CMAKE_CURRENT_BINARY_DIR}/protocol)
file(MAKE_DIRECTORY ${CAPTURE_GEN})
foreach(kind client-header server-header private-code)
    if(kind STREQUAL "client-header")
        set(out ${CAPTURE_GEN}/zirah-capture-v1-client-protocol.h)
    elseif(kind STREQUAL "server-header")
        set(out ${CAPTURE_GEN}/zirah-capture-v1-server-protocol.h)
    else()
        set(out ${CAPTURE_GEN}/zirah-capture-v1-protocol.c)
    endif()
    add_custom_command(OUTPUT ${out}
        COMMAND ${WAYLAND_SCANNER} ${kind} ${CAPTURE_XML} ${out}
        DEPENDS ${CAPTURE_XML}
        COMMENT "wayland-scanner ${kind} zirah-capture-v1")
endforeach()

# The pointer's picture, for Zirah Remote's screen program (pointer.hpp; its
# client side is built in src/remotedesktop from the same file)
set(POINTER_XML ${CMAKE_CURRENT_SOURCE_DIR}/zirah-pointer-v1.xml)
foreach(kind server-header private-code)
    if(kind STREQUAL "server-header")
        set(out ${CAPTURE_GEN}/zirah-pointer-v1-server-protocol.h)
    else()
        set(out ${CAPTURE_GEN}/zirah-pointer-v1-protocol.c)
    endif()
    add_custom_command(OUTPUT ${out}
        COMMAND ${WAYLAND_SCANNER} ${kind} ${POINTER_XML} ${out}
        DEPENDS ${POINTER_XML}
        COMMENT "wayland-scanner ${kind} zirah-pointer-v1")
endforeach()

# --- Client library ----------------------------------------------------------
add_library(zirah-capture-client STATIC
    capture.cpp capture.h
    program.cpp
    trust.cpp trust.hpp
    ${CAPTURE_GEN}/zirah-capture-v1-client-protocol.h
    ${CAPTURE_GEN}/zirah-capture-v1-protocol.c
)
set_target_properties(zirah-capture-client PROPERTIES AUTOMOC OFF)
target_include_directories(zirah-capture-client PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} PRIVATE ${CAPTURE_GEN})
# startProgram/connectProtected (program.cpp) ask logind about the compositor's session
pkg_check_modules(CAPTURE_SYSTEMD REQUIRED IMPORTED_TARGET libsystemd)
target_link_libraries(zirah-capture-client PUBLIC Qt6::Gui PRIVATE PkgConfig::WAYLAND_CLIENT PkgConfig::CAPTURE_SYSTEMD)
target_compile_options(zirah-capture-client PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra>)

# --- Test programs (not installed) -------------------------------------------
qt_add_executable(zirah-capture-test test/capture-test.cpp)
set_target_properties(zirah-capture-test PROPERTIES AUTOMOC OFF)
target_link_libraries(zirah-capture-test PRIVATE zirah-capture-client Qt6::Gui LayerShellQt::Interface)

add_executable(zirah-capture-probe test/probe.cpp)
target_link_libraries(zirah-capture-probe PRIVATE PkgConfig::WAYLAND_CLIENT)

qt_add_executable(zirah-capture-window test/window.cpp)
set_target_properties(zirah-capture-window PROPERTIES AUTOMOC OFF)
target_link_libraries(zirah-capture-window PRIVATE Qt6::Gui LayerShellQt::Interface)

# --- Wayfire plugin ----------------------------------------------------------
pkg_check_modules(WAYFIRE REQUIRED IMPORTED_TARGET wayfire)
pkg_check_modules(GLESV2 REQUIRED IMPORTED_TARGET glesv2)
pkg_check_modules(CAPTURE_INPUT REQUIRED IMPORTED_TARGET xkbcommon libinput)
pkg_get_variable(WAYFIRE_PLUGIN_DIR wayfire plugindir)
pkg_get_variable(WAYFIRE_METADATA_DIR wayfire metadatadir)
# Wayfire's IPC method repository is written with nlohmann::json; the version
# must be the one Wayfire was built with (3.11.3 in Debian trixie).
find_package(nlohmann_json 3.11 QUIET)
if(NOT nlohmann_json_FOUND)
    message(FATAL_ERROR "zirah-capture needs nlohmann-json3-dev (Wayfire's IPC headers use it)")
endif()

add_library(zirah-capture MODULE
    plugin.cpp
    gate.cpp gate.hpp
    trust.cpp trust.hpp
    guard.cpp guard.hpp
    ipc-server.cpp ipc-server.hpp
    render.cpp render.hpp
    # The covered screen (Zirah Remote): the desktop on twins of the screens, this computer's own keys to the cover
    cover.cpp cover.hpp
    # The pointer's picture, for Zirah Remote
    pointer.cpp pointer.hpp
    ${CAPTURE_GEN}/zirah-pointer-v1-server-protocol.h
    ${CAPTURE_GEN}/zirah-pointer-v1-protocol.c
    # A friend who helps (src/friend): their mouse and keys, kept from what's covered here
    ../friend/plugin/hand.cpp ../friend/plugin/hand.hpp ../friend/plugin/rules.hpp
    ${CAPTURE_GEN}/zirah-capture-v1-server-protocol.h
    ${CAPTURE_GEN}/zirah-capture-v1-protocol.c
)
set_target_properties(zirah-capture PROPERTIES AUTOMOC OFF PREFIX "lib")
target_compile_definitions(zirah-capture PRIVATE WLR_USE_UNSTABLE WAYFIRE_PLUGIN)
target_include_directories(zirah-capture PRIVATE ${CAPTURE_GEN} ../friend/plugin)
target_link_libraries(zirah-capture PRIVATE PkgConfig::WAYFIRE PkgConfig::GLESV2 PkgConfig::CAPTURE_INPUT nlohmann_json::nlohmann_json)
target_compile_options(zirah-capture PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra>)
if(ZIRAH_CAPTURE_DEV)
    message(WARNING "zirah-capture: development build, the test client may capture the screen")
    target_compile_definitions(zirah-capture PRIVATE
        ZIRAH_CAPTURE_DEV_CLIENT="$<TARGET_FILE:zirah-capture-test>")
endif()

install(TARGETS zirah-capture LIBRARY DESTINATION ${WAYFIRE_PLUGIN_DIR})
install(FILES zirah-capture.xml DESTINATION ${WAYFIRE_METADATA_DIR})
