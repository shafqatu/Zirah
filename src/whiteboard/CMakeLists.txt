# Zirah Whiteboard (canvas boards Whiteboard and WhiteboardMore): an endless
# board with sketchy or normal shapes, fills, shape detection, joined arrows,
# pictures, frames and Present, templates, shape libraries and mind maps.
#
#   zirah-whiteboard                  /usr/bin; one copy runs (D-Bus org.zirah.Whiteboard)
#   org.zirah.Whiteboard.desktop      the app, and what opens .fxboard files
#   zirah-whiteboard.xml              the board file's type (application/x-zirah-board)
#
# Shape detection and the smoothing of freehand lines come from Zirah.Draw
# (src/draw, shared with Screenshot), so draw must be built too.
#
# The Mac app (~/work/whiteboard) is built from the same files: the list of
# them is files.cmake, which both read.
if(NOT TARGET zirahdraw)
    message(STATUS "Whiteboard left out: it needs Zirah.Draw (add draw to ZIRAH_ONLY)")
    return()
endif()
find_package(Qt6 6.8 REQUIRED COMPONENTS Svg DBus Network)

include(files.cmake)
set_source_files_properties(Tokens.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_executable(zirah-whiteboard
    main.cpp
    ${WHITEBOARD_TESTS}
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
)
qt_add_qml_module(zirah-whiteboard
    URI Zirah.Whiteboard
    VERSION 1.0
    QML_FILES ${WHITEBOARD_QML}
    SOURCES ${WHITEBOARD_SOURCES}
)
target_include_directories(zirah-whiteboard PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
# Print: Zirah's one print sheet (src/common/print)
if(NOT TARGET zirahprint)
    add_subdirectory(${CMAKE_SOURCE_DIR}/common/print ${CMAKE_BINARY_DIR}/common/print)
endif()
target_link_libraries(zirah-whiteboard PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::Svg Qt6::DBus Qt6::Network
    zirahuiplugin zirahdraw zirahdrawplugin zirahprint zirahprintplugin
)
target_compile_options(zirah-whiteboard PRIVATE -Wall -Wextra)
install(TARGETS zirah-whiteboard RUNTIME DESTINATION bin)
install(FILES org.zirah.Whiteboard.desktop DESTINATION share/applications)
install(FILES zirah-whiteboard.xml DESTINATION share/mime/packages)

# wb-mermaid-dev (not installed, -DZIRAH_WHITEBOARD_DEV=ON): the Mermaid
# readers and the drawing engine without the app, for working on the readers.
option(ZIRAH_WHITEBOARD_DEV "Build wb-mermaid-dev" OFF)
if(ZIRAH_WHITEBOARD_DEV)
    qt_add_executable(wb-mermaid-dev
        dev/mermaid_dev.cpp
        roughpen.cpp element.cpp board.cpp templates.cpp render.cpp export.cpp
        graphlayout.cpp mermaid.cpp mermaidboard.cpp mm_graph.cpp mm_sequence.cpp mm_charts.cpp mm_plans.cpp
    )
    target_include_directories(wb-mermaid-dev PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(wb-mermaid-dev PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Svg zirahdraw)
endif()

