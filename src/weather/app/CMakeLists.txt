# Zirah Weather, the window (Qt Quick, in the desktop's look; no GTK or KDE)
qt_add_executable(zirah-weather
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/places.cpp ${CMAKE_SOURCE_DIR}/common/places.h
)
set_source_files_properties(Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(zirah-weather
    URI Zirah.Weather
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES
        Main.qml
        Look.qml
        IconBtn.qml
        Sidebar.qml
        SkyCard.qml
        HoursChart.qml
        TodayPage.qml
        WeekPage.qml
        RainWindPage.qml
        WarningPage.qml
        AddPlaceSheet.qml
        SettingsSheet.qml
        worldmap.js
    SOURCES
        weatherapp.cpp weatherapp.h
)
target_include_directories(zirah-weather PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-weather PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus
    zirah-weather-core
    zirahuiplugin
)
target_compile_options(zirah-weather PRIVATE -Wall -Wextra)
install(TARGETS zirah-weather RUNTIME DESTINATION bin)
install(FILES org.zirah.Weather.desktop DESTINATION share/applications)
install(FILES org.zirah.Weather.service DESTINATION share/dbus-1/services)
