# Lockers: containers and Linux boxes with Podman, rootless, in the
# desktop's look (Qt Quick, no GTK or KDE). Talks to Podman's API on its
# socket for what is there (live), runs podman and docker-compose for
# changes. A terminal inside a container or box opens in Zirah Terminal.
# Virtual machines: QEMU run as you
# (zirah-vm, in the user unit zirah-vm@NAME.service), their windows a
# client of QEMU's D-Bus display (GIO's D-Bus, sound with Qt Multimedia).
find_package(PkgConfig REQUIRED)
pkg_check_modules(LOCKERS_GIO REQUIRED IMPORTED_TARGET gio-2.0 gio-unix-2.0)
find_package(Qt6 REQUIRED COMPONENTS Network Multimedia)

qt_add_executable(zirah-lockers
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/rowsmodel.cpp ${CMAKE_SOURCE_DIR}/common/rowsmodel.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/sysfacts.cpp ${CMAKE_SOURCE_DIR}/common/sysfacts.h
)
set_source_files_properties(Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
include(${CMAKE_SOURCE_DIR}/lend/sources.cmake)
qt_add_qml_module(zirah-lockers
    URI Zirah.Lockers
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES
        Main.qml
        Look.qml
        Sidebar.qml
        PageHeader.qml
        Section.qml
        Tile.qml
        Spark.qml
        Pill.qml
        IconButton.qml
        Shape2.qml
        AllPage.qml
        ItemRow.qml
        ImagesPage.qml
        DataPage.qml
        NewContainer.qml
        ProjectsPage.qml
        DetailPage.qml
        WallsView.qml
        NewBox.qml
        BoxPage.qml
        BoxPanel.qml
        VmsPage.qml
        VmPage.qml
        NewVm.qml
        # While this computer is lent to a child, or without new apps (src/lend)
        LentPage.qml
        VmWindow.qml
        VmSharePanel.qml
        VmPicture.qml
        VmResources.qml
        VmWalls.qml
        DiscsPage.qml
        CopiesPage.qml
        CopiesTab.qml
        PutBackSheet.qml
        CommandsPage.qml
        WhoAnswers.qml
        WhoTile.qml
        AddonCard.qml
        trail.js
    SOURCES
        engine.cpp engine.h
        boxes.cpp boxes.h
        boxesdoors.cpp
        aiapps.cpp aiapps.h
        boxfind.cpp boxfind.h
        logstream.cpp logstream.h
        registry.cpp registry.h
        unixhttp.cpp unixhttp.h
        vms.cpp vms.h
        qmp.cpp qmp.h
        vmconfig.cpp vmconfig.h
        vmscreen.cpp vmscreen.h
        copies.cpp copies.h
        boxanswers.cpp boxanswers.h boxpm.h
        boxfolder.cpp boxfolder.h
        commands.cpp commands.h
        doorsrules.cpp doorsrules.h
        lent.h ${ZIRAH_LEND_CLIENT}
)
target_include_directories(zirah-lockers PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR} ${ZIRAH_LEND_INCLUDES})
target_link_libraries(zirah-lockers PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Network Qt6::Multimedia
    PkgConfig::LOCKERS_GIO util crypt
    zirahuiplugin
)
install(TARGETS zirah-lockers RUNTIME DESTINATION bin)
install(PROGRAMS zirah-box DESTINATION bin)
# A box's own X server for apps that only draw with X11 (zirah-box starts it)
install(PROGRAMS zirah-box-x11 DESTINATION libexec/zirah)
# Starts a box or a container in a unit of its own (everything that starts one does)
install(PROGRAMS zirah-locker-start DESTINATION libexec/zirah)

# Commands typed in Zirah Terminal that a Linux box has and Zirah doesn't
# (boxanswers.h): the program that answers them, and `box`, its name for people
qt_add_executable(zirah-box-commands boxcmd.cpp boxanswers.cpp boxanswers.h boxindex.cpp boxindex.h boxfolder.cpp boxfolder.h boxpm.h
    boxuse.cpp boxuse.h)
target_include_directories(zirah-box-commands PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-box-commands PRIVATE Qt6::Core)
install(TARGETS zirah-box-commands RUNTIME DESTINATION libexec/zirah)
install(CODE "file(CREATE_LINK ../libexec/zirah/zirah-box-commands \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/bin/box\" SYMBOLIC)")
find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(zirah-boxanswers-tests EXCLUDE_FROM_ALL tests/tst_boxanswers.cpp boxanswers.cpp boxanswers.h)
target_include_directories(zirah-boxanswers-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-boxanswers-tests PRIVATE Qt6::Core Qt6::Test)
# Where Back goes (trail.js, read from here as the window reads it)
add_executable(zirah-lockerstrail-tests EXCLUDE_FROM_ALL tests/tst_lockerstrail.cpp)
target_compile_definitions(zirah-lockerstrail-tests PRIVATE TRAIL_JS="${CMAKE_CURRENT_SOURCE_DIR}/trail.js")
target_link_libraries(zirah-lockerstrail-tests PRIVATE Qt6::Core Qt6::Qml Qt6::Test)
# What "Find" in a box shows
add_executable(zirah-boxfind-tests EXCLUDE_FROM_ALL tests/tst_boxfind.cpp boxfind.cpp boxfind.h boxpm.h)
target_include_directories(zirah-boxfind-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-boxfind-tests PRIVATE Qt6::Core Qt6::Test)

