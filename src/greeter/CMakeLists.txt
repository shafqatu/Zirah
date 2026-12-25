# Lend it safely (src/lend/CONTRACT.md): after a restart while it's lent, two ways in
include(${CMAKE_SOURCE_DIR}/lend/sources.cmake)
qt_add_executable(zirah-greeter
    main.cpp
    # The text caret rests 10 s after the last key or click (src/common/caretrest.h)
    ${CMAKE_SOURCE_DIR}/common/caretrest.cpp ${CMAKE_SOURCE_DIR}/common/caretrest.h
    greeter.cpp greeter.h
    # Alarms of people who aren't logged in ring here, the time only (Zirah Clocks' wake helper)
    greeteralarm.cpp greeteralarm.h
    # The screen goes darker, then off, then the computer sleeps when nobody is at it (rest.h)
    rest.cpp rest.h
    ${ZIRAH_LEND_CLIENT}
)
qt_add_qml_module(zirah-greeter
    URI Zirah.Greeter
    VERSION 1.0
    QML_FILES
        Main.qml
)
target_include_directories(zirah-greeter PRIVATE ${CMAKE_SOURCE_DIR}/common ${ZIRAH_LEND_INCLUDES})
target_link_libraries(zirah-greeter PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Svg Qt6::Network
    zirahuiplugin
)
install(TARGETS zirah-greeter RUNTIME DESTINATION bin)

# zirah-wait-screen: the start-up screen's picture and blocks bar while the
# login screen (inside cage) or the desktop (inside Wayfire) is still loading.
# Plain C++ with Cairo and Pango, no Qt, so it is up in a moment even on a slow
# disk (docs/design.md, "Start-up on slow disks").
enable_language(C)   # wayland-scanner writes C
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAIT_SCREEN REQUIRED IMPORTED_TARGET wayland-client cairo pangocairo)
pkg_get_variable(WAYLAND_SCANNER wayland-scanner wayland_scanner)
if(NOT WAYLAND_SCANNER)
    find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
endif()
pkg_get_variable(WAYLAND_PROTOCOLS wayland-protocols pkgdatadir)
set(WAIT_GEN ${CMAKE_CURRENT_BINARY_DIR}/wait-protocols)
file(MAKE_DIRECTORY ${WAIT_GEN})
set(WAIT_SOURCES)
foreach(xml ${WAYLAND_PROTOCOLS}/stable/xdg-shell/xdg-shell.xml
            ${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-layer-shell-unstable-v1.xml)
    get_filename_component(name ${xml} NAME_WE)
    add_custom_command(OUTPUT ${WAIT_GEN}/${name}-client-protocol.h
        COMMAND ${WAYLAND_SCANNER} client-header ${xml} ${WAIT_GEN}/${name}-client-protocol.h
        DEPENDS ${xml} COMMENT "wayland-scanner client-header ${name}")
    add_custom_command(OUTPUT ${WAIT_GEN}/${name}-protocol.c
        COMMAND ${WAYLAND_SCANNER} private-code ${xml} ${WAIT_GEN}/${name}-protocol.c
        DEPENDS ${xml} COMMENT "wayland-scanner private-code ${name}")
    list(APPEND WAIT_SOURCES ${WAIT_GEN}/${name}-client-protocol.h ${WAIT_GEN}/${name}-protocol.c)
endforeach()
add_executable(zirah-wait-screen waitscreen.cpp stopped.cpp waitwords.h ${WAIT_SOURCES})
set_target_properties(zirah-wait-screen PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
target_include_directories(zirah-wait-screen PRIVATE ${WAIT_GEN})
target_link_libraries(zirah-wait-screen PRIVATE PkgConfig::WAIT_SCREEN)
install(TARGETS zirah-wait-screen RUNTIME DESTINATION bin)
