# Zirah's update service (zirah-updated, sealed Zirah): checks, downloads
# into the spare copy with systemd-sysupdate, restarts into it, goes back.
# Control Panel › Updates & Recovery and the shell talk to it on the system bus.
find_package(Qt6 REQUIRED COMPONENTS Network)
add_executable(zirah-updated main.cpp updated.cpp updated.h addons.cpp usrsets.h smaller.cpp pieces.cpp pieces.h fetch.cpp fetch.h
               ${CMAKE_SOURCE_DIR}/common/buscaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.h)
target_link_libraries(zirah-updated PRIVATE Qt6::Core Qt6::DBus Qt6::Network)
target_include_directories(zirah-updated PRIVATE ${CMAKE_SOURCE_DIR}/common)   # powerstate.h
install(TARGETS zirah-updated RUNTIME DESTINATION libexec/zirah)
install(FILES zirah-updated.service DESTINATION lib/systemd/system)
install(FILES org.zirah.Updates.conf DESTINATION share/dbus-1/system.d)
install(FILES org.zirah.Updates.service DESTINATION share/dbus-1/system-services)
install(FILES org.zirah.updates.policy DESTINATION share/polkit-1/actions)

# Tests (not installed): smaller updates' piece fetcher against
# scripts/range-server.py, with lists from scripts/pieces.py (tests/piecetests.cpp)
add_executable(zirah-updated-tests tests/piecetests.cpp pieces.cpp pieces.h fetch.cpp fetch.h)
target_link_libraries(zirah-updated-tests PRIVATE Qt6::Core Qt6::Network)
target_compile_definitions(zirah-updated-tests PRIVATE ZIRAH_SOURCE_ROOT="${CMAKE_SOURCE_DIR}/..")
