# zirah-lock: Zirah's own lock screen (in swaylock's place), drawn like the
# login screen, unlocking with "password or finger" (PAM service zirah-lock,
# through zirah-lock-auth). It holds the compositor's session lock
# (ext-session-lock-v1) through a small QtWaylandClient shell integration,
# which needs QtWaylandClient's private headers (qt6-wayland-private-dev, a
# build package only).
find_package(Qt6 REQUIRED COMPONENTS WaylandClient)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LOCK_WAYLAND REQUIRED IMPORTED_TARGET wayland-client)
pkg_check_modules(LOCK_SYSTEMD REQUIRED IMPORTED_TARGET libsystemd)
pkg_get_variable(LOCK_PROTOCOLS wayland-protocols pkgdatadir)
if(NOT LOCK_PROTOCOLS)
    set(LOCK_PROTOCOLS /usr/share/wayland-protocols)
endif()

# Lend it safely's faces (src/lend/CONTRACT.md): the Lend singleton
include(${CMAKE_SOURCE_DIR}/lend/sources.cmake)
qt_add_executable(zirah-lock
    main.cpp
    # The text caret rests 10 s after the last key or click (src/common/caretrest.h)
    ${CMAKE_SOURCE_DIR}/common/caretrest.cpp ${CMAKE_SOURCE_DIR}/common/caretrest.h
    lockscreen.cpp lockscreen.h
    sessionlock.cpp sessionlock.h
    # Zirah Remote's covered screen: the shell's door to try the password someone signed in with
    remoteunlock.cpp remoteunlock.h
    # An alarm or timer ringing while locked: Snooze and Stop (Zirah Clocks, src/clocks)
    lockalarm.cpp lockalarm.h
    ${CMAKE_SOURCE_DIR}/clocks/client/clocksclient.cpp ${CMAKE_SOURCE_DIR}/clocks/client/clocksclient.h ${CMAKE_SOURCE_DIR}/clocks/common/clockswire.h
    # Starting protected (installed setgid zirah-lock: src/capture/capture.h)
    ${CMAKE_SOURCE_DIR}/capture/program.cpp ${CMAKE_SOURCE_DIR}/capture/capture.h
    ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/capture/trust.hpp
    ${CMAKE_SOURCE_DIR}/capture/keptgroup.cpp
    ${ZIRAH_LEND_CLIENT}
)
# libdbus calls the program's own getresgid() (keptgroup.cpp): exported for it
target_link_options(zirah-lock PRIVATE -Wl,--export-dynamic-symbol=getresgid)
target_include_directories(zirah-lock PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/clocks/client ${CMAKE_SOURCE_DIR}/clocks/common ${ZIRAH_LEND_INCLUDES})
qt6_generate_wayland_protocol_client_sources(zirah-lock
    FILES ${LOCK_PROTOCOLS}/staging/ext-session-lock/ext-session-lock-v1.xml)
qt_add_qml_module(zirah-lock
    URI Zirah.Lock
    VERSION 1.0
    QML_FILES
        Main.qml
)
# QtWaylandClient's private headers: with Qt (the build package), or where a
# developer unpacked them (-DZIRAH_QT_PRIVATE_INCLUDE=…/include/<arch>/qt6)
set(ZIRAH_QT_PRIVATE_INCLUDE "" CACHE PATH "Folder holding QtWaylandClient/<version>/QtWaylandClient/private, if not Qt's own")
if(ZIRAH_QT_PRIVATE_INCLUDE)
    set(_lock_qt_include ${ZIRAH_QT_PRIVATE_INCLUDE})
else()
    get_target_property(_lock_qt_include Qt6::Core INTERFACE_INCLUDE_DIRECTORIES)
    list(GET _lock_qt_include 0 _lock_qt_include)
    get_filename_component(_lock_qt_include ${_lock_qt_include} DIRECTORY)
endif()
target_include_directories(zirah-lock PRIVATE
    ${_lock_qt_include}/QtWaylandClient
    ${_lock_qt_include}/QtWaylandClient/${Qt6_VERSION}
    ${_lock_qt_include}/QtWaylandClient/${Qt6_VERSION}/QtWaylandClient
    ${_lock_qt_include}/QtWaylandGlobal
    ${_lock_qt_include}/QtWaylandGlobal/${Qt6_VERSION}
    ${_lock_qt_include}/QtWaylandGlobal/${Qt6_VERSION}/QtWaylandGlobal)
target_link_libraries(zirah-lock PRIVATE
    Qt6::Core Qt6::Gui Qt6::GuiPrivate Qt6::Qml Qt6::Quick Qt6::DBus Qt6::WaylandClient Qt6::Network
    PkgConfig::LOCK_WAYLAND PkgConfig::LOCK_SYSTEMD
    zirahuiplugin
)
install(TARGETS zirah-lock RUNTIME DESTINATION bin)

# The PAM conversation, in its own small process (as the person)
enable_language(C)
find_path(LOCK_PAM_INCLUDE_DIR security/pam_appl.h)
find_library(LOCK_PAM_LIBRARY pam)
if(DEFINED FINGER_PAM_INCLUDE_DIR AND NOT LOCK_PAM_INCLUDE_DIR)
    set(LOCK_PAM_INCLUDE_DIR ${FINGER_PAM_INCLUDE_DIR})
endif()
if(DEFINED FINGER_PAM_LIBRARY AND NOT LOCK_PAM_LIBRARY)
    set(LOCK_PAM_LIBRARY ${FINGER_PAM_LIBRARY})
endif()
add_executable(zirah-lock-auth auth/zirah-lock-auth.c)
set_target_properties(zirah-lock-auth PROPERTIES AUTOMOC OFF)
target_include_directories(zirah-lock-auth PRIVATE ${LOCK_PAM_INCLUDE_DIR})
target_compile_options(zirah-lock-auth PRIVATE -Wall -Wextra)
target_link_libraries(zirah-lock-auth PRIVATE ${LOCK_PAM_LIBRARY})
install(TARGETS zirah-lock-auth RUNTIME DESTINATION libexec/zirah)
