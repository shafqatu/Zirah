# Lockers: containers and Linux boxes with Podman, rootless, in the
# desktop's look (Qt Quick, no GTK or KDE). Talks to Podman's API on its
# socket for what is there (live), runs podman and docker-compose for
# changes. A terminal inside a container or box opens in Ferrix Terminal.
# Virtual machines: QEMU run as you
# (ferrix-vm, in the user unit ferrix-vm@NAME.service), their windows a
# client of QEMU's D-Bus display (GIO's D-Bus, sound with Qt Multimedia).
find_package(PkgConfig REQUIRED)
pkg_check_modules(LOCKERS_GIO REQUIRED IMPORTED_TARGET gio-2.0 gio-unix-2.0)
find_package(Qt6 REQUIRED COMPONENTS Network Multimedia)

qt_add_executable(ferrix-lockers
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/ferrixapp.cpp ${CMAKE_SOURCE_DIR}/common/ferrixapp.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/rowsmodel.cpp ${CMAKE_SOURCE_DIR}/common/rowsmodel.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
)
set_source_files_properties(Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(ferrix-lockers
    URI Ferrix.Lockers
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
        WallsMini.qml
        NewBox.qml
        BoxPage.qml
        VmsPage.qml
        VmPage.qml
        NewVm.qml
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
)
target_include_directories(ferrix-lockers PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ferrix-lockers PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Network Qt6::Multimedia
    PkgConfig::LOCKERS_GIO util crypt
    ferrixuiplugin
)
install(TARGETS ferrix-lockers RUNTIME DESTINATION bin)
install(PROGRAMS ferrix-box DESTINATION bin)
# A box's own X server for apps that only draw with X11 (ferrix-box starts it)
install(PROGRAMS ferrix-box-x11 DESTINATION libexec/ferrix)

# Commands typed in Ferrix Terminal that a Linux box has and Ferrix doesn't
# (boxanswers.h): the program that answers them, and `box`, its name for people
qt_add_executable(ferrix-box-commands boxcmd.cpp boxanswers.cpp boxanswers.h boxindex.cpp boxindex.h boxfolder.cpp boxfolder.h boxpm.h
    boxuse.cpp boxuse.h)
target_include_directories(ferrix-box-commands PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ferrix-box-commands PRIVATE Qt6::Core)
install(TARGETS ferrix-box-commands RUNTIME DESTINATION libexec/ferrix)
install(CODE "file(CREATE_LINK ../libexec/ferrix/ferrix-box-commands \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/bin/box\" SYMBOLIC)")
find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(ferrix-boxanswers-tests EXCLUDE_FROM_ALL tests/tst_boxanswers.cpp boxanswers.cpp boxanswers.h)
target_include_directories(ferrix-boxanswers-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ferrix-boxanswers-tests PRIVATE Qt6::Core Qt6::Test)
# Where Back goes (trail.js, read from here as the window reads it)
add_executable(ferrix-lockerstrail-tests EXCLUDE_FROM_ALL tests/tst_lockerstrail.cpp)
target_compile_definitions(ferrix-lockerstrail-tests PRIVATE TRAIL_JS="${CMAKE_CURRENT_SOURCE_DIR}/trail.js")
target_link_libraries(ferrix-lockerstrail-tests PRIVATE Qt6::Core Qt6::Qml Qt6::Test)
# What "Find" in a box shows
add_executable(ferrix-boxfind-tests EXCLUDE_FROM_ALL tests/tst_boxfind.cpp boxfind.cpp boxfind.h boxpm.h)
target_include_directories(ferrix-boxfind-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ferrix-boxfind-tests PRIVATE Qt6::Core Qt6::Test)

# The Debian apps box and the Fedora box, which software packages install
# into (the Installer, Control Panel › Software, the shell's uninstall and a
# daily user timer use it; see appsbox.cpp)
qt_add_executable(ferrix-apps-box appsbox.cpp boxremove.cpp boxremove.h boxpm.h boxuse.cpp boxuse.h registry.cpp registry.h unixhttp.cpp unixhttp.h
    # Chromium-based and Electron apps get Wayland and typing switches (chromiumflags.h)
    ${CMAKE_SOURCE_DIR}/common/chromiumflags.cpp ${CMAKE_SOURCE_DIR}/common/chromiumflags.h)
target_include_directories(ferrix-apps-box PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(ferrix-apps-box PRIVATE Qt6::Core Qt6::Network Qt6::DBus)
install(TARGETS ferrix-apps-box RUNTIME DESTINATION libexec/ferrix)
add_executable(ferrix-boxremove-tests EXCLUDE_FROM_ALL tests/tst_boxremove.cpp boxremove.cpp boxremove.h boxpm.h)
target_include_directories(ferrix-boxremove-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ferrix-boxremove-tests PRIVATE Qt6::Core Qt6::Test)
install(FILES ferrix-apps-box-update.service ferrix-apps-box-update.timer DESTINATION lib/systemd/user)
install(FILES org.ferrix.Lockers.desktop DESTINATION share/applications)

# Starting one virtual machine: its helpers (swtpm, virtiofsd, passt), then
# QEMU itself, as the person, in the user unit ferrix-vm@NAME.service
qt_add_executable(ferrix-vm vmrunner.cpp vmconfig.cpp vmconfig.h)
target_include_directories(ferrix-vm PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ferrix-vm PRIVATE Qt6::Core)
install(TARGETS ferrix-vm RUNTIME DESTINATION libexec/ferrix)
install(FILES ferrix-vm@.service DESTINATION lib/systemd/user)

# Giving USB devices to a virtual machine: a small system service opens the
# device after polkit says the person at the computer asked (vmusb.cpp). It
# also turns hardware access for Linux boxes on or off for the computer
# (/etc/ferrix/devboards; its path unit applies it to devices plugged in now)
# The person's answer comes only from the kernel-protected shell (src/capture/capture.h)
add_executable(ferrix-vm-usb vmusb.cpp
    ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/capture/trust.hpp
    ${CMAKE_SOURCE_DIR}/common/protectedcaller.cpp ${CMAKE_SOURCE_DIR}/common/protectedcaller.h)
target_link_libraries(ferrix-vm-usb PRIVATE Qt6::Core Qt6::DBus)
install(TARGETS ferrix-vm-usb RUNTIME DESTINATION libexec/ferrix)
install(FILES ferrix-vm-usb.service ferrix-devboards.path ferrix-devboards-apply.service DESTINATION lib/systemd/system)
install(FILES org.ferrix.VmUsb.conf DESTINATION share/dbus-1/system.d)
install(FILES org.ferrix.VmUsb.service DESTINATION share/dbus-1/system-services)
install(FILES org.ferrix.lockers.policy DESTINATION share/polkit-1/actions)

# Boxes with "Stop when I'm not using it" on: a small user agent stops them
# once nothing of the person's has run in them for a while (boxidle.cpp;
# what counts is boxuse.h's, shared with the apps boxes' update)
qt_add_executable(ferrix-box-idle boxidle.cpp boxuse.cpp boxuse.h)
target_include_directories(ferrix-box-idle PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ferrix-box-idle PRIVATE Qt6::Core)
install(TARGETS ferrix-box-idle RUNTIME DESTINATION libexec/ferrix)
install(FILES ferrix-box-idle.service ferrix-box-idle.path DESTINATION lib/systemd/user)
find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(ferrix-boxuse-tests EXCLUDE_FROM_ALL tests/tst_boxuse.cpp boxuse.cpp boxuse.h)
target_include_directories(ferrix-boxuse-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ferrix-boxuse-tests PRIVATE Qt6::Core Qt6::Test)

# USB, JTAG and serial devices in Linux boxes: udev marks debug probes, JTAG
# cables, programmers, logic analysers and USB serial ports (and gives the
# person at the computer access while /etc/ferrix/devboards exists); a user
# agent puts them into the boxes that have the switch on, also when they are
# plugged in later, and takes them out again (boxdevices.cpp, nsbind.cpp)
# Lockers' copies in Ferrix Backup (ferrix-lockers backup|copies|restore,
# which ferrix-lockers hands to this program): see copy/copytool.h
find_package(Qt6 REQUIRED COMPONENTS DBus)
qt_add_executable(ferrix-lockers-copy copy/main.cpp copy/copytool.h copy/common.cpp copy/copy.cpp copy/putback.cpp
    copy/copyplan.cpp copy/copyplan.h copy/nbd.cpp copy/nbd.h copy/guestagent.cpp copy/guestagent.h
    qmp.cpp qmp.h vmconfig.cpp vmconfig.h
    ${CMAKE_SOURCE_DIR}/backup/backupcore.cpp ${CMAKE_SOURCE_DIR}/backup/backupcore.h)
target_include_directories(ferrix-lockers-copy PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/copy ${CMAKE_SOURCE_DIR}/backup
    ${CMAKE_SOURCE_DIR}/common)   # drivemounts.h, for backupcore.cpp
target_link_libraries(ferrix-lockers-copy PRIVATE Qt6::Core Qt6::Network Qt6::DBus)
install(TARGETS ferrix-lockers-copy RUNTIME DESTINATION libexec/ferrix)
install(FILES ferrix-lockers-wait.service ferrix-lockers-wait.timer DESTINATION lib/systemd/user)
add_executable(ferrix-copyplan-tests EXCLUDE_FROM_ALL tests/tst_copyplan.cpp copy/copyplan.cpp copy/copyplan.h)
target_include_directories(ferrix-copyplan-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/copy)
target_link_libraries(ferrix-copyplan-tests PRIVATE Qt6::Core Qt6::Test)

qt_add_executable(ferrix-box-devices boxdevices.cpp nsbind.cpp nsbind.h unixhttp.cpp unixhttp.h)
target_include_directories(ferrix-box-devices PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ferrix-box-devices PRIVATE Qt6::Core Qt6::Network)
install(TARGETS ferrix-box-devices RUNTIME DESTINATION libexec/ferrix)
install(FILES ferrix-box-devices.service ferrix-box-devices.path DESTINATION lib/systemd/user)
install(FILES 70-ferrix-devboards.rules DESTINATION lib/udev/rules.d)
