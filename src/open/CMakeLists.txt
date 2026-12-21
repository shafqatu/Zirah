# zirah-open: the one way Zirah's confined apps (Zirah Reader, Mail) start
# other apps. It checks what they ask for (links: http, https, mailto; files
# and folders: the home folder's visible folders, the person's drives, Mail's
# opened attachments; never programs) and asks systemd --user to start the
# app in app.slice. Qt Core and D-Bus only. The sealed apps (src/seal) reach it
# through zirah-open.socket (relay.h). Installed in /usr/libexec, with
# its own AppArmor profile (mkosi.extra/etc/apparmor.d/zirah.open).

# The checks and the desktop-entry logic, shared with the tests
add_library(zirah-open-core STATIC
    opencheck.cpp opencheck.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
)
target_include_directories(zirah-open-core PUBLIC ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-open-core PUBLIC Qt6::Core)

qt_add_executable(zirah-open main.cpp launch.cpp launch.h relay.cpp relay.h)
target_link_libraries(zirah-open PRIVATE zirah-open-core Qt6::DBus)
install(TARGETS zirah-open RUNTIME DESTINATION libexec)
# The sealed apps' way to it (relay.h): a socket systemd --user listens on, one
# zirah-open per request (enabled for every account in mkosi.postinst.chroot)
install(FILES zirah-open.socket zirah-open@.service DESTINATION lib/systemd/user)

# Tests of the checks, and of zirah-open itself with --dry-run (nothing is
# started). Build with `ninja zirah-open-tests`, then run it; it makes its
# own folders. Not installed.
qt_add_executable(zirah-open-tests EXCLUDE_FROM_ALL tests/tests.cpp)
target_link_libraries(zirah-open-tests PRIVATE zirah-open-core)
target_compile_definitions(zirah-open-tests PRIVATE ZIRAH_OPEN_BINARY="$<TARGET_FILE:zirah-open>")
add_dependencies(zirah-open-tests zirah-open)
