# Ferrix Screenshot: screenshots of an area, a window or a screen, scrolling
# capture, text and colours from the screen, the thumbnail, pinned pictures,
# and (with its editor/ and recorder/ parts) marking up and recording.
#
#   ferrix-screenshot                 /usr/bin; the D-Bus service and the command line.
#                                     The image installs it setgid ferrix-capture (2755): that
#                                     group is how the capture plugin knows it, and it keeps
#                                     other apps from attaching to it (src/capture/capture.h)
#   org.ferrix.Screenshot.desktop     the app (launcher)
#   org.ferrix.Screenshot.service     D-Bus activation file for the session bus
#   ferrix-screenshot.service         user unit D-Bus activation starts (log in the journal)
#   ferrix-screenshot-tests           offscreen tests of the logic (not installed)
#
# editor/ (agent "draw") and recorder/ (agent "recorder") list their files in
# files.cmake; they build into this program and its QML module.
find_package(Qt6 6.8 REQUIRED COMPONENTS Concurrent)
find_package(PkgConfig REQUIRED)
pkg_check_modules(WaylandClient REQUIRED IMPORTED_TARGET wayland-client)   # clipper.cpp

set(SCREENSHOT_EDITOR_QML "")
set(SCREENSHOT_EDITOR_SOURCES "")
set(SCREENSHOT_EDITOR_LIBS "")
set(SCREENSHOT_EDITOR_INCLUDES "")
set(SCREENSHOT_EDITOR_RESOURCES "")
set(SCREENSHOT_RECORDER_QML "")
set(SCREENSHOT_RECORDER_SOURCES "")
set(SCREENSHOT_RECORDER_LIBS "")
set(SCREENSHOT_RECORDER_INCLUDES "")
set(SCREENSHOT_RECORDER_RESOURCES "")
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/editor/files.cmake)
    include(${CMAKE_CURRENT_SOURCE_DIR}/editor/files.cmake)
endif()
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/recorder/files.cmake)
    include(${CMAKE_CURRENT_SOURCE_DIR}/recorder/files.cmake)
endif()

set_source_files_properties(Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_executable(ferrix-screenshot
    main.cpp
    service.cpp service.h
    grabber.cpp grabber.h
    clipper.cpp clipper.h
    scrollworker.cpp scrollworker.h
    stitcher.cpp stitcher.h
    saving.cpp saving.h
    colours.cpp colours.h
    images.cpp images.h
    wayfire.cpp wayfire.h
    callers.cpp callers.h
    ${CMAKE_SOURCE_DIR}/portal/appinfo.cpp ${CMAKE_SOURCE_DIR}/portal/appinfo.h
    ${CMAKE_SOURCE_DIR}/common/ferrixapp.cpp ${CMAKE_SOURCE_DIR}/common/ferrixapp.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/packagekind.h
    ${CMAKE_SOURCE_DIR}/common/fullframes.h
)
qt_add_qml_module(ferrix-screenshot
    URI Ferrix.Screenshot
    VERSION 1.0
    QML_FILES
        Main.qml
        Look.qml
        Overlay.qml
        Shade.qml
        Pill.qml
        CaptureBar.qml
        ModeTile.qml
        BarMenu.qml
        ColourCard.qml
        ScrollPanel.qml
        Countdown.qml
        Thumbnail.qml
        PinWindow.qml
        AskCard.qml
        ${SCREENSHOT_EDITOR_QML}
        ${SCREENSHOT_RECORDER_QML}
    SOURCES
        app.cpp app.h
        settings.cpp settings.h
        layer.cpp layer.h
        loupe.cpp loupe.h
        ${SCREENSHOT_EDITOR_SOURCES}
        ${SCREENSHOT_RECORDER_SOURCES}
    RESOURCES
        ${SCREENSHOT_EDITOR_RESOURCES}
        ${SCREENSHOT_RECORDER_RESOURCES}
)
target_include_directories(ferrix-screenshot PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/portal
    ${SCREENSHOT_EDITOR_INCLUDES} ${SCREENSHOT_RECORDER_INCLUDES})
foreach(part editor recorder)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${part})
        target_include_directories(ferrix-screenshot PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/${part})
    endif()
endforeach()
target_link_libraries(ferrix-screenshot PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Concurrent
    LayerShellQt::Interface
    PkgConfig::WaylandClient
    ferrixuiplugin
    ${SCREENSHOT_EDITOR_LIBS}
    ${SCREENSHOT_RECORDER_LIBS}
)
# The capture plugin's client (src/capture); without it the app builds, says
# it can't read the screen, and can still be tried with FERRIX_SCREENSHOT_FAKE
if(TARGET ferrix-capture-client)
    target_link_libraries(ferrix-screenshot PRIVATE ferrix-capture-client)
    # Who may have a picture at once (callers.h), and how this program is recognised
    include(GNUInstallDirs)
    target_sources(ferrix-screenshot PRIVATE ${CMAKE_SOURCE_DIR}/common/protectedcaller.cpp ${CMAKE_SOURCE_DIR}/common/protectedcaller.h)
    target_compile_definitions(ferrix-screenshot PRIVATE FERRIX_HAVE_CAPTURE=1
        SCREENSHOT_EXE="${CMAKE_INSTALL_FULL_BINDIR}/ferrix-screenshot"
        SHELL_EXE="${CMAKE_INSTALL_FULL_BINDIR}/ferrix-shell")
else()
    message(STATUS "ferrix-screenshot: built without src/capture (add capture to FERRIX_ONLY)")
endif()
# The marks engine (src/draw), for the editor
if(TARGET ferrixdraw)
    target_link_libraries(ferrix-screenshot PRIVATE ferrixdraw)
    if(TARGET ferrixdrawplugin)
        target_link_libraries(ferrix-screenshot PRIVATE ferrixdrawplugin)
    endif()
endif()
target_compile_options(ferrix-screenshot PRIVATE -Wall -Wextra)
# Development only: scripted sessions with pictures of the app's own windows
# (selftest.h, tests/snapshots.sh). Never in images: the overlay shows the
# frozen screen, so a script read from the environment could save it.
option(FERRIX_SCREENSHOT_SELFTEST "Build the scripted test hook (development only, never in images)" OFF)
if(FERRIX_SCREENSHOT_SELFTEST)
    message(WARNING "ferrix-screenshot: development build with the scripted test hook")
    target_sources(ferrix-screenshot PRIVATE selftest.cpp selftest.h)
    target_compile_definitions(ferrix-screenshot PRIVATE FERRIX_SCREENSHOT_SELFTEST=1)
endif()

install(TARGETS ferrix-screenshot RUNTIME DESTINATION bin)
install(FILES org.ferrix.Screenshot.desktop DESTINATION share/applications)
install(FILES org.ferrix.Screenshot.service DESTINATION share/dbus-1/services)
install(FILES ferrix-screenshot.service DESTINATION lib/systemd/user)

# Tests without a screen: stitching made-up scrolls, colour words, file names, settings
find_package(Qt6 6.8 QUIET COMPONENTS Test)
if(Qt6Test_FOUND)
    qt_add_executable(ferrix-screenshot-tests
        tests/logic.cpp
        stitcher.cpp stitcher.h
        saving.cpp saving.h
        colours.cpp colours.h
        settings.cpp settings.h
    )
    target_include_directories(ferrix-screenshot-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(ferrix-screenshot-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Test)
endif()
