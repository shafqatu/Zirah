# Problem reports (CONTRACT.md): a report of a crash or a problem, read before
# it goes, cleaned on this computer, sent only to Zirah's own report server
# (reports.zirah.org) and only with the person's yes, each time or once for all.
#
#   /usr/bin/zirah-problems                      the window: a report to read, a problem in your
#                                                own words, what came of it, the privacy page
#   /usr/libexec/zirah/zirah-problems-agent      as the person (zirah-problems.service, .timer):
#                                                makes the reports the desktop asked for, sends
#                                                what waits, asks once a day what became of them
#   /usr/libexec/zirah-problems-send             the only part that goes online (sealed: zirah-seal
#                                                "problems-send" + AppArmor zirah.problems-send)
#   receiver/                                    the server (Node), not part of the image
#
# All of it stays hidden while /usr/share/zirah/problems/receiver is missing or empty.
find_package(Qt6 REQUIRED COMPONENTS DBus Network Test)
include(${CMAKE_CURRENT_SOURCE_DIR}/sources.cmake)

set(ZIRAH_PROBLEMS_CORE
    core/store.cpp core/store.h core/scrub.cpp core/scrub.h core/make.cpp core/make.h core/sender.cpp core/sender.h
)

# The only part that goes online
# (the store only for the receiver's address and the size limit)
add_executable(zirah-problems-send send/main.cpp ${CMAKE_SOURCE_DIR}/common/seal.h core/store.cpp core/store.h)
target_include_directories(zirah-problems-send PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_link_libraries(zirah-problems-send PRIVATE Qt6::Core Qt6::Network)
target_compile_options(zirah-problems-send PRIVATE -Wall -Wextra)
install(TARGETS zirah-problems-send RUNTIME DESTINATION libexec)

add_executable(zirah-problems-agent agent/main.cpp ${ZIRAH_PROBLEMS_CORE})
target_include_directories(zirah-problems-agent PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_link_libraries(zirah-problems-agent PRIVATE Qt6::Core)
target_compile_options(zirah-problems-agent PRIVATE -Wall -Wextra)
install(TARGETS zirah-problems-agent RUNTIME DESTINATION libexec/zirah)
install(FILES zirah-problems.service zirah-problems.timer DESTINATION lib/systemd/user)

qt_add_executable(zirah-problems
    window/main.cpp
    ${ZIRAH_PROBLEMS_CORE}
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
)
set_source_files_properties(window/Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set(ZIRAH_PROBLEMS_QML Main Look HeroCard PlainCard IconBox TwoLines LinkText PageBody Hero PartRow WordsBox Paper
                       ReportPage CheckPage ProblemPage SentPage WaitPage SeePage PrivacyPage HowPage QuietPage)
set(ZIRAH_PROBLEMS_QML_FILES ${ZIRAH_PROBLEMS_SHARED_QML})
foreach(qml IN LISTS ZIRAH_PROBLEMS_QML)
    set_source_files_properties(window/${qml}.qml PROPERTIES QT_RESOURCE_ALIAS ${qml}.qml)
    list(APPEND ZIRAH_PROBLEMS_QML_FILES window/${qml}.qml)
endforeach()
qt_add_qml_module(zirah-problems
    URI Zirah.Problems
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES ${ZIRAH_PROBLEMS_QML_FILES}
    SOURCES window/problemsapp.cpp window/problemsapp.h
)
target_include_directories(zirah-problems PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/window ${CMAKE_CURRENT_SOURCE_DIR}/core ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-problems PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus
    zirahuiplugin
)
install(TARGETS zirah-problems RUNTIME DESTINATION bin)
install(FILES org.zirah.Problems.desktop DESTINATION share/applications)

# Tests (not installed): make tests APP=problems
qt_add_executable(zirah-problems-tests EXCLUDE_FROM_ALL
    tests/tst_problems.cpp
    ${ZIRAH_PROBLEMS_CORE}
)
target_include_directories(zirah-problems-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_link_libraries(zirah-problems-tests PRIVATE Qt6::Core Qt6::Test)
target_compile_options(zirah-problems-tests PRIVATE -Wall -Wextra)
