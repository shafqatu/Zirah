# Zirah Remote (0.9.12): Zirah's own remote desktop, for the Zirah Remote app on
# a Mac, a Windows PC or another Linux (remote-app/). Not RDP, not VNC; how the
# pieces talk is src/remote/CONTRACT.md.
#
#   zirah-remote-line            /usr/libexec/zirah; the door on UDP, and over TCP (QUIC, X25519MLKEM768,
#                                pairing, the picture as datagrams): Rust, src/remote/line,
#                                built offline from Debian 13's own crates. The shell starts
#                                it behind zirah-seal (spec "remote-line") while it's on
#   zirah-remote-desktop         /usr/libexec; one person's look at the screen: through the
#                                compositor's gate, as H.264 (VA-API on the graphics chip,
#                                else x264) and exact PNG tiles; keys and the pointer back.
#                                The shell starts it once someone is let in
#   zirah-remote-desktop-check   /usr/libexec/zirah; the password check (PAM, its own small
#                                process, as the lock screen's), started by the shell
#   zirah-relay                  /usr/bin; the relay a company runs itself, for Zirahs nobody
#                                can reach directly (src/remote/relay/README.md): built with
#                                the line, its unit installed off (zirah-relay.service)
#   zirah-remote-sound           /usr/libexec/zirah; the sound for one person working here
#                                (see and use): a PipeWire sink every program plays to while
#                                they're in, and their microphone once asked; plain samples to
#                                and from their screen program, which makes and reads the Opus
#   zirah-remote-files           /usr/libexec/zirah; the files one person working here drops on
#                                the app's window: made in Downloads › From <their computer>,
#                                the one folder the shell opened for it (Landlock, nothing read)
#   zirah-remote-printer         /usr/libexec/zirah; root, from its socket: the printer "On
#                                <their computer>" while they're connected (print/printer.cpp)
#   zirah-remote                 /usr/lib/cups/backend, 0700; that printer's backend (root, then lp): each
#                                job's PDF to their shell (print/backend.cpp)
#   zirah-remote-logsend         /usr/libexec/zirah; Zirah Remote's log to a company's log server over
#                                TLS, for the security service (logsend/main.cpp), from its socket
#
#   zirah-remote-desktop --check-sandbox   its walls, tried
#   zirah-remote-desktop --encoders        which H.264 makers this computer has
#   zirah-remote-line --check              the whole line, both ends in one process
find_package(Qt6 6.8 REQUIRED COMPONENTS Core)
find_package(PkgConfig REQUIRED)
pkg_check_modules(RD_AV REQUIRED IMPORTED_TARGET libavcodec libavutil libswscale)
pkg_check_modules(RD_WL REQUIRED IMPORTED_TARGET wayland-client xkbcommon libpng)
pkg_check_modules(RD_OPUS REQUIRED IMPORTED_TARGET opus)
pkg_check_modules(RD_PW REQUIRED IMPORTED_TARGET libpipewire-0.3)

enable_language(C)   # wayland-scanner writes C
pkg_get_variable(RD_WAYLAND_SCANNER wayland-scanner wayland_scanner)
if(NOT RD_WAYLAND_SCANNER)
    find_program(RD_WAYLAND_SCANNER wayland-scanner REQUIRED)
endif()
set(RD_WL_GEN ${CMAKE_CURRENT_BINARY_DIR}/protocol)
file(MAKE_DIRECTORY ${RD_WL_GEN})
set(RD_WL_SOURCES)
# wlroots' protocols (protocols/, MIT); the compositor's gate (src/capture/gate.cpp)
# offers them to this program only when the protected shell started it
foreach(proto wlr-screencopy-unstable-v1 wlr-virtual-pointer-unstable-v1 virtual-keyboard-unstable-v1 wlr-data-control-unstable-v1)
    add_custom_command(OUTPUT ${RD_WL_GEN}/${proto}-client-protocol.h ${RD_WL_GEN}/${proto}-protocol.c
        COMMAND ${RD_WAYLAND_SCANNER} client-header ${CMAKE_CURRENT_SOURCE_DIR}/protocols/${proto}.xml ${RD_WL_GEN}/${proto}-client-protocol.h
        COMMAND ${RD_WAYLAND_SCANNER} private-code ${CMAKE_CURRENT_SOURCE_DIR}/protocols/${proto}.xml ${RD_WL_GEN}/${proto}-protocol.c
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/protocols/${proto}.xml
        COMMENT "wayland-scanner ${proto}")
    list(APPEND RD_WL_SOURCES ${RD_WL_GEN}/${proto}-client-protocol.h ${RD_WL_GEN}/${proto}-protocol.c)
