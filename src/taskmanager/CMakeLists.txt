# Zirah Task Manager: apps and processes, performance and services, in the
# desktop's look (Qt Quick, no GTK or KDE).
qt_add_executable(zirah-task-manager
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/sysfacts.cpp ${CMAKE_SOURCE_DIR}/common/sysfacts.h
    ${CMAKE_SOURCE_DIR}/common/rowsmodel.cpp ${CMAKE_SOURCE_DIR}/common/rowsmodel.h
)
qt_add_qml_module(zirah-task-manager
    URI Zirah.TaskManager
    VERSION 1.0
    QML_FILES
        Main.qml
        Icons.js
        Graph.qml
        ProcessesView.qml
        PerformanceView.qml
        ServicesView.qml
    SOURCES
        monitor.cpp monitor.h
)
target_include_directories(zirah-task-manager PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-task-manager PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Concurrent
    zirahuiplugin
)
install(TARGETS zirah-task-manager RUNTIME DESTINATION bin)
install(FILES org.zirah.TaskManager.desktop DESTINATION share/applications)

# The computer's memory, counted one way everywhere (make tests APP=memory)
find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(zirah-memory-tests EXCLUDE_FROM_ALL tests/tst_memory.cpp ${CMAKE_SOURCE_DIR}/common/memory.h)
target_include_directories(zirah-memory-tests PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-memory-tests PRIVATE Qt6::Core Qt6::Test)
