# Ferrix Task Manager: apps and processes, performance and services, in the
# desktop's look (Qt Quick, no GTK or KDE).
qt_add_executable(ferrix-task-manager
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/ferrixapp.cpp ${CMAKE_SOURCE_DIR}/common/ferrixapp.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/sysfacts.cpp ${CMAKE_SOURCE_DIR}/common/sysfacts.h
    ${CMAKE_SOURCE_DIR}/common/rowsmodel.cpp ${CMAKE_SOURCE_DIR}/common/rowsmodel.h
)
qt_add_qml_module(ferrix-task-manager
    URI Ferrix.TaskManager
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
target_include_directories(ferrix-task-manager PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ferrix-task-manager PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Concurrent
    ferrixuiplugin
)
install(TARGETS ferrix-task-manager RUNTIME DESTINATION bin)
install(FILES org.ferrix.TaskManager.desktop DESTINATION share/applications)

# The computer's memory, counted one way everywhere (make tests APP=memory)
find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(ferrix-memory-tests EXCLUDE_FROM_ALL tests/tst_memory.cpp ${CMAKE_SOURCE_DIR}/common/memory.h)
target_include_directories(ferrix-memory-tests PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(ferrix-memory-tests PRIVATE Qt6::Core Qt6::Test)
