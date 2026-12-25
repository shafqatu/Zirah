# Ask Professor, the chat window (0.9.6, boards AIWindow and AIWindowMore;
# one professor since 16 Dec 2026): the window where a person talks with the
# professor and the AI on this computer (src/ai, zirah-aid on the system bus)
# at length: chats kept sealed, projects, files read by Zirah's walled readers
# (zirah-search-read), the model and the style, the side sheet; and carries on
# what his card in the top bar began.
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
        Composer.qml
        Turn.qml
        FileChip.qml
        TextLink.qml
        PictureBox.qml
        AnswerText.qml
        StateCard.qml
        FilePicker.qml
        IconButton.qml
        Sparkle.qml
        Sidebar.qml
        Pop.qml
        ModelsMenu.qml
        OptionsPopover.qml
        AddModelSheet.qml
        ChatsPage.qml
        ProjectsPage.qml
        SettingsSheet.qml
        SideSheet.qml
        SaveSheet.qml
        ${HELP_PAGES}
        ${PROFESSOR_FACTS}
    SOURCES
        askapp.cpp askapp.h
        # Files read by Zirah's walled readers, and fitted to what the model reads at once
        filereader.cpp filereader.h fitting.h
        # The colours of the professor's code (0.9.8)
        codecolours.cpp codecolours.h codetokens.h
        ${CMAKE_SOURCE_DIR}/search/service/kinds.h
        # Whole chats from the history's entries
        ${CMAKE_SOURCE_DIR}/common/aichats.h
        # One conversation with his card in the top bar
        ${CMAKE_SOURCE_DIR}/common/professorchat.h
        # The assistant (Ai) and the person's kept answers (AiHistory)
        ${CMAKE_SOURCE_DIR}/common/aiclient.cpp ${CMAKE_SOURCE_DIR}/common/aiclient.h
        ${CMAKE_SOURCE_DIR}/common/aihistory.cpp ${CMAKE_SOURCE_DIR}/common/aihistory.h
)
target_include_directories(zirah-ask PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/search/service)
# Print and Save as PDF: Zirah's one print sheet (src/common/print)
if(NOT TARGET zirahprint)
    add_subdirectory(${CMAKE_SOURCE_DIR}/common/print ${CMAKE_BINARY_DIR}/common/print)
endif()
target_link_libraries(zirah-ask PRIVATE
    Qt6::Core Qt6::Gui Qt6::GuiPrivate Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus
    OpenSSL::Crypto
    zirahuiplugin zirahprint zirahprintplugin
)
target_compile_options(zirah-ask PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra>)
install(TARGETS zirah-ask RUNTIME DESTINATION bin)
install(FILES org.zirah.Ask.desktop DESTINATION share/applications)

# Tests for the pure parts (make compile builds them on demand): scripts/dev.sh --in-vm tests ask
find_package(Qt6 6.8 COMPONENTS Test)
if(Qt6Test_FOUND)
    qt_add_executable(zirah-ask-tests tests/tst_ask.cpp)
    set_target_properties(zirah-ask-tests PROPERTIES EXCLUDE_FROM_ALL TRUE)
    target_include_directories(zirah-ask-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/common)
    target_link_libraries(zirah-ask-tests PRIVATE Qt6::Core Qt6::Test)
endif()
