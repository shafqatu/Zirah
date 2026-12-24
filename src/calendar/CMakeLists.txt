# Zirah Calendar (must-have B, built 4 December 2026): every calendar of every
# account in one week, month, day or agenda, on Zirah's calendars and contacts
# service (src/pim, zirah-pim). Qt Quick in the desktop's look; no GTK or KDE.
#
#   /usr/bin/zirah-calendar      the window (org.zirah.Calendar, one per session)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick DBus)

qt_add_executable(zirah-calendar
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
)
set_source_files_properties(Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(zirah-calendar
    URI Zirah.Calendar
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES
        Main.qml
        Look.qml
        IconBtn.qml
        Face.qml
        Sidebar.qml
        MiniMonth.qml
        Toolbar.qml
        WeekView.qml
        MonthView.qml
        AgendaView.qml
        EventCard.qml
        EditorSheet.qml
        ScopeSheet.qml
        ImportSheet.qml
        Sheet.qml
    SOURCES
        calapp.cpp calapp.h
)
target_include_directories(zirah-calendar PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-calendar PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus
    zirah-pim-client
    zirahuiplugin
)
target_compile_options(zirah-calendar PRIVATE -Wall -Wextra)
install(TARGETS zirah-calendar RUNTIME DESTINATION bin)
install(FILES org.zirah.Calendar.desktop DESTINATION share/applications)
install(FILES org.zirah.Calendar.service DESTINATION share/dbus-1/services)
