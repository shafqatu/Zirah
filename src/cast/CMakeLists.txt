# Cast: the screen, a window, a video or photos on a TV (canvas board Cast).
# Google Cast written here (CASTV2 over TLS with the genuine-device check),
# Miracast through iwd's Wi-Fi Direct and over the network; ffmpeg, Avahi and
# iwd from the image do the rest. See docs/design.md "Cast".
#
#   zirah-cast                    /usr/bin; the service (D-Bus org.zirah.Cast), started on demand
#   zirah-cast-mirror             /usr/libexec, setgid zirah-capture: the screen or a window as
#                                  live fragmented MP4 (the shell starts it, hands its output to zirah-cast)
#   zirah-cast.service            user unit (Type=dbus), quits when there's nothing to do
#   org.zirah.Cast.service        D-Bus activation file for the session bus
#   roots/                         Google's Cast root certificates (from openscreen, BSD-3-Clause)
#
#   zirah-cast --list | --play FILE --to TV | --photos F... --to TV | --plan FILE   (tests)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Network DBus Concurrent)
find_package(OpenSSL 3 REQUIRED)

qt_add_library(zirah-cast-core STATIC
    pb.h
    deviceauth.cpp deviceauth.h
    channel.cpp channel.h
    discovery.cpp discovery.h
    pipereader.cpp pipereader.h
    livestream.cpp livestream.h
    httpserver.cpp httpserver.h
    media.cpp media.h
    door.cpp door.h
    googlecast.cpp googlecast.h
    miracast/p2p.cpp miracast/p2p.h
    miracast/wfd.cpp miracast/wfd.h
    miracast/miracast.cpp miracast/miracast.h
)
qt_add_resources(zirah-cast-core cast_roots
    PREFIX /cast
    FILES roots/cast-root-ca.pem roots/eureka-root-ca.pem
)
target_include_directories(zirah-cast-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-cast-core PUBLIC Qt6::Core Qt6::Gui Qt6::Network Qt6::DBus Qt6::Concurrent OpenSSL::Crypto)
target_compile_options(zirah-cast-core PRIVATE -Wall -Wextra)

qt_add_executable(zirah-cast
    main.cpp
    service.cpp service.h
    ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/capture/trust.hpp
    ${CMAKE_SOURCE_DIR}/common/protectedcaller.cpp ${CMAKE_SOURCE_DIR}/common/protectedcaller.h ${CMAKE_SOURCE_DIR}/common/buscaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.h
)
target_include_directories(zirah-cast PRIVATE ${CMAKE_SOURCE_DIR}/capture)
target_compile_definitions(zirah-cast PRIVATE ZIRAH_HAVE_TRUST)
target_link_libraries(zirah-cast PRIVATE zirah-cast-core)
target_compile_options(zirah-cast PRIVATE -Wall -Wextra)
install(TARGETS zirah-cast RUNTIME DESTINATION bin)
install(FILES zirah-cast.service DESTINATION lib/systemd/user)
install(FILES org.zirah.Cast.service DESTINATION share/dbus-1/services)
install(FILES roots/LICENSE.openscreen DESTINATION share/doc/zirah-cast)

# The screen or a window as a live picture: one of Zirah's capture programs,
# installed setgid zirah-capture (mkosi.postinst.chroot) and listed in the
# capture plugin's gate (src/capture/gate.cpp); only the shell starts it
if(TARGET zirah-capture-client)
    qt_add_executable(zirah-cast-mirror mirror/main.cpp)
    target_link_libraries(zirah-cast-mirror PRIVATE Qt6::Gui zirah-capture-client)
    target_compile_options(zirah-cast-mirror PRIVATE -Wall -Wextra)
    # Help from a friend: the same picture as VP8 (src/friend/mirror), with libvpx
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(CAST_VPX IMPORTED_TARGET vpx)
    if(CAST_VPX_FOUND)
        target_sources(zirah-cast-mirror PRIVATE ../friend/mirror/vp8out.cpp ../friend/mirror/vp8out.h)
        target_include_directories(zirah-cast-mirror PRIVATE ../friend/mirror)
        target_compile_definitions(zirah-cast-mirror PRIVATE ZIRAH_FRIEND_VP8)
        target_link_libraries(zirah-cast-mirror PRIVATE PkgConfig::CAST_VPX)
    elseif(ZIRAH_WHOLE)
        message(FATAL_ERROR "src/cast: the picture for a friend can't be built, it needs libvpx-dev")
    endif()
    install(TARGETS zirah-cast-mirror RUNTIME DESTINATION libexec)
endif()

# Tests (not installed): tests/casttests.cpp and the pretend TV tests/fakecast.py
# (with the service itself, for Control Panel › Casting's switch; without the
# shell's check, so nothing in the tests can cast the screen)
qt_add_executable(zirah-cast-tests tests/casttests.cpp service.cpp service.h
                  ${CMAKE_SOURCE_DIR}/common/buscaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.h)
target_include_directories(zirah-cast-tests PRIVATE ${CMAKE_SOURCE_DIR}/capture)
target_link_libraries(zirah-cast-tests PRIVATE zirah-cast-core)
