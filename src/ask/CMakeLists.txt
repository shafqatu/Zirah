# Ask Professor (canvas boards AIDesktop "An answer" and "Handing it things",
# AIRecords "Past answers"; one professor since 16 Dec 2026): the window where
# a person talks with the professor and the AI on this computer (src/ai,
# zirah-aid on the system bus) at length, carrying on what his card in the
# top bar began, hands it selected text or a text file, and rereads past answers.
#
#   zirah-ask                  /usr/bin; one window (a socket in $XDG_RUNTIME_DIR)
#   org.zirah.Ask.desktop      the app
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick DBus)
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)    # the history's sealing (aihistory.cpp)

qt_add_executable(zirah-ask
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/instancesocket.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
)
set_source_files_properties(Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# What the professor looks up before the model answers: Zirah Help's pages
# (src/help/pages) and the look-up his card uses too (src/common/professor)
include(${CMAKE_SOURCE_DIR}/help/pages.cmake)
include(${CMAKE_SOURCE_DIR}/common/professor/professor.cmake)
qt_add_qml_module(zirah-ask
    URI Zirah.Ask
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES
        Main.qml
        Look.qml
        ChatView.qml
        Turn.qml
        PictureBox.qml
        AnswerText.qml
        Suggestions.qml
        HandedChip.qml
        StateCard.qml
        FilePicker.qml
        HistoryView.qml
        IconButton.qml
        Sparkle.qml
        ${HELP_PAGES}
        ${PROFESSOR_FACTS}
    SOURCES
        askapp.cpp askapp.h
        # One conversation with his card in the top bar
        ${CMAKE_SOURCE_DIR}/common/professorchat.h
        # The assistant (Ai) and the person's kept answers (AiHistory)
        ${CMAKE_SOURCE_DIR}/common/aiclient.cpp ${CMAKE_SOURCE_DIR}/common/aiclient.h
        ${CMAKE_SOURCE_DIR}/common/aihistory.cpp ${CMAKE_SOURCE_DIR}/common/aihistory.h
)
target_include_directories(zirah-ask PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-ask PRIVATE
    Qt6::Core Qt6::Gui Qt6::GuiPrivate Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus
    OpenSSL::Crypto
    zirahuiplugin
)
target_compile_options(zirah-ask PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra>)
install(TARGETS zirah-ask RUNTIME DESTINATION bin)
install(FILES org.zirah.Ask.desktop DESTINATION share/applications)
