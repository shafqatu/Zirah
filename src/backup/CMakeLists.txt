# Zirah Backup's background program (no window; Control Panel › Backup is
# its face). zirah-backup runs restic: a backup when one is due (an hourly
# check by a systemd user timer), thinning out old backups by the keeping
# rule, and the Control Panel's restic runs (listing, finding and restoring
# files) with the password from the login keyring.
#
#   zirah-backup             /usr/bin
#   zirah-backup.service     user unit: one backup if one is due
#   zirah-backup.timer       user timer, every 15 minutes; enabled by the page while backups are on
#
# backupcore.* and backupsecret.* are also built into the Control Panel.
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBSECRET REQUIRED IMPORTED_TARGET libsecret-1)

qt_add_executable(zirah-backup
    main.cpp
    runner.cpp runner.h
    backupcore.cpp backupcore.h
    backupsecret.cpp backupsecret.h
)
target_include_directories(zirah-backup PRIVATE ${CMAKE_SOURCE_DIR}/common)   # travelstate.h
target_link_libraries(zirah-backup PRIVATE Qt6::Core PkgConfig::LIBSECRET)
install(TARGETS zirah-backup RUNTIME DESTINATION bin)
install(FILES zirah-backup.service zirah-backup.timer DESTINATION lib/systemd/user)
