# Zirah Camera (canvas board "Zirah Camera"): photos, films, QR codes and a
# mirror, from any camera PipeWire offers (USB webcams through V4L2, laptop
# cameras through libcamera). Sealed (src/seal spec "camera"): no network.
#
#   zirah-camera                    /usr/bin; one window (a socket in $XDG_RUNTIME_DIR, no D-Bus)
#   org.zirah.Camera.desktop        the app
#
#   zirah-camera --take [--for NAME]   Contacts' "Take one…": one picture, its path on stdout
#   zirah-camera --selftest DIR     codes, a photo and films without a camera
#   zirah-camera --screenshot OUT.png --theme NAME [--dark] --step STEP
#                                    the window as a step of the design shows it, offscreen
#                                    (ZIRAH_CAMERA_SCENES: a folder with the drawn scenes)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick DBus)
find_package(PkgConfig REQUIRED)
pkg_check_modules(PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)
pkg_check_modules(LIBAV REQUIRED IMPORTED_TARGET libavformat libavcodec libswscale libavutil)
pkg_check_modules(ZXING REQUIRED IMPORTED_TARGET zxing)
pkg_check_modules(EXIV2 REQUIRED IMPORTED_TARGET exiv2)
pkg_check_modules(QRENCODE REQUIRED IMPORTED_TARGET libqrencode)

qt_add_executable(zirah-camera
    main.cpp
    selftest.cpp selftest.h
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
)
set_source_files_properties(Tokens.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(zirah-camera
    URI Zirah.Camera
    VERSION 1.0
    QML_FILES
        Main.qml
        Tokens.qml
        CamIcons.js
        Picture.qml
        Controls.qml
        Shutter.qml
        ToolButton.qml
        SidePanel.qml
        CodePanel.qml
        CamerasPopup.qml
        PrefsPopup.qml
        WallNote.qml
        CamIcon.qml
    SOURCES
        pw.cpp pw.h
        filmer.cpp filmer.h
        codes.cpp codes.h
        shots.cpp shots.h
        view.cpp view.h
        app.cpp app.h
)
target_include_directories(zirah-camera PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-camera PRIVATE
    Qt6::Core Qt6::Gui Qt6::GuiPrivate Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus
    PkgConfig::PIPEWIRE PkgConfig::LIBAV PkgConfig::ZXING PkgConfig::EXIV2 PkgConfig::QRENCODE
    zirahuiplugin
)
target_compile_options(zirah-camera PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wno-missing-field-initializers>)
install(TARGETS zirah-camera RUNTIME DESTINATION bin)
install(FILES org.zirah.Camera.desktop DESTINATION share/applications)
