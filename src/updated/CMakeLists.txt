# Ferrix's update service (ferrix-updated, sealed Ferrix): checks, downloads
# into the spare copy with systemd-sysupdate, restarts into it, goes back.
# Control Panel › Updates & Recovery and the shell talk to it on the system bus.
find_package(Qt6 REQUIRED COMPONENTS Network)
add_executable(ferrix-updated main.cpp updated.cpp updated.h addons.cpp usrsets.h smaller.cpp pieces.cpp pieces.h)
target_link_libraries(ferrix-updated PRIVATE Qt6::Core Qt6::DBus Qt6::Network)
target_include_directories(ferrix-updated PRIVATE ${CMAKE_SOURCE_DIR}/common)   # powerstate.h
install(TARGETS ferrix-updated RUNTIME DESTINATION libexec/ferrix)
install(FILES ferrix-updated.service DESTINATION lib/systemd/system)
install(FILES org.ferrix.Updates.conf DESTINATION share/dbus-1/system.d)
install(FILES org.ferrix.Updates.service DESTINATION share/dbus-1/system-services)
install(FILES org.ferrix.updates.policy DESTINATION share/polkit-1/actions)

# Tests (not installed): smaller updates' piece fetcher against
# scripts/range-server.py, with lists from scripts/pieces.py (tests/piecetests.cpp)
add_executable(ferrix-updated-tests tests/piecetests.cpp pieces.cpp pieces.h)
target_link_libraries(ferrix-updated-tests PRIVATE Qt6::Core Qt6::Network)
target_compile_definitions(ferrix-updated-tests PRIVATE FERRIX_SOURCE_ROOT="${CMAKE_SOURCE_DIR}/..")
