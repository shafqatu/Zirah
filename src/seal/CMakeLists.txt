# zirah-seal: starts Zirah's walled apps (Zirah Reader, Scan, Mail, Pictures,
# and Files' previews by Pictures and Video) in namespaces of their own, so the
# sockets AppArmor can't guard on Debian's 6.12 kernel (the session bus,
# systemd's) aren't there at all. main.cpp says what each app sees. Plain
# C++, no Qt: it runs before the app does.
#
#   /usr/libexec/zirah-seal SPEC -- ARGS…   AppArmor: zirah.seal
#
# The apps start it themselves (src/common/seal.h); zirah-seal-probe (not
# installed, `ninja zirah-seal-probe`) tries every way out from inside.
add_executable(zirah-seal main.cpp)
set_target_properties(zirah-seal PROPERTIES AUTOMOC OFF)
install(TARGETS zirah-seal RUNTIME DESTINATION libexec)

add_executable(zirah-seal-probe EXCLUDE_FROM_ALL tests/probe.cpp)
set_target_properties(zirah-seal-probe PROPERTIES AUTOMOC OFF)
# The same walls around zirah-seal-probe in a spec's place, where the spec's
# own program isn't installed (the build VM): not installed, never in an image
#   ZIRAH_SEAL_TEST_PROGRAM=$PWD/seal/zirah-seal-probe seal/zirah-seal-tests remote-line-relay -- --tcp-may-connect 443 …
# With no arguments it tries Zirah Remote's two specs' TCP walls that way by itself
# (scripts/dev.sh tests seal)
add_executable(zirah-seal-tests EXCLUDE_FROM_ALL main.cpp)
set_target_properties(zirah-seal-tests PROPERTIES AUTOMOC OFF)
target_compile_definitions(zirah-seal-tests PRIVATE ZIRAH_SEAL_TESTS)
add_dependencies(zirah-seal-tests zirah-seal-probe)
