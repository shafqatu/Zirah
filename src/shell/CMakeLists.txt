qt_add_executable(zirah-shell
    main.cpp
    # The text caret rests 10 s after the last key or click (src/common/caretrest.h)
    ${CMAKE_SOURCE_DIR}/common/caretrest.cpp ${CMAKE_SOURCE_DIR}/common/caretrest.h
    shell.cpp shell.h
    barlayout.cpp barlayout.h
    # Plugins' items and tiles, drawn from the widget host's data (src/widgets/CONTRACT.md)
    plugins.cpp plugins.h
    pluginitems.cpp pluginitems.h
    wayfire.cpp wayfire.h
    apps.cpp apps.h
    layer.cpp layer.h
    iconprovider.cpp iconprovider.h
    wallpaperonce.h
    desktop.cpp desktop.h
    drives.cpp drives.h
    polkitagent.cpp polkitagent.h
    askwords.cpp askwords.h
    uninstall.cpp uninstall.h
    status.cpp status.h
    pwwatch.cpp pwwatch.h
    security.cpp security.h
    lockscreen.cpp lockscreen.h
    remotedesktop.cpp remotedesktop.h remoterelay.h remotedesk.cpp remotedesk.h remotesound.cpp remotesound.h remoteclip.cpp remoteclip.h remotefiles.cpp remotefiles.h remoteprint.cpp remoteprint.h remoteparts.h remotechecks.h remotetries.h
    # Its covered screen: the desktop on the compositor's twins, the cover on this computer's own screens
    remotecover.cpp remotecover.h remotecoverrules.h
    # Zirah Remote: the fonts for Chinese, Japanese and Korean, offered once
    remotefonts.cpp remotefonts.h cjkletters.h
    capture.cpp capture.h
    wifiagent.cpp wifiagent.h
    cameraguard.cpp cameraguard.h
    btagent.cpp btagent.h
    appprogress.cpp appprogress.h
    sessionsettings.cpp sessionsettings.h
    onbattery.cpp onbattery.h ${CMAKE_SOURCE_DIR}/common/minuteclock.h ${CMAKE_SOURCE_DIR}/common/kernelnews.h
    updates.cpp updates.h
    nearby.cpp nearby.h
    printjobs.cpp printjobs.h
    cast.cpp cast.h
    # Open it just this once (src/once): what's open in throwaway lockers now
    once.cpp once.h ${CMAKE_SOURCE_DIR}/common/once.h
    signins.cpp signins.h
    # "Check it for viruses?" for a stick you plug in (src/viruscheck)
    ${CMAKE_SOURCE_DIR}/common/viruscheck.cpp ${CMAKE_SOURCE_DIR}/common/viruscheck.h
    media.cpp media.h
    professoracts.cpp professoracts.h ${CMAKE_SOURCE_DIR}/common/professorchat.h
    ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/capture/trust.hpp
    ${CMAKE_SOURCE_DIR}/capture/program.cpp ${CMAKE_SOURCE_DIR}/capture/capture.h
    ${CMAKE_SOURCE_DIR}/capture/keptgroup.cpp
    ${CMAKE_SOURCE_DIR}/common/shortcuts.h ${CMAKE_SOURCE_DIR}/common/wayfireini.h
    ${CMAKE_SOURCE_DIR}/common/netcontrol.cpp ${CMAKE_SOURCE_DIR}/common/netcontrol.h
    ${CMAKE_SOURCE_DIR}/common/netextras.cpp ${CMAKE_SOURCE_DIR}/common/netextras.h
    ${CMAKE_SOURCE_DIR}/common/btcontrol.cpp ${CMAKE_SOURCE_DIR}/common/btcontrol.h
    ${CMAKE_SOURCE_DIR}/earbuds/core/models.cpp ${CMAKE_SOURCE_DIR}/earbuds/core/models.h   # (it knows earbuds when it sees them)
    ${CMAKE_SOURCE_DIR}/common/audiocontrol.cpp ${CMAKE_SOURCE_DIR}/common/audiocontrol.h
    notifications.cpp notifications.h
    gamemode.cpp gamemode.h
    netnotes.cpp netnotes.h
    # The helper's warnings: apps that stop or freeze, the battery, the disk
    warnings.cpp warnings.h
    # What apps in lockers do, for their diary; the day before an update, offered (src/diary)
    diary.cpp diary.h
    # The tour and Help's "Show me on my screen" (GuideHost.qml)
    # (and his offer to rename the home folders after a language change)
    homefolders.cpp homefolders.h
    guide.cpp guide.h ${CMAKE_SOURCE_DIR}/common/helpmark.h ${CMAKE_SOURCE_DIR}/common/askopener.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp ${CMAKE_SOURCE_DIR}/common/activation.h
    ${CMAKE_SOURCE_DIR}/common/installedpackages.cpp ${CMAKE_SOURCE_DIR}/common/installedpackages.h
    ${CMAKE_SOURCE_DIR}/common/wallpapers.cpp ${CMAKE_SOURCE_DIR}/common/wallpapers.h
    # The built-in AI, the professor's way of thinking: his card, the launcher's
    # Ask Professor row and Explain this request (Ai, AiHistory, AiShell)
    ${CMAKE_SOURCE_DIR}/common/aiclient.cpp ${CMAKE_SOURCE_DIR}/common/aiclient.h
    ${CMAKE_SOURCE_DIR}/common/aihistory.cpp ${CMAKE_SOURCE_DIR}/common/aihistory.h
    aishell.cpp aishell.h
    # The screen reader: Orca from its add-on, its key monitor and speech panel
    reader.cpp reader.h
    # Typing help (sticky, slow and bounce keys, src/a11y-plugin) and visual alerts
    a11ykeys.cpp a11ykeys.h
    # Live captions (src/captions' listener and walled engine) and mono sound
    captions.cpp captions.h
    # Typing: Fcitx 5 started and linked here, the virtual keyboard, the on-screen keyboard
    typing.cpp typing.h
    typingflags.cpp typingflags.h
    # Wayland and typing switches for Chromium-based and Electron apps, at login
    ${CMAKE_SOURCE_DIR}/common/chromiumflags.cpp ${CMAKE_SOURCE_DIR}/common/chromiumflags.h
    # Your browser: a web app's window menu opens it in another one (WindowMenu.qml; Browsers)
    ${CMAKE_SOURCE_DIR}/common/browsers.cpp ${CMAKE_SOURCE_DIR}/common/browsers.h
    ${CMAKE_SOURCE_DIR}/common/browserlist.cpp ${CMAKE_SOURCE_DIR}/common/browserlist.h
    ${CMAKE_SOURCE_DIR}/common/cjkfonts.cpp ${CMAKE_SOURCE_DIR}/common/cjkfonts.h
    virtualkeyboard.cpp virtualkeyboard.h
    # Clipboard history (Super+V) on the shell's own data-control link, and the
    # emoji picker (Super+.); emoji/emoji.json is made by emoji/make-emoji.py
    clipwatch.cpp clipwatch.h
    clipboard.cpp clipboard.h
    emoji.cpp emoji.h
    # Zirah Dictionary's Look up card (Super+Shift+D; zirah-dictionary-lookup reads the words)
    lookup.cpp lookup.h
    # Voice typing (Ctrl twice; src/captions' listener and engine) and its plain rules
    voicetyping.cpp voicetyping.h dictationrules.cpp dictationrules.h
    # Read aloud (Super+R; src/readaloud's player and engine)
    readaloud.cpp readaloud.h
    # The shortcut sheet (hold Super): what each key does (sheetkeys) and when it
    # shows (KeySheet); appkeys.json has every app's own shortcuts
    sheetkeys.cpp sheetkeys.h keysheet.cpp keysheet.h ${CMAKE_SOURCE_DIR}/common/keynames.h
    # Search everything: the launcher's side of Zirah's search service (zirah-search)
    searchclient.cpp searchclient.h
    # Calendar and Contacts (src/pim): today in the clock's panel, the next-event pill, reminders
    agenda.cpp agenda.h
    ${CMAKE_SOURCE_DIR}/pim/client/pimclient.cpp ${CMAKE_SOURCE_DIR}/pim/client/pimclient.h
    # Zirah Phone (src/phone): the top bar's phone, its panel, the phone's cards, the shared clipboard
    earbudcards.cpp earbudcards.h ${CMAKE_SOURCE_DIR}/earbuds/client/earbuds.cpp ${CMAKE_SOURCE_DIR}/earbuds/client/earbuds.h ${CMAKE_SOURCE_DIR}/earbuds/client/earbudsbus.h
    phone.cpp phone.h ${CMAKE_SOURCE_DIR}/phone/client/phonebus.h
    # Zirah for Mac (src/mac): the clipboard, Finder drops and the window's sharpness, in Apple's virtual machines
    maclink.cpp maclink.h
    # Cloud drives (src/clouds): the top bar's capsule and its panel ask zirah-clouds
    ${CMAKE_SOURCE_DIR}/clouds/client/cloudsclient.cpp ${CMAKE_SOURCE_DIR}/clouds/client/cloudsclient.h ${CMAKE_SOURCE_DIR}/clouds/common/cloudswire.h
    # Zirah Weather (src/weather): the top bar's weather, the clock panel's block, warnings as notifications
    weather.cpp weather.h
    ${CMAKE_SOURCE_DIR}/weather/core/wxcore.cpp ${CMAKE_SOURCE_DIR}/weather/core/wxcore.h
    ${CMAKE_SOURCE_DIR}/weather/core/wxforecast.cpp ${CMAKE_SOURCE_DIR}/weather/core/wxforecast.h
    ${CMAKE_SOURCE_DIR}/weather/core/wxwarn.cpp ${CMAKE_SOURCE_DIR}/weather/core/wxwarn.h
    # Zirah Clocks (src/clocks): the alarm card, the timers' banner and pill, the clock panel's clocks
    clocks.cpp clocks.h
    ${CMAKE_SOURCE_DIR}/clocks/client/clocksclient.cpp ${CMAKE_SOURCE_DIR}/clocks/client/clocksclient.h ${CMAKE_SOURCE_DIR}/clocks/common/clockswire.h
    # Zirah Workflows (src/workflows, 0.9.7): its light, keys, Search rows and clipboard box
    workflowbridge.cpp workflowbridge.h
    # Who is on the other end of a bus name, in the bus's one answer (src/common/buscaller.h)
    ${CMAKE_SOURCE_DIR}/common/buscaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.h
)
# The professor's weekly report (src/report): Monday's card, the dot on his face, his card about a week
include(${CMAKE_SOURCE_DIR}/report/sources.cmake)
target_sources(zirah-shell PRIVATE ${ZIRAH_REPORT_CORE} ${ZIRAH_REPORT_CLIENT})
target_include_directories(zirah-shell PRIVATE ${ZIRAH_REPORT_INCLUDES})
qt_add_resources(zirah-shell "weekly_services" PREFIX "/netmonitor" BASE ${CMAKE_SOURCE_DIR}/netmonitor/data FILES ${CMAKE_SOURCE_DIR}/netmonitor/data/services.json)
# Problem reports (src/problems): the choice, Zirah's own programs and a crash to
# report, for the stopped app's card (included by path: report/core has a store.h too)
include(${CMAKE_SOURCE_DIR}/problems/sources.cmake)
target_sources(zirah-shell PRIVATE ${ZIRAH_PROBLEMS_STORE})
# Travel mode (src/travel): the suitcase, its card, the locks the desktop holds
include(${CMAKE_SOURCE_DIR}/travel/sources.cmake)
target_sources(zirah-shell PRIVATE ${ZIRAH_TRAVEL_CLIENT} ${ZIRAH_TRAVEL_SHELL})
target_include_directories(zirah-shell PRIVATE ${ZIRAH_TRAVEL_INCLUDES} ${CMAKE_SOURCE_DIR}/travel/shell)
# A friend helps (src/friend): the bar, what they point at, what they ask
include(${CMAKE_SOURCE_DIR}/friend/sources.cmake)
target_sources(zirah-shell PRIVATE ${ZIRAH_FRIEND_SHELL} ${ZIRAH_FRIEND_VISITS})
target_include_directories(zirah-shell PRIVATE ${CMAKE_SOURCE_DIR}/friend/shell ${CMAKE_SOURCE_DIR}/friend)
target_link_libraries(zirah-shell PRIVATE zirahfriend)
# Lend it safely (src/lend): the power card's row, the Lend sheet, the switch and the note
# afterwards; the borrower's Hello, Lent tag, Lent card and Give it back (lendshell.h)
include(${CMAKE_SOURCE_DIR}/lend/sources.cmake)
target_sources(zirah-shell PRIVATE ${ZIRAH_LEND_CLIENT} lendshell.cpp lendshell.h)
target_include_directories(zirah-shell PRIVATE ${ZIRAH_LEND_INCLUDES})
set_source_files_properties(LendLook.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set_source_files_properties(AiLook.qml SecurityExplain.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# Search finds Control Panel's pages from Control Panel's own list (one list, two programs)
set_source_files_properties(${CMAKE_SOURCE_DIR}/controlpanel/Items.js PROPERTIES QT_RESOURCE_ALIAS CpItems.js)
# The earbuds' cards stand on Control Panel's coloured card
set_source_files_properties(${CMAKE_SOURCE_DIR}/controlpanel/PageHero.qml PROPERTIES QT_RESOURCE_ALIAS PageHero.qml)
set_source_files_properties(${CMAKE_SOURCE_DIR}/controlpanel/Paint.js PROPERTIES QT_RESOURCE_ALIAS Paint.js)
# Zirah Help's pages, for his card and "Show me" (one list: src/help/pages)
include(${CMAKE_SOURCE_DIR}/help/pages.cmake)
# What the professor looks up before the model answers (src/common/professor)
include(${CMAKE_SOURCE_DIR}/common/professor/professor.cmake)
qt_add_qml_module(zirah-shell
    URI Zirah.Shell
    VERSION 1.0
    QML_FILES
        Main.qml
        ScreenDesktop.qml
        MainParts.qml
        TopBar.qml
        BarZones.qml
        BarSlot.qml
        BarLights.qml
        BarMenu.qml
        ArrangeBar.qml
        ShellMenu.qml
        BellMenu.qml
        PluginMenu.qml
        NotifyMenu.qml
        NotifyUndoCard.qml
        ClockApps.qml
        ProfessorButton.qml
        BarButton.qml
        BarTip.qml
        LauncherMark.qml
        Dock.qml
        DockItem.qml
        Launcher.qml
        AppTile.qml
        Popup.qml
        Presence.qml
        Lazy.qml
        QuickSettings.qml
        LookPanel.qml
        ClockPanel.qml
        SecurityPanel.qml
        WindowMenu.qml
        # Arrange: the card under a window's maximize button, and the Window card's little screens
        Arrange.js
        ArrangeTiles.qml
        ArrangeScreen.qml
        DesktopIcons.qml
        Overlay.qml
        GoodbyeScreen.qml
        RemoteCoverScreen.qml
        AppDrag.qml
        StatusArea.qml
        MorePanel.qml
        SecurityPrompts.qml
        NotificationCard.qml
        # The helper: his warnings (warnings.h) and his card in the top bar (Ask Professor)
        WarningCard.qml
        DiaryOffer.qml
        DiaryPeek.qml
        ProfessorPanel.qml
        HowTo.js
        DockOrder.js
        # The tour and Help's "Show me on my screen": his card and his pen's ring
        GuideHost.qml
        GuideCard.qml
        GuideMark.qml
        ${ZIRAH_REPORT_SHELL_QML}
        # Travel mode (src/travel)
        ${ZIRAH_TRAVEL_SHELL_QML}
        # A friend helps (src/friend)
        ${ZIRAH_FRIEND_SHELL_QML}
        ${HELP_PAGES}
        ${PROFESSOR_FACTS}
        PowerMenu.qml
        ScreenSharedPanel.qml
        CaptureLight.qml
        CapturePanel.qml
        NearbyCard.qml
        CameraCard.qml
        GuestCard.qml
        PrivacyPanel.qml
        PrintCard.qml
        CastPanel.qml
        CastLight.qml
        CastingPanel.qml
        MediaLight.qml
        NowPlayingPanel.qml
        VpnSignIn.qml
        AiLook.qml
        SecurityExplain.qml
        ReaderLight.qml
        ReaderPanel.qml
        KeysLight.qml
        AlertFlash.qml
        CaptionsBar.qml
        # Typing (typing.h): Fcitx's look, the Ctrl+Space strip, the top bar's
        # "EN" and its menu, the on-screen keyboard
        TypingLook.qml
        TypingSwitch.qml
        TypingLight.qml
        TypingMenu.qml
        OnScreenKeyboard.qml
        ClipboardPanel.qml
        EmojiPicker.qml
        LookUpCard.qml
        VoiceTypingCard.qml
        ReadAloudCard.qml
        ReadAloudLight.qml
        ShortcutSheet.qml
        SheetKey.qml
        SheetRow.qml
        SheetPic.qml
        # Search everything (the launcher in search; canvas board Search)
        SearchView.qml
        SearchRow.qml
        SearchPreview.qml
        SearchWhy.qml
        ProfessorFound.qml
        SearchFilters.qml
        SearchBadge.qml
        SearchSettings.js
        # Calendar: the next event in the top bar (agenda.h)
        NextEventLight.qml
        # Zirah Phone (phone.h): the teal phone item, its panel, cards and reply box
        PhoneLight.qml
        GameLight.qml
        PhonePanel.qml
        PhoneCard.qml
        PhoneReply.qml
        # Cloud drives (src/clouds): the capsule while files go up or something needs you, and its panel
        CloudsLight.qml
        CloudsPanel.qml
        # Open it just this once (src/once): the pill, its list, and the panel of one
        OnceLight.qml
        SignInLight.qml
        SignInPanel.qml
        BoxLinkAsk.qml
        BoxLinkCard.qml
        BoxBadge.qml
        OnceList.qml
        OncePanel.qml
        # Zirah Weather: the clock panel's weather (weather.h)
        ClockPanelWeather.qml
        # Zirah Clocks (src/clocks): the alarm card over everything, the timers' banner,
        # the bar's timer pill and its panel, the clock panel's world clocks and next alarm
        AlarmCard.qml
        TimerBanner.qml
        TimerLight.qml
        TimersPanel.qml
        ClockPanelClocks.qml
        # Earbuds (earbudcards.h): their cards, and their part of Quick settings' Bluetooth page
        EarbudCard.qml
        EarbudFace.qml
        EarbudsFace.qml
        # Zirah Workflows (workflowbridge.h): the top bar's pill and its panel
        WorkflowLight.qml
        WorkflowsPanel.qml
        # Lend it safely (lendshell.h): the owner's and the borrower's faces
        LendLook.qml
        LendParts.qml
        LendHost.qml
        LendSheet.qml
        LendSwitching.qml
        LendNote.qml
        LendLanes.qml
        LendHello.qml
        LendGiveBack.qml
        LentTag.qml
        LentCard.qml
        LentWarning.qml
        LentWelcome.qml
        LentWash.qml
        LendKeyBadge.qml
        LendSealed.qml
        LendTagPill.qml
        LendRing.qml
        LendPill.qml
        LendStatusIcon.qml
        LendOption.qml
        LendCheckBox.qml
        LendChoice.qml
        LendCard.qml
        ${CMAKE_SOURCE_DIR}/controlpanel/PageHero.qml
        ${CMAKE_SOURCE_DIR}/controlpanel/Paint.js
        ${CMAKE_SOURCE_DIR}/controlpanel/Items.js
)
target_include_directories(zirah-shell PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/capture ${CMAKE_SOURCE_DIR}/phone/client ${CMAKE_SOURCE_DIR}/earbuds/client
                           ${CMAKE_SOURCE_DIR}/pim/client ${CMAKE_SOURCE_DIR}/pim/core
                           ${CMAKE_SOURCE_DIR}/clouds/client ${CMAKE_SOURCE_DIR}/clouds/common ${CMAKE_SOURCE_DIR}/weather/core
                           ${CMAKE_SOURCE_DIR}/clocks/client ${CMAKE_SOURCE_DIR}/clocks/common)
# The session's password prompt for administrator actions (polkit agent)
find_package(Qt6 REQUIRED COMPONENTS Network)   # remote desktop's door
find_package(PkgConfig REQUIRED)
pkg_check_modules(POLKIT_AGENT REQUIRED IMPORTED_TARGET polkit-agent-1)
# Starting protected (src/capture/program.cpp asks logind about the compositor)
pkg_check_modules(SHELL_SYSTEMD REQUIRED IMPORTED_TARGET libsystemd)
# libdbus calls the program's own getresgid() (capture/keptgroup.cpp): exported for it
target_link_options(zirah-shell PRIVATE -Wl,--export-dynamic-symbol=getresgid)
# The printing card (printjobs.h) asks CUPS how a job is going
pkg_check_modules(SHELL_CUPS REQUIRED IMPORTED_TARGET cups)
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)   # AiHistory (the panel reads its counts)
# Typing (typing.cpp, virtualkeyboard.cpp) and clipboard history: Wayland
# connections of the shell's own, apart from Qt's, for the virtual keyboard
# and data-control (the compositor's gate offers both to the shell only);
# the protocols are wlroots' (protocols/, MIT)
enable_language(C)   # wayland-scanner writes C
pkg_check_modules(SHELL_WL REQUIRED IMPORTED_TARGET wayland-client xkbcommon)
pkg_get_variable(SHELL_WAYLAND_SCANNER wayland-scanner wayland_scanner)
if(NOT SHELL_WAYLAND_SCANNER)
    find_program(SHELL_WAYLAND_SCANNER wayland-scanner REQUIRED)
endif()
set(SHELL_WL_GEN ${CMAKE_CURRENT_BINARY_DIR}/protocol)
file(MAKE_DIRECTORY ${SHELL_WL_GEN})
foreach(proto virtual-keyboard-unstable-v1 wlr-data-control-unstable-v1)
    add_custom_command(OUTPUT ${SHELL_WL_GEN}/${proto}-client-protocol.h ${SHELL_WL_GEN}/${proto}-protocol.c
        COMMAND ${SHELL_WAYLAND_SCANNER} client-header ${CMAKE_CURRENT_SOURCE_DIR}/protocols/${proto}.xml ${SHELL_WL_GEN}/${proto}-client-protocol.h
        COMMAND ${SHELL_WAYLAND_SCANNER} private-code ${CMAKE_CURRENT_SOURCE_DIR}/protocols/${proto}.xml ${SHELL_WL_GEN}/${proto}-protocol.c
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/protocols/${proto}.xml
        COMMENT "wayland-scanner ${proto}")
    target_sources(zirah-shell PRIVATE ${SHELL_WL_GEN}/${proto}-client-protocol.h ${SHELL_WL_GEN}/${proto}-protocol.c)
endforeach()
target_include_directories(zirah-shell PRIVATE ${SHELL_WL_GEN})
qt_add_resources(zirah-shell "zirah-emoji" PREFIX "/zirah" FILES emoji/emoji.json)
qt_add_resources(zirah-shell "zirah-appkeys" PREFIX "/zirah" FILES appkeys.json)
target_link_libraries(zirah-shell PRIVATE
    PkgConfig::SHELL_SYSTEMD
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Svg Qt6::Concurrent Qt6::Network
    PkgConfig::POLKIT_AGENT PkgConfig::SHELL_CUPS
    OpenSSL::Crypto
    LayerShellQt::Interface
    PkgConfig::SHELL_WL
    zirahuiplugin
)
install(TARGETS zirah-shell RUNTIME DESTINATION bin)
install(FILES org.zirah.Shell.desktop DESTINATION share/applications)

# What the shortcut sheet puts on its keys (make tests APP=keysheet)
find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(zirah-keysheet-tests EXCLUDE_FROM_ALL tests/tst_keysheet.cpp sheetkeys.cpp sheetkeys.h)
target_include_directories(zirah-keysheet-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/common)
target_compile_definitions(zirah-keysheet-tests PRIVATE
    ZIRAH_APPKEYS="${CMAKE_CURRENT_SOURCE_DIR}/appkeys.json"
    ZIRAH_WAYFIRE_INI="${CMAKE_SOURCE_DIR}/../mkosi/mkosi.extra/etc/zirah/wayfire.ini")
target_link_libraries(zirah-keysheet-tests PRIVATE Qt6::Core Qt6::Test)

# Zirah Remote's covered screen: when it covers, and its password field (make tests APP=remotecover)
add_executable(zirah-remotecover-tests EXCLUDE_FROM_ALL tests/tst_remotecover.cpp remotecoverrules.h ${CMAKE_SOURCE_DIR}/common/screens.h)
target_include_directories(zirah-remotecover-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-remotecover-tests PRIVATE Qt6::Core Qt6::Test)

# Which lamp is the screen's (src/common/backlight.h), on made-up laptops (make tests APP=backlight)
add_executable(zirah-backlight-tests EXCLUDE_FROM_ALL tests/tst_backlight.cpp)
target_include_directories(zirah-backlight-tests PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-backlight-tests PRIVATE Qt6::Core Qt6::DBus Qt6::Test)

# The open drives, found without asking a server that may be gone
# (src/common/drivemounts.h; make tests APP=drivemounts)
add_executable(zirah-drivemounts-tests EXCLUDE_FROM_ALL tests/tst_drivemounts.cpp)
target_include_directories(zirah-drivemounts-tests PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-drivemounts-tests PRIVATE Qt6::Core Qt6::Test)

# The card the desktop draws on and whether it draws itself (src/common/drawingcard.h
# and mkosi's zirah-gpu-accelerated), on made-up computers (make tests APP=drawingcard)
add_executable(zirah-drawingcard-tests EXCLUDE_FROM_ALL tests/tst_drawingcard.cpp ${CMAKE_SOURCE_DIR}/common/drawingcard.h)
target_include_directories(zirah-drawingcard-tests PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_compile_definitions(zirah-drawingcard-tests PRIVATE ZIRAH_SRC="${CMAKE_SOURCE_DIR}")
target_link_libraries(zirah-drawingcard-tests PRIVATE Qt6::Core Qt6::Test)

# The top bar's order and its rules, the same in C++ and in QML, and the
# keyboard's flags (barlayout.h, ../ui/BarItems.qml, typingflags.h; make tests APP=barlayout)
add_executable(zirah-barlayout-tests EXCLUDE_FROM_ALL tests/tst_barlayout.cpp barlayout.cpp barlayout.h typingflags.cpp typingflags.h
               pluginitems.cpp pluginitems.h)
target_include_directories(zirah-barlayout-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(zirah-barlayout-tests PRIVATE BARITEMS_QML="${CMAKE_SOURCE_DIR}/ui/BarItems.qml")
target_link_libraries(zirah-barlayout-tests PRIVATE Qt6::Core Qt6::Qml Qt6::Test)

# Where a dragged app goes in the dock (make tests APP=dockorder)
add_executable(zirah-dockorder-tests EXCLUDE_FROM_ALL tests/tst_dockorder.cpp)
target_compile_definitions(zirah-dockorder-tests PRIVATE DOCKORDER_JS="${CMAKE_CURRENT_SOURCE_DIR}/DockOrder.js")
target_link_libraries(zirah-dockorder-tests PRIVATE Qt6::Core Qt6::Qml Qt6::Test)

# How see-through windows are, each look its own: looks switched back and
# forth, 0.9.13's one level moved (../common/windowlevel.h; make tests APP=windowlevel)
add_executable(zirah-windowlevel-tests EXCLUDE_FROM_ALL tests/tst_windowlevel.cpp ${CMAKE_SOURCE_DIR}/common/windowlevel.h)
target_include_directories(zirah-windowlevel-tests PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_compile_definitions(zirah-windowlevel-tests PRIVATE
    THEME_QML="${CMAKE_SOURCE_DIR}/ui/Theme.qml"
    CARD_QML="${CMAKE_SOURCE_DIR}/controlpanel/WindowGlassCard.qml"
    SHELL_MAIN_QML="${CMAKE_CURRENT_SOURCE_DIR}/Main.qml"
    SHELL_CPP="${CMAKE_CURRENT_SOURCE_DIR}/shell.cpp"
    PANETINT_JS="${CMAKE_SOURCE_DIR}/ui/panetint.js"
    ZIRAHAPP_CPP="${CMAKE_SOURCE_DIR}/common/zirahapp.cpp")
target_link_libraries(zirah-windowlevel-tests PRIVATE Qt6::Core Qt6::Qml Qt6::Test)

# Which little screens the Arrange card offers on which screen, and its keys (make tests APP=arrange)
add_executable(zirah-arrange-tests EXCLUDE_FROM_ALL tests/tst_arrange.cpp)
target_compile_definitions(zirah-arrange-tests PRIVATE ARRANGE_JS="${CMAKE_CURRENT_SOURCE_DIR}/Arrange.js")
target_link_libraries(zirah-arrange-tests PRIVATE Qt6::Core Qt6::Qml Qt6::Test)

# What a password card says will happen (make tests APP=askwords)
add_executable(zirah-askwords-tests EXCLUDE_FROM_ALL tests/tst_askwords.cpp askwords.cpp askwords.h)
target_include_directories(zirah-askwords-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
# (its list of Zirah's own actions is checked against their .policy files in src/)
target_compile_definitions(zirah-askwords-tests PRIVATE ZIRAH_SRC="${CMAKE_SOURCE_DIR}")
target_link_libraries(zirah-askwords-tests PRIVATE Qt6::Core Qt6::Test)

# Voice typing's plain rules and the speech engine's "agree twice" (make tests APP=dictation)
add_executable(zirah-dictation-tests EXCLUDE_FROM_ALL tests/tst_dictation.cpp dictationrules.cpp dictationrules.h
               ${CMAKE_SOURCE_DIR}/captions/dictate.cpp ${CMAKE_SOURCE_DIR}/captions/dictate.h)
target_include_directories(zirah-dictation-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
# dictate.cpp includes whisper.h for its engine part; the tests use only its words
target_compile_definitions(zirah-dictation-tests PRIVATE ZIRAH_DICTATE_WORDS_ONLY)
target_link_libraries(zirah-dictation-tests PRIVATE Qt6::Core Qt6::Test)

# Zirah Remote through a relay: what the line is given, when it starts again,
# and what it says of its link (remoterelay.h; make tests APP=remoterelay)
add_executable(zirah-remoterelay-tests EXCLUDE_FROM_ALL tests/tst_remoterelay.cpp remoterelay.h)
target_include_directories(zirah-remoterelay-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-remoterelay-tests PRIVATE Qt6::Core Qt6::Test)

# Zirah Remote's plain checks of files: Send to never through /proc's links, the
# file keeper's parts left behind (remotechecks.h; make tests APP=remotechecks)
add_executable(zirah-remotechecks-tests EXCLUDE_FROM_ALL tests/tst_remotechecks.cpp remotechecks.h)
set_target_properties(zirah-remotechecks-tests PROPERTIES AUTOMOC ON)
target_include_directories(zirah-remotechecks-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-remotechecks-tests PRIVATE Qt6::Core Qt6::Test)
# Zirah Remote's rules on the shell's side, and the pages a print carries
# (remoteparts.h; make tests APP=remoteparts)
add_executable(zirah-remoteparts-tests EXCLUDE_FROM_ALL tests/tst_remoteparts.cpp remoteparts.h)
set_target_properties(zirah-remoteparts-tests PROPERTIES AUTOMOC ON)
target_include_directories(zirah-remoteparts-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-remoteparts-tests PRIVATE Qt6::Core Qt6::Test)
# Wrong passwords at remote desktop's door: by app, by place, through the
# relay (remotetries.h; make tests APP=remotetries)
add_executable(zirah-remotetries-tests EXCLUDE_FROM_ALL tests/tst_remotetries.cpp remotetries.h)
target_include_directories(zirah-remotetries-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-remotetries-tests PRIVATE Qt6::Core Qt6::Network Qt6::Test)

# Which letters need the fonts for Chinese, Japanese and Korean (cjkletters.h; make tests APP=cjkletters)
add_executable(zirah-cjkletters-tests EXCLUDE_FROM_ALL tests/tst_cjkletters.cpp cjkletters.h)
target_include_directories(zirah-cjkletters-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-cjkletters-tests PRIVATE Qt6::Core Qt6::Test)

# Starts the desktop, and starts it again should it stop by itself (wayfire.ini's autostart)
add_executable(zirah-desktop-keeper keeper/keeper.cpp keeper/rules.h)
install(TARGETS zirah-desktop-keeper RUNTIME DESTINATION libexec/zirah)
add_executable(zirah-keeper-tests EXCLUDE_FROM_ALL tests/tst_keeper.cpp keeper/rules.h)
add_dependencies(zirah-keeper-tests zirah-desktop-keeper)
target_include_directories(zirah-keeper-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(zirah-keeper-tests PRIVATE ZIRAH_KEEPER="$<TARGET_FILE:zirah-desktop-keeper>")
target_link_libraries(zirah-keeper-tests PRIVATE Qt6::Core Qt6::Test)
