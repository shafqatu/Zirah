# Zirah Notes: the text editor, in the shell's look (Qt Quick, no GTK).
# Markdown files also show as a page (mdpreview), a folder as one book (book);
# a note's pictures are read by zirah-notes-pictures behind walls (zirah-seal
# "notes-pictures"/"notes-web-pictures" + AppArmor zirah.notes-pictures).
find_package(Qt6 6.8 REQUIRED COMPONENTS Network)
qt_add_executable(zirah-notes
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
)
qt_add_qml_module(zirah-notes
    URI Zirah.Notes
    VERSION 1.0
    QML_FILES
        Main.qml
        FindBar.qml
        FileDialog.qml
    SOURCES
        textdoc.cpp textdoc.h
        dirmodel.cpp dirmodel.h
        notesapp.cpp notesapp.h
        mdpreview.cpp mdpreview.h
        mdhighlight.cpp mdhighlight.h
        picturehelper.cpp picturehelper.h
        book.cpp book.h
)
target_include_directories(zirah-notes PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
# Print: Zirah's one print sheet (src/common/print)
if(NOT TARGET zirahprint)
    add_subdirectory(${CMAKE_SOURCE_DIR}/common/print ${CMAKE_BINARY_DIR}/common/print)
endif()
target_link_libraries(zirah-notes PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus
    zirahuiplugin zirahprint zirahprintplugin
)
install(TARGETS zirah-notes RUNTIME DESTINATION bin)

# The picture helper: beside zirah-notes in the build folder (Notes finds it
# there when it runs from the build), in /usr/libexec when installed
add_executable(zirah-notes-pictures pictures/main.cpp ${CMAKE_SOURCE_DIR}/common/seal.h)
target_include_directories(zirah-notes-pictures PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-notes-pictures PRIVATE Qt6::Core Qt6::Gui Qt6::Network)
target_compile_options(zirah-notes-pictures PRIVATE -Wall -Wextra)
install(TARGETS zirah-notes-pictures RUNTIME DESTINATION libexec)
install(FILES org.zirah.Notes.desktop DESTINATION share/applications)

# What the input method is told of a long line, every app's (common/surroundingcap.h;
# make tests APP=surroundingcap)
find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(zirah-surroundingcap-tests EXCLUDE_FROM_ALL tests/tst_surroundingcap.cpp ${CMAKE_SOURCE_DIR}/common/surroundingcap.h)
target_include_directories(zirah-surroundingcap-tests PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-surroundingcap-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Test)
