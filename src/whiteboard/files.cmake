# What Zirah Whiteboard is made of: the one list both builds read, so a file
# added here is in both.
#   CMakeLists.txt beside this      Zirah's own program, zirah-whiteboard
#   ~/work/whiteboard               the Mac app, Whiteboard.app (its own main,
#                                   window frame, menu bar and print dialog)
# Paths are from this folder. main.cpp (one copy over D-Bus) is Zirah's alone.
set(WHITEBOARD_QML
    Main.qml
    WbIcons.js
    ToolButton.qml
    Popover.qml
    StyleRow.qml
    StylePanel.qml
    PenCard.qml
    DetectCard.qml
    FramesPanel.qml
    PagesPanel.qml
    SidePanel.qml
    QuickAdd.qml
    ConnectAISheet.qml
    BotSign.qml
    Watermark.qml
    ShapesLibrary.qml
    PictureBar.qml
    TextEditor.qml
    Sheet.qml
    NewBoardSheet.qml
    OpenSheet.qml
    ExportSheet.qml
    ShareSheet.qml
    JoinSheet.qml
    PointerMark.qml
    PicturePicker.qml
    PresentWindow.qml
    BoardChip.qml
    Choice.qml
    Tokens.qml
    CodeArea.qml
    MermaidPanel.qml
    MermaidMenu.qml
    MermaidSheet.qml
    MermaidFileSheet.qml
    DiagramBar.qml
)
set(WHITEBOARD_SOURCES
    roughpen.cpp roughpen.h
    parts.cpp parts.h
    element.cpp element.h
    board.cpp board.h
    share.cpp share.h
    identity.cpp identity.h
    testcerts.h
    policy.cpp policy.h
    oldnames.h
    templates.cpp
    chiptemplates.cpp chiptemplates.h
    waves.cpp waves.h
    mermaidcomplete.cpp mermaidcomplete.h
    aitools.cpp aiskills.cpp aitools.h
    aibridge.cpp aibridge.h
    aiconnect.cpp aiconnect.h
    mcpserver.cpp mcpserver.h
    render.cpp render.h
    canvas.cpp canvas.h
    canvasedit.cpp
    canvasmermaid.cpp
    canvasparts.cpp
    mermaidedit.cpp mermaidedit.h
    views.cpp views.h
    export.cpp export.h
    app.cpp app.h
    graphlayout.cpp graphlayout.h
    mermaid.cpp mermaid.h
    mermaidboard.cpp mermaidboard.h
    mm_graph.cpp
    mm_sequence.cpp
    mm_charts.cpp
    mm_plans.cpp
)
# --selftest, the same checks in both
set(WHITEBOARD_TESTS selftest.cpp selftest.h uitest.cpp)
