# "Open it just this once" (CONTRACT.md): any program, document, archive or
# link in a locker that sees only it, without the internet, thrown away when
# it closes.
#
#   /usr/bin/zirah-once                      the command; and the keeper of one (its user service)
#   /usr/bin/zirah-once-window               its windows: the question, "Opening…", "Gone"
#   /usr/libexec/zirah/zirah-once-wall      the walls (namespaces) for Windows programs, documents, links
#   /usr/libexec/zirah/zirah-once-net       the name lookup inside, which notes what it tries
#
# Linux apps run in a fresh Podman box (zirah-apps-box once-image, src/lockers).
find_package(Qt6 REQUIRED COMPONENTS Network DBus Test)
add_executable(zirah-once-wall wall.cpp)
set_target_properties(zirah-once-wall PROPERTIES AUTOMOC OFF)
find_package(Threads REQUIRED)
add_executable(zirah-once-net net.cpp)
set_target_properties(zirah-once-net PROPERTIES AUTOMOC OFF)
target_link_libraries(zirah-once-net PRIVATE Threads::Threads)
install(TARGETS zirah-once-wall zirah-once-net RUNTIME DESTINATION libexec/zirah)

qt_add_executable(zirah-once
    main.cpp
    keeper.cpp keeper.h
    made.cpp made.h
    store.h
    ${CMAKE_SOURCE_DIR}/common/once.h ${CMAKE_SOURCE_DIR}/common/windowsdrive.h
    ${CMAKE_SOURCE_DIR}/common/packagekind.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/chromiumflags.cpp ${CMAKE_SOURCE_DIR}/common/chromiumflags.h
)
target_include_directories(zirah-once PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-once PRIVATE Qt6::Core Qt6::Network Qt6::DBus)
install(TARGETS zirah-once RUNTIME DESTINATION bin)

qt_add_executable(zirah-once-window
    window/main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
)
set_source_files_properties(window/Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
foreach(qml Main Look OnceIcon DashedBox AskView OpeningView GoneView)
    set_source_files_properties(window/${qml}.qml PROPERTIES QT_RESOURCE_ALIAS ${qml}.qml)
endforeach()
qt_add_qml_module(zirah-once-window
    URI Zirah.Once
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES
        window/Main.qml
        window/Look.qml
        window/OnceIcon.qml
        window/DashedBox.qml
        window/AskView.qml
        window/OpeningView.qml
        window/GoneView.qml
    SOURCES
        window/oncewindow.cpp window/oncewindow.h
)
target_include_directories(zirah-once-window PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/window ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-once-window PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus
    zirahuiplugin
)
install(TARGETS zirah-once-window RUNTIME DESTINATION bin)
install(FILES org.zirah.Once.desktop DESTINATION share/applications)

# Tests (not installed): make tests APP=once; tests/trial.sh tries it for real on a test machine
qt_add_executable(zirah-once-tests EXCLUDE_FROM_ALL tests/tst_once.cpp made.cpp made.h store.h ${CMAKE_SOURCE_DIR}/common/once.h)
target_include_directories(zirah-once-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-once-tests PRIVATE Qt6::Core Qt6::Test)
