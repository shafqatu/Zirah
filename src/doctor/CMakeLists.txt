# Zirah Doctor (CONTRACT.md; boards DoctorMain, DoctorClean, DoctorAround and
# DoctorIcon, 23 Dec 2026): a check-up that fixes what it can. One window, the
# professor as a doctor on every page, and a front door to the tools Zirah has
# already (Virus check, Disks, Disk health, Task Manager, Updates, Backup,
# Security Center, Lockers): it reads them and opens them, it doesn't copy them.
#
#   /usr/bin/zirah-doctor                    the window (org.zirah.Doctor); also
#     --check | --resume                     This computer, and its check starts (board PcCheck)
#     --monthly                              the monthly check-up, without a window (zirah-doctor-monthly.timer, off until turned on)
#     --record-start                         notes how long this start took (zirah-doctor-starts.service, at sign-in)
#   /usr/libexec/zirah/zirah-doctor-helper   the few system changes, through pkexec (org.zirah.doctor.policy)
#
# The reading and the deciding are in core/ (Qt Core, tested: make tests
# APP=doctor); app/ puts them in front of QML.
find_package(Qt6 REQUIRED COMPONENTS Core Gui Qml Quick DBus Concurrent Network Test)
# Lend it safely (src/lend/CONTRACT.md): a repair shop's account gets its own pages (app/shop.h)
include(${CMAKE_SOURCE_DIR}/lend/sources.cmake)

set(ZIRAH_DOCTOR_CORE
    core/doctorlog.cpp core/doctorlog.h
    core/checkups.cpp core/checkups.h
    core/findings.h
    core/spacescan.cpp core/spacescan.h
    core/copyfinder.cpp core/copyfinder.h
    core/tempscan.cpp core/tempscan.h
    core/speedread.cpp core/speedread.h
    core/starts.cpp core/starts.h
    core/safetyread.cpp core/safetyread.h
    core/repairread.cpp core/repairread.h
    core/healthread.cpp core/healthread.h
    core/netcheck.cpp core/netcheck.h
    core/memtest.cpp core/memtest.h
    core/repaircheckup.cpp core/repaircheckup.h
    # "Will Zirah work on this computer?" (board PcCheck): the parts, read and decided
    core/pcread.cpp core/pcread.h core/pcdecide.cpp core/pcdecide.h ${CMAKE_SOURCE_DIR}/common/checkid.h
    ${CMAKE_SOURCE_DIR}/common/autostart.h
    ${CMAKE_SOURCE_DIR}/common/memory.h
    ${CMAKE_SOURCE_DIR}/common/powerstate.h
    ${CMAKE_SOURCE_DIR}/common/wifisignal.h
)

