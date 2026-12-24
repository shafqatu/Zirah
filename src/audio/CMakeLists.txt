# Zirah Audio: the music player. The library from ~/Music (and other
# folders) in SQLite with FTS5 search, playlists as ~/Music/Playlists/*.m3u8,
# gapless playback through libmpv with ReplayGain, a 10-band equalizer,
# speed, output choice and a sleep timer, tag editing (TagLib), lyrics
# (.lrc beside the song, or in the file), MPRIS and Cast. Tags and cover
# art are read by a sealed helper, never in the app itself.
#
#   zirah-audio                    /usr/bin; one copy runs (D-Bus org.zirah.Audio, Open(paths))
#   zirah-audio-scan               /usr/libexec; reads tags, cover art and loudness, sealed
#                                   (seccomp + Landlock, scan/sandbox.h)
#   org.zirah.Audio.desktop        the app
#
#   zirah-audio --selftest DIR     checks without a screen (makes sample files in DIR with ffmpeg)
#   zirah-audio --screenshot OUT.png --theme NAME [--dark] --step STEP
#   zirah-audio-scan --check-sandbox --root DIR
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick DBus Concurrent)
find_package(PkgConfig REQUIRED)
pkg_check_modules(AUDIO_MPV REQUIRED IMPORTED_TARGET mpv>=2.0)
pkg_check_modules(AUDIO_TAGLIB REQUIRED IMPORTED_TARGET taglib>=2.0)
pkg_check_modules(AUDIO_SQLITE REQUIRED IMPORTED_TARGET sqlite3>=3.43)
pkg_check_modules(AUDIO_EBUR128 REQUIRED IMPORTED_TARGET libebur128)
pkg_check_modules(AUDIO_AV REQUIRED IMPORTED_TARGET libavformat libavcodec libswresample libavutil)

# ---- the sealed scanner: QtCore and QtGui (pictures) only, no Quick, network or D-Bus --------------
add_executable(zirah-audio-scan
    scan/main.cpp
    scan/reader.cpp scan/reader.h
    scan/loudness.cpp scan/loudness.h
    scan/sandbox.cpp scan/sandbox.h)
target_link_libraries(zirah-audio-scan PRIVATE Qt6::Core Qt6::Gui PkgConfig::AUDIO_TAGLIB PkgConfig::AUDIO_EBUR128 PkgConfig::AUDIO_AV)
target_compile_options(zirah-audio-scan PRIVATE -Wall -Wextra)
install(TARGETS zirah-audio-scan RUNTIME DESTINATION libexec)

# ---- the app ---------------------------------------------------------------------------------------
qt_add_executable(zirah-audio
    main.cpp
    selftest.cpp selftest.h
    samples.cpp samples.h
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp
)
set_source_files_properties(Tokens.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(zirah-audio
    URI Zirah.Audio
    VERSION 1.0
    QML_FILES
        Main.qml
        Tokens.qml
        AudioIcons.js
        IconButton.qml
        Cover.qml
        ChoiceChip.qml
        TagLabel.qml
        PageButton.qml
        SeekBar.qml
        VolumeSlider.qml
        PlayBar.qml
        Sidebar.qml
        AlbumGrid.qml
        AlbumPage.qml
        SongTable.qml
        ArtistsView.qml
        SearchView.qml
        NowPlaying.qml
        QueuePanel.qml
        SoundPanel.qml
        EqCurve.qml
        TagsSheet.qml
        AskSheet.qml
        AboutSheet.qml
        MiniPlayer.qml
    SOURCES
        formats.h
        song.cpp song.h
        artcache.cpp artcache.h
        scanclient.cpp scanclient.h
        playlistfile.cpp playlistfile.h
        library.cpp library.h
        models.cpp models.h
        player.cpp player.h
        queue.cpp queue.h
        sleeptimer.cpp sleeptimer.h
        lyrics.cpp lyrics.h
        tageditor.cpp tageditor.h
        mpris.cpp mpris.h
        castlink.cpp castlink.h
        audioapp.cpp audioapp.h
        demo.cpp
        layer.cpp layer.h
)
target_include_directories(zirah-audio PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-audio PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Concurrent
    LayerShellQt::Interface
    PkgConfig::AUDIO_MPV PkgConfig::AUDIO_TAGLIB PkgConfig::AUDIO_SQLITE
    zirahuiplugin
)
# A program running from the build tree uses the scanner built next to it
target_compile_definitions(zirah-audio PRIVATE
    ZIRAH_AUDIO_SCAN_DEV="$<TARGET_FILE:zirah-audio-scan>"
    ZIRAH_BUILD_DIR="${CMAKE_BINARY_DIR}")
add_dependencies(zirah-audio zirah-audio-scan)
target_compile_options(zirah-audio PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra>)
install(TARGETS zirah-audio RUNTIME DESTINATION bin)
install(FILES org.zirah.Audio.desktop DESTINATION share/applications)
