# Zirah Console: logs in plain words and crash reports, in the desktop's
# look (Qt Quick, no GTK or KDE).
qt_add_executable(zirah-console
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/rowsmodel.cpp ${CMAKE_SOURCE_DIR}/common/rowsmodel.h
)
qt_add_qml_module(zirah-console
    URI Zirah.Console
    VERSION 1.0
    QML_FILES
        Main.qml
        CrashesView.qml
        LogsView.qml
    SOURCES
        logs.cpp logs.h
        crashes.cpp crashes.h
        explain.cpp explain.h
)
target_include_directories(zirah-console PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-console PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Concurrent
    zirahuiplugin
)
install(TARGETS zirah-console RUNTIME DESTINATION bin)
install(FILES org.zirah.Console.desktop DESTINATION share/applications)
