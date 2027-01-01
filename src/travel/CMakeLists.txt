# Travel mode (CONTRACT.md): what you don't need on the trip stays at home,
# sealed on a drive, and comes back when you do.
#
#   core/                                            the trip itself: copied, compared, taken off, unpacked
#   /usr/libexec/zirah/zirah-travel-engine         org.zirah.Travel, in the session: does it, window or not
#   /usr/bin/zirah-travel                           the windows (org.zirah.Travel)
#   /usr/libexec/zirah/zirah-travel-sweep          root's part: the empty space, the journal, TRIM
find_package(Qt6 REQUIRED COMPONENTS DBus Network Test)

add_library(zirahtravelcore STATIC
    core/files.cpp core/files.h core/tarstream.cpp core/tarstream.h core/erase.cpp core/erase.h
    core/restic.cpp core/restic.h core/trip.cpp core/trip.h core/tracestext.cpp core/tracestext.h
)
target_include_directories(zirahtravelcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirahtravelcore PUBLIC Qt6::Core)
target_compile_options(zirahtravelcore PRIVATE -Wall -Wextra)

# Tests (not installed): make tests APP=travel. The trial is one trip's step as a
# program that can be killed anywhere; the hooks for that are in it only.
set(ZIRAH_TRAVEL_CORE core/files.cpp core/tarstream.cpp core/erase.cpp core/restic.cpp core/trip.cpp core/tracestext.cpp)
foreach(program zirah-travel-trial zirah-travel-tests zirah-travel-kills-tests)
    qt_add_executable(${program} EXCLUDE_FROM_ALL ${ZIRAH_TRAVEL_CORE} tests/fakehelpers.h)
    target_include_directories(${program} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core ${CMAKE_CURRENT_SOURCE_DIR}/tests ${CMAKE_SOURCE_DIR}/common)
    target_link_libraries(${program} PRIVATE Qt6::Core Qt6::Test)
    target_compile_definitions(${program} PRIVATE ZIRAH_TRAVEL_TESTHOOKS)
    target_compile_options(${program} PRIVATE -Wall -Wextra)
endforeach()
target_sources(zirah-travel-trial PRIVATE tests/trial.cpp)
# (the locks are zirah-securityd's: src/securityd)
foreach(program zirah-travel-tests zirah-travel-kills-tests)
    target_sources(${program} PRIVATE tests/tst_travel.cpp locks/locks.cpp locks/locks.h)
    add_dependencies(${program} zirah-travel-trial)
endforeach()
# (killing a trip at every step: minutes, in a program of its own)
target_compile_definitions(zirah-travel-kills-tests PRIVATE ZIRAH_TRAVEL_KILLS)
# (older versions against a stand-in service, on a bus of its own)
qt_add_executable(zirah-travel-versions-tests EXCLUDE_FROM_ALL tests/tst_versions.cpp engine/olderversions.cpp engine/olderversions.h ${ZIRAH_TRAVEL_CORE})
target_include_directories(zirah-travel-versions-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core ${CMAKE_CURRENT_SOURCE_DIR}/engine ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-travel-versions-tests PRIVATE Qt6::Core Qt6::DBus Qt6::Test)
target_compile_options(zirah-travel-versions-tests PRIVATE -Wall -Wextra)

# The engine, in the session
find_package(PkgConfig REQUIRED)
pkg_check_modules(TRAVEL_SQLITE REQUIRED IMPORTED_TARGET sqlite3>=3.40)
if(NOT TARGET zirah-keyring-client)
    find_package(OpenSSL 3.2 REQUIRED COMPONENTS Crypto)
    add_library(zirah-keyring-client STATIC
        ${CMAKE_SOURCE_DIR}/keyring/client/keyringclient.cpp ${CMAKE_SOURCE_DIR}/keyring/client/keyringclient.h
        ${CMAKE_SOURCE_DIR}/keyring/client/sessioncrypto.cpp ${CMAKE_SOURCE_DIR}/keyring/client/sessioncrypto.h)
    target_include_directories(zirah-keyring-client PUBLIC ${CMAKE_SOURCE_DIR}/keyring/client)
    target_link_libraries(zirah-keyring-client PUBLIC Qt6::Core Qt6::DBus OpenSSL::Crypto)
