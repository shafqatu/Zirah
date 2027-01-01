# Check for viruses (CONTRACT.md): ClamAV, as an add-on, looks at a file, a
# folder or a stick when someone asks.
#
#   /usr/bin/zirah-viruscheck                  the windows (org.zirah.VirusCheck)
#   /usr/libexec/zirah/zirah-virusd           the service: the list's fetch, and what's locked away
#   zirah-virus-engine (engine/) isn't built here: it's linked with ClamAV's
#   library, so the add-on builds it (mkosi/addons/viruscheck/build.sh).
find_package(Qt6 REQUIRED COMPONENTS Network DBus Test)
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)

qt_add_executable(zirah-virusd
    service/main.cpp
    service/virusd.cpp service/virusd.h
    service/store.cpp service/store.h
    ${CMAKE_SOURCE_DIR}/common/passwordwait.h
    ${CMAKE_SOURCE_DIR}/common/buscaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.h
)
target_include_directories(zirah-virusd PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/service ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-virusd PRIVATE Qt6::Core Qt6::DBus OpenSSL::Crypto)
target_compile_options(zirah-virusd PRIVATE -Wall -Wextra)
install(TARGETS zirah-virusd RUNTIME DESTINATION libexec/zirah)
install(FILES zirah-virusd.service zirah-virus-engine.socket zirah-virus-engine@.service zirah-virus-list.service
              zirah-viruses-tidy.service zirah-viruses-tidy.timer DESTINATION lib/systemd/system)
install(FILES org.zirah.Viruses.conf DESTINATION share/dbus-1/system.d)
install(FILES org.zirah.Viruses.service DESTINATION share/dbus-1/system-services)
install(FILES org.zirah.viruses.policy DESTINATION share/polkit-1/actions)
install(FILES zirah-viruses.sysusers DESTINATION lib/sysusers.d RENAME zirah-viruses.conf)
install(FILES freshclam.conf DESTINATION share/zirah/viruscheck)

qt_add_executable(zirah-viruscheck
    window/main.cpp
    ${CMAKE_SOURCE_DIR}/common/viruscheck.cpp ${CMAKE_SOURCE_DIR}/common/viruscheck.h ${CMAKE_SOURCE_DIR}/common/once.h
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/sysfacts.cpp ${CMAKE_SOURCE_DIR}/common/sysfacts.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
)
set_source_files_properties(window/VirusLook.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set(ZIRAH_VIRUS_QML Main VirusLook VirusArt VirusPath VirusBug VirusPage HeroCard PlainCard IconBox TwoLines Tag RadioDot ProgressLine PageBody PageHead Words LinkText
                     UnlockSheet PickPage FirstPage Belt CheckingPage NonePage FoundPage TroublePage HowPage)
foreach(qml IN LISTS ZIRAH_VIRUS_QML)
    set_source_files_properties(window/${qml}.qml PROPERTIES QT_RESOURCE_ALIAS ${qml}.qml)
    list(APPEND ZIRAH_VIRUS_QML_FILES window/${qml}.qml)
endforeach()
qt_add_qml_module(zirah-viruscheck
    URI Zirah.VirusCheck
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES ${ZIRAH_VIRUS_QML_FILES}
    SOURCES window/checkapp.cpp window/checkapp.h
)
target_include_directories(zirah-viruscheck PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/window ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/language)
target_link_libraries(zirah-viruscheck PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus
    zirahuiplugin
)
install(TARGETS zirah-viruscheck RUNTIME DESTINATION bin)
install(FILES org.zirah.VirusCheck.desktop DESTINATION share/applications)

# Tests (not installed): make tests APP=viruscheck. With the real engine:
# tests/engine-trial.py; with its walls, on a test machine: tests/trial.sh
qt_add_executable(zirah-viruscheck-tests EXCLUDE_FROM_ALL
    tests/tst_viruscheck.cpp
    service/store.cpp service/store.h
    ${CMAKE_SOURCE_DIR}/common/viruscheck.cpp ${CMAKE_SOURCE_DIR}/common/viruscheck.h ${CMAKE_SOURCE_DIR}/common/once.h
)
target_include_directories(zirah-viruscheck-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/service ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-viruscheck-tests PRIVATE Qt6::Core Qt6::DBus Qt6::Test OpenSSL::Crypto)
target_compile_options(zirah-viruscheck-tests PRIVATE -Wall -Wextra)
