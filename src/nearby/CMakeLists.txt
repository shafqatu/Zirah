# Nearby Share: files, links and text to phones and computers nearby, with
# LocalSend's open protocol (the canvas board NearbyShare). See README.md.
#
#   zirah-nearby                    /usr/bin; the window, and (--service) the background service
#   org.zirah.Nearby.desktop        the app (launcher, dock)
#   zirah-nearby.service            user unit, started by D-Bus activation or at login
#                                    while anyone may send (zirah-nearby --login)
#   org.zirah.Nearby.service        D-Bus activation file for the session bus
find_package(Qt6 6.8 REQUIRED COMPONENTS Network DBus)
find_package(OpenSSL 3 REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SODIUM REQUIRED IMPORTED_TARGET libsodium)
pkg_check_modules(QRENCODE REQUIRED IMPORTED_TARGET libqrencode)
option(ZIRAH_NEARBY_TESTING "Let any program use the service (tests only; never for an image)" OFF)

qt_add_library(zirah-nearby-engine STATIC
    engine.cpp engine-send.cpp engine.h
    httpserver.cpp httpserver.h
    identity.cpp identity.h
    protocol.cpp protocol.h
    store.cpp store.h
    service.cpp service.h
    linkdoor.cpp linkdoor.h
    ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/capture/trust.hpp
    ${CMAKE_SOURCE_DIR}/common/protectedcaller.cpp ${CMAKE_SOURCE_DIR}/common/protectedcaller.h ${CMAKE_SOURCE_DIR}/common/buscaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.h
)
# Share by link: the phone's page (link/), with Zirah Scan's copy of TweetNaCl and the mark
set_source_files_properties(${CMAKE_SOURCE_DIR}/scan/phone/nacl-fast.min.js PROPERTIES QT_RESOURCE_ALIAS nacl-fast.min.js)
set_source_files_properties(${CMAKE_SOURCE_DIR}/scan/phone/mark.svg PROPERTIES QT_RESOURCE_ALIAS mark.svg)
qt_add_resources(zirah-nearby-engine "nearby-link" PREFIX "/nearby-link" BASE link
    FILES link/index.html link/page.css link/page.js ${CMAKE_SOURCE_DIR}/scan/phone/nacl-fast.min.js ${CMAKE_SOURCE_DIR}/scan/phone/mark.svg)
target_include_directories(zirah-nearby-engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/capture)
target_link_libraries(zirah-nearby-engine PUBLIC Qt6::Core Qt6::Network Qt6::DBus OpenSSL::Crypto PkgConfig::SODIUM PkgConfig::QRENCODE)
target_compile_options(zirah-nearby-engine PRIVATE -Wall -Wextra)
if(ZIRAH_NEARBY_TESTING)
    target_compile_definitions(zirah-nearby-engine PUBLIC ZIRAH_NEARBY_TESTING)
endif()

# The service on its own (tests; not installed)
qt_add_executable(zirah-nearby-service tests/service-main.cpp)
target_link_libraries(zirah-nearby-service PRIVATE zirah-nearby-engine)
if(ZIRAH_NEARBY_ENGINE_ONLY)
    return()
endif()

qt_add_executable(zirah-nearby
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h
    # Names for devices from Contacts (Calendar and Contacts' service, src/pim)
    ${CMAKE_SOURCE_DIR}/pim/client/pimclient.cpp ${CMAKE_SOURCE_DIR}/pim/client/pimclient.h
)
qt_add_qml_module(zirah-nearby
    URI Zirah.Nearby
    VERSION 1.0
    QML_FILES
        Main.qml
        SendPage.qml
        DeviceBubble.qml
        ReceivedPage.qml
        DevicesPage.qml
        WhoPage.qml
        HowPage.qml
        Sheet.qml
        ComposeSheet.qml
        ComposeForm.qml
        ComposeWindow.qml
        CodeSheet.qml
        AddressSheet.qml
        PickSheet.qml
        LinkSheet.qml
        PersonLink.qml
        Glyphs.js
    SOURCES
        client.cpp client.h
)
target_include_directories(zirah-nearby PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR}
                           ${CMAKE_SOURCE_DIR}/pim/client ${CMAKE_SOURCE_DIR}/pim/core)
target_link_libraries(zirah-nearby PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Network
    zirah-nearby-engine zirahuiplugin
)
target_compile_options(zirah-nearby PRIVATE -Wall -Wextra)
install(TARGETS zirah-nearby RUNTIME DESTINATION bin)
install(FILES org.zirah.Nearby.desktop DESTINATION share/applications)
install(FILES zirah-nearby.service DESTINATION lib/systemd/user)
install(FILES org.zirah.Nearby.service DESTINATION share/dbus-1/services)

# Tests (not installed): the engine against a LocalSend peer in Python
#   tests/run-tests.sh (in the build VM)
