# The printer box (docs/design.md, "The printer box"): makers' own printer and
# scanner drivers (.deb files the person downloads) in one walled Debian 13 box
# that belongs to the computer, with its own CUPS; Zirah's CUPS sends it pages
# through the queue door, Zirah Scan reaches its scanners through the scanner
# door. Rootless Podman as the system account zirah-printbox.
#   zirah-printbox            its service (org.zirah.PrintBox, root), its jobs,
#                             the daily updates, its walls, the USB agent
#   zirah-printbox-door       the scanner door (one per connection, root)
#   zirah-printbox-usb-acl    udev's helper: one USB printer for the box's account
enable_language(C)
find_package(Qt6 REQUIRED COMPONENTS Core DBus Network)

qt_add_executable(zirah-printbox main.cpp service.cpp work.cpp work.h common.cpp common.h debcheck.cpp debcheck.h
    usbagent.cpp fits.h makers.h paths.h
    # Lockers' way of putting a device file into a running box, with no help from root
    ${CMAKE_SOURCE_DIR}/lockers/nsbind.cpp ${CMAKE_SOURCE_DIR}/lockers/nsbind.h)
target_link_libraries(zirah-printbox PRIVATE Qt6::Core Qt6::DBus Qt6::Network)
install(TARGETS zirah-printbox RUNTIME DESTINATION libexec/zirah)

add_executable(zirah-printbox-door door.c)
add_executable(zirah-printbox-usb-acl usbacl.c)
foreach(helper zirah-printbox-door zirah-printbox-usb-acl)
    set_target_properties(${helper} PROPERTIES AUTOMOC OFF)
    target_compile_options(${helper} PRIVATE -O2 -Wall -Wextra)
endforeach()
install(TARGETS zirah-printbox-door zirah-printbox-usb-acl RUNTIME DESTINATION libexec/zirah)

# Inside the box (read only, at /usr/local/share/zirah-printbox): its first process and
# Zirah's settings for its CUPS, saned, apt and dpkg
install(PROGRAMS box/run box/policy-rc.d DESTINATION share/zirah/printbox/box)
install(FILES box/cupsd.conf box/apt.conf box/dpkg.cfg DESTINATION share/zirah/printbox/box)
install(FILES box/sane/saned.conf DESTINATION share/zirah/printbox/box/sane)
install(FILES containers.conf DESTINATION share/zirah/printbox)

install(FILES zirah-printbox.service zirah-printbox-usb.service zirah-printbox-manage.service
              zirah-printbox-update.service zirah-printbox-update.timer
              zirah-printbox-scan.socket zirah-printbox-scan@.service
        DESTINATION lib/systemd/system)
# Walled in (0.9.11, docs/design.md "Services walled in")
foreach(unit zirah-printbox zirah-printbox-usb zirah-printbox-manage zirah-printbox-update zirah-printbox-scan@)
    install(FILES ${unit}.service.d/50-zirah-hardening.conf DESTINATION lib/systemd/system/${unit}.service.d)
endforeach()
install(FILES org.zirah.PrintBox.conf DESTINATION share/dbus-1/system.d)
install(FILES org.zirah.PrintBox.service DESTINATION share/dbus-1/system-services)
install(FILES org.zirah.printbox.policy DESTINATION share/polkit-1/actions)
install(FILES zirah-printbox.sysusers DESTINATION lib/sysusers.d RENAME zirah-printbox.conf)
install(FILES zirah-printbox.tmpfiles DESTINATION lib/tmpfiles.d RENAME zirah-printbox.conf)

# What fits.h and the driver reader decide (make zirah-printbox-tests)
find_package(Qt6 REQUIRED COMPONENTS Test)
qt_add_executable(zirah-printbox-tests EXCLUDE_FROM_ALL tests/tst_printbox.cpp debcheck.cpp debcheck.h common.cpp common.h fits.h makers.h)
target_include_directories(zirah-printbox-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-printbox-tests PRIVATE Qt6::Core Qt6::Test)
