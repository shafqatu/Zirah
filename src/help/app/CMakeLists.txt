# Zirah Help (docs/design.md "The tour and Zirah Help"): what people want to
# do, in their own words, one question a page, with a picture of the place in
# their own look. "Show me on my screen" is the shell's (src/shell/GuideHost.qml).
#
#   zirah-help                 /usr/bin; one window (a socket in $XDG_RUNTIME_DIR)
#   org.zirah.Help.desktop     the app
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick DBus)

qt_add_executable(zirah-help
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/instancesocket.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
)
include(${CMAKE_SOURCE_DIR}/help/pages.cmake)
# The pictures show the real start button, and Control Panel's own names and drawings
set_source_files_properties(${CMAKE_SOURCE_DIR}/shell/LauncherMark.qml PROPERTIES QT_RESOURCE_ALIAS LauncherMark.qml)
# Items.js under its own name: Control Panel's Tile.qml imports it so (0.9.10's Help didn't start)
set_source_files_properties(${CMAKE_SOURCE_DIR}/controlpanel/Items.js PROPERTIES QT_RESOURCE_ALIAS Items.js)
set_source_files_properties(${CMAKE_SOURCE_DIR}/controlpanel/Tile.qml PROPERTIES QT_RESOURCE_ALIAS Tile.qml)
qt_add_qml_module(zirah-help
    URI Zirah.Help
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES
        Main.qml
        HomeView.qml
        QuestionList.qml
        PageView.qml
        QuestionRow.qml
        Picture.qml
        MockWindow.qml
        TopicIcon.qml
        HelpBar.qml
        ${CMAKE_SOURCE_DIR}/shell/LauncherMark.qml
        ${CMAKE_SOURCE_DIR}/controlpanel/Tile.qml
        ${CMAKE_SOURCE_DIR}/controlpanel/Items.js
        ${HELP_PAGES}
    SOURCES
        helpapp.cpp helpapp.h
)
target_include_directories(zirah-help PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-help PRIVATE
    Qt6::Core Qt6::Gui Qt6::GuiPrivate Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus
    zirahuiplugin
)
target_compile_options(zirah-help PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra>)
install(TARGETS zirah-help RUNTIME DESTINATION bin)
install(FILES org.zirah.Help.desktop DESTINATION share/applications)
