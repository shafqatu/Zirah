# Zirah.Ui: QML pieces shared by the shell, the greeter and the Zirah apps
# (theme, logo, wallpaper, window buttons).
qt_add_library(zirahui STATIC)
# QR codes (QrCode): the hotspot's join code, a VPN key. Not in the Mac
# Whiteboard (src/whiteboard/files.cmake), which has no use for them.
set(UI_QRCODE qrcode.cpp qrcode.h)
# The screen keyboards' faces, read from xkb layouts (KeyFaces, ScreenKeys)
set(UI_KEYFACES keyfaces.cpp keyfaces.h)
if(APPLE)
    set(UI_QRCODE "")
    set(UI_KEYFACES "")
endif()
set_source_files_properties(Theme.qml CommandHub.qml EarbudArt.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# What can be on the top bar, for the shell and Control Panel (0.9.6)
set_source_files_properties(BarItems.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# The top bar's row for maximized windows (0.9.7)
set_source_files_properties(FullScreen.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(zirahui
    URI Zirah.Ui
    VERSION 1.0
    QML_FILES
        Theme.qml
        FullScreen.qml
        Mark.qml
        CrestMark.qml
        Wallpaper.qml
        Glass.qml
        FButton.qml
        FSwitch.qml
        Avatar.qml
        Repainter.qml
        PathIcon.qml
        WeatherGlyph.qml
        Stripes.qml
        WindowButtons.qml
        TitleBar.qml
        WindowBackdrop.qml
        Panel.qml
        Sheen.qml
        ContextMenu.qml
        ConfirmDialog.qml
        FileIcon.qml
        ScrollBar.qml
        Card.qml
        SettingRow.qml
        Segmented.qml
        Toggle.qml
        ValueSlider.qml
        PushButton.qml
        Field.qml
        Chip.qml
        Dropdown.qml
        IconTile.qml
        FxIcon.qml
        AppIcon.qml
        BarIcon.qml
        StatusRow.qml
        BarItems.qml
        BarPicture.qml
        # "Touch the reader": fingerprint login's ring, for every screen that offers a finger
        FingerZone.qml
        # Zirah's helper, the professor (branding/professor)
        Professor.qml
        # ... as Zirah Doctor's doctor: its app icon on each theme's tile
        DoctorIcon.qml
        # ... and the marks of his pen (the tour, Help's "Show me on my screen")
        InkMark.qml
        KeyCap.qml
        # Every command findable: one list per window, its menu card and button,
        # More for toolbars (CommandList.qml; the app base: src/common/commandbridge.h)
        CommandHub.qml
        CommandList.qml
        MenuCard.qml
        MenuButton.qml
        OverflowRow.qml
        HoverTip.qml
        # A sidebar that floats over the page in a narrow window, and its button in the window's row
        SideShade.qml
        SideButton.qml
        # The screen keyboards' keys in any layout (the shell's and the lock screen's)
        ScreenKeys.qml
        # Spell check everywhere: the wavy lines, the menu and the F7 card of any writing field
        SpellCheck.qml
        SpellCard.qml
        inkmark.js
        # Earbuds, drawn for Zirah: a bud, the case, a battery round them, a listening mode (src/earbuds)
        Earbud.qml
        EarbudCase.qml
        EarbudBattery.qml
        EarbudNoise.qml
        EarbudArt.qml
        earbud.js
        barmodel.js
        panetint.js                         # Glass's pane and panels as strong as their words need over the wallpaper (Theme.build)
    SOURCES
        wallpaperindex.cpp wallpaperindex.h
        say.h
        numbervalidator.h                   # whole numbers from any keyboard (Urdu's ۲۱ is 21)
        roundpicture.cpp roundpicture.h     # small pictures with round corners (search, albums)
        # Spell check everywhere: the apps' side of the spelling service (src/spell)
        spellclient.cpp spellclient.h
        spellwatcher.cpp spellwatcher.h
        spelling.h
        # Voice typing and read aloud from a writing field's menu (the shell's, over D-Bus)
        speechlink.cpp speechlink.h
        flagpicture.cpp flagpicture.h       # a keyboard's flag, from Noto Color Emoji (the top bar, typing)
        # The Arrange card under the window's own maximize button (the desktop's, src/desktop-plugin)
        windowarrange.cpp windowarrange.h
        ${UI_QRCODE}
        ${UI_KEYFACES}
)
# (Network: the spelling service's socket)
find_package(Qt6 REQUIRED COMPONENTS Network)
target_link_libraries(zirahui PRIVATE Qt6::Core Qt6::Qml Qt6::Quick Qt6::Network)
# (DBus: read aloud's following along, speechlink.cpp; not in the Mac Whiteboard)
if(NOT APPLE)
    find_package(Qt6 REQUIRED COMPONENTS DBus)
    target_link_libraries(zirahui PRIVATE Qt6::DBus)
    target_compile_definitions(zirahui PRIVATE ZIRAH_UI_DBUS)
endif()
# (Wayland: Arrange's request, with Zirah's own protocol from src/desktop-plugin; not on the Mac)
if(NOT APPLE)
    find_package(PkgConfig REQUIRED)
    find_package(Qt6 REQUIRED COMPONENTS Gui)
    pkg_check_modules(UI_WAYLAND REQUIRED IMPORTED_TARGET wayland-client)
    pkg_get_variable(UI_SCANNER wayland-scanner wayland_scanner)
    if(NOT UI_SCANNER)
        find_program(UI_SCANNER wayland-scanner REQUIRED)
    endif()
    enable_language(C)   # wayland-scanner writes C
    set(UI_GEN ${CMAKE_CURRENT_BINARY_DIR}/protocol)
    set(UI_WINDOW_XML ${CMAKE_CURRENT_SOURCE_DIR}/../desktop-plugin/zirah-window-v1.xml)
    file(MAKE_DIRECTORY ${UI_GEN})
    add_custom_command(OUTPUT ${UI_GEN}/zirah-window-v1-client-protocol.h
        COMMAND ${UI_SCANNER} client-header ${UI_WINDOW_XML} ${UI_GEN}/zirah-window-v1-client-protocol.h
        DEPENDS ${UI_WINDOW_XML} COMMENT "wayland-scanner zirah-window-v1 (client)")
    add_custom_command(OUTPUT ${UI_GEN}/zirah-window-v1-protocol.c
        COMMAND ${UI_SCANNER} private-code ${UI_WINDOW_XML} ${UI_GEN}/zirah-window-v1-protocol.c
        DEPENDS ${UI_WINDOW_XML} COMMENT "wayland-scanner zirah-window-v1 (code)")
    target_sources(zirahui PRIVATE ${UI_GEN}/zirah-window-v1-client-protocol.h ${UI_GEN}/zirah-window-v1-protocol.c)
    target_include_directories(zirahui PRIVATE ${UI_GEN})
    target_link_libraries(zirahui PRIVATE Qt6::Gui Qt6::GuiPrivate PkgConfig::UI_WAYLAND)
    target_compile_definitions(zirahui PRIVATE ZIRAH_UI_WAYLAND)
endif()
# (Say's language part is in every program through zirahuiplugin: src/language)
target_include_directories(zirahui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../language)
if(UI_QRCODE)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(QRENCODE REQUIRED IMPORTED_TARGET libqrencode)
    target_link_libraries(zirahui PRIVATE PkgConfig::QRENCODE)
endif()
if(UI_KEYFACES)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(UI_XKB REQUIRED IMPORTED_TARGET xkbcommon)
    target_link_libraries(zirahui PRIVATE PkgConfig::UI_XKB)
endif()
