# The screenshot editor (agent "draw"), for src/screenshot/CMakeLists.txt:
#
#   include(editor/files.cmake)
#   qt_add_qml_module(<app> … QML_FILES … ${SCREENSHOT_EDITOR_QML} SOURCES … ${SCREENSHOT_EDITOR_SOURCES})
#   target_include_directories(<app> PRIVATE … ${SCREENSHOT_EDITOR_INCLUDES})
#   target_link_libraries(<app> PRIVATE … ${SCREENSHOT_EDITOR_LIBS})
#
# Paths are relative to src/screenshot. The QML and the C++ must go into the
# same QML module: Editor.qml uses Ocr and EditorFiles from it without an
# import (Qt's generated type registration includes ocr.h and editorfiles.h by
# name, hence the include folder). Editor.qml imports Zirah.Ui, Zirah.App
# (zirah::registerAppTypes) and Zirah.Draw, so src/draw must be built too
# (ZIRAH_ONLY="…;draw;screenshot"); without it the editor is left out.
set(SCREENSHOT_EDITOR_QML "")
set(SCREENSHOT_EDITOR_SOURCES "")
set(SCREENSHOT_EDITOR_LIBS "")
set(SCREENSHOT_EDITOR_INCLUDES "")
if(NOT TARGET zirahdrawplugin)
    message(STATUS "Screenshot editor left out: it needs Zirah.Draw (add draw to ZIRAH_ONLY)")
    return()
endif()
find_package(PkgConfig REQUIRED)
pkg_check_modules(ZIRAH_TESSERACT REQUIRED IMPORTED_TARGET tesseract)
find_package(Qt6 6.8 REQUIRED COMPONENTS Concurrent)

set(SCREENSHOT_EDITOR_QML
    editor/Editor.qml
    editor/EditorToolbar.qml
    editor/TextPanel.qml
    editor/TextOverlay.qml
    editor/SaveAsSheet.qml
    editor/EditorIcons.js
)
set(SCREENSHOT_EDITOR_SOURCES
    editor/ocr.cpp editor/ocr.h
    editor/editorfiles.cpp editor/editorfiles.h
)
set(SCREENSHOT_EDITOR_INCLUDES ${CMAKE_CURRENT_LIST_DIR})
set(SCREENSHOT_EDITOR_LIBS PkgConfig::ZIRAH_TESSERACT Qt6::Concurrent zirahdraw zirahdrawplugin)
