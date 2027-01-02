# Zirah's security service (zirah-securityd): answers OpenSnitch's engine,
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
add_library(zirah-opensnitch-proto STATIC ${GEN}/ui.pb.cc ${GEN}/ui.grpc.pb.cc)
set_target_properties(zirah-opensnitch-proto PROPERTIES AUTOMOC OFF POSITION_INDEPENDENT_CODE ON)
target_include_directories(zirah-opensnitch-proto PUBLIC ${GEN})
target_link_libraries(zirah-opensnitch-proto PUBLIC protobuf::libprotobuf PkgConfig::GRPCPP)

add_executable(zirah-securityd main.cpp service.cpp service.h remote.cpp remote.h secondstep.cpp secondstep.h
               # Zirah Remote's rules for work, the company's signed file, and its log (W9)
               remoterules.cpp remoterules.h remotework.cpp remotelog.cpp remotelog.h logfence.h
               ${CMAKE_SOURCE_DIR}/keyring/totp.cpp ${CMAKE_SOURCE_DIR}/keyring/secure.cpp snitch.cpp snitch.h identity.cpp identity.h
               traffic.cpp traffic.h netfilter.cpp netfilter.h tools.h vpn.cpp vpn.h hotspot.cpp hotspot.h netuse.cpp netuse.h
               downloadwatch.cpp downloadwatch.h rosenpass.cpp rosenpass.h tailscale.cpp tailscale.h
               # The only keyboard at the sign-in or lock screen (0.9.9)
               onlykeyboard.h
               # Ludo's door (0.9.11)
               ludodoor.h localnet.h
               # Zirah Remote's line in the app firewall: its relay, mDNS, nothing else (W2)
               linerules.h
               # Which processes hold sockets, new ones in one look (socketpids.h)
               socketpids.h
               # The camera at Strict: only PipeWire may open it (camerastrict.h)
               camerastrict.cpp camerastrict.h
               # Fingerprint login: the finger broker and fprintd (fingerbroker.h)
               fingerbroker.cpp fingerbroker.h fingers.cpp fingers.h quickmethod.h
               # Travel mode's stricter locks (src/travel)
               ${CMAKE_SOURCE_DIR}/travel/locks/locks.cpp ${CMAKE_SOURCE_DIR}/travel/locks/locks.h
               # Only the kernel-protected shell answers questions, and only the
               # protected lock screen unlocks (src/capture/trust.hpp)
               ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/common/protectedcaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.cpp)
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
find_path(FINGER_PAM_INCLUDE_DIR security/pam_modules.h REQUIRED)
find_library(FINGER_PAM_LIBRARY pam REQUIRED)
target_include_directories(zirah-securityd PRIVATE ${FINGER_PAM_INCLUDE_DIR})
target_link_libraries(zirah-securityd PRIVATE Qt6::Core Qt6::DBus Qt6::Network zirah-opensnitch-proto OpenSSL::Crypto ${FINGER_PAM_LIBRARY})
install(TARGETS zirah-securityd RUNTIME DESTINATION libexec/zirah)
# The only keyboard's rule on made-up devices and seats (onlykeyboard.h; make tests APP=onlykeyboard)
find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(zirah-onlykeyboard-tests EXCLUDE_FROM_ALL tests/tst_onlykeyboard.cpp onlykeyboard.h)
target_link_libraries(zirah-onlykeyboard-tests PRIVATE Qt6::Core Qt6::Test)
# Ludo's door: its port, the networks it opens on, "Open here for this game" (ludodoor.h; make tests APP=ludodoor)
add_executable(zirah-ludodoor-tests EXCLUDE_FROM_ALL tests/tst_ludodoor.cpp ludodoor.h)
target_link_libraries(zirah-ludodoor-tests PRIVATE Qt6::Core Qt6::Test)
# An app's "accept connections" question goes once nothing listens behind it (incominggone.h; make tests APP=incominggone)
add_executable(zirah-incominggone-tests EXCLUDE_FROM_ALL tests/tst_incominggone.cpp incominggone.h)
target_link_libraries(zirah-incominggone-tests PRIVATE Qt6::Core Qt6::Test)
# Which processes hold sockets, all new ones in one look through /proc (socketpids.h; make tests APP=socketpids)
add_executable(zirah-socketpids-tests EXCLUDE_FROM_ALL tests/tst_socketpids.cpp socketpids.h)
target_link_libraries(zirah-socketpids-tests PRIVATE Qt6::Core Qt6::Test)
# Zirah Remote's second step: RFC 6238's codes, each once, a clock a little off (secondstep.h; make tests APP=secondstep)
add_executable(zirah-secondstep-tests EXCLUDE_FROM_ALL tests/tst_secondstep.cpp secondstep.cpp secondstep.h
               ${CMAKE_SOURCE_DIR}/keyring/totp.cpp ${CMAKE_SOURCE_DIR}/keyring/secure.cpp)
