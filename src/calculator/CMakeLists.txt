# Zirah Calculator: simple sums for everyone; a worksheet with science,
# graphs, solving, units and programmer tools when opened up. Qt Quick in the
# desktop's look (no GTK or KDE); the maths is libqalculate's.
find_package(PkgConfig REQUIRED)
pkg_check_modules(QALCULATE REQUIRED IMPORTED_TARGET libqalculate)

qt_add_executable(zirah-calculator
    main.cpp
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
        Key.qml
        AdvancedView.qml
        Worksheet.qml
        GraphPane.qml
        SolvePane.qml
        UnitsPane.qml
        ProgrammerPane.qml
        PaneTitle.qml
        Palette.js
    SOURCES
        engine.cpp engine.h
        worker.cpp worker.h
        program.cpp program.h
        plot.cpp plot.h
        programmer.cpp programmer.h
)
target_include_directories(zirah-calculator PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-calculator PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus
    PkgConfig::QALCULATE
    zirahuiplugin
)
install(TARGETS zirah-calculator RUNTIME DESTINATION bin)
install(FILES org.zirah.Calculator.desktop DESTINATION share/applications)
