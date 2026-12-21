# Zirah's disk watcher (zirah-disk-health, every 10 minutes, as root): the
# disks' own health through udisks2, a history for the charts, and a level for
# each disk that the shell, Control Panel › Hardware › Storage, Disk Usage and
# Files show. And in every session, zirah-health-notices: the disk warning
# for everyone who signs in (with Back up now), and how a firmware update at
# a restart went.
add_executable(zirah-disk-health diskhealth.cpp)
target_link_libraries(zirah-disk-health PRIVATE Qt6::Core Qt6::DBus)
add_executable(zirah-health-notices notices.cpp healthwords.h ${CMAKE_SOURCE_DIR}/firmware/fwupdbus.h)
target_link_libraries(zirah-health-notices PRIVATE Qt6::Core Qt6::DBus)
install(TARGETS zirah-disk-health zirah-health-notices RUNTIME DESTINATION libexec/zirah)
install(FILES zirah-disk-health.service zirah-disk-health.timer DESTINATION lib/systemd/system)
install(FILES zirah-disk-health.tmpfiles DESTINATION lib/tmpfiles.d RENAME zirah-disk-health.conf)
