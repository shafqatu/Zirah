# The recorder's pipeline on its own, for tests (not installed, not part of
# the image build): a project of its own so it builds before and apart from
# the app.
#   cmake -G Ninja -S src/screenshot/recorder/tests -B <build dir> && cmake --build <build dir>
#   QT_QPA_PLATFORM=offscreen <build dir>/zirah-recorder-test record --format mp4
cmake_minimum_required(VERSION 3.25)
project(zirah-recorder-test LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml)
set(R ${CMAKE_CURRENT_SOURCE_DIR}/..)
# Plain add_executable: no QML in it, so no QML import scan
add_executable(zirah-recorder-test
    recorder-test.cpp
    ${R}/mkvstream.cpp ${R}/mkvstream.h
    ${R}/encoder.cpp ${R}/encoder.h
    ${R}/framepump.cpp ${R}/framepump.h
    ${R}/audiomixer.cpp ${R}/audiomixer.h
    ${R}/ffmpegargs.cpp ${R}/ffmpegargs.h
    ${R}/timeline.h
    ${R}/recorder.cpp ${R}/recorder.h
    ${R}/trimsession.cpp ${R}/trimsession.h
)
target_include_directories(zirah-recorder-test PRIVATE ${R})
target_link_libraries(zirah-recorder-test PRIVATE Qt6::Core Qt6::Gui Qt6::Qml)
target_compile_options(zirah-recorder-test PRIVATE -Wall -Wextra)

# The windows, drawn offscreen in each theme (needs the shared QML: src/ui)
qt_standard_project_setup(REQUIRES 6.8)
qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)
set(QT_QML_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml")
find_package(Qt6 6.8 REQUIRED COMPONENTS Quick DBus Svg Concurrent)
find_package(LayerShellQt REQUIRED)
add_subdirectory(${R}/../../ui ui)
set(COMMON ${R}/../../common)
qt_add_executable(zirah-recorder-ui-test ui-test.cpp ${COMMON}/zirahapp.cpp ${COMMON}/zirahapp.h)
include(${R}/files.cmake)
qt_add_qml_module(zirah-recorder-ui-test
    URI Zirah.Screenshot
    VERSION 1.0
    QML_FILES ${SCREENSHOT_RECORDER_QML} UiTest.qml
    SOURCES ${SCREENSHOT_RECORDER_SOURCES}
)
target_include_directories(zirah-recorder-ui-test PRIVATE ${R} ${COMMON})
# (files.cmake's QML paths are relative to this folder: ../X.qml, aliased to X.qml)
target_link_libraries(zirah-recorder-ui-test PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick ${SCREENSHOT_RECORDER_LIBS} zirahuiplugin)
target_compile_options(zirah-recorder-ui-test PRIVATE -Wall -Wextra)
