# Zirah Terminal: Zirah's terminal, drawn in the shell's look (Qt Quick, no
# GTK or KDE). Terminal emulation by libvterm.
find_package(PkgConfig REQUIRED)
pkg_check_modules(VTERM REQUIRED IMPORTED_TARGET vterm)
# Right-to-left words (Urdu, Pashto, Arabic): the Unicode bidi algorithm
pkg_check_modules(FRIBIDI REQUIRED IMPORTED_TARGET fribidi)

qt_add_executable(zirah-terminal
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h
)
qt_add_qml_module(zirah-terminal
    URI Zirah.Terminal
    VERSION 1.0
    QML_FILES
        Main.qml
        TabStrip.qml
        ColoursSheet.qml
        SettingsCard.qml
        CommandsCard.qml
        BoxCard.qml
        BoxTile.qml
        Looks.js
    SOURCES
        terminalview.cpp terminalview.h
        terminalapp.cpp terminalapp.h
        # The box a folder uses: Lockers' rules and files
        boxfolders.cpp boxfolders.h
        ${CMAKE_SOURCE_DIR}/lockers/boxanswers.cpp ${CMAKE_SOURCE_DIR}/lockers/boxanswers.h
)
target_include_directories(zirah-terminal PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/lockers)
target_link_libraries(zirah-terminal PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate
    # The bell asks the shell for a visual alert (org.zirah.Shell.Alert)
    Qt6::DBus
    PkgConfig::VTERM PkgConfig::FRIBIDI util
    zirahuiplugin
)
install(TARGETS zirah-terminal RUNTIME DESTINATION bin)
install(FILES org.zirah.Terminal.desktop DESTINATION share/applications)
