# Zirah.Widgets: the Widgets kit (src/widgets/CONTRACT.md). Everything a
# widget draws comes from here, so every widget looks like Zirah in each of
# the six looks: the host's own widgets (zirah-widgets), a person's widget in
# zirah-widget-walled, and Control Panel's previews of one.
#
# Programs link zirahwidgetkit and zirahwidgetkitplugin and `import Zirah.Widgets`;
# C++ can include widgetfeed.h (what feeds the kit: battery, computer, weather,
# calendar, the look; and the hooks that tell what a BarItem or QuickTile shows).
find_package(Qt6 REQUIRED COMPONENTS Core Gui Qml Quick)
qt_add_library(zirahwidgetkit STATIC)
set_source_files_properties(Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(zirahwidgetkit
    URI Zirah.Widgets
    VERSION 1.0
    QML_FILES
        Look.qml
        Widget.qml
        Label.qml
        Symbol.qml
        Ring.qml
        Meter.qml
        Spark.qml
        Countdown.qml
        Fetch.qml
        BarItem.qml
        MenuRow.qml
        QuickTile.qml
        Battery.qml
        Computer.qml
        Weather.qml
        Events.qml
        WidgetWindow.qml
    SOURCES
        widgetfeed.cpp widgetfeed.h
        widgetlayer.cpp widgetlayer.h       # a copy of src/video/layer.h, as WidgetLayer
)
target_include_directories(zirahwidgetkit PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirahwidgetkit PUBLIC Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick PRIVATE LayerShellQt::Interface)
target_compile_options(zirahwidgetkit PRIVATE -Wall -Wextra)