qt_add_executable(zirah-doctor
    app/main.cpp
    ${ZIRAH_DOCTOR_CORE}
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/sysfacts.cpp ${CMAKE_SOURCE_DIR}/common/sysfacts.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/viruscheck.cpp ${CMAKE_SOURCE_DIR}/common/viruscheck.h ${CMAKE_SOURCE_DIR}/common/once.h
    ${CMAKE_SOURCE_DIR}/common/audiocontrol.cpp ${CMAKE_SOURCE_DIR}/common/audiocontrol.h
    # This computer (board PcCheck): Wi-Fi (iwd), Bluetooth (BlueZ) and the radio switches,
    # the screen's lamp, Clocks' wake helper for the sleep try, the stick
    ${CMAKE_SOURCE_DIR}/common/netcontrol.cpp ${CMAKE_SOURCE_DIR}/common/netcontrol.h
    ${CMAKE_SOURCE_DIR}/common/btcontrol.cpp ${CMAKE_SOURCE_DIR}/common/btcontrol.h
    ${CMAKE_SOURCE_DIR}/earbuds/core/models.cpp ${CMAKE_SOURCE_DIR}/earbuds/core/models.h   # (it knows earbuds when it sees them)
    ${CMAKE_SOURCE_DIR}/common/radioswitch.h ${CMAKE_SOURCE_DIR}/common/backlight.h ${CMAKE_SOURCE_DIR}/common/onstick.h
    ${CMAKE_SOURCE_DIR}/clocks/common/clockswire.h
)
set_source_files_properties(app/DoctorLook.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set(ZIRAH_DOCTOR_QML
    # the frame and the parts every page uses
    Main DoctorLook DocPage DocCard StatusIcon AreaIcon BarTrack SparkLine DocCheck DocRadio ProfessorCorner Sheet SectionHead
    # Check-up: the first page, the check-up as it goes, what it found; the monthly one
    CheckupPage MonthlyPage
    # Space: the three piles and the review sheet; exact copies; temporary files; the Doctor's log
    SpacePage ReviewSheet CopiesPage TempsPage LogPage
    # Speed ("Why is it slow?") and Start-up
    SpeedPage StartupPage
    # Safety, Updates & repair, Disk & battery, Internet & sound
    SafetyPage RepairPage HealthPage InternetPage
    # A repair shop's (Lend it safely, board LendDesktop): Hardware and its tests, Drivers, Firmware
    HardwarePage HwTile KeyMap KeyTestWindow ScreenTestWindow SoundSheet ShopPill AddonRow FirmwareRow DriversPage FirmwarePage
    # This computer: "Will Zirah work on this computer?" (board PcCheck), on the install stick too
    ComputerPage)
foreach(qml IN LISTS ZIRAH_DOCTOR_QML)
    set_source_files_properties(app/${qml}.qml PROPERTIES QT_RESOURCE_ALIAS ${qml}.qml)
    list(APPEND ZIRAH_DOCTOR_QML_FILES app/${qml}.qml)
endforeach()
qt_add_qml_module(zirah-doctor
    URI Zirah.Doctor
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES ${ZIRAH_DOCTOR_QML_FILES}
    SOURCES
        app/doctorapp.cpp app/doctorapp.h
        app/area.cpp app/area.h
        app/checkup.cpp app/checkup.h
        app/monthly.cpp app/monthly.h
        app/logbook.cpp app/logbook.h
        app/space.cpp app/space.h
        app/copies.cpp app/copies.h
        app/temps.cpp app/temps.h
        app/speed.cpp app/speed.h
        app/startup.cpp app/startup.h
        app/safety.cpp app/safety.h
        app/virus.cpp app/virus.h
        app/repair.cpp app/repair.h
        app/health.cpp app/health.h
        app/internet.cpp app/internet.h
        app/shop.cpp app/shop.h
        app/hardware.cpp app/hardware.h
        app/shopdrivers.cpp app/shopdrivers.h
        app/shopfirmware.cpp app/shopfirmware.h ${CMAKE_SOURCE_DIR}/firmware/fwupdbus.h
        app/thiscomputer.cpp app/thiscomputer.h
        ${ZIRAH_LEND_CLIENT}
)
target_include_directories(zirah-doctor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/app ${CMAKE_CURRENT_SOURCE_DIR}/core
                           ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/language ${CMAKE_SOURCE_DIR}/diskhealth
                           ${CMAKE_SOURCE_DIR}/firmware ${CMAKE_SOURCE_DIR}/clocks/common ${ZIRAH_LEND_INCLUDES})
target_link_libraries(zirah-doctor PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Concurrent Qt6::Network
    zirahuiplugin
)
target_compile_options(zirah-doctor PRIVATE -Wall -Wextra)
install(TARGETS zirah-doctor RUNTIME DESTINATION bin)
install(FILES org.zirah.Doctor.desktop DESTINATION share/applications)
# The monthly check-up (off until the person turns it on: user-preset 70-zirah)
# and the note of each start's time
install(FILES zirah-doctor-monthly.service zirah-doctor-monthly.timer zirah-doctor-starts.service zirah-doctor-starts.timer
        DESTINATION lib/systemd/user)

# The few system changes: a start that waits for a drive that's gone; on the install
# stick, the check of this computer kept on the stick (check-*)
add_executable(zirah-doctor-helper helper/doctor-helper.cpp ${CMAKE_SOURCE_DIR}/admin/helperutil.h ${CMAKE_SOURCE_DIR}/common/checkid.h)
target_include_directories(zirah-doctor-helper PRIVATE ${CMAKE_SOURCE_DIR}/admin)
target_compile_options(zirah-doctor-helper PRIVATE -Wall -Wextra)
install(TARGETS zirah-doctor-helper RUNTIME DESTINATION libexec/zirah)
install(FILES org.zirah.doctor.policy DESTINATION share/polkit-1/actions)

# Tests (not installed): make tests APP=doctor
qt_add_executable(zirah-doctor-tests EXCLUDE_FROM_ALL
    tests/main.cpp
    tests/tst_log.cpp tests/tst_space.cpp tests/tst_speed.cpp tests/tst_around.cpp tests/tst_pc.cpp
    ${ZIRAH_DOCTOR_CORE}
)
target_include_directories(zirah-doctor-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/diskhealth)
target_link_libraries(zirah-doctor-tests PRIVATE Qt6::Core Qt6::DBus Qt6::Concurrent Qt6::Test)
target_compile_options(zirah-doctor-tests PRIVATE -Wall -Wextra)
