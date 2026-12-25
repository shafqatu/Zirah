# Zirah Whiteboard's board files (.fxboard, and PNGs that carry a board): the
# loading code in src/whiteboard (board.cpp, element.cpp) and what draws a
# board's thumbnail (render.cpp), with the parts of Zirah.Draw they use
# (src/draw/sketch.cpp).
#   fuzz-whiteboard-board
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml)

set(_wb ${CMAKE_SOURCE_DIR}/whiteboard)
zirah_fuzz(whiteboard-board
    SOURCES whiteboard_board.cpp
            ${_wb}/board.cpp ${_wb}/board.h ${_wb}/element.cpp ${_wb}/roughpen.cpp ${_wb}/parts.cpp ${_wb}/waves.cpp
            ${_wb}/mermaidboard.cpp ${_wb}/graphlayout.cpp ${_wb}/render.cpp
            # (Mermaid's readers: a diagram on a board is drawn again from its text when it changes)
            ${_wb}/mermaid.cpp ${_wb}/mm_graph.cpp ${_wb}/mm_sequence.cpp ${_wb}/mm_charts.cpp ${_wb}/mm_plans.cpp
            ${CMAKE_SOURCE_DIR}/draw/sketch.cpp
    LIBS Qt6::Core Qt6::Gui Qt6::Qml
    INCLUDES ${_wb} ${CMAKE_SOURCE_DIR}/draw)
