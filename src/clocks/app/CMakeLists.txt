# Zirah Clocks, the window (Qt Quick, in the desktop's look; no GTK or KDE)
qt_add_executable(zirah-clocks
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    # The offline places list (GeoNames cities5000), shared with Zirah Weather
    ${CMAKE_SOURCE_DIR}/common/places.cpp ${CMAKE_SOURCE_DIR}/common/places.h
)
set_source_files_properties(Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(zirah-clocks
    URI Zirah.Clocks
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES
        Main.qml
        Look.qml
        Sun.js
        WorldLand.js
        Sidebar.qml
        IconBtn.qml
        DayDots.qml
        ClockFace.qml
        Dial24.qml
        RingProgress.qml
        WorldMap.qml
        AlarmsPage.qml
        AlarmSheet.qml
        TimersPage.qml
        TimerSheet.qml
        StopwatchPage.qml
        WorldPage.qml
        CitySheet.qml
        WakePage.qml
    SOURCES
        clocksapp.cpp clocksapp.h
)
target_include_directories(zirah-clocks PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/language ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-clocks PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Network
    zirah-clocks-client
    zirahuiplugin
)
target_compile_options(zirah-clocks PRIVATE -Wall -Wextra)
install(TARGETS zirah-clocks RUNTIME DESTINATION bin)
install(FILES org.zirah.Clocks.desktop DESTINATION share/applications)
install(FILES org.zirah.Clocks.service DESTINATION share/dbus-1/services)
