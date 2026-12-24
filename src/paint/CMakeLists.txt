# Zirah Paint (canvas boards Paint and PaintMore): layers, eight brushes with
# pen pressure, tidy shapes, selections, adjustments, filters, and OpenRaster
# (.ora) files that other painting apps open too.
#
#   zirah-paint                  /usr/bin; one copy runs (D-Bus org.zirah.Paint, Open(paths))
#   org.zirah.Paint.desktop      the app; .ora pictures open in it (mimeapps.list)
#
#   zirah-paint --selftest DIR   checks of the engine without a screen (developers)
#   zirah-paint --screenshot OUT.png --theme NAME [--dark] [--step STEP]
#                                 the window with the demo picture, drawn offscreen
#
# Tidy shapes uses Zirah.Draw's shape finder (src/draw, shared with Whiteboard
# and Screenshot), so draw comes first in the program list. Building Paint on
# its own (ZIRAH_ONLY=paint) brings draw in from here.
if(NOT TARGET zirahdraw)
    if(ZIRAH_ONLY AND NOT "draw" IN_LIST ZIRAH_ONLY)
        add_subdirectory(${CMAKE_SOURCE_DIR}/draw ${CMAKE_BINARY_DIR}/draw-for-paint EXCLUDE_FROM_ALL)
    else()
        message(FATAL_ERROR "Paint needs Zirah.Draw: put paint after draw in ZIRAH_PROGRAMS")
    endif()
endif()
find_package(Qt6 6.8 REQUIRED COMPONENTS Svg DBus)

set_source_files_properties(Tokens.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_executable(zirah-paint
    main.cpp
    selftest.cpp selftest.h
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
)
qt_add_qml_module(zirah-paint
    URI Zirah.Paint
    VERSION 1.0
    QML_FILES
        Main.qml
        Tokens.qml
        PaintIcons.js
        RailButton.qml
        ToolRail.qml
        OptionBar.qml
        BarChip.qml
        BarSlider.qml
        BarPill.qml
        IconButton.qml
        PanelSlider.qml
        PanelSwitch.qml
        Tile.qml
        PopCard.qml
        ColourPanel.qml
        LayersPanel.qml
        TidyPanel.qml
        SelectPanel.qml
        AdjustPanel.qml
        FiltersPanel.qml
        SavePanel.qml
        BrushPopup.qml
        BlendPopup.qml
        SelectionBar.qml
        StatusBar.qml
        NewSheet.qml
        OpenSheet.qml
        TextEntry.qml
    SOURCES
        pixels.cpp pixels.h
        brush.cpp brush.h
        document.cpp document.h
        ora.cpp ora.h
        demo.cpp demo.h
        canvas.cpp canvas.h
        app.cpp app.h
        images.cpp images.h
)
# Paint's icon, drawn for each theme (branding/icons, generated from
# FxIcon.dc.html): shown in the New picture sheet when the installed
# pictures aren't there (screenshots in a build tree)
set(paint_icons "")
foreach(theme frosted glass gel unix gray mono)
    set(icon "${CMAKE_SOURCE_DIR}/../branding/icons/${theme}/paint.svg")
    if(EXISTS "${icon}")
        set_source_files_properties("${icon}" PROPERTIES QT_RESOURCE_ALIAS "${theme}.svg")
        list(APPEND paint_icons "${icon}")
    endif()
endforeach()
qt_add_resources(zirah-paint "paint_icons" PREFIX "/paint/icons" FILES ${paint_icons})

# The pixel loops (blending, brushes, filters, strokes) are what painting waits on:
# optimised even in a debug build, where they would be several times slower
set_source_files_properties(pixels.cpp brush.cpp document.cpp PROPERTIES COMPILE_OPTIONS "-O2")

target_include_directories(zirah-paint PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-paint PRIVATE
    Qt6::Core Qt6::CorePrivate Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Svg Qt6::DBus
    zirahuiplugin zirahdraw
)
target_compile_options(zirah-paint PRIVATE -Wall -Wextra)
install(TARGETS zirah-paint RUNTIME DESTINATION bin)
install(FILES org.zirah.Paint.desktop DESTINATION share/applications)
