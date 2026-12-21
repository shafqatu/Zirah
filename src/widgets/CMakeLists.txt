# Widgets and plugins (0.9.6 wish 4; the canvas board "WidgetsPlugins";
# CONTRACT.md says what the parts agree on):
#
#   kit/       the Widgets kit, QML module Zirah.Widgets (static, zirahwidgetkitplugin)
#   walled/    /usr/libexec/zirah/zirah-widget-walled: one person's widget, walled off;
#              Control Panel's live previews; bar scripts
#   host/      /usr/libexec/zirah/zirah-widgets: the widget host the shell starts
add_subdirectory(kit)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/walled/CMakeLists.txt)
    add_subdirectory(walled)
endif()
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/host/CMakeLists.txt)
    add_subdirectory(host)
endif()