target_link_libraries(zirah-secondstep-tests PRIVATE Qt6::Core Qt6::Test OpenSSL::Crypto)
# The security service's side of it: setting up, the rule, the locks on wrong numbers (remote.h; make tests APP=remotesecond),
# and the relay: its setting, its lookups, its link, the line's firewall rules (linerules.h)
add_executable(zirah-remotesecond-tests EXCLUDE_FROM_ALL tests/tst_remotesecond.cpp tests/remote0913.h remote.cpp remote.h secondstep.cpp secondstep.h linerules.h
               remoterules.cpp remoterules.h remotework.cpp
               ${CMAKE_SOURCE_DIR}/keyring/totp.cpp ${CMAKE_SOURCE_DIR}/keyring/secure.cpp)
target_compile_definitions(zirah-remotesecond-tests PRIVATE ZIRAH_REMOTE_TESTS
    ZIRAH_NFTABLES_CONF="${CMAKE_SOURCE_DIR}/../mkosi/mkosi.extra/etc/nftables.conf"
    ZIRAH_LINES_STOP="${CMAKE_CURRENT_SOURCE_DIR}/zirah-remote-lines-stop")
target_link_libraries(zirah-remotesecond-tests PRIVATE Qt6::Core Qt6::Network Qt6::Test OpenSSL::Crypto)
# Zirah Remote's rules for work: each rule, the company's signed file, its forget list, and the
# log's lines and queue (remoterules.h, remote.h, remotelog.h; make tests APP=remoterules)
add_executable(zirah-remoterules-tests EXCLUDE_FROM_ALL tests/tst_remoterules.cpp remote.cpp remote.h secondstep.cpp secondstep.h
               remoterules.cpp remoterules.h remotework.cpp remotelog.cpp remotelog.h
               ${CMAKE_SOURCE_DIR}/keyring/totp.cpp ${CMAKE_SOURCE_DIR}/keyring/secure.cpp)
target_compile_definitions(zirah-remoterules-tests PRIVATE ZIRAH_REMOTE_TESTS)
target_link_libraries(zirah-remoterules-tests PRIVATE Qt6::Core Qt6::Network Qt6::Test OpenSSL::Crypto)
# zirah-remote-rules: a company makes its key, signs its rules file and checks one (rulestool.cpp)
add_executable(zirah-remote-rules rulestool.cpp remoterules.cpp remoterules.h)
target_link_libraries(zirah-remote-rules PRIVATE Qt6::Core Qt6::Network OpenSSL::Crypto)
install(TARGETS zirah-remote-rules RUNTIME DESTINATION bin)
# The finger broker going away with connections open (31 Dec 2026: the
# service's SIGSEGV when it stopped): run under the memory checker by make asan-check
add_executable(zirah-fingerbroker-tests EXCLUDE_FROM_ALL tests/tst_fingerbroker.cpp fingerbroker.cpp fingerbroker.h fingers.cpp fingers.h quickmethod.h
               ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/common/protectedcaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.cpp)
