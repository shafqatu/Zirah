# zirah-widgets, the widget host (../CONTRACT.md): Zirah's own widgets, the
# walled ones' programs, the bar scripts, the "Add widgets" sheet and the
# "Add …?" card, org.zirah.Widgets, the shell's lines. Installed in
# /usr/libexec/zirah; the shell starts it (src/shell/plugins.h).
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick DBus Test)
find_package(LayerShellQt REQUIRED)

# Zirah's eight widgets and what feeds them (zirah/files.cmake sets
# ZIRAH_OWN_WIDGET_QML, ZIRAH_OWN_WIDGET_SOURCES, ZIRAH_OWN_WIDGET_LIBS,
# ZIRAH_OWN_WIDGET_INCLUDES)
include(${CMAKE_CURRENT_SOURCE_DIR}/zirah/files.cmake OPTIONAL)

qt_add_executable(zirah-widgets
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
)
qt_add_qml_module(zirah-widgets
    URI Zirah.WidgetHost
    VERSION 1.0
    QML_FILES
        Main.qml
        Sheet.qml
        AddCard.qml
        KeyCard.qml
        ZirahPlacement.qml
        ${ZIRAH_OWN_WIDGET_QML}
    SOURCES
        host.cpp host.h
        store.cpp store.h
        zwidget.cpp zwidget.h
        children.cpp children.h
        keybox.cpp keybox.h
        hostkeys.cpp
        ../net/rules.cpp ../net/rules.h
        # who calls the keys' methods (Control Panel's program, unsteered), in the bus's one answer
        ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/capture/trust.hpp
        ${CMAKE_SOURCE_DIR}/common/buscaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.h
        ${ZIRAH_OWN_WIDGET_SOURCES}
)
# Zirah's own widgets: which there are (the sheet, List(), Feeds)
qt_add_resources(zirah-widgets "ownwidgets" PREFIX "/zirah" BASE zirah FILES zirah/ownwidgets.json)
target_include_directories(zirah-widgets PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../net ${ZIRAH_OWN_WIDGET_INCLUDES})
target_link_libraries(zirah-widgets PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus
    LayerShellQt::Interface
    zirahuiplugin
    zirahwidgetkit
    zirahwidgetkitplugin
    ${ZIRAH_OWN_WIDGET_LIBS}
)
target_compile_options(zirah-widgets PRIVATE -Wall -Wextra)
# Development only: ZIRAH_WIDGET_WALLED / ZIRAH_WIDGET_NET may name other
# programs to start in their place (never in an image: the courier is handed keys)
option(ZIRAH_WIDGETS_DEV_PROGRAMS "Let ZIRAH_WIDGET_WALLED and ZIRAH_WIDGET_NET name other programs (development only)" OFF)
if(ZIRAH_WIDGETS_DEV_PROGRAMS)
    target_compile_definitions(zirah-widgets PRIVATE ZIRAH_WIDGETS_DEV_PROGRAMS)
endif()
install(TARGETS zirah-widgets RUNTIME DESTINATION libexec/zirah)

# A .zwidget file opens in the host's card (zirah-widgets --add)
install(FILES data/zirah-widgets.xml DESTINATION share/mime/packages)
install(FILES data/org.zirah.WidgetFile.desktop DESTINATION share/applications)

# make tests APP=widgets: .zwidget files, the reads/online scan, widgets.json,
# what scripts print (no screen, no QML)
add_executable(zirah-widgets-tests EXCLUDE_FROM_ALL
    tests/tst_widgets.cpp
    zwidget.cpp zwidget.h store.cpp store.h children.cpp children.h keybox.cpp keybox.h
    ../net/rules.cpp ../net/rules.h)
set_target_properties(zirah-widgets-tests PROPERTIES AUTOMOC ON)
target_include_directories(zirah-widgets-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../net)
target_link_libraries(zirah-widgets-tests PRIVATE Qt6::Core Qt6::Test)
