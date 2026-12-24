# Zirah Workflows, the window (Qt Quick in the desktop's look; no GTK or KDE)
qt_add_executable(zirah-workflows
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/aiclient.cpp ${CMAKE_SOURCE_DIR}/common/aiclient.h
)
set_source_files_properties(Tokens.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(zirah-workflows
    URI Zirah.Workflows
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES
        Main.qml
        Tokens.qml
        Icons.js
        Sidebar.qml
        Palette.qml
        Inspector.qml
        LibraryPage.qml
        WorkflowCard.qml
        MiniDiagram.qml
        Pill.qml
        EditorPage.qml
        Board.qml
        NodeBox.qml
        Picker.qml
        StickyNote.qml
        HazardStripes.qml
        TryStrip.qml
        RunsList.qml
        RunReport.qml
        ReachPanel.qml
        StartersSheet.qml
        DescribeSheet.qml
        Toast.qml
        MiniFlow.qml
        QuestionField.qml
        GalleryPage.qml
        RunsPage.qml
        LookInside.qml
        AskWindow.qml
        ShareSheet.qml
    SOURCES
        workflowsapp.cpp workflowsapp.h
        editor.cpp editor.h
        words.h
)
target_include_directories(zirah-workflows PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-workflows PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Concurrent
    zirah-workflows-core
    zirahuiplugin
)
target_compile_options(zirah-workflows PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wno-missing-field-initializers>)
install(TARGETS zirah-workflows RUNTIME DESTINATION bin)
install(FILES org.zirah.Workflows.desktop DESTINATION share/applications)
