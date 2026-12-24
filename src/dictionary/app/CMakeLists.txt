# Zirah Dictionary, the window (Qt Quick, in the desktop's look; no GTK or KDE)
qt_add_executable(zirah-dictionary
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
)
set_source_files_properties(Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(zirah-dictionary
    URI Zirah.Dictionary
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES
        Main.qml
        Look.qml
        IconBtn.qml
        Sidebar.qml
        EntryView.qml
        SettingsSheet.qml
    SOURCES
        dictapp.cpp dictapp.h
)
target_include_directories(zirah-dictionary PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-dictionary PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus
    zirah-dictionary-core
    zirahuiplugin
)
target_compile_options(zirah-dictionary PRIVATE -Wall -Wextra)
install(TARGETS zirah-dictionary RUNTIME DESTINATION bin)
install(FILES org.zirah.Dictionary.desktop DESTINATION share/applications)
install(FILES org.zirah.Dictionary.service DESTINATION share/dbus-1/services)
