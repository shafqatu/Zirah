# Zirah's root helpers, each run only through pkexec after an administrator's
# password (polkit). Kept small and free of Qt.
add_executable(zirah-software-helper software-helper.cpp)
# debversion.h: Debian version and dependency parsing, shared with PackageInfo
target_include_directories(zirah-software-helper PRIVATE ${CMAKE_SOURCE_DIR}/common)
install(TARGETS zirah-software-helper RUNTIME DESTINATION libexec/zirah)
install(FILES org.zirah.software.policy DESTINATION share/polkit-1/actions)

# Accounts (Control Panel › Users) and power settings (› Power & Battery)
add_executable(zirah-users-helper users-helper.cpp helperutil.h)
add_executable(zirah-power-helper power-helper.cpp helperutil.h)
install(TARGETS zirah-users-helper zirah-power-helper RUNTIME DESTINATION libexec/zirah)
install(FILES org.zirah.users.policy org.zirah.power.policy DESTINATION share/polkit-1/actions)
install(FILES zirah-power.service zirah-power-graphics@.service DESTINATION lib/systemd/system)
install(FILES 90-zirah-power.rules DESTINATION lib/udev/rules.d)
# Walled in (0.9.9, docs/design.md "Services walled in"); the graphics cap's
# units (zirah-power-graphics@) run the same helper the same way
install(FILES zirah-power.service.d/50-zirah-hardening.conf DESTINATION lib/systemd/system/zirah-power.service.d)
install(FILES zirah-power-graphics@.service.d/50-zirah-hardening.conf DESTINATION lib/systemd/system/zirah-power-graphics@.service.d)
# The power modes on a made-up laptop, and src/common/powerstate.h beside them
# (make tests APP=power)
find_package(Qt6 REQUIRED COMPONENTS Core Test)
add_executable(zirah-power-tests EXCLUDE_FROM_ALL tests/tst_power.cpp)
add_dependencies(zirah-power-tests zirah-power-helper)
target_include_directories(zirah-power-tests PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_compile_definitions(zirah-power-tests PRIVATE ZIRAH_POWER_HELPER="$<TARGET_FILE:zirah-power-helper>")
target_link_libraries(zirah-power-tests PRIVATE Qt6::Core Qt6::Test)

# Everyday system-wide settings (Control Panel › Language & Region, Privacy,
# Updates & Recovery), and the one-time recovery start
add_executable(zirah-settings-helper settings-helper.cpp helperutil.h)
install(TARGETS zirah-settings-helper RUNTIME DESTINATION libexec/zirah)
install(FILES org.zirah.settings.policy DESTINATION share/polkit-1/actions)
install(PROGRAMS zirah-recovery-start DESTINATION libexec/zirah)
install(FILES zirah-recovery.service DESTINATION lib/systemd/system)
# Walled in (0.9.9, docs/design.md "Services walled in")
install(FILES zirah-recovery.service.d/50-zirah-hardening.conf DESTINATION lib/systemd/system/zirah-recovery.service.d)
install(FILES rescue.service.d/zirah.conf DESTINATION lib/systemd/system/rescue.service.d)

# The Wi-Fi switch (Quick settings, Control Panel › Network): a radio's
# software block lifted when the desktop can't, and a Wi-Fi card that stopped
# answering restarted. No password for the person at the computer
add_executable(zirah-wifi-helper wifi-helper.cpp helperutil.h ${CMAKE_SOURCE_DIR}/common/radioswitch.h)
target_include_directories(zirah-wifi-helper PRIVATE ${CMAKE_SOURCE_DIR}/common)
install(TARGETS zirah-wifi-helper RUNTIME DESTINATION libexec/zirah)
install(FILES org.zirah.wifi.policy DESTINATION share/polkit-1/actions)
# The helper and src/common/radioswitch.h on made-up computers (make tests APP=wifi)
add_executable(zirah-wifi-tests EXCLUDE_FROM_ALL tests/tst_wifi.cpp)
add_dependencies(zirah-wifi-tests zirah-wifi-helper)
target_include_directories(zirah-wifi-tests PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_compile_definitions(zirah-wifi-tests PRIVATE ZIRAH_WIFI_HELPER="$<TARGET_FILE:zirah-wifi-helper>")
target_link_libraries(zirah-wifi-tests PRIVATE Qt6::Core Qt6::Test)

# Files > Network: Windows/Samba shared folders (mount.cifs needs root);
# no password for the person at the computer, as with a stick
add_executable(zirah-netmount-helper netmount-helper.cpp helperutil.h)
install(TARGETS zirah-netmount-helper RUNTIME DESTINATION libexec/zirah)
install(FILES org.zirah.netmount.policy DESTINATION share/polkit-1/actions)

# Install Zirah (src/install-zirah): lays out a disk, copies Zirah from the
# install stick and sets up start-up (systemd-repart, bootctl, efibootmgr,
# mokutil, ntfsresize beside Windows). Its own JSON reader, no Qt.
add_executable(zirah-install-helper install-helper.cpp)
# libcrypt: the one-time code becomes the password hash mokutil queues for MokManager
target_link_libraries(zirah-install-helper PRIVATE crypt)
install(TARGETS zirah-install-helper RUNTIME DESTINATION libexec/zirah)
install(FILES org.zirah.installsystem.policy DESTINATION share/polkit-1/actions)
# On the install stick its person needs no password for these (only there: see the rule)
install(FILES 50-zirah-install-stick.rules DESTINATION share/polkit-1/rules.d)

# Welcome (src/welcome), the first start: the first account and this
# computer's setup, for the zirah-welcome user only, and only while nobody
# has an account (polkit rule 50-zirah-welcome.rules). The disk's PIN,
# start-up password and recovery key go through zirah-disk-helper
# (systemd-cryptenroll; it loads libcryptsetup only to check for an empty
# key), which Control Panel also runs, after an administrator's password, to
# make a new recovery key. Its status (no secrets) is also in
# /run/zirah/disk.json, written at start-up on sealed Zirah
# (mkosi.profiles/sealed: zirah-disk-status.service).
add_executable(zirah-welcome-helper welcome-helper.cpp helperutil.h)
add_executable(zirah-disk-helper disk-helper.cpp helperutil.h)
target_link_libraries(zirah-disk-helper PRIVATE ${CMAKE_DL_LIBS})
# The disk's firmware pass (zirah-disk-helper firmware-pass, before a firmware
# update's restart): the chip's side, in plain C because the initrd runs it too
# (mkosi.images/initrd/mkosi.profiles/sealed/mkosi.build.chroot compiles its own
# copy). libtss2 and libcryptsetup are loaded with dlopen, so no -dev packages.
# Tests on a software TPM: tests/firmware-pass-test.sh.
enable_language(C)
add_executable(zirah-pass-tpm zirah-pass-tpm.c firmware-pass-tpm.c firmware-pass-tpm.h)
set_target_properties(zirah-pass-tpm PROPERTIES C_STANDARD 11 C_EXTENSIONS ON AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
target_compile_options(zirah-pass-tpm PRIVATE -Wall -Wextra)
target_link_libraries(zirah-pass-tpm PRIVATE ${CMAKE_DL_LIBS})
install(TARGETS zirah-pass-tpm RUNTIME DESTINATION libexec/zirah)
install(TARGETS zirah-welcome-helper zirah-disk-helper RUNTIME DESTINATION libexec/zirah)
install(FILES org.zirah.welcome.policy org.zirah.disk.policy DESTINATION share/polkit-1/actions)
install(FILES 50-zirah-welcome.rules DESTINATION share/polkit-1/rules.d)

# Disks (src/diskusage): the disk's parts. Looking needs no password; shrinking
# Windows, new places for files, setting up and erasing a disk inside the
# computer, growing Your files and "restart from the stick" need an
# administrator's (org.zirah.disks.*). Its places open at every start
# (zirah-places.service), and Zirah's own swap part gets a new key
# (zirah-swap.service). libcryptsetup is loaded with dlopen, as above.
add_executable(zirah-parts-helper parts-helper.cpp)
target_link_libraries(zirah-parts-helper PRIVATE ${CMAKE_DL_LIBS})
install(TARGETS zirah-parts-helper RUNTIME DESTINATION libexec/zirah)
install(FILES org.zirah.disks.policy DESTINATION share/polkit-1/actions)
install(FILES zirah-places.service zirah-swap.service zirah-swap-on.service DESTINATION lib/systemd/system)
# Walled in (0.9.9, docs/design.md "Services walled in")
install(FILES zirah-places.service.d/50-zirah-hardening.conf DESTINATION lib/systemd/system/zirah-places.service.d)
install(FILES zirah-swap.service.d/50-zirah-hardening.conf DESTINATION lib/systemd/system/zirah-swap.service.d)
install(FILES zirah-swap-on.service.d/50-zirah-hardening.conf DESTINATION lib/systemd/system/zirah-swap-on.service.d)
# Your files grow at start-up with only the file-system step, in place of
# systemd-growfs (whose encryption step libcryptsetup refuses at every start:
# growfs.cpp says why). Tests on loop devices: tests/growfs-test.sh.
add_executable(zirah-growfs growfs.cpp)
install(TARGETS zirah-growfs RUNTIME DESTINATION libexec/zirah)
install(FILES systemd-growfs-root.service.d/zirah.conf DESTINATION lib/systemd/system/systemd-growfs-root.service.d)
