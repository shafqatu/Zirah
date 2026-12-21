# Firmware updates (fwupd and the LVFS): Zirah's root helper for installing
# them (zirah-firmware-helper, through pkexec, an administrator's password
# every time), its polkit actions and Zirah's rule over fwupd's own, and the
# daily look for updates (only after the person said yes).
add_executable(zirah-firmware-helper firmware-helper.cpp fwupdbus.h)
target_link_libraries(zirah-firmware-helper PRIVATE Qt6::Core Qt6::DBus)
install(TARGETS zirah-firmware-helper RUNTIME DESTINATION libexec/zirah)
install(FILES org.zirah.firmware.policy DESTINATION share/polkit-1/actions)
install(FILES 10-zirah-firmware.rules DESTINATION share/polkit-1/rules.d)
install(FILES zirah-firmware-check.timer DESTINATION lib/systemd/system)
install(FILES fwupd-refresh.service.d/zirah.conf DESTINATION lib/systemd/system/fwupd-refresh.service.d)
install(PROGRAMS zirah-firmware-may-check zirah-firmware-message DESTINATION lib/zirah)
install(FILES plymouth-reboot.service.d/zirah-firmware.conf DESTINATION lib/systemd/system/plymouth-reboot.service.d)
