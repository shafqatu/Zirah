# Zirah Recorder (canvas board "Recorder"): records voice, calls and music
# from PipeWire into small files (Opus with DTX by default), with markers,
# trims, cuts and splits that don't re-encode Opus or AAC, noise reduction
# (FFmpeg's afftdn, no AI), and playback with libmpv.
#
#   zirah-recorder                 /usr/bin; one window (a socket in $XDG_RUNTIME_DIR, no D-Bus)
#   org.zirah.Recorder.desktop     the app
#
#   zirah-recorder --selftest DIR  checks without a microphone (sample sound made in DIR)
#   zirah-recorder --screenshot OUT.png --theme NAME [--dark] --step STEP
#                                   the window as a step of the design shows it, offscreen
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick Concurrent DBus)
find_package(PkgConfig REQUIRED)
pkg_check_modules(PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)
pkg_check_modules(OPUS REQUIRED IMPORTED_TARGET opus)
pkg_check_modules(LIBAV REQUIRED IMPORTED_TARGET libavformat libavcodec libavfilter libswresample libavutil)
pkg_check_modules(TAGLIB REQUIRED IMPORTED_TARGET taglib>=2.0)
pkg_check_modules(MPV REQUIRED IMPORTED_TARGET mpv>=2.0)

qt_add_executable(zirah-recorder
    main.cpp
    selftest.cpp selftest.h
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
)
set_source_files_properties(Tokens.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(zirah-recorder
    URI Zirah.Recorder
    VERSION 1.0
    QML_FILES
        Main.qml
        Tokens.qml
        RecorderIcons.js
        IconButton.qml
        BarButton.qml
        RecordButton.qml
        LevelMeter.qml
        RecordingsList.qml
        LeftoversCard.qml
        Stage.qml
        ControlBar.qml
        EditBar.qml
        SidePanel.qml
        SourcesPanel.qml
        QualityPanel.qml
        NoisePanel.qml
        DetailsPanel.qml
        ConsentCard.qml
        Chip.qml
        PanelSwitch.qml
        Toast.qml
    SOURCES
        basics.cpp basics.h
        presets.cpp presets.h
        writer.cpp writer.h
        media.cpp media.h
        tags.cpp tags.h
        trash.cpp trash.h
        edits.cpp edits.h
        capture.cpp capture.h
        sources.cpp sources.h
        recorder.cpp recorder.h
        library.cpp library.h
        editor.cpp editor.h
        player.cpp player.h
        waveform.cpp waveform.h
        app.cpp app.h
)
target_include_directories(zirah-recorder PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-recorder PRIVATE
    Qt6::Core Qt6::Gui Qt6::GuiPrivate Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::Concurrent Qt6::DBus
    PkgConfig::PIPEWIRE PkgConfig::OPUS PkgConfig::LIBAV PkgConfig::TAGLIB PkgConfig::MPV
    zirahuiplugin
)
target_compile_options(zirah-recorder PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wno-missing-field-initializers>)
install(TARGETS zirah-recorder RUNTIME DESTINATION bin)
install(FILES org.zirah.Recorder.desktop DESTINATION share/applications)
