# Zirah Screenshot: screenshots of an area, a window or a screen, scrolling
# capture, text and colours from the screen, the thumbnail, pinned pictures,
# and (with its editor/ and recorder/ parts) marking up and recording.
#
#   zirah-screenshot                 /usr/bin; the D-Bus service and the command line.
#                                     The image installs it setgid zirah-capture (2755): that
#                                     group is how the capture plugin knows it, and it keeps
#                                     other apps from attaching to it (src/capture/capture.h)
#   org.zirah.Screenshot.desktop     the app (launcher)
#   org.zirah.Screenshot.service     D-Bus activation file for the session bus
#   zirah-screenshot.service         user unit D-Bus activation starts (log in the journal)
#   zirah-screenshot-tests           offscreen tests of the logic (not installed)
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

qt_add_executable(zirah-screenshot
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
    # who asked (callers.cpp, appinfo.cpp; protectedcaller.cpp below builds on it)
    ${CMAKE_SOURCE_DIR}/common/buscaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.h
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/packagekind.h
    ${CMAKE_SOURCE_DIR}/common/fullframes.h
)
qt_add_qml_module(zirah-screenshot
    URI Zirah.Screenshot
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
target_include_directories(zirah-screenshot PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/portal
    ${SCREENSHOT_EDITOR_INCLUDES} ${SCREENSHOT_RECORDER_INCLUDES})
foreach(part editor recorder)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${part})
        target_include_directories(zirah-screenshot PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/${part})
    endif()
endforeach()
target_link_libraries(zirah-screenshot PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Concurrent
    LayerShellQt::Interface
    PkgConfig::WaylandClient
    zirahuiplugin
    ${SCREENSHOT_EDITOR_LIBS}
    ${SCREENSHOT_RECORDER_LIBS}
)
# The capture plugin's client (src/capture); without it the app builds, says
# it can't read the screen, and can still be tried with ZIRAH_SCREENSHOT_FAKE
if(TARGET zirah-capture-client)
    target_link_libraries(zirah-screenshot PRIVATE zirah-capture-client)
    # Who may have a picture at once (callers.h), and how this program is recognised
    include(GNUInstallDirs)
    target_sources(zirah-screenshot PRIVATE ${CMAKE_SOURCE_DIR}/common/protectedcaller.cpp ${CMAKE_SOURCE_DIR}/common/protectedcaller.h)
    target_compile_definitions(zirah-screenshot PRIVATE ZIRAH_HAVE_CAPTURE=1
        SCREENSHOT_EXE="${CMAKE_INSTALL_FULL_BINDIR}/zirah-screenshot"
        SHELL_EXE="${CMAKE_INSTALL_FULL_BINDIR}/zirah-shell")
else()
    message(STATUS "zirah-screenshot: built without src/capture (add capture to ZIRAH_ONLY)")
endif()
# The marks engine (src/draw), for the editor
if(TARGET zirahdraw)
    target_link_libraries(zirah-screenshot PRIVATE zirahdraw)
    if(TARGET zirahdrawplugin)
        target_link_libraries(zirah-screenshot PRIVATE zirahdrawplugin)
    endif()
endif()
target_compile_options(zirah-screenshot PRIVATE -Wall -Wextra)
# Development only: scripted sessions with pictures of the app's own windows
# (selftest.h, tests/snapshots.sh). Never in images: the overlay shows the
# frozen screen, so a script read from the environment could save it.
option(ZIRAH_SCREENSHOT_SELFTEST "Build the scripted test hook (development only, never in images)" OFF)
if(ZIRAH_SCREENSHOT_SELFTEST)
    message(WARNING "zirah-screenshot: development build with the scripted test hook")
    target_sources(zirah-screenshot PRIVATE selftest.cpp selftest.h)
    target_compile_definitions(zirah-screenshot PRIVATE ZIRAH_SCREENSHOT_SELFTEST=1)
endif()

install(TARGETS zirah-screenshot RUNTIME DESTINATION bin)
install(FILES org.zirah.Screenshot.desktop DESTINATION share/applications)
install(FILES org.zirah.Screenshot.service DESTINATION share/dbus-1/services)
install(FILES zirah-screenshot.service DESTINATION lib/systemd/user)

# Tests without a screen: stitching made-up scrolls, colour words, file names, settings
find_package(Qt6 6.8 QUIET COMPONENTS Test)
if(Qt6Test_FOUND)
    qt_add_executable(zirah-screenshot-tests
        tests/logic.cpp
        stitcher.cpp stitcher.h
        saving.cpp saving.h
        colours.cpp colours.h
        settings.cpp settings.h
    )
    target_include_directories(zirah-screenshot-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(zirah-screenshot-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Test)
endif()
