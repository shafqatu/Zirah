# Zirah Office (designed 6 Dec 2026, the canvas row "Next: Documents, like
# office"): Zirah's home for documents, which hands editing to Debian's
# LibreOffice walled by Zirah (a signed add-on fetched the first time someone
# edits), and the sealed readers that let Files, Quick Look and the safe
# viewer show office files without it.
#
#   /usr/bin/zirah-office               the window (home, templates, getting the
#                                        editor, the safe read-only viewer)
#   /usr/libexec/zirah-office-peek      the sealed reader: facts, pages drawn from
#                                        the words, thumbnails, copies without macros
#   /usr/libexec/zirah-office-edit      starts LibreOffice behind zirah-seal's walls
#                                        (spec "office") with Zirah's settings
#   /usr/libexec/zirah-office-ai        Zirah AI's door for the editor (one socket shown in
#                                        its walls; asks zirah-aid as "Zirah Office")
#   /usr/libexec/zirah-office-render    LibreOffice without a window in its own walls
#                                        (spec "office-render"): a copy in, a PDF out
#   qt6/plugins/styles/libzirahstyle.so Zirah's style for Qt Widgets apps (LibreOffice's
#                                        Qt 6 windows): each theme's colours and shapes
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Qml Quick DBus Concurrent)
find_package(PkgConfig REQUIRED)
pkg_check_modules(OFFICE_ARCHIVE REQUIRED IMPORTED_TARGET libarchive)

# ---- the sealed reader: QtCore and QtGui (drawing), libarchive; no network or D-Bus ----
add_executable(zirah-office-peek
    peek/main.cpp
    peek/model.cpp peek/model.h
    peek/draw.cpp peek/draw.h
    peek/strip.cpp peek/strip.h
    peek/sandbox.cpp peek/sandbox.h)
target_link_libraries(zirah-office-peek PRIVATE Qt6::Core Qt6::Gui PkgConfig::OFFICE_ARCHIVE)
target_compile_options(zirah-office-peek PRIVATE -Wall -Wextra)
install(TARGETS zirah-office-peek RUNTIME DESTINATION libexec)

# ---- the editor's door and its exact pages: plain C++, sealed by zirah-seal ----
add_executable(zirah-office-edit edit/main.cpp)
target_include_directories(zirah-office-edit PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_compile_options(zirah-office-edit PRIVATE -Wall -Wextra)
add_executable(zirah-office-render render/main.cpp)
target_include_directories(zirah-office-render PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_compile_options(zirah-office-render PRIVATE -Wall -Wextra)
install(TARGETS zirah-office-edit zirah-office-render RUNTIME DESTINATION libexec)

# ---- Zirah AI inside the editor: LibreOffice's one door to the AI service ----
# (the extension itself, src/office/ai/extension, is built into the signed office
# add-on by scripts/build-addon.sh, never into the image)
add_executable(zirah-office-ai
    ai/helper/main.cpp
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h)
set_target_properties(zirah-office-ai PROPERTIES AUTOMOC ON)
target_include_directories(zirah-office-ai PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-office-ai PRIVATE Qt6::Core Qt6::DBus)
target_compile_options(zirah-office-ai PRIVATE -Wall -Wextra)
install(TARGETS zirah-office-ai RUNTIME DESTINATION libexec)
install(FILES ai/helper/zirah-office-ai.socket ai/helper/zirah-office-ai@.service DESTINATION lib/systemd/user)

# ---- "Open this website?" for links in the editor (runs inside its walls) ----
qt_add_executable(zirah-office-link
    link/main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/askopener.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h)
qt_add_qml_module(zirah-office-link
    URI Zirah.OfficeLink
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES link/Link.qml)
target_include_directories(zirah-office-link PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-office-link PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate zirahuiplugin)
target_compile_options(zirah-office-link PRIVATE -Wall -Wextra)
install(TARGETS zirah-office-link RUNTIME DESTINATION libexec)

# ---- Zirah's style for Qt Widgets (LibreOffice's Qt 6 windows) ----
qt_add_plugin(zirahstyle CLASS_NAME ZirahStylePlugin style/zirahstyle.cpp style/zirahstyle.h)
target_link_libraries(zirahstyle PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets)
target_compile_options(zirahstyle PRIVATE -Wall -Wextra)
install(TARGETS zirahstyle LIBRARY DESTINATION ${QT6_INSTALL_PLUGINS}/styles)
# Pictures of the style in each theme (not installed): zirah-style-gallery THEME DARK OUT.png
add_executable(zirah-style-gallery style/gallery.cpp style/zirahstyle.cpp style/zirahstyle.h)
target_link_libraries(zirah-style-gallery PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets)

# ---- the window ----
qt_add_executable(zirah-office
    app/main.cpp
    app/officeapp.cpp app/officeapp.h
    ${CMAKE_SOURCE_DIR}/common/officepeek.cpp ${CMAKE_SOURCE_DIR}/common/officepeek.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
)
set_source_files_properties(app/Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE QT_RESOURCE_ALIAS Look.qml)
foreach(q Main Sidebar HomePage TemplatesPage GettingPage ViewerPage FileCard OfficeIcon Sheet IconBtn)
    set_source_files_properties(app/${q}.qml PROPERTIES QT_RESOURCE_ALIAS ${q}.qml)
endforeach()
qt_add_qml_module(zirah-office
    URI Zirah.Office
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES
        app/Main.qml app/Look.qml app/Sidebar.qml app/HomePage.qml app/TemplatesPage.qml app/GettingPage.qml
        app/ViewerPage.qml app/FileCard.qml app/OfficeIcon.qml app/Sheet.qml app/IconBtn.qml
)
if(NOT TARGET zirahprint)
    add_subdirectory(${CMAKE_SOURCE_DIR}/common/print ${CMAKE_BINARY_DIR}/common/print)
endif()
target_include_directories(zirah-office PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_link_libraries(zirah-office PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Concurrent
    zirahuiplugin zirahprint zirahprintplugin)
target_compile_options(zirah-office PRIVATE -Wall -Wextra)
install(TARGETS zirah-office RUNTIME DESTINATION bin)
install(FILES app/org.zirah.Office.desktop app/org.zirah.Office.Viewer.desktop DESTINATION share/applications)
install(FILES app/org.zirah.Office.service DESTINATION share/dbus-1/services)
file(GLOB OFFICE_TEMPLATES templates/*.docx templates/*.odt templates/*.xlsx templates/*.ods templates/*.pptx templates/*.odp templates/templates.json)
install(FILES ${OFFICE_TEMPLATES} DESTINATION share/zirah/office/templates)
# LibreOffice's "xdg-open", inside the editor's walls: Zirah's link question
install(PROGRAMS edit/xdg-open DESTINATION lib/zirah/office)