# The Debian apps box and the Fedora box, which software packages install
# into (the Installer, Control Panel › Software, the shell's uninstall and a
# daily user timer use it; see appsbox.cpp)
qt_add_executable(zirah-apps-box appsbox.cpp boxremove.cpp boxremove.h boxpm.h boxuse.cpp boxuse.h registry.cpp registry.h unixhttp.cpp unixhttp.h
    # Box apps' kinds of link, for "Apps in your Linux boxes" (the doors)
    doorsrules.cpp doorsrules.h
    # Chromium-based and Electron apps get Wayland and typing switches (chromiumflags.h)
    ${CMAKE_SOURCE_DIR}/common/chromiumflags.cpp ${CMAKE_SOURCE_DIR}/common/chromiumflags.h)
target_include_directories(zirah-apps-box PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-apps-box PRIVATE Qt6::Core Qt6::Network Qt6::DBus)
install(TARGETS zirah-apps-box RUNTIME DESTINATION libexec/zirah)
add_executable(zirah-boxremove-tests EXCLUDE_FROM_ALL tests/tst_boxremove.cpp boxremove.cpp boxremove.h boxpm.h)
target_include_directories(zirah-boxremove-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-boxremove-tests PRIVATE Qt6::Core Qt6::Test)
install(FILES zirah-apps-box-update.service zirah-apps-box-update.timer DESTINATION lib/systemd/user)
install(FILES org.zirah.Lockers.desktop DESTINATION share/applications)

# Starting one virtual machine: its helpers (swtpm, virtiofsd, passt), then
# QEMU itself, as the person, in the user unit zirah-vm@NAME.service
qt_add_executable(zirah-vm vmrunner.cpp vmconfig.cpp vmconfig.h)
target_include_directories(zirah-vm PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-vm PRIVATE Qt6::Core)
install(TARGETS zirah-vm RUNTIME DESTINATION libexec/zirah)
install(FILES zirah-vm@.service DESTINATION lib/systemd/user)

# Giving USB devices to a virtual machine: a small system service opens the
# device after polkit says the person at the computer asked (vmusb.cpp). It
# also turns hardware access for Linux boxes on or off for the computer
# (/etc/zirah/devboards; its path unit applies it to devices plugged in now)
# The person's answer comes only from the kernel-protected shell (src/capture/capture.h)
add_executable(zirah-vm-usb vmusb.cpp
    ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/capture/trust.hpp
    ${CMAKE_SOURCE_DIR}/common/protectedcaller.cpp ${CMAKE_SOURCE_DIR}/common/protectedcaller.h ${CMAKE_SOURCE_DIR}/common/buscaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.h)
target_link_libraries(zirah-vm-usb PRIVATE Qt6::Core Qt6::DBus)
install(TARGETS zirah-vm-usb RUNTIME DESTINATION libexec/zirah)
install(FILES zirah-vm-usb.service zirah-devboards.path zirah-devboards-apply.service DESTINATION lib/systemd/system)
install(FILES org.zirah.VmUsb.conf DESTINATION share/dbus-1/system.d)
install(FILES org.zirah.VmUsb.service DESTINATION share/dbus-1/system-services)
install(FILES org.zirah.lockers.policy DESTINATION share/polkit-1/actions)

# Boxes with "Stop when I'm not using it" on: a small user agent stops them
# once nothing of the person's has run in them for a while (boxidle.cpp;
# what counts is boxuse.h's, shared with the apps boxes' update)
qt_add_executable(zirah-box-idle boxidle.cpp boxuse.cpp boxuse.h)
target_include_directories(zirah-box-idle PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-box-idle PRIVATE Qt6::Core)
install(TARGETS zirah-box-idle RUNTIME DESTINATION libexec/zirah)
install(FILES zirah-box-idle.service zirah-box-idle.path DESTINATION lib/systemd/user)
find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(zirah-boxuse-tests EXCLUDE_FROM_ALL tests/tst_boxuse.cpp boxuse.cpp boxuse.h)
target_include_directories(zirah-boxuse-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-boxuse-tests PRIVATE Qt6::Core Qt6::Test)

# USB, JTAG and serial devices in Linux boxes: udev marks debug probes, JTAG
# cables, programmers, logic analysers and USB serial ports (and gives the
# person at the computer access while /etc/zirah/devboards exists); a user
# agent puts them into the boxes that have the switch on, also when they are
# plugged in later, and takes them out again (boxdevices.cpp, nsbind.cpp)
# Lockers' copies in Zirah Backup (zirah-lockers backup|copies|restore,
# which zirah-lockers hands to this program): see copy/copytool.h
find_package(Qt6 REQUIRED COMPONENTS DBus)
qt_add_executable(zirah-lockers-copy copy/main.cpp copy/copytool.h copy/common.cpp copy/copy.cpp copy/putback.cpp
    copy/copyplan.cpp copy/copyplan.h copy/nbd.cpp copy/nbd.h copy/guestagent.cpp copy/guestagent.h
    qmp.cpp qmp.h vmconfig.cpp vmconfig.h
    ${CMAKE_SOURCE_DIR}/backup/backupcore.cpp ${CMAKE_SOURCE_DIR}/backup/backupcore.h)
