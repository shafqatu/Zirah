# Zirah's own widgets and their Feeds (src/widgets/host/zirah), for the host's
# CMakeLists.txt: include(${CMAKE_CURRENT_SOURCE_DIR}/zirah/files.cmake), then
#   qt_add_qml_module(zirah-widgets URI Zirah.WidgetHost …
#       QML_FILES ${ZIRAH_OWN_WIDGET_QML}  SOURCES ${ZIRAH_OWN_WIDGET_SOURCES})
#   target_include_directories(zirah-widgets PRIVATE ${ZIRAH_OWN_WIDGET_INCLUDES})
#   target_link_libraries(zirah-widgets PRIVATE ${ZIRAH_OWN_WIDGET_LIBS})
# The widgets import Zirah.Ui (Say, PathIcon, WeatherGlyph) and Zirah.Widgets (the
# kit), so the host links zirahuiplugin, which also brings src/language's code
# (language.h, used by feeds.cpp), and zirahwidgetkitplugin.
# Paths are absolute: the files may be included from any folder.
set(_zw ${CMAKE_CURRENT_LIST_DIR})

set(ZIRAH_OWN_WIDGET_QML
    ${_zw}/ClockWidget.qml
    ${_zw}/WeatherWidget.qml
    ${_zw}/EventsWidget.qml
    ${_zw}/ComputerWidget.qml
    ${_zw}/BatteryWidget.qml
    ${_zw}/NotesWidget.qml
    ${_zw}/WorldClocksWidget.qml
    ${_zw}/PhotoWidget.qml
    ${_zw}/ZirahWidgetHead.qml
)
# qt_add_qml_module wants files under the module's folder or an alias for each
foreach(_f IN LISTS ZIRAH_OWN_WIDGET_QML)
    get_filename_component(_n ${_f} NAME)
    set_source_files_properties(${_f} PROPERTIES QT_RESOURCE_ALIAS ${_n})
endforeach()

set(ZIRAH_OWN_WIDGET_SOURCES ${_zw}/feeds.cpp ${_zw}/feeds.h)

# (ownwidgets.json, the list the sheet shows, is the host's own resource
# ":/zirah/ownwidgets.json": src/widgets/host/CMakeLists.txt adds it)

set(ZIRAH_OWN_WIDGET_INCLUDES
    ${_zw}
    ${CMAKE_SOURCE_DIR}/common          # memory.h
    ${CMAKE_SOURCE_DIR}/language        # language.h (its code comes with zirahuiplugin)
)

# Weather's cache reader, Calendar's and Clocks' socket clients (src/weather, src/pim,
# src/clocks: built before src/widgets, see ZIRAH_PROGRAMS in src/CMakeLists.txt)
set(ZIRAH_OWN_WIDGET_LIBS zirah-weather-core zirah-pim-client zirah-clocks-client Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick)
unset(_zw)

# make tests APP=widgets: zirah-feeds-tests (../../tests/tst_feeds.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/../../tests/tst_feeds.cmake OPTIONAL)
