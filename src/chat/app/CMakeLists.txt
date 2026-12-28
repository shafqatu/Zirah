# Zirah Chat, the window (Qt Quick, in the desktop's look; no GTK or KDE)
qt_add_executable(zirah-chat
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/sysfacts.cpp ${CMAKE_SOURCE_DIR}/common/sysfacts.h
    ${CMAKE_SOURCE_DIR}/common/instancesocket.h ${CMAKE_SOURCE_DIR}/common/askopener.h ${CMAKE_SOURCE_DIR}/common/seal.h
)
set_source_files_properties(Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(zirah-chat
    URI Zirah.Chat
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES
        Main.qml
        Look.qml
        Store.qml
        IconBtn.qml
        Face.qml
        RelayArt.qml
        ChatList.qml
        ChatView.qml
        Bubble.qml
        FirstStart.qml
        AddSheet.qml
        PeopleSheet.qml
        ChatInfoSheet.qml
        SettingsSheet.qml
        PictureView.qml
        AttachPicker.qml
    SOURCES
        chatapp.cpp chatapp.h
)
target_include_directories(zirah-chat PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-chat PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::Network Qt6::DBus
    zirah-chat-core
    zirahuiplugin
)
target_compile_options(zirah-chat PRIVATE -Wall -Wextra)
install(TARGETS zirah-chat RUNTIME DESTINATION bin)
install(FILES org.zirah.Chat.desktop DESTINATION share/applications)