target_compile_definitions(zirah-fingerbroker-tests PRIVATE ZIRAH_FINGER_TESTS)
target_include_directories(zirah-fingerbroker-tests PRIVATE ${FINGER_PAM_INCLUDE_DIR})
target_link_libraries(zirah-fingerbroker-tests PRIVATE Qt6::Core Qt6::DBus Qt6::Network Qt6::Test OpenSSL::Crypto ${FINGER_PAM_LIBRARY})
install(FILES zirah-securityd.service DESTINATION lib/systemd/system)
# (its ExecStopPost=: Zirah Remote's lines stop once it has)
install(PROGRAMS zirah-remote-lines-stop DESTINATION libexec/zirah)
# VPNs: one OpenVPN unit per VPN (started by the service), and its names script
install(FILES zirah-vpn@.service DESTINATION lib/systemd/system)
install(PROGRAMS zirah-vpn-names DESTINATION libexec/zirah)
# Every other kind (company gateways, IKEv2, L2TP, SSTP): zirah-vpn-run, one
# unit per VPN (vpnrun/runner.h), and the same program as the script that
# strongSwan and pppd run. libopenconnect is opened when it's needed, so
# nothing here links to it.
add_executable(zirah-vpn-run vpnrun/main.cpp vpnrun/runner.cpp vpnrun/runner.h vpnrun/tunnel.cpp vpnrun/tunnel.h vpnrun/gateway.cpp vpnrun/gateway.h
               vpnrun/names.cpp vpnrun/names.h vpnrun/probe.cpp vpnrun/probe.h vpnrun/link.h vpnrun/openconnect.h tools.h)
find_package(Threads REQUIRED)
target_link_libraries(zirah-vpn-run PRIVATE Qt6::Core Qt6::Network Threads::Threads ${CMAKE_DL_LIBS})
target_compile_options(zirah-vpn-run PRIVATE -Wall -Wextra)
install(TARGETS zirah-vpn-run RUNTIME DESTINATION libexec/zirah)
install(CODE "file(CREATE_LINK zirah-vpn-run \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/libexec/zirah/zirah-vpn-hook\" SYMBOLIC)")
install(FILES zirah-vpn-run@.service zirah-vpn-lookup@.service DESTINATION lib/systemd/system)
install(FILES zirah-vpn.sysusers DESTINATION lib/sysusers.d RENAME zirah-vpn.conf)
# Post-quantum keys for a WireGuard VPN: one Rosenpass unit per VPN (started by the service)
install(FILES zirah-rosenpass@.service DESTINATION lib/systemd/system)
install(FILES zirah-rosenpass.sysusers DESTINATION lib/sysusers.d RENAME zirah-rosenpass.conf)
install(FILES org.zirah.Security.conf DESTINATION share/dbus-1/system.d)
install(FILES org.zirah.security.policy DESTINATION share/polkit-1/actions)

# "Password or finger": the one PAM step greetd, polkit and the lock screen
# share (pam/pam_zirah_finger.c). It hands the keyring's keys over the way
# the keyring's own module hands the password (src/keyring/pam/handoff.c).
enable_language(C)
include(GNUInstallDirs)
add_library(pam_zirah_finger MODULE pam/pam_zirah_finger.c ${CMAKE_SOURCE_DIR}/keyring/pam/handoff.c)
set_target_properties(pam_zirah_finger PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden AUTOMOC OFF)
target_include_directories(pam_zirah_finger PRIVATE ${FINGER_PAM_INCLUDE_DIR})
target_compile_definitions(pam_zirah_finger PRIVATE ZIRAH_KEYRING_HELPER="/usr/libexec/zirah/zirah-keyring")
target_compile_options(pam_zirah_finger PRIVATE -Wall -Wextra)
target_link_libraries(pam_zirah_finger PRIVATE ${FINGER_PAM_LIBRARY})
install(TARGETS pam_zirah_finger LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/security)
