# Zirah.Print: one print sheet for every app (canvas board PrintEmail). The
# sheet (PrintSheet.qml: the printer, pages, copies, both sides, pages on a
# sheet, ink, paper and turn, beside the pages as they'll come out), its
# window-free overlay for Zirah's own apps (PrintOverlay.qml) and its C++
# side over this computer's CUPS (printservice.h). The pages are drawn by
# Zirah's safe PDF reader (printpages.h over src/common/pdfrender), so no app
# that shows the sheet parses a PDF itself.
#
# Brought in by whoever uses it (Pictures, Notes, Zirah Reader, Mail,
# Whiteboard, the print portal):
#   if(NOT TARGET zirahprint)
#       add_subdirectory(${CMAKE_SOURCE_DIR}/common/print ${CMAKE_BINARY_DIR}/common/print)
#   endif()
#   target_link_libraries(APP PRIVATE zirahprint zirahprintplugin)
# and `import Zirah.Print` in QML.
find_package(PkgConfig REQUIRED)
pkg_check_modules(FXPRINT_CUPS REQUIRED IMPORTED_TARGET GLOBAL cups)
if(NOT TARGET zirahpdfrender)
    add_subdirectory(${CMAKE_SOURCE_DIR}/reader/render ${CMAKE_BINARY_DIR}/reader/render)
endif()

qt_add_library(zirahprint STATIC)
qt_add_qml_module(zirahprint
    URI Zirah.Print
    VERSION 1.0
    QML_FILES
        PrintSheet.qml
        PrintOverlay.qml
        PrintTile.qml
        PrintCaption.qml
        PrintPaper.qml
    SOURCES
        printservice.cpp printservice.h
        printpages.cpp printpages.h
)
target_include_directories(zirahprint PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirahprint PUBLIC Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Concurrent zirahpdfrender PkgConfig::FXPRINT_CUPS)
target_compile_options(zirahprint PRIVATE -Wall -Wextra)