target_include_directories(zirah-lockers-copy PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/copy ${CMAKE_SOURCE_DIR}/backup
    ${CMAKE_SOURCE_DIR}/common)   # drivemounts.h, for backupcore.cpp
target_link_libraries(zirah-lockers-copy PRIVATE Qt6::Core Qt6::Network Qt6::DBus)
install(TARGETS zirah-lockers-copy RUNTIME DESTINATION libexec/zirah)
install(FILES zirah-lockers-wait.service zirah-lockers-wait.timer DESTINATION lib/systemd/user)
add_executable(zirah-copyplan-tests EXCLUDE_FROM_ALL tests/tst_copyplan.cpp copy/copyplan.cpp copy/copyplan.h)
target_include_directories(zirah-copyplan-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/copy)
target_link_libraries(zirah-copyplan-tests PRIVATE Qt6::Core Qt6::Test)

# The doors in the Linux boxes' walls (boxdoors.cpp; 0.9.7): web links out to the
# person's browser, sign-ins back to the app that asked (a return port for one
# sign-in, the box apps' own kinds of link through "Apps in your Linux boxes"),
# and a session bus of each box's own, where Zirah's keyring answers for that
# box alone. A user service started when zirah-box first asks; the box's
# xdg-open (boxopen.c, static: boxes have any Linux) is its other end.
enable_language(C)
qt_add_executable(zirah-box-doors boxdoors.cpp doorsrules.cpp doorsrules.h doorsnet.cpp doorsnet.h nsbind.cpp nsbind.h
    boxanswers.cpp boxanswers.h
    ${CMAKE_SOURCE_DIR}/open/launch.cpp ${CMAKE_SOURCE_DIR}/open/launch.h
    ${CMAKE_SOURCE_DIR}/common/buscaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.h)
target_include_directories(zirah-box-doors PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/open ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-box-doors PRIVATE Qt6::Core Qt6::Network Qt6::DBus)
install(TARGETS zirah-box-doors RUNTIME DESTINATION libexec/zirah)
install(FILES zirah-box-doors.service DESTINATION lib/systemd/user)
install(FILES org.zirah.BoxDoors.service DESTINATION share/dbus-1/services)
install(FILES box-bus.conf zirah-box-browser.desktop DESTINATION share/zirah/lockers)
add_executable(zirah-box-open boxopen.c)
set_target_properties(zirah-box-open PROPERTIES AUTOMOC OFF)
target_compile_options(zirah-box-open PRIVATE -Os -Wall -Wextra)
# Static but position-independent (0.9.8), and with no library search path (0.9.11)
zirah_static_pie(zirah-box-open)
install(TARGETS zirah-box-open RUNTIME DESTINATION libexec/zirah)
# The Calculator for AI tools (0.9.8): the box-side bridge to the Calculator's
# door, as zirah-calculator-mcp and zirah-calculator in each running box
add_executable(zirah-box-calculator boxcalc.c)
set_target_properties(zirah-box-calculator PROPERTIES AUTOMOC OFF)
target_compile_options(zirah-box-calculator PRIVATE -Os -Wall -Wextra)
# Static but position-independent (0.9.8), and with no library search path (0.9.11)
zirah_static_pie(zirah-box-calculator)
install(TARGETS zirah-box-calculator RUNTIME DESTINATION libexec/zirah)
# Setting the Calculator up in a box's AI apps (aiapps.h): only Zirah's own entry, kept safe from the box's links
add_executable(zirah-aiapps-tests EXCLUDE_FROM_ALL tests/tst_aiapps.cpp aiapps.cpp aiapps.h)
target_include_directories(zirah-aiapps-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-aiapps-tests PRIVATE Qt6::Core Qt6::Test)
# What may go out of a box and come back in (doorsrules.h)
add_executable(zirah-doorsrules-tests EXCLUDE_FROM_ALL tests/tst_doorsrules.cpp doorsrules.cpp doorsrules.h)
target_include_directories(zirah-doorsrules-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-doorsrules-tests PRIVATE Qt6::Core Qt6::Network Qt6::Test)

qt_add_executable(zirah-box-devices boxdevices.cpp nsbind.cpp nsbind.h unixhttp.cpp unixhttp.h)
target_include_directories(zirah-box-devices PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-box-devices PRIVATE Qt6::Core Qt6::Network)
install(TARGETS zirah-box-devices RUNTIME DESTINATION libexec/zirah)
install(FILES zirah-box-devices.service zirah-box-devices.path DESTINATION lib/systemd/user)
install(FILES 70-zirah-devboards.rules DESTINATION lib/udev/rules.d)
