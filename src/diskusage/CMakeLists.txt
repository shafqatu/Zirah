# Zirah Disks (was Disk Usage): a map of what fills the disk and ways to free
# space, and each disk's parts with the changes Zirah allows (Parts tab, through
# zirah-parts-helper in src/admin), in the desktop's look (Qt Quick, no GTK or KDE).
qt_add_executable(zirah-disk-usage
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/sysfacts.cpp ${CMAKE_SOURCE_DIR}/common/sysfacts.h
)
qt_add_qml_module(zirah-disk-usage
    URI Zirah.DiskUsage
    VERSION 1.0
    QML_FILES
        Main.qml
        Treemap.qml
        PartsView.qml
        Ruler.qml
        Hatch.qml
        EraseDialog.qml
        parts.js
    SOURCES
        scanner.cpp scanner.h
        parts.cpp parts.h
)
# Each drive's health (Zirah's disk watcher, src/diskhealth/healthwords.h)
target_include_directories(zirah-disk-usage PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/diskhealth ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-disk-usage PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Concurrent
    zirahuiplugin
)
install(TARGETS zirah-disk-usage RUNTIME DESTINATION bin)
install(FILES org.zirah.DiskUsage.desktop DESTINATION share/applications)
