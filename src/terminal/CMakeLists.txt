# Zirah Terminal: Zirah's terminal, drawn in the shell's look (Qt Quick, no
# GTK or KDE). Terminal emulation by libvterm.
find_package(PkgConfig REQUIRED)
pkg_check_modules(VTERM REQUIRED IMPORTED_TARGET vterm)
# Right-to-left words (Urdu, Pashto, Arabic): the Unicode bidi algorithm
pkg_check_modules(FRIBIDI REQUIRED IMPORTED_TARGET fribidi)
# Lend it safely (src/lend/CONTRACT.md): a repair shop's sides open in the shop's box (shopbox.h)
include(${CMAKE_SOURCE_DIR}/lend/sources.cmake)

qt_add_executable(zirah-terminal
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    # Links and file:line open in their apps (Notes at that line), never as programs
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
)
qt_add_qml_module(zirah-terminal
    URI Zirah.Terminal
    VERSION 1.0
    QML_FILES
        Main.qml
        TabStrip.qml
        BoxCard.qml
        BoxTile.qml
        Looks.js
        # 0.9.6: Looks (colours, background, type), Settings in one window, the
        # palette, pasting with a look first, command blocks and links
        LooksSheet.qml
        ColoursPane.qml
        BackgroundPane.qml
        TypePane.qml
        SchemeEditor.qml
        SettingsDialog.qml
        Palette.qml
        PasteCard.qml
        Paste.js
        Actions.js
        BlockBar.qml
        StickyHeader.qml
        LinkHints.qml
        ExplainCard.qml
        CursorGlide.qml
        PaneHeader.qml
    SOURCES
        terminalview.cpp terminalview.h
        terminalapp.cpp terminalapp.h
        # Colour files of other terminals, colours from a picture, background pictures made readable
        schemetools.cpp schemetools.h
        # Explain: Zirah's own AI, on this computer (it never goes online)
        ${CMAKE_SOURCE_DIR}/common/aiclient.cpp ${CMAKE_SOURCE_DIR}/common/aiclient.h
        # The box a folder uses: Lockers' rules and files
        boxfolders.cpp boxfolders.h
        ${CMAKE_SOURCE_DIR}/lockers/boxanswers.cpp ${CMAKE_SOURCE_DIR}/lockers/boxanswers.h
        shopbox.cpp shopbox.h
        ${ZIRAH_LEND_CLIENT}
)
target_include_directories(zirah-terminal PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/lockers ${ZIRAH_LEND_INCLUDES})
target_link_libraries(zirah-terminal PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate
    # The bell asks the shell for a visual alert (org.zirah.Shell.Alert)
    Qt6::DBus
    PkgConfig::VTERM PkgConfig::FRIBIDI util
    zirahuiplugin
)
install(TARGETS zirah-terminal RUNTIME DESTINATION bin)
install(FILES org.zirah.Terminal.desktop DESTINATION share/applications)

# Tests: `ninja zirah-terminal-tests`, not installed
find_package(Qt6 6.8 REQUIRED COMPONENTS Test)
add_executable(zirah-terminal-tests EXCLUDE_FROM_ALL tests/tst_schemetools.cpp tests/tst_paste.cpp schemetools.cpp schemetools.h)
target_compile_definitions(zirah-terminal-tests PRIVATE PASTE_JS="${CMAKE_CURRENT_SOURCE_DIR}/Paste.js"
    ACTIONS_JS="${CMAKE_CURRENT_SOURCE_DIR}/Actions.js")
set_target_properties(zirah-terminal-tests PROPERTIES AUTOMOC ON)
target_include_directories(zirah-terminal-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-terminal-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Test)
