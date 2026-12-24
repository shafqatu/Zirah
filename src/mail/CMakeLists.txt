# Zirah Mail: Gmail, Outlook and any IMAP/SMTP account, with S/MIME
# signing and encryption, in the desktop's look (Qt Quick, no GTK or KDE).
find_package(Qt6 REQUIRED COMPONENTS Network)
find_package(PkgConfig REQUIRED)
pkg_check_modules(VMIME REQUIRED IMPORTED_TARGET vmime)
pkg_check_modules(OPENSSL REQUIRED IMPORTED_TARGET openssl)

# Mail without its window: accounts, secrets, certificates, S/MIME, MIME,
# IMAP and SMTP. Shared by the app and its tests.
add_library(zirah-mail-core STATIC
    accounts.cpp accounts.h
    certstore.cpp certstore.h ossl.h
    mime.cpp mime.h
    net.cpp net.h
    oauth.cpp oauth.h
    secrets.cpp secrets.h secrets_keyring.cpp
    smime.cpp smime.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    # The one list of accounts shared with Calendar and Contacts (~/.config/zirah/accounts.json)
    ${CMAKE_SOURCE_DIR}/pim/core/accountsfile.cpp ${CMAKE_SOURCE_DIR}/pim/core/accountsfile.h
    # Calendar and Contacts' service, over Mail's narrow socket: invitations, address completion
    ${CMAKE_SOURCE_DIR}/pim/core/wire.h
)
target_include_directories(zirah-mail-core PUBLIC ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/pim/core)
# No D-Bus: Mail's passwords go over the keyring's own socket (secrets_keyring.cpp)
target_link_libraries(zirah-mail-core PUBLIC
    Qt6::Core Qt6::Gui Qt6::Network
    PkgConfig::VMIME PkgConfig::OPENSSL
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp")
qt_add_executable(zirah-mail
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/rowsmodel.cpp ${CMAKE_SOURCE_DIR}/common/rowsmodel.h
    ${CMAKE_SOURCE_DIR}/common/sysfacts.cpp ${CMAKE_SOURCE_DIR}/common/sysfacts.h
    # Calendar and Contacts' service over Mail's narrow socket (invitations, address completion)
    ${CMAKE_SOURCE_DIR}/pim/client/pimclient.cpp ${CMAKE_SOURCE_DIR}/pim/client/pimclient.h
)
target_include_directories(zirah-mail PRIVATE ${CMAKE_SOURCE_DIR}/pim/client)
qt_add_qml_module(zirah-mail
    URI Zirah.Mail
    VERSION 1.0
    QML_FILES
        Main.qml
        Sidebar.qml
        MessageList.qml
        Reader.qml
        Banner.qml
        Compose.qml
        RecipientField.qml
        # Invitations (Calendar and Contacts' service reads them; Mail answers)
        InviteCard.qml
        AccountSheet.qml
        AccountSettings.qml
        AttachPicker.qml
        ComposeWindow.qml
        InfoSheet.qml
        IconButton.qml
        Icons.js
    SOURCES
        mailapp.cpp mailapp.h
        partimages.cpp partimages.h
)
# Print: Zirah's one print sheet (src/common/print); the message goes to it as text
if(NOT TARGET zirahprint)
    add_subdirectory(${CMAKE_SOURCE_DIR}/common/print ${CMAKE_BINARY_DIR}/common/print)
endif()
target_link_libraries(zirah-mail PRIVATE
    zirah-mail-core
    Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::Concurrent
    zirahuiplugin zirahprint zirahprintplugin
)
install(TARGETS zirah-mail RUNTIME DESTINATION bin)
install(FILES org.zirah.Mail.desktop DESTINATION share/applications)
endif()

# Tests without a mail server: MIME, S/MIME and the secret file.
# Build with `ninja zirah-mail-tests`; not installed.
qt_add_executable(zirah-mail-tests EXCLUDE_FROM_ALL tests/tests.cpp)
target_link_libraries(zirah-mail-tests PRIVATE zirah-mail-core)
