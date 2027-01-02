# Zirah Control Panel: every setting in one window, in the desktop's look
# (Qt Quick, no GTK or KDE).
qt_add_executable(zirah-control-panel
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/sysfacts.cpp ${CMAKE_SOURCE_DIR}/common/sysfacts.h
    ${CMAKE_SOURCE_DIR}/common/wallpapers.cpp ${CMAKE_SOURCE_DIR}/common/wallpapers.h
)
# "Check for viruses" lends its pictures and cards (src/viruscheck/window)
set(ZIRAH_VIRUS_SHARED)
foreach(qml IN ITEMS VirusLook VirusArt VirusPath VirusBug VirusPage HeroCard PlainCard IconBox TwoLines ProgressLine LinkText)
    set_source_files_properties(${CMAKE_SOURCE_DIR}/viruscheck/window/${qml}.qml PROPERTIES QT_RESOURCE_ALIAS ${qml}.qml)
    list(APPEND ZIRAH_VIRUS_SHARED ${CMAKE_SOURCE_DIR}/viruscheck/window/${qml}.qml)
endforeach()
set_source_files_properties(${CMAKE_SOURCE_DIR}/viruscheck/window/VirusLook.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# The professor's weekly report (src/report): its page under Notifications
include(${CMAKE_SOURCE_DIR}/report/sources.cmake)
target_include_directories(zirah-control-panel PRIVATE ${ZIRAH_REPORT_INCLUDES})
qt_add_resources(zirah-control-panel "weekly_services" PREFIX "/netmonitor" BASE ${CMAKE_SOURCE_DIR}/netmonitor/data FILES ${CMAKE_SOURCE_DIR}/netmonitor/data/services.json)
# Travel (src/travel): its page
include(${CMAKE_SOURCE_DIR}/travel/sources.cmake)
target_include_directories(zirah-control-panel PRIVATE ${ZIRAH_TRAVEL_INCLUDES})
# Problem reports (src/problems): their card under Privacy, with the sheet of what's
# sent by itself (the client by path: report/core has a store.h too)
include(${CMAKE_SOURCE_DIR}/problems/sources.cmake)
target_include_directories(zirah-control-panel PRIVATE ${CMAKE_SOURCE_DIR}/problems/client)
# Help from a friend (src/friend): its card under Sharing, its visits in Security Center
include(${CMAKE_SOURCE_DIR}/friend/sources.cmake)
target_include_directories(zirah-control-panel PRIVATE ${CMAKE_SOURCE_DIR}/friend ${CMAKE_SOURCE_DIR}/friend/panel ${CMAKE_SOURCE_DIR}/language)
# Lend it safely (src/lend/CONTRACT.md): Security Center › Lending reads the record (the Lend singleton)
include(${CMAKE_SOURCE_DIR}/lend/sources.cmake)
target_include_directories(zirah-control-panel PRIVATE ${ZIRAH_LEND_INCLUDES})
qt_add_qml_module(zirah-control-panel
    URI Zirah.ControlPanel
    VERSION 1.0
    QML_FILES
        Main.qml
        Items.js
        Tile.qml
        TopBarCard.qml
        # Widgets & plugins (src/widgets/CONTRACT.md): the list, the scripts switch, the editor
        WidgetsPage.qml
        WidgetEditor.qml
        WidgetKeys.qml
        Home.qml
        Nav.qml
        TitleTool.qml
        TitlePill.qml
        PageHeader.qml
        PickerPopup.qml
        AppearancePage.qml
        WindowGlassCard.qml
        FontsPage.qml
        EnvPage.qml
        HardwarePage.qml
        DriversPage.qml
        SecurityPage.qml
        SoftwarePage.qml
        # Software › Windows apps (src/windows/CONTRACT.md): the home's card and
        # tiles, one app's page, and the pictures they share
        SoftwareWindows.qml
        SoftwareWindowsApp.qml
        WinFrame.qml
        WinIcon.qml
        DisplaysPage.qml
        AboutPage.qml
        WallpaperPage.qml
        WallpaperAbout.qml
        CertificatesPage.qml
        PlannedPage.qml
        RemotePage.qml
        RemoteRules.qml
        CastingPage.qml
        SplitNote.qml
        WebAppsPage.qml
        BrowserPage.qml
        BrowserTile.qml
        NetworkPage.qml
        BluetoothPage.qml
        # Bluetooth › your earbuds: AirPods, Galaxy Buds and any other (src/earbuds; canvas board AirPods)
        BudsPage.qml
        BudsHero.qml
        BudsListening.qml
        BudsButtons.qml
        BudsMic.qml
        BudsPhone.qml
        BudsAbout.qml
        BudsConnect.qml
        BudsFinger.qml
        BudsGrid.qml
        BudsTile.qml
        SoundPage.qml
        UsersPage.qml
        # Fingerprint login: Users' fingers, the administrator's card, Hardware's reader
        FingersCard.qml
        FingerHands.qml
        FingerPrint.qml
        FingerAddSheet.qml
        FingerAdminCard.qml
        FingerReaderCard.qml
        PowerPage.qml
        OnBatteryCard.qml
        KeyboardPage.qml
        ScreenshotPage.qml
        # The everyday pages and the system ones (canvas boards "Control Panel:
        # Everyday" and "…: hardware and system"), and what they share
        Paint.js
        WorldMap.js
        PageHero.qml
        WorldMapView.qml
        DesktopPage.qml
        NotificationsPage.qml
        # Search everything: Control Panel › Search (searchcenter.h asks zirah-search)
        SearchPage.qml
        # Search › By meaning (src/meaning; the Meaning singleton asks zirah-search)
        SearchMeaning.qml
        LanguagePage.qml
        AccessibilityPage.qml
        VoicePage.qml
        # Accessibility › Typing help: sticky, slow and bounce keys (src/a11y-plugin)
        TypingHelpPage.qml
        # Accessibility › Hearing: live captions (src/captions), visual alerts, mono sound
        HearingPage.qml
        # Accessibility › Screen reader: Orca from its add-on, drawn by Zirah (src/shell/reader.cpp)
        ReaderPage.qml
        # Accessibility › On-screen keyboard: when it comes up and its size (the shell draws it)
        OskPage.qml
        # Language & Region › Typing: the ways to type (Fcitx 5) and adding one
        TypingCard.qml
        AddTypingSheet.qml
        # Spell check everywhere: Language & Region's Spelling card, Words I added, Add a language
        SpellingCard.qml
        WordsSheet.qml
        AddLanguageSheet.qml
        # Keyboard & Mouse › Typing: clipboard history and the emoji picker
        KeyTabs.qml
        KeyTypingPage.qml
        # Keyboard & Mouse › a Mac keyboard's keys and top row, and trackpad gestures
        MacKeyboardCard.qml
        KeyGlyph.qml
        GesturesCard.qml
        GestureArt.qml
        UpdatesPage.qml
        # Firmware updates: Updates & Recovery's card, the restart sheet and the drawing; Hardware's
        # firmware (fwupd's security ladder, every part's firmware); disk health in Hardware › Storage
        FirmwareArt.qml
        FirmwareCard.qml
        FirmwareSheet.qml
        HwFirmware.qml
        HwStorage.qml
        HealthChart.qml
        HealthTones.qml
        PrivacyPage.qml
        ProblemReportsCard.qml
        ${ZIRAH_PROBLEMS_SHARED_QML}
        CameraPrivacy.qml
        PrintersPage.qml
        BackupPage.qml
        VersionsCard.qml
        RestoreDialog.qml
        DialogButton.qml
        DialogField.qml
        RecoveryKeyDialog.qml
        # The disk's PIN, start-up password, level and chip (Security Center),
        # a report and resetting the computer (Updates & Recovery)
        DiskDialog.qml
        ReportDialog.qml
        ResetDialog.qml
        # Network's own pages: VPN, Hotspot, Metered networks, Data used (canvas
        # boards "VPN", "Hotspot" and "Metered networks"), and what they share
        NetFormat.js
        NetHead.qml
        NetPill.qml
        NetIconBox.qml
        NetSpark.qml
        NetGauge.qml
        NetTile.qml
        NetSheet.qml
        NetSwitchCard.qml
        NetSummary.qml
        NetThisNetwork.qml
        NetVpnPage.qml
        NetVpnOne.qml
        NetVpnNew.qml
        NetVpnPlaces.qml
        NetVpnProvider.qml
        NetVpnWork.qml
        VpnMark.qml
        VpnProviders.js
        NetVpnSheets.qml
        NetQrCamera.qml
        NetHotspotPage.qml
        NetHotspotSettings.qml
        NetMeteredPage.qml
        NetDataPage.qml
        # Post-quantum keys on a WireGuard VPN (Rosenpass) and Tailscale, the
        # add-on (canvas boards "Rosenpass" and "Tailscale")
        PqTs.js
        NetVpnHero.qml
        NetPqCard.qml
        NetPqSheets.qml
        NetPqTrouble.qml
        NetVpnPq.qml
        NetTsHero.qml
        NetTsPage.qml
        NetTsExit.qml
        NetTsReach.qml
        NetTsSignIn.qml
        # AI Assistant, its History, and Security Center's AI engine and AI log
        # (canvas boards AISetup and AIRecords); the walls picture and the
        # examples are Welcome's too
        AiPaint.js
        AiWalls.qml
        AiAsks.qml
        AiButton.qml
        AiMemBar.qml
        AiMemoryCard.qml
        AiPage.qml
        AiHistoryView.qml
        AiLog.js
        AiSecurity.qml
        AiLogView.qml
        # Security Center › Just this once: throwaway lockers (src/once/CONTRACT.md, canvas board OnceKinds)
        OncePage.qml
        OnceDetails.qml
        OnceWeek.qml
        OnceMark.qml
        OnceSummary.qml
        # Security Center › Lending: every time this computer was lent (src/lend; canvas board LendBack, "Afterwards")
        LendingPage.qml
        LendingSummary.qml
        LendingLane.qml
        LendWords.js
        # Security Center › Viruses (src/viruscheck; canvas board VirusAround), with the window's own pictures
        VirusesPage.qml
        VirusesAway.qml
        VirusesSummary.qml
        ${ZIRAH_VIRUS_SHARED}
        # Security Center › Diary (src/diary/CONTRACT.md; canvas boards LockerDiary and LockerRewind)
        DiaryPage.qml
        DiaryCrumbs.qml
        DiaryEvery.qml
        DiaryOne.qml
        DiaryBack.qml
        DiaryPart.qml
        DiarySheet.qml
        DiarySettings.qml
        DiarySummary.qml
        DiaryDoor.qml
        DiaryIcon.qml
        DiaryLook.js
        # Notifications › The professor's weekly report (src/report)
        ${ZIRAH_REPORT_PANEL_QML}
        # Travel (src/travel)
        ${ZIRAH_TRAVEL_PANEL_QML}
        ${ZIRAH_FRIEND_PANEL_QML}
        # Accounts: one list for Mail, Calendar and Contacts (zirah-pim, src/pim)
        AccountsPage.qml
        AccountsHero.qml
        AccountCard.qml
        AccountsAdd.qml
        AccountsSignIn.qml
        AccountsServer.qml
        AccountsSmall.qml
        AccountsWhere.qml
        AccountsHow.qml
        # …and its Files part: cloud drives (zirah-clouds, src/clouds)
        AccountsFiles.qml
        AccountsParts.js
        # Phones: Zirah Phone's settings (src/phone; canvas board PhoneSettings)
        PhonesPage.qml
        # Games: controllers, the button test, game mode, Will it play? (zirah-games, src/games; the Gaming board)
        GamesPage.qml
        GamesPads.qml
        GamesPadArt.qml
        GamesTest.qml
        GamesMode.qml
        GamesWill.qml
        GamesVerdict.qml
    SOURCES
        cpapp.cpp cpapp.h
        # Wallpaper › More pictures: the shelf, fetched from zirah.org (zirah-wallpaper-fetch)
        morepictures.cpp morepictures.h
        fonts.cpp fonts.h
        environment.cpp environment.h
        hardware.cpp hardware.h
        security.cpp security.h
        # Just this once: its settings, its diary and the once-lockers open now
        onceinfo.cpp onceinfo.h ${CMAKE_SOURCE_DIR}/common/once.h ${CMAKE_SOURCE_DIR}/common/packagekind.h
        ${ZIRAH_REPORT_CORE} ${ZIRAH_REPORT_CLIENT}
        ${ZIRAH_PROBLEMS_CLIENT}
        ${ZIRAH_TRAVEL_CLIENT}
        ${ZIRAH_FRIEND_VISITS} ${ZIRAH_FRIEND_PANEL}
        ${ZIRAH_LEND_CLIENT}
        # Viruses: the list, the last checks and what's locked away (zirah-virusd)
        virusinfo.cpp virusinfo.h ${CMAKE_SOURCE_DIR}/common/viruscheck.cpp ${CMAKE_SOURCE_DIR}/common/viruscheck.h
        # The diary of every locker, and its ways back (the zirah-diary command)
        diaryinfo.cpp diaryinfo.h
        fingerprints.cpp fingerprints.h
        sharing.cpp sharing.h
        # Casting's switch and choices (cast.json), the screens and casts from the Cast service
        castsettings.cpp castsettings.h
        # Remote access's "On" in the sidebar and at Home, asked without waiting
        remotemark.cpp remotemark.h
        webapps.cpp webapps.h
        # Your browser (Browser page): browsers.h's registry, as the QML singleton Browsers
        ${CMAKE_SOURCE_DIR}/common/browsers.cpp ${CMAKE_SOURCE_DIR}/common/browsers.h
        ${CMAKE_SOURCE_DIR}/common/browserlist.cpp ${CMAKE_SOURCE_DIR}/common/browserlist.h
        ${CMAKE_SOURCE_DIR}/common/netcontrol.cpp ${CMAKE_SOURCE_DIR}/common/netcontrol.h
        ${CMAKE_SOURCE_DIR}/common/netextras.cpp ${CMAKE_SOURCE_DIR}/common/netextras.h
        # …files of every kind, the kind behind an address, places on the map
        vpnfinder.cpp vpnfinder.h vpnplaces.cpp vpnplaces.h
        # The AI service (Ai) and each person's AI history (AiHistory)
        ${CMAKE_SOURCE_DIR}/common/aiclient.cpp ${CMAKE_SOURCE_DIR}/common/aiclient.h
        ${CMAKE_SOURCE_DIR}/common/aihistory.cpp ${CMAKE_SOURCE_DIR}/common/aihistory.h
        ${CMAKE_SOURCE_DIR}/common/btcontrol.cpp ${CMAKE_SOURCE_DIR}/common/btcontrol.h
        ${CMAKE_SOURCE_DIR}/earbuds/core/models.cpp ${CMAKE_SOURCE_DIR}/earbuds/core/models.h   # (it knows earbuds when it sees them)
        ${CMAKE_SOURCE_DIR}/common/audiocontrol.cpp ${CMAKE_SOURCE_DIR}/common/audiocontrol.h
        # Bluetooth › your earbuds: what their service says, and the five-second microphone try
        ${CMAKE_SOURCE_DIR}/earbuds/client/earbuds.cpp ${CMAKE_SOURCE_DIR}/earbuds/client/earbuds.h ${CMAKE_SOURCE_DIR}/earbuds/client/earbudsbus.h
        mictry.cpp mictry.h
        software.cpp software.h
        displays.cpp displays.h
        certificates.cpp certificates.h
        accounts.cpp accounts.h
        powersettings.cpp powersettings.h
        inputsettings.cpp inputsettings.h
        screenshotsettings.cpp screenshotsettings.h
        # Widgets & plugins: the widget host's door (org.zirah.Widgets), own widgets, live pictures, code colours
        widgetsettings.cpp widgetsettings.h codecolours.cpp codecolours.h
        notifysettings.cpp notifysettings.h
        # Accessibility › Screen reader's settings (~/.config/zirah/reader.json), sample and voices
        readersettings.cpp readersettings.h
        region.cpp region.h
        updatesinfo.cpp updatesinfo.h
        # Firmware (fwupd, src/firmware) and disk health (the disk watcher's findings, src/diskhealth)
        firmware.cpp firmware.h ${CMAKE_SOURCE_DIR}/firmware/fwupdbus.h
        diskhealthinfo.cpp diskhealthinfo.h ${CMAKE_SOURCE_DIR}/diskhealth/healthwords.h
        # Drivers: system add-ons such as NVIDIA's driver (zirah-updated's Addons())
        addons.cpp addons.h
        diskkey.cpp diskkey.h
        qrreader.cpp qrreader.h
        privacycenter.cpp privacycenter.h
        cameraaccess.cpp cameraaccess.h
        searchcenter.cpp searchcenter.h
        ${CMAKE_SOURCE_DIR}/meaning/client/meaningclient.cpp ${CMAKE_SOURCE_DIR}/meaning/client/meaningclient.h
        # Phones (Zirah Phone's service, org.zirah.Phone)
        phonesettings.cpp phonesettings.h ${CMAKE_SOURCE_DIR}/phone/client/phonebus.h
        # Games (the person's game service, org.zirah.Games: src/games/service.h)
        games.cpp games.h
        # Accessibility › Hearing: live captions' speech models and settings
        captionsmodels.cpp captionsmodels.h
        # Voice typing & reading: read aloud's voices, the try-it strip (VoicePage.qml)
        voicesettings.cpp voicesettings.h
        # Language & Region › Typing (the shell's org.zirah.Shell.Typing, Mozc and CJK font add-ons)
        typingsettings.cpp typingsettings.h ${CMAKE_SOURCE_DIR}/common/cjkfonts.cpp ${CMAKE_SOURCE_DIR}/common/cjkfonts.h
        clipsettings.cpp clipsettings.h
        printing.cpp printing.h
        backupsettings.cpp backupsettings.h
        # Accounts: signing in to Google and Microsoft (Mail's OAuth code), the shared accounts.json
        accountsignin.cpp accountsignin.h
        ${CMAKE_SOURCE_DIR}/mail/oauth.cpp ${CMAKE_SOURCE_DIR}/mail/oauth.h
        ${CMAKE_SOURCE_DIR}/mail/accounts.cpp ${CMAKE_SOURCE_DIR}/mail/accounts.h
        ${CMAKE_SOURCE_DIR}/mail/secrets.cpp ${CMAKE_SOURCE_DIR}/mail/secrets_keyring.cpp ${CMAKE_SOURCE_DIR}/mail/secrets.h
        ${CMAKE_SOURCE_DIR}/pim/core/accountsfile.cpp ${CMAKE_SOURCE_DIR}/pim/core/accountsfile.h ${CMAKE_SOURCE_DIR}/pim/core/signin.h
        # …and zirah-pim's socket (built in here, so the Control Panel needs nothing of src/pim's build)
        ${CMAKE_SOURCE_DIR}/pim/client/pimclient.cpp ${CMAKE_SOURCE_DIR}/pim/client/pimclient.h ${CMAKE_SOURCE_DIR}/pim/core/wire.h
        # …and cloud drives' service socket (the Files part; src/clouds)
        ${CMAKE_SOURCE_DIR}/clouds/client/cloudsclient.cpp ${CMAKE_SOURCE_DIR}/clouds/client/cloudsclient.h ${CMAKE_SOURCE_DIR}/clouds/common/cloudswire.h
        ${CMAKE_SOURCE_DIR}/backup/backupcore.cpp ${CMAKE_SOURCE_DIR}/backup/backupcore.h
        ${CMAKE_SOURCE_DIR}/backup/backupsecret.cpp ${CMAKE_SOURCE_DIR}/backup/backupsecret.h
        ${CMAKE_SOURCE_DIR}/common/shortcuts.h ${CMAKE_SOURCE_DIR}/common/wayfireini.h
)
target_include_directories(zirah-control-panel PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/phone/client ${CMAKE_SOURCE_DIR}/earbuds/client ${CMAKE_SOURCE_DIR}/backup ${CMAKE_SOURCE_DIR}/firmware ${CMAKE_SOURCE_DIR}/diskhealth ${CMAKE_SOURCE_DIR}/meaning/client ${CMAKE_CURRENT_SOURCE_DIR}
    # Accounts: Mail's sign-in code, the shared accounts list and zirah-pim's socket (last, so their names never shadow ours)
    ${CMAKE_SOURCE_DIR}/mail ${CMAKE_SOURCE_DIR}/pim/core ${CMAKE_SOURCE_DIR}/pim/client
    ${CMAKE_SOURCE_DIR}/clouds/client ${CMAKE_SOURCE_DIR}/clouds/common)
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
# Printers & Scanners: printers, queues, ink and toner
find_package(Cups 2.4 REQUIRED)
# Backup: the password in the keyring (libsecret)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBSECRET REQUIRED IMPORTED_TARGET libsecret-1)
# Network › VPN: a provider's .zip with a file for each place
pkg_check_modules(CP_ARCHIVE REQUIRED IMPORTED_TARGET libarchive)
find_package(Qt6 REQUIRED COMPONENTS Network)   # Network: addresses of the Wi-Fi and wired links
# Network › VPN › Scan a QR code: the camera (Qt Multimedia) and the decoding (ZXing-C++)
find_package(Qt6 REQUIRED COMPONENTS Multimedia)
find_package(ZXing 2.0 REQUIRED)
target_link_libraries(zirah-control-panel PRIVATE
    OpenSSL::Crypto
    Cups::Cups
    PkgConfig::LIBSECRET
    PkgConfig::CP_ARCHIVE
    Qt6::Network
    Qt6::Multimedia
    ZXing::ZXing
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Concurrent
    zirahuiplugin
)
# Backup's older versions card: the Versions singleton
if(NOT TARGET zirah-versions-client)
    add_subdirectory(${CMAKE_SOURCE_DIR}/versions ${CMAKE_BINARY_DIR}/versions)
endif()
target_link_libraries(zirah-control-panel PRIVATE zirah-versions-client)
target_link_libraries(zirah-control-panel PRIVATE zirahfriend)
# (ZIRAH_WIDGET_WALLED for Widgets & plugins' pictures: development only, src/widgets/host/CMakeLists.txt)
option(ZIRAH_WIDGETS_DEV_PROGRAMS "Let ZIRAH_WIDGET_WALLED and ZIRAH_WIDGET_NET name other programs (development only)" OFF)
if(ZIRAH_WIDGETS_DEV_PROGRAMS)
    target_compile_definitions(zirah-control-panel PRIVATE ZIRAH_WIDGETS_DEV_PROGRAMS)
endif()
install(TARGETS zirah-control-panel RUNTIME DESTINATION bin)
# Wallpaper › More pictures' online part: one file of a picture from zirah.org,
# on its standard output (sealed: zirah-seal "wallpapers", AppArmor
# zirah.wallpaper-fetch; the firewall lets it reach zirah.org only)
add_executable(zirah-wallpaper-fetch wallpaperfetch/main.cpp ${CMAKE_SOURCE_DIR}/common/seal.h)
target_include_directories(zirah-wallpaper-fetch PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-wallpaper-fetch PRIVATE Qt6::Core Qt6::Network)
target_compile_options(zirah-wallpaper-fetch PRIVATE -Wall -Wextra)
install(TARGETS zirah-wallpaper-fetch RUNTIME DESTINATION libexec)
install(FILES org.zirah.ControlPanel.desktop DESTINATION share/applications)

# Where a VPN's places are, from their files' names: make tests APP=vpnplaces
find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(zirah-vpnplaces-tests EXCLUDE_FROM_ALL tests/tst_vpnplaces.cpp vpnplaces.cpp vpnplaces.h)
target_link_libraries(zirah-vpnplaces-tests PRIVATE Qt6::Core Qt6::Test)
