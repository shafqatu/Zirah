# Zirah Passwords: website passwords, verification codes and secure notes, in
# the desktop's look (Qt Quick, no GTK or KDE). Everything is kept by the login
# keyring (src/keyring) through its client library; this app has no network
# code. See passwordsapp.h.

# The keyring's client library comes from src/keyring; build it here when only
# this folder is being built.
if(NOT TARGET zirah-keyring-client)
    find_package(OpenSSL 3.2 REQUIRED COMPONENTS Crypto)
    add_library(zirah-keyring-client STATIC
        ${CMAKE_SOURCE_DIR}/keyring/client/keyringclient.cpp ${CMAKE_SOURCE_DIR}/keyring/client/keyringclient.h
        ${CMAKE_SOURCE_DIR}/keyring/client/sessioncrypto.cpp ${CMAKE_SOURCE_DIR}/keyring/client/sessioncrypto.h)
    target_include_directories(zirah-keyring-client PUBLIC ${CMAKE_SOURCE_DIR}/keyring/client)
    target_link_libraries(zirah-keyring-client PUBLIC Qt6::Core Qt6::DBus OpenSSL::Crypto)
endif()

qt_add_executable(zirah-passwords
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
)
# "The rest wait at home" while travelling (src/travel)
include(${CMAKE_SOURCE_DIR}/travel/sources.cmake)
qt_add_qml_module(zirah-passwords
    URI Zirah.Passwords
    VERSION 1.0
    QML_FILES
        Main.qml
        Icons.js
        Sidebar.qml
        ItemList.qml
        Detail.qml
        LockedView.qml
        SiteTile.qml
        Sheet.qml
        SheetBlock.qml
        SheetField.qml
        CheckBox.qml
        ItemSheet.qml
        ExportSheet.qml
        ImportSheet.qml
        FileDialog.qml
        AwayNote.qml
    SOURCES
        ${ZIRAH_TRAVEL_CLIENT}
        passwordsapp.cpp passwordsapp.h
        strength.cpp strength.h
        dirmodel.cpp dirmodel.h
)
target_include_directories(zirah-passwords PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR} ${ZIRAH_TRAVEL_INCLUDES})
target_link_libraries(zirah-passwords PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus
    zirah-keyring-client
    zirahuiplugin
)
install(TARGETS zirah-passwords RUNTIME DESTINATION bin)
install(FILES org.zirah.Passwords.desktop DESTINATION share/applications)
# .zirahpasswords exports open in Passwords (update-mime-database runs at image build)
install(FILES zirah-passwords.xml DESTINATION share/mime/packages)

# ---- tests (not installed) ------------------------------------------------------------
#   ninja zirah-passwords-tests zirah-keyring zirah-passwords
#   dbus-run-session -- ./passwords/zirah-passwords-tests
# Drives the app's side (PasswordsApp) against the real keyring daemon on a
# private bus, and plays the keyring's prompt itself (see tests/tests.cpp).
# Also seeds a test keyring with the design's made-up items for snapshots:
#   zirah-passwords-tests --seed
qt_add_executable(zirah-passwords-tests EXCLUDE_FROM_ALL
    tests/tests.cpp
    passwordsapp.cpp passwordsapp.h
    strength.cpp strength.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
)
find_package(Qt6 REQUIRED COMPONENTS Test)
target_include_directories(zirah-passwords-tests PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-passwords-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::DBus Qt6::Test zirah-keyring-client)

# Test switches only in test builds (see keyring/testhooks.h)
if(ZIRAH_KEYRING_TEST_HOOKS)
    target_compile_definitions(zirah-passwords PRIVATE ZIRAH_KEYRING_TEST_HOOKS)
    target_compile_definitions(zirah-passwords-tests PRIVATE ZIRAH_KEYRING_TEST_HOOKS)
endif()