endforeach()
# Where each screen is in the desktop, in its points (xdg-output, from
# wayland-protocols as Debian has it): the pointer's place on any of them
pkg_get_variable(RD_WL_PROTOCOLS wayland-protocols pkgdatadir)
if(NOT RD_WL_PROTOCOLS)
    set(RD_WL_PROTOCOLS /usr/share/wayland-protocols)
endif()
set(RD_XDG_OUTPUT_XML ${RD_WL_PROTOCOLS}/unstable/xdg-output/xdg-output-unstable-v1.xml)
add_custom_command(OUTPUT ${RD_WL_GEN}/xdg-output-unstable-v1-client-protocol.h ${RD_WL_GEN}/xdg-output-unstable-v1-protocol.c
    COMMAND ${RD_WAYLAND_SCANNER} client-header ${RD_XDG_OUTPUT_XML} ${RD_WL_GEN}/xdg-output-unstable-v1-client-protocol.h
    COMMAND ${RD_WAYLAND_SCANNER} private-code ${RD_XDG_OUTPUT_XML} ${RD_WL_GEN}/xdg-output-unstable-v1-protocol.c
    DEPENDS ${RD_XDG_OUTPUT_XML}
    COMMENT "wayland-scanner xdg-output-unstable-v1")
list(APPEND RD_WL_SOURCES ${RD_WL_GEN}/xdg-output-unstable-v1-client-protocol.h ${RD_WL_GEN}/xdg-output-unstable-v1-protocol.c)
# The pointer's picture and place (the capture plugin's, src/capture/pointer.hpp):
# the other computer shows it as its own pointer
set(RD_POINTER_XML ${CMAKE_SOURCE_DIR}/capture/zirah-pointer-v1.xml)
add_custom_command(OUTPUT ${RD_WL_GEN}/zirah-pointer-v1-client-protocol.h ${RD_WL_GEN}/zirah-pointer-v1-protocol.c
    COMMAND ${RD_WAYLAND_SCANNER} client-header ${RD_POINTER_XML} ${RD_WL_GEN}/zirah-pointer-v1-client-protocol.h
    COMMAND ${RD_WAYLAND_SCANNER} private-code ${RD_POINTER_XML} ${RD_WL_GEN}/zirah-pointer-v1-protocol.c
    DEPENDS ${RD_POINTER_XML}
    COMMENT "wayland-scanner zirah-pointer-v1")
list(APPEND RD_WL_SOURCES ${RD_WL_GEN}/zirah-pointer-v1-client-protocol.h ${RD_WL_GEN}/zirah-pointer-v1-protocol.c)

add_executable(zirah-remote-desktop
    main.cpp
    stream.cpp stream.h tiles.h view.h
    media.cpp media.h
    screen.cpp screen.h place.h
    keys.cpp keys.h
    encoder.cpp encoder.h
    tilepng.cpp tilepng.h
    clippng.cpp clippng.h
    control.cpp control.h
    sound.cpp sound.h
    walls.cpp walls.h
    ${RD_WL_SOURCES})
