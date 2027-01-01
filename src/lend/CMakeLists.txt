# Lend it safely (CONTRACT.md; boards LendStart, LendDesktop, LendBack and
# LendSafe, 23 Dec 2026): one switch hands the computer to someone else. They
# get a walled desktop of their own at once; the owner's session waits behind,
# locked, with the keyring locked; only the owner's password takes it back.
#
#   /usr/libexec/zirah/zirah-lendd             root, zirah-lend.service, system bus org.zirah.Lend
#   zirah-lent-session@USER.service            the borrower's desktop, on virtual terminal 8
#
# The faces are the shell's, the lock's, the greeter's, Control Panel's and
# the Doctor's, through the QML singleton Lend (client/, sources.cmake).
find_package(Qt6 REQUIRED COMPONENTS Core DBus Network Test)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LEND_SYSTEMD REQUIRED IMPORTED_TARGET libsystemd)
find_path(LEND_PAM_INCLUDE_DIR security/pam_appl.h REQUIRED)
find_library(LEND_PAM_LIBRARY pam REQUIRED)
find_library(LEND_CRYPT_LIBRARY crypt REQUIRED)

# What's tested: the plan, the firewall's script, the sites, the PIN, the tries
add_library(zirah-lend-plan STATIC service/plan.cpp service/plan.h service/pamcheck.cpp service/pamcheck.h)
target_include_directories(zirah-lend-plan PRIVATE ${LEND_PAM_INCLUDE_DIR})
target_link_libraries(zirah-lend-plan PUBLIC Qt6::Core Qt6::Network PRIVATE ${LEND_PAM_LIBRARY})

add_executable(zirah-lendd service/main.cpp service/lendd.cpp service/lendd.h service/system.cpp service/system.h
               service/record.cpp service/record.h
               # Only the kernel-protected shell lends, only the protected lock unlocks (src/capture/trust.hpp)
               ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/capture/trust.hpp
               ${CMAKE_SOURCE_DIR}/common/buscaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.h)
target_compile_options(zirah-lendd PRIVATE -Wall -Wextra)
target_link_libraries(zirah-lendd PRIVATE zirah-lend-plan Qt6::Core Qt6::DBus PkgConfig::LEND_SYSTEMD ${LEND_CRYPT_LIBRARY})
install(TARGETS zirah-lendd RUNTIME DESTINATION libexec/zirah)

install(FILES system/zirah-lend.service system/zirah-lent-session@.service DESTINATION lib/systemd/system)
install(FILES system/org.zirah.Lend.conf DESTINATION share/dbus-1/system.d)
install(FILES system/org.zirah.Lend.service DESTINATION share/dbus-1/system-services)
# Before Zirah's other rules (10-…): a lent account is no administrator
install(FILES system/05-zirah-lend.rules DESTINATION share/polkit-1/rules.d)
# (the PAM stacks zirah-lent and zirah-lend-check are in mkosi/mkosi.extra/etc/pam.d)
# Every PAM service but the lent desktop's own (and its user manager, its lock
# and zirah-lendd's checks) refuses a lent account: no text console, su, SSH,
# remote desktop or greetd session as zlentN, which would be outside the walls.
# mkosi.postinst.chroot enables it (pam-auth-update), into common-account.
install(FILES system/pam-configs/zirah-lent DESTINATION share/pam-configs)
install(FILES system/zirah-lend.sysusers DESTINATION lib/sysusers.d RENAME zirah-lend.conf)
install(FILES system/zirah-lend.tmpfiles DESTINATION lib/tmpfiles.d RENAME zirah-lend.conf)

# Tests (not installed): make tests APP=lend
qt_add_executable(zirah-lend-tests EXCLUDE_FROM_ALL tests/tst_lend.cpp)
target_link_libraries(zirah-lend-tests PRIVATE zirah-lend-plan Qt6::Test)
target_compile_options(zirah-lend-tests PRIVATE -Wall -Wextra)
