# Ferrix's security service (ferrix-securityd): answers OpenSnitch's engine,
# keeps the firewall's switches, asks about apps accepting connections,
# counts traffic for Network Monitor, and runs VPNs (with post-quantum keys:
# Rosenpass), Tailscale (an add-on), the hotspot and metered networks
# (Control Panel › Network). Licensed GPL-3.0-or-later: it is built
# from OpenSnitch's protocol (proto/ui.proto, GPL-3.0-or-later).
find_package(Qt6 REQUIRED COMPONENTS Network)
find_package(Protobuf REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GRPCPP REQUIRED IMPORTED_TARGET grpc++)
find_program(GRPC_CPP_PLUGIN grpc_cpp_plugin REQUIRED)

set(GEN ${CMAKE_CURRENT_BINARY_DIR}/gen)
file(MAKE_DIRECTORY ${GEN})
add_custom_command(
    OUTPUT ${GEN}/ui.pb.cc ${GEN}/ui.pb.h ${GEN}/ui.grpc.pb.cc ${GEN}/ui.grpc.pb.h
    COMMAND protobuf::protoc --proto_path=${CMAKE_CURRENT_SOURCE_DIR}/proto --cpp_out=${GEN} --grpc_out=${GEN}
            --plugin=protoc-gen-grpc=${GRPC_CPP_PLUGIN} ${CMAKE_CURRENT_SOURCE_DIR}/proto/ui.proto
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/proto/ui.proto
    COMMENT "OpenSnitch's protocol (proto/ui.proto)")
add_library(ferrix-opensnitch-proto STATIC ${GEN}/ui.pb.cc ${GEN}/ui.grpc.pb.cc)
set_target_properties(ferrix-opensnitch-proto PROPERTIES AUTOMOC OFF POSITION_INDEPENDENT_CODE ON)
target_include_directories(ferrix-opensnitch-proto PUBLIC ${GEN})
target_link_libraries(ferrix-opensnitch-proto PUBLIC protobuf::libprotobuf PkgConfig::GRPCPP)

add_executable(ferrix-securityd main.cpp service.cpp service.h remote.cpp remote.h snitch.cpp snitch.h identity.cpp identity.h
               traffic.cpp traffic.h netfilter.cpp netfilter.h tools.h vpn.cpp vpn.h hotspot.cpp hotspot.h netuse.cpp netuse.h
               downloadwatch.cpp downloadwatch.h rosenpass.cpp rosenpass.h tailscale.cpp tailscale.h
               # The camera at Strict: only PipeWire may open it (camerastrict.h)
               camerastrict.cpp camerastrict.h
               # Fingerprint login: the finger broker and fprintd (fingerbroker.h)
               fingerbroker.cpp fingerbroker.h fingers.cpp fingers.h quickmethod.h
               # Travel mode's stricter locks (src/travel)
               ${CMAKE_SOURCE_DIR}/travel/locks/locks.cpp ${CMAKE_SOURCE_DIR}/travel/locks/locks.h
               # Only the kernel-protected shell answers questions, and only the
               # protected lock screen unlocks (src/capture/trust.hpp)
               ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/common/protectedcaller.cpp)
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
find_path(FINGER_PAM_INCLUDE_DIR security/pam_modules.h REQUIRED)
find_library(FINGER_PAM_LIBRARY pam REQUIRED)
target_include_directories(ferrix-securityd PRIVATE ${FINGER_PAM_INCLUDE_DIR})
target_link_libraries(ferrix-securityd PRIVATE Qt6::Core Qt6::DBus Qt6::Network ferrix-opensnitch-proto OpenSSL::Crypto ${FINGER_PAM_LIBRARY})
install(TARGETS ferrix-securityd RUNTIME DESTINATION libexec/ferrix)
install(FILES ferrix-securityd.service DESTINATION lib/systemd/system)
# VPNs: one OpenVPN unit per VPN (started by the service), and its names script
install(FILES ferrix-vpn@.service DESTINATION lib/systemd/system)
install(PROGRAMS ferrix-vpn-names DESTINATION libexec/ferrix)
# Every other kind (company gateways, IKEv2, L2TP, SSTP): ferrix-vpn-run, one
# unit per VPN (vpnrun/runner.h), and the same program as the script that
# strongSwan and pppd run. libopenconnect is opened when it's needed, so
# nothing here links to it.
add_executable(ferrix-vpn-run vpnrun/main.cpp vpnrun/runner.cpp vpnrun/runner.h vpnrun/tunnel.cpp vpnrun/tunnel.h vpnrun/gateway.cpp vpnrun/gateway.h
               vpnrun/names.cpp vpnrun/names.h vpnrun/probe.cpp vpnrun/probe.h vpnrun/link.h vpnrun/openconnect.h tools.h)
find_package(Threads REQUIRED)
target_link_libraries(ferrix-vpn-run PRIVATE Qt6::Core Qt6::Network Threads::Threads ${CMAKE_DL_LIBS})
target_compile_options(ferrix-vpn-run PRIVATE -Wall -Wextra)
install(TARGETS ferrix-vpn-run RUNTIME DESTINATION libexec/ferrix)
install(CODE "file(CREATE_LINK ferrix-vpn-run \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/libexec/ferrix/ferrix-vpn-hook\" SYMBOLIC)")
install(FILES ferrix-vpn-run@.service ferrix-vpn-lookup@.service DESTINATION lib/systemd/system)
install(FILES ferrix-vpn.sysusers DESTINATION lib/sysusers.d RENAME ferrix-vpn.conf)
# Post-quantum keys for a WireGuard VPN: one Rosenpass unit per VPN (started by the service)
install(FILES ferrix-rosenpass@.service DESTINATION lib/systemd/system)
install(FILES ferrix-rosenpass.sysusers DESTINATION lib/sysusers.d RENAME ferrix-rosenpass.conf)
install(FILES org.ferrix.Security.conf DESTINATION share/dbus-1/system.d)
install(FILES org.ferrix.security.policy DESTINATION share/polkit-1/actions)

# "Password or finger": the one PAM step greetd, polkit and the lock screen
# share (pam/pam_ferrix_finger.c). It hands the keyring's keys over the way
# the keyring's own module hands the password (src/keyring/pam/handoff.c).
enable_language(C)
include(GNUInstallDirs)
add_library(pam_ferrix_finger MODULE pam/pam_ferrix_finger.c ${CMAKE_SOURCE_DIR}/keyring/pam/handoff.c)
set_target_properties(pam_ferrix_finger PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden AUTOMOC OFF)
target_include_directories(pam_ferrix_finger PRIVATE ${FINGER_PAM_INCLUDE_DIR})
target_compile_definitions(pam_ferrix_finger PRIVATE FERRIX_KEYRING_HELPER="/usr/libexec/ferrix/ferrix-keyring")
target_compile_options(pam_ferrix_finger PRIVATE -Wall -Wextra)
target_link_libraries(pam_ferrix_finger PRIVATE ${FINGER_PAM_LIBRARY})
install(TARGETS pam_ferrix_finger LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/security)
