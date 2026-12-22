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
