# Zirah Calculator: simple sums for everyone; a worksheet with science,
# graphs, solving, units and programmer tools when opened up. Qt Quick in the
# desktop's look (no GTK or KDE); the maths is libqalculate's.
find_package(PkgConfig REQUIRED)
pkg_check_modules(QALCULATE REQUIRED IMPORTED_TARGET libqalculate)
add_subdirectory(lang)

qt_add_executable(zirah-calculator
    main.cpp
    mcp.cpp mcp.h mcpdraw.cpp mcpwalls.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
)
qt_add_qml_module(zirah-calculator
    URI Zirah.Calculator
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES
        Main.qml
        SimpleView.qml
        AdvancedView.qml
        Worksheet.qml
        GraphPane.qml
        SolvePane.qml
        UnitsPane.qml
        ProgrammerPane.qml
        ProgramPane.qml
        PaneTitle.qml
        Body.qml
        Lcd.qml
        CalcKey.qml
        Solar.qml
        Led.qml
        Slide.qml
        LcdButton.qml
        LcdField.qml
        LcdChoice.qml
        LcdScroll.qml
        Palette.js
        Look.js
    SOURCES
        engine.cpp engine.h
        worker.cpp worker.h
        program.cpp program.h
        plot.cpp plot.h
        programmer.cpp programmer.h
        lcdtext.cpp lcdtext.h
        programrun.cpp programrun.h
        programedit.cpp programedit.h
)
target_include_directories(zirah-calculator PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-calculator PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus
    PkgConfig::QALCULATE
    zirahuiplugin
    zirah-calc-lang
)
install(TARGETS zirah-calculator RUNTIME DESTINATION bin)
install(FILES org.zirah.Calculator.desktop DESTINATION share/applications)
# For AI apps (zirah-calculator --mcp): how to use the Calculator instead of guessing
install(FILES skill/SKILL.md DESTINATION share/zirah/skills/calculator)

# The matrix language's tests:  ninja zirah-calculator-tests && ./calculator/zirah-calculator-tests
find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(zirah-calculator-tests EXCLUDE_FROM_ALL tests/tst_lang.cpp)
target_link_libraries(zirah-calculator-tests PRIVATE zirah-calc-lang Qt6::Test)
