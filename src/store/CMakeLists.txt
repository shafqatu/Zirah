# Zirah Store: apps from Flathub on Flatpak (libflatpak), each in its own
# walls, in the desktop's look (Qt Quick, no GTK or KDE). Checked publishers
# only (the remote "flathub" with Flathub's verified subset); community apps
# behind a switch (the remote "flathub-community"). Installs once for every
# account, in /var/lib/flatpak on the data partition.
#
#   /usr/bin/zirah-store                 the app (org.zirah.Store on the session bus)
#   /usr/libexec/zirah-store-helper      root helper: checked apps, updates, going back (no password)
#   /usr/libexec/zirah-store-admin       root helper: community apps, removing, the switch (administrator)
#   /usr/libexec/zirah-store-keys        refreshes Flathub's key from the image
#   share/zirah/store/flathub.flatpakrepo   Flathub's remote file (with its signing key)
#   zirah-flathub.service                adds Flathub (checked subset) at start
#   zirah-store-update.{service,timer}   updates in the background, never on a metered network
#   org.zirah.store.policy, 10-zirah-flatpak.rules   who may do what (Flatpak's own CLI asks)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FLATPAK REQUIRED IMPORTED_TARGET flatpak)
find_package(Qt6 REQUIRED COMPONENTS Network Concurrent)

qt_add_executable(zirah-store
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    # Wayland and typing switches for Chromium-based and Electron apps it installs
    ${CMAKE_SOURCE_DIR}/common/chromiumflags.cpp ${CMAKE_SOURCE_DIR}/common/chromiumflags.h
)
set_source_files_properties(Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# While this computer is lent (src/lend): a borrower's apps go into their own space
include(${CMAKE_SOURCE_DIR}/lend/sources.cmake)
qt_add_qml_module(zirah-store
    URI Zirah.Store
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES
        Main.qml
        Look.qml
        Sidebar.qml
        SideRow.qml
        AppTile.qml
        AppCard.qml
        Label.qml
        Stars.qml
        ProgressLine.qml
        Shot.qml
        HomePage.qml
        ListPage.qml
        AppPage.qml
        WallsDrawing.qml
        RiskyDialog.qml
        InstalledPage.qml
        InstalledRow.qml
        UpdatesPage.qml
        SettingsPage.qml
        NoInstalls.qml
        GamesHero.qml
        GetSteamSheet.qml
    SOURCES
        store.cpp store.h
        appstream.cpp appstream.h
        walls.cpp walls.h
        flatpakdata.cpp flatpakdata.h
        ${ZIRAH_LEND_CLIENT}
)
target_include_directories(zirah-store PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR} ${ZIRAH_LEND_INCLUDES})
target_link_libraries(zirah-store PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Network Qt6::Concurrent
    PkgConfig::FLATPAK
    zirahuiplugin
)
target_compile_options(zirah-store PRIVATE -Wall -Wextra)
install(TARGETS zirah-store RUNTIME DESTINATION bin)

# The root helpers: one source, two programs (pkexec ties each to its action)
foreach(helper zirah-store-helper zirah-store-admin)
    add_executable(${helper} helper/helper.cpp)
    target_link_libraries(${helper} PRIVATE Qt6::Core PkgConfig::FLATPAK)
    target_include_directories(${helper} PRIVATE ${CMAKE_SOURCE_DIR}/common)   # powerstate.h
    target_compile_options(${helper} PRIVATE -Wall -Wextra)
    install(TARGETS ${helper} RUNTIME DESTINATION libexec)
endforeach()
target_compile_definitions(zirah-store-admin PRIVATE STORE_ADMIN)

install(PROGRAMS data/zirah-store-keys DESTINATION libexec)
install(FILES data/flathub.flatpakrepo DESTINATION share/zirah/store)
install(FILES data/org.zirah.Store.desktop DESTINATION share/applications)
install(FILES data/org.zirah.Store.service DESTINATION share/dbus-1/services)
install(FILES data/org.zirah.store.policy DESTINATION share/polkit-1/actions)
install(FILES data/10-zirah-flatpak.rules DESTINATION share/polkit-1/rules.d)
install(FILES data/zirah-flathub.service data/zirah-store-update.service data/zirah-store-update.timer
        DESTINATION lib/systemd/system)
# Walled in (0.9.9, docs/design.md "Services walled in")
install(FILES data/zirah-flathub.service.d/50-zirah-hardening.conf DESTINATION lib/systemd/system/zirah-flathub.service.d)
install(FILES data/zirah-store-update.service.d/50-zirah-hardening.conf DESTINATION lib/systemd/system/zirah-store-update.service.d)
