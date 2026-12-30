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
        Tm.js
        Graph.qml
        Hatch.qml
        HeatCell.qml
        PowerCell.qml
        NameCell.qml
        RowIcon.qml
        ToneChip.qml
        ListHead.qml
        SortButton.qml
        SortMenu.qml
        LiveCards.qml
        RunningView.qml
        ServicesView.qml
        SinceView.qml
        DetailsPanel.qml
        PerformanceView.qml
    SOURCES
        monitor.cpp monitor.h monitorparts.h services.cpp words.cpp tmdata.h
        ${CMAKE_SOURCE_DIR}/common/passwordwait.h
)
target_include_directories(zirah-task-manager PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-task-manager PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Concurrent
    zirahuiplugin
)
install(TARGETS zirah-task-manager RUNTIME DESTINATION bin)
install(FILES org.zirah.TaskManager.desktop DESTINATION share/applications)

# While on battery: the processor time every service and app had used when the
# charger came out, noted by a tiny oneshot that udev starts (nothing keeps running)
add_executable(zirah-unplugged unplugged.cpp)
install(TARGETS zirah-unplugged RUNTIME DESTINATION libexec/zirah)
install(FILES zirah-unplugged.service DESTINATION lib/systemd/system)
install(FILES zirah-unplugged.service.d/50-zirah-hardening.conf DESTINATION lib/systemd/system/zirah-unplugged.service.d)
install(FILES zirah-unplugged.sysusers DESTINATION lib/sysusers.d RENAME zirah-unplugged.conf)
install(FILES 91-zirah-unplugged.rules DESTINATION lib/udev/rules.d)

# The computer's memory, counted one way everywhere (make tests APP=memory)
find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(zirah-memory-tests EXCLUDE_FROM_ALL tests/tst_memory.cpp ${CMAKE_SOURCE_DIR}/common/memory.h)
target_include_directories(zirah-memory-tests PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-memory-tests PRIVATE Qt6::Core Qt6::Test)

# What Task Manager reads, on made-up files: cgroups, /proc, DRM, the battery, swap,
# the security service's counts, systemd's words and the unplug note (make tests APP=taskmanager)
add_executable(zirah-taskmanager-tests EXCLUDE_FROM_ALL tests/tst_taskmanager.cpp tmdata.h)
target_include_directories(zirah-taskmanager-tests PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-taskmanager-tests PRIVATE Qt6::Core Qt6::Test)
target_compile_definitions(zirah-taskmanager-tests PRIVATE ZIRAH_UNPLUGGED_BIN="$<TARGET_FILE:zirah-unplugged>")
add_dependencies(zirah-taskmanager-tests zirah-unplugged)
