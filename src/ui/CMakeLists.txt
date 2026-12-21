# Zirah.Ui: QML pieces shared by the shell, the greeter and the Zirah apps
# (theme, logo, wallpaper, window buttons).
qt_add_library(zirahui STATIC)
# QR codes (QrCode): the hotspot's join code, a VPN key. Not in the Mac
# Whiteboard (src/whiteboard/files.cmake), which has no use for them.
set(UI_QRCODE qrcode.cpp qrcode.h)
if(APPLE)
    set(UI_QRCODE "")
endif()
set_source_files_properties(Theme.qml CommandHub.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(zirahui
    URI Zirah.Ui
    VERSION 1.0
    QML_FILES
        Theme.qml
        Mark.qml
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
        # "Touch the reader": fingerprint login's ring, for every screen that offers a finger
        FingerZone.qml
        # Zirah's helper, the professor (branding/professor)
        Professor.qml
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
        inkmark.js
        barmodel.js
    SOURCES
        wallpaperindex.cpp wallpaperindex.h
        say.h
        numbervalidator.h                   # whole numbers from any keyboard (Urdu's ۲۱ is 21)
        roundpicture.cpp roundpicture.h     # small pictures with round corners (search, albums)
        ${UI_QRCODE}
)
target_link_libraries(zirahui PRIVATE Qt6::Core Qt6::Qml Qt6::Quick)
# (Say's language part is in every program through zirahuiplugin: src/language)
target_include_directories(zirahui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../language)
if(UI_QRCODE)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(QRENCODE REQUIRED IMPORTED_TARGET libqrencode)
    target_link_libraries(zirahui PRIVATE PkgConfig::QRENCODE)
endif()