endif()
qt_add_executable(zirah-travel-engine
    engine/main.cpp engine/engine.cpp engine/engine.h engine/helpers.cpp engine/helpers.h
    engine/olderversions.cpp engine/olderversions.h
    ${CMAKE_SOURCE_DIR}/common/travelstate.h
    ${CMAKE_SOURCE_DIR}/common/protectedcaller.cpp ${CMAKE_SOURCE_DIR}/common/protectedcaller.h ${CMAKE_SOURCE_DIR}/common/buscaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.h
    ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/capture/trust.hpp
    ${CMAKE_SOURCE_DIR}/backup/backupcore.cpp ${CMAKE_SOURCE_DIR}/backup/backupcore.h
    ${CMAKE_SOURCE_DIR}/pim/core/accountsfile.cpp ${CMAKE_SOURCE_DIR}/pim/core/accountsfile.h
    ${CMAKE_SOURCE_DIR}/mail/secrets.cpp ${CMAKE_SOURCE_DIR}/mail/secrets_keyring.cpp ${CMAKE_SOURCE_DIR}/mail/secrets.h
)
# (cloud drives' key, for a trip that waits in one)
target_compile_definitions(zirah-travel-engine PRIVATE ZIRAH_SECRETS_SCHEMA="org.zirah.Clouds" ZIRAH_SECRETS_LABEL="Zirah cloud drives: "
                           ZIRAH_SECRETS_FOLDER="clouds")
target_include_directories(zirah-travel-engine PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/engine ${CMAKE_SOURCE_DIR}/backup ${CMAKE_SOURCE_DIR}/clouds/common
                           ${CMAKE_SOURCE_DIR}/pim/core ${CMAKE_SOURCE_DIR}/mail)
target_link_libraries(zirah-travel-engine PRIVATE zirahtravelcore zirah-keyring-client Qt6::DBus Qt6::Network PkgConfig::TRAVEL_SQLITE)
target_compile_options(zirah-travel-engine PRIVATE -Wall -Wextra)
install(TARGETS zirah-travel-engine RUNTIME DESTINATION libexec/zirah)
install(FILES data/zirah-travel-engine.service data/zirah-travel-signin.service DESTINATION lib/systemd/user)
install(FILES data/org.zirah.Travel.service DESTINATION share/dbus-1/services)

# The windows. Cards and tones are those of "Check for viruses" (src/viruscheck/window)
qt_add_executable(zirah-travel
    window/main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/sysfacts.cpp ${CMAKE_SOURCE_DIR}/common/sysfacts.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
)
set(ZIRAH_TRAVEL_QML_FILES)
foreach(qml IN ITEMS Main Plan TravelLook Line TopRound StepHead StepPage Door TripIcon SuitcaseFrame HouseFrame PackTile TileGrid PackPage KeyRing KeyCard KeyPicker KeysPage
                     WhereArt WhereCard WherePage SealPage ReadyPage HomeArt HomePage DonePage InsidePage BackSheet PaperSheet)
    set_source_files_properties(window/${qml}.qml PROPERTIES QT_RESOURCE_ALIAS ${qml}.qml)
    list(APPEND ZIRAH_TRAVEL_QML_FILES window/${qml}.qml)
endforeach()
set_source_files_properties(window/TravelLook.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
foreach(qml IN ITEMS VirusLook VirusArt VirusPath HeroCard PlainCard IconBox TwoLines ProgressLine LinkText RadioDot)
    set_source_files_properties(${CMAKE_SOURCE_DIR}/viruscheck/window/${qml}.qml PROPERTIES QT_RESOURCE_ALIAS ${qml}.qml)
    list(APPEND ZIRAH_TRAVEL_QML_FILES ${CMAKE_SOURCE_DIR}/viruscheck/window/${qml}.qml)
endforeach()
set_source_files_properties(${CMAKE_SOURCE_DIR}/viruscheck/window/VirusLook.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(zirah-travel
    URI Zirah.Travel
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES ${ZIRAH_TRAVEL_QML_FILES}
    SOURCES window/travelstart.h client/travelinfo.cpp client/travelinfo.h client/tripwords.h ${CMAKE_SOURCE_DIR}/common/travelstate.h
)
target_include_directories(zirah-travel PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/window ${CMAKE_CURRENT_SOURCE_DIR}/client ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/language)
target_link_libraries(zirah-travel PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus zirahuiplugin)
install(TARGETS zirah-travel RUNTIME DESTINATION bin)
install(FILES data/org.zirah.Travel.desktop DESTINATION share/applications)

# Root's part
add_executable(zirah-travel-sweep sweep/main.cpp)
target_compile_options(zirah-travel-sweep PRIVATE -Wall -Wextra)
target_link_libraries(zirah-travel-sweep PRIVATE ${CMAKE_DL_LIBS})
install(TARGETS zirah-travel-sweep RUNTIME DESTINATION libexec/zirah)
install(FILES data/zirah-travel-sweep.service DESTINATION lib/systemd/system)
install(FILES data/60-zirah-travel.rules DESTINATION share/polkit-1/rules.d)