set_target_properties(zirah-remote-desktop PROPERTIES AUTOMOC OFF)
target_include_directories(zirah-remote-desktop PRIVATE ${RD_WL_GEN} ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(zirah-remote-desktop PRIVATE -Wall -Wextra)
target_link_libraries(zirah-remote-desktop PRIVATE Qt6::Core PkgConfig::RD_AV PkgConfig::RD_WL PkgConfig::RD_OPUS)
install(TARGETS zirah-remote-desktop RUNTIME DESTINATION libexec)

# The sound helper (soundhelper.cpp): PipeWire for one person working here from
# another computer, plain samples to and from that person's screen program;
# its own AppArmor profile (zirah.remote-sound) and the screen's walls; only
# for the protected shell (../capture/trust.cpp)
add_executable(zirah-remote-sound soundhelper.cpp control.cpp control.h walls.cpp walls.h
    ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/capture/trust.hpp)
set_target_properties(zirah-remote-sound PROPERTIES AUTOMOC OFF)
target_include_directories(zirah-remote-sound PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/capture)
target_compile_options(zirah-remote-sound PRIVATE -Wall -Wextra)
target_link_libraries(zirah-remote-sound PRIVATE Qt6::Core PkgConfig::RD_PW)
install(TARGETS zirah-remote-sound RUNTIME DESTINATION libexec/zirah)

# The file keeper (fileshelper.cpp): what one person working here from another
# computer drops on the app's window, into the folder the shell made for it;
# its own AppArmor profile (zirah.remote-files) and the screen's walls
add_executable(zirah-remote-files fileshelper.cpp media.cpp media.h control.cpp control.h walls.cpp walls.h)
set_target_properties(zirah-remote-files PROPERTIES AUTOMOC OFF)
target_include_directories(zirah-remote-files PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(zirah-remote-files PRIVATE -Wall -Wextra)
target_link_libraries(zirah-remote-files PRIVATE Qt6::Core)
install(TARGETS zirah-remote-files RUNTIME DESTINATION libexec/zirah)

# Zirah Remote's log to a company's log server (logsend/main.cpp; CONTRACT.md
# "Rules"): syslog over TLS from the security service's lines, walled in on its
# own (its units, its AppArmor profile zirah.remote-logsend); started by its
# socket only while "Send the log to" is set
find_package(Qt6 REQUIRED COMPONENTS Network)
add_executable(zirah-remote-logsend logsend/main.cpp)
set_target_properties(zirah-remote-logsend PROPERTIES AUTOMOC OFF)
target_compile_options(zirah-remote-logsend PRIVATE -Wall -Wextra)
target_link_libraries(zirah-remote-logsend PRIVATE Qt6::Core Qt6::Network)
install(TARGETS zirah-remote-logsend RUNTIME DESTINATION libexec/zirah)
install(FILES logsend/zirah-remote-logsend.socket logsend/zirah-remote-logsend.service DESTINATION lib/systemd/system)

# The printer for the app's computer (print/, CONTRACT.md "Printing and files
# back"): zirah-remote-printer (root, one a connection from the protected shell,
# zirah-remote-printer.socket) makes a CUPS printer named after that computer for
# the person working from it, and takes it away when they go; cupsd's backend
# zirah-remote (root, then lp, its own AppArmor profile zirah.remote-print,
# Landlock and seccomp) hands each job's PDF to that person's shell
pkg_check_modules(RD_CUPS REQUIRED IMPORTED_TARGET cups)
add_executable(zirah-remote-printer print/printer.cpp ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/capture/trust.hpp)
set_target_properties(zirah-remote-printer PROPERTIES AUTOMOC OFF)
target_include_directories(zirah-remote-printer PRIVATE ${CMAKE_SOURCE_DIR}/capture)
target_compile_options(zirah-remote-printer PRIVATE -Wall -Wextra)
target_link_libraries(zirah-remote-printer PRIVATE PkgConfig::RD_CUPS)
install(TARGETS zirah-remote-printer RUNTIME DESTINATION libexec/zirah)
add_executable(zirah-remote-backend print/backend.cpp)
set_target_properties(zirah-remote-backend PROPERTIES AUTOMOC OFF OUTPUT_NAME zirah-remote)
target_compile_options(zirah-remote-backend PRIVATE -Wall -Wextra)
# (0700, root's alone: cupsd runs a backend that others can't read or run as
# root, backend(7), so it connects to the helper as root, which lp can't, then
# becomes lp itself; mkosi.postinst.chroot sees that the image keeps the mode)
install(TARGETS zirah-remote-backend RUNTIME DESTINATION lib/cups/backend
        PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
install(FILES print/zirah-remote.ppd DESTINATION share/zirah/remote)
install(FILES print/zirah-remote-printer.socket print/zirah-remote-printer@.service print/zirah-remote-printer-tidy.service
        DESTINATION lib/systemd/system)
install(FILES print/zirah-remote-print.tmpfiles DESTINATION lib/tmpfiles.d RENAME zirah-remote-print.conf)

# The password check: PAM in a process of its own, never in the shell's or the line's
find_path(RD_PAM_INCLUDE_DIR security/pam_appl.h REQUIRED)
find_library(RD_PAM_LIBRARY pam REQUIRED)
add_executable(zirah-remote-desktop-check check/zirah-remote-desktop-check.c)
set_target_properties(zirah-remote-desktop-check PROPERTIES AUTOMOC OFF)
target_include_directories(zirah-remote-desktop-check PRIVATE ${RD_PAM_INCLUDE_DIR})
target_compile_options(zirah-remote-desktop-check PRIVATE -Wall -Wextra)
target_link_libraries(zirah-remote-desktop-check PRIVATE ${RD_PAM_LIBRARY})
install(TARGETS zirah-remote-desktop-check RUNTIME DESTINATION libexec/zirah)
# Its PAM service is mkosi/mkosi.extra/etc/pam.d/zirah-remote-desktop

# The line (Rust): a copy of its source in the build folder (cargo writes its
# Cargo.lock beside Cargo.toml), Debian's crates only, never the network
find_program(RD_CARGO cargo REQUIRED)
set(RD_LINE_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../remote/line)
set(RD_LINE_COPY ${CMAKE_CURRENT_BINARY_DIR}/line)
set(RD_LINE_BIN ${CMAKE_CURRENT_BINARY_DIR}/cargo/release/zirah-remote-line)
set(RD_RELAY_BIN ${CMAKE_CURRENT_BINARY_DIR}/cargo/release/zirah-relay)
file(GLOB_RECURSE RD_LINE_FILES CONFIGURE_DEPENDS ${RD_LINE_SRC}/src/*.rs)
set(RD_CARGO_RUN ${CMAKE_COMMAND} -E env CARGO_TARGET_DIR=${CMAKE_CURRENT_BINARY_DIR}/cargo CARGO_HOME=${CMAKE_CURRENT_BINARY_DIR}/cargo-home
    CARGO_BUILD_JOBS=2 ${RD_CARGO})
add_custom_command(OUTPUT ${RD_LINE_BIN} ${RD_RELAY_BIN}
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${RD_LINE_COPY}/src
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${RD_LINE_SRC}/src ${RD_LINE_COPY}/src
    COMMAND ${CMAKE_COMMAND} -E copy ${RD_LINE_SRC}/Cargo.toml ${RD_LINE_SRC}/build.rs ${RD_LINE_SRC}/debian-cargo.toml ${RD_LINE_COPY}/
    COMMAND ${RD_CARGO_RUN} --config ${RD_LINE_COPY}/debian-cargo.toml build --offline --release --manifest-path ${RD_LINE_COPY}/Cargo.toml
    DEPENDS ${RD_LINE_FILES} ${RD_LINE_SRC}/Cargo.toml ${RD_LINE_SRC}/build.rs ${RD_LINE_SRC}/debian-cargo.toml
    COMMENT "cargo: zirah-remote-line and zirah-relay (Debian's crates, offline)"
    VERBATIM)
add_custom_target(zirah-remote-line ALL DEPENDS ${RD_LINE_BIN} ${RD_RELAY_BIN})
install(PROGRAMS ${RD_LINE_BIN} DESTINATION libexec/zirah)
# The relay: never on by itself (its unit waits for /etc/zirah-relay/allowed.json too)
install(PROGRAMS ${RD_RELAY_BIN} DESTINATION bin)
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/../remote/relay/zirah-relay.service DESTINATION lib/systemd/system)
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/../remote/relay/README.md DESTINATION share/doc/zirah-relay)

# Tests (make tests APP=remotedesktop): the keyboard, the tiles, the media framing,
# PNG (the tiles', and the clipboard's made again), H.264, the printer's look at
# its queue and at the backend's mounts; and the line's own (cargo test, which runs both ends of it)
find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(zirah-remotedesktop-tests EXCLUDE_FROM_ALL tests/tst_remotedesktop.cpp keys.cpp keys.h place.h screen.h tiles.h view.h encoder.cpp encoder.h
    media.cpp media.h tilepng.cpp tilepng.h clippng.cpp clippng.h sound.cpp sound.h print/queuecheck.h
    ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/capture/trust.hpp)
set_target_properties(zirah-remotedesktop-tests PROPERTIES AUTOMOC ON)
target_include_directories(zirah-remotedesktop-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/capture)
target_link_libraries(zirah-remotedesktop-tests PRIVATE Qt6::Core Qt6::Test PkgConfig::RD_AV PkgConfig::RD_WL PkgConfig::RD_OPUS)
# make tests runs each zirah-NAME-tests program it finds in the build folder,
# so the line's tests are a script of that name: building the target compiles
# them (cargo test --no-run), and the script runs them (cargo test, already
# built). It's written when CMake runs; nothing installs it.
set(RD_LINE_TESTS ${CMAKE_CURRENT_BINARY_DIR}/zirah-remote-line-tests)
file(WRITE ${RD_LINE_TESTS} "#!/bin/sh\n# Zirah Remote's line: its own tests (src/remotedesktop/CMakeLists.txt)\n"
    "exec env CARGO_TARGET_DIR='${CMAKE_CURRENT_BINARY_DIR}/cargo' CARGO_HOME='${CMAKE_CURRENT_BINARY_DIR}/cargo-home' CARGO_BUILD_JOBS=2 "
    "ZIRAH_SHELL_DIR='${CMAKE_CURRENT_SOURCE_DIR}/../shell' "
    "'${RD_CARGO}' --config '${RD_LINE_COPY}/debian-cargo.toml' test --offline --release --manifest-path '${RD_LINE_COPY}/Cargo.toml'\n")
file(CHMOD ${RD_LINE_TESTS} PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
add_custom_target(zirah-remote-line-tests
    COMMAND ${RD_CARGO_RUN} --config ${RD_LINE_COPY}/debian-cargo.toml test --no-run --offline --release --manifest-path ${RD_LINE_COPY}/Cargo.toml
    DEPENDS zirah-remote-line
    VERBATIM)
