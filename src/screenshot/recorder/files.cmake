# The recorder's part of zirah-screenshot (src/screenshot/recorder): screen
# recording, the recording bar, drawing on the screen, the camera bubble and
# the trim window. Included by src/screenshot/CMakeLists.txt, which puts
#   SCREENSHOT_RECORDER_QML       into its QML module's QML_FILES
#   SCREENSHOT_RECORDER_SOURCES   into the module's sources (QML_ELEMENT types: Recorder,
#                                 RecorderLayer, TrimSession, VideoSinkView)
#   SCREENSHOT_RECORDER_LIBS      into target_link_libraries
#
# At run time: ffmpeg and ffprobe (encoding, trimming, thumbnails), pw-record
# (pipewire-bin: the microphone and the sound from apps), libqt6multimedia6
# and qml6-module-qtmultimedia (camera bubble, playback in the trim window).
find_package(Qt6 6.8 REQUIRED COMPONENTS Quick Multimedia)

# QML paths relative to the including folder (qt_add_qml_module wants them so).
file(RELATIVE_PATH _rec ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_LIST_DIR})
set(SCREENSHOT_RECORDER_QML "")
foreach(name RecorderUi RecordingState RecordingBar RecordingFrame DrawOnScreen CameraBubble
             TrimWindow TrimTimeline PlayGlyph)
    list(APPEND SCREENSHOT_RECORDER_QML ${_rec}/${name}.qml)
    # At the module's top level (not under recorder/), so these files see the
    # module's C++ types, and the app finds them as "RecorderUi.qml" beside its own.
    set_source_files_properties(${_rec}/${name}.qml PROPERTIES QT_RESOURCE_ALIAS ${name}.qml)
endforeach()

set(SCREENSHOT_RECORDER_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/recorder.cpp ${CMAKE_CURRENT_LIST_DIR}/recorder.h
    ${CMAKE_CURRENT_LIST_DIR}/timeline.h
    ${CMAKE_CURRENT_LIST_DIR}/framepump.cpp ${CMAKE_CURRENT_LIST_DIR}/framepump.h
    ${CMAKE_CURRENT_LIST_DIR}/audiomixer.cpp ${CMAKE_CURRENT_LIST_DIR}/audiomixer.h
    ${CMAKE_CURRENT_LIST_DIR}/encoder.cpp ${CMAKE_CURRENT_LIST_DIR}/encoder.h
    ${CMAKE_CURRENT_LIST_DIR}/mkvstream.cpp ${CMAKE_CURRENT_LIST_DIR}/mkvstream.h
    ${CMAKE_CURRENT_LIST_DIR}/ffmpegargs.cpp ${CMAKE_CURRENT_LIST_DIR}/ffmpegargs.h
    ${CMAKE_CURRENT_LIST_DIR}/trimsession.cpp ${CMAKE_CURRENT_LIST_DIR}/trimsession.h
    ${CMAKE_CURRENT_LIST_DIR}/videosinkview.cpp ${CMAKE_CURRENT_LIST_DIR}/videosinkview.h
    ${CMAKE_CURRENT_LIST_DIR}/recorderlayer.cpp ${CMAKE_CURRENT_LIST_DIR}/recorderlayer.h
)

# QuickPrivate: whole-frame painting with the software renderer (common/fullframes.h)
set(SCREENSHOT_RECORDER_LIBS Qt6::Quick Qt6::QuickPrivate Qt6::Multimedia LayerShellQt::Interface)
# The screen comes through Zirah's capture plugin; without its client library
# (a build of the app alone) the recorder builds, and start() reports that it
# can't see the screen.
if(TARGET zirah-capture-client)
    list(APPEND SCREENSHOT_RECORDER_LIBS zirah-capture-client)
    set_source_files_properties(${CMAKE_CURRENT_LIST_DIR}/framepump.cpp PROPERTIES
                                COMPILE_DEFINITIONS ZIRAH_RECORDER_HAVE_CAPTURE=1)
endif()
