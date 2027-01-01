# zirah-keyring: the login keyring. A small daemon on the session bus that
# speaks the freedesktop Secret Service (for Mail and any libsecret app) and
# org.zirah.Keyring (for the Passwords app and the Firefox add-on), keeps
# everything encrypted under the login password, and asks for passwords in
# Zirah's own look. See FORMAT.md for the file format and the design notes,
# and org.zirah.Keyring.xml for the interface the apps use.
#
# Pieces:
#   zirah-keyring           daemon, CLI and the PAM helper (Qt Core + DBus, OpenSSL)
#   zirah-keyring-prompt    the password prompts (Qt Quick, layer shell), started by the daemon
#   pam_zirah_keyring.so    hands the login password to the keyring at login
#   zirah-keyring-client    small library the Passwords app and the Firefox bridge link
#   zirah-keyring-tests     tests, not installed (`ninja zirah-keyring-tests`)
include(GNUInstallDirs)
enable_language(C)

# Argon2id came with OpenSSL 3.2.
find_package(OpenSSL 3.2 REQUIRED COMPONENTS Crypto)
find_package(PkgConfig REQUIRED)

set(KEYRING_HELPER "${CMAKE_INSTALL_FULL_LIBEXECDIR}/zirah/zirah-keyring")
set(KEYRING_PROMPT "${CMAKE_INSTALL_FULL_LIBEXECDIR}/zirah/zirah-keyring-prompt")

# ---- the client library (also used by the daemon for the bus session crypto) ------
add_library(zirah-keyring-client STATIC
    client/keyringclient.cpp client/keyringclient.h
    client/sessioncrypto.cpp client/sessioncrypto.h
)
target_include_directories(zirah-keyring-client PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/client)
target_link_libraries(zirah-keyring-client PUBLIC Qt6::Core Qt6::DBus OpenSSL::Crypto)

# Test-only switches read from the environment (see testhooks.h). OFF for the
# installed keyring; the tests (here, in src/passwords and in
# src/passwords-firefox) need a build configured with it ON.
option(ZIRAH_KEYRING_TEST_HOOKS "Let tests steer the keyring through ZIRAH_KEYRING_* variables (never for installed builds)" OFF)

# ---- everything the daemon does, as a library the tests link too ------------------
add_library(zirah-keyring-core STATIC
    secure.cpp secure.h
    crypto.cpp crypto.h
    collection.cpp collection.h
    keyring.cpp keyring.h
    domains.cpp domains.h
    totp.cpp totp.h
    generator.cpp generator.h
    csvimport.cpp csvimport.h
    callers.cpp callers.h
    # Who asked, in the bus's one answer (GetConnectionCredentials, with its pidfd)
    ${CMAKE_SOURCE_DIR}/common/buscaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.h
    # The shell and the lock screen, told by their group (they can't be read in /proc)
    ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/capture/trust.hpp
    prompter.cpp prompter.h
    broker.cpp broker.h
    # Fingerprint login: the finger broker's socket (src/securityd/fingerbroker.h)
    fingerlink.cpp fingerlink.h
    control.cpp control.h
    secretservice.cpp secretservice.h
    # Each Lockers box's own keyring, on its own bus (0.9.7)
    boxbuses.cpp boxbuses.h
    zirahapi.cpp zirahapi.h
    passkey.cpp passkey.h
    passkeys.cpp passkeys.h
    pam/handoff.c pam/handoff.h
)
target_include_directories(zirah-keyring-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# browsers.h: the Chrome-type browsers Zirah Passwords' bridge may speak for
target_include_directories(zirah-keyring-core PRIVATE ${CMAKE_SOURCE_DIR}/browser-helpers)
# The browser bridges that may speak for a Chrome-type browser in its sandbox
# (callers.h, speakFor): Zirah Passwords' bridge, as zirah-browser-host starts it
set(KEYRING_SPEAKERS "${CMAKE_INSTALL_FULL_LIBEXECDIR}/zirah/zirah-passwords-bridge")
target_compile_definitions(zirah-keyring-core PUBLIC
    ZIRAH_KEYRING_PROMPT="${KEYRING_PROMPT}"
    ZIRAH_KEYRING_HELPER="${KEYRING_HELPER}"
    ZIRAH_KEYRING_SPEAKERS="${KEYRING_SPEAKERS}")
find_package(Qt6 REQUIRED COMPONENTS Network)
target_link_libraries(zirah-keyring-core PUBLIC zirah-keyring-client Qt6::Core Qt6::DBus Qt6::Network OpenSSL::Crypto)
set_target_properties(zirah-keyring-core zirah-keyring-client PROPERTIES POSITION_INDEPENDENT_CODE ON)

qt_add_executable(zirah-keyring main.cpp)
target_link_libraries(zirah-keyring PRIVATE zirah-keyring-core)
install(TARGETS zirah-keyring RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/zirah)

# ---- the prompts --------------------------------------------------------------------
qt_add_executable(zirah-keyring-prompt
    prompt/main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
)
qt_add_qml_module(zirah-keyring-prompt
    URI Zirah.KeyringPrompt
    VERSION 1.0
    QML_FILES prompt/Main.qml
    SOURCES prompt/promptcontroller.cpp prompt/promptcontroller.h
)
target_include_directories(zirah-keyring-prompt PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR}/prompt)
target_link_libraries(zirah-keyring-prompt PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate
    OpenSSL::Crypto
    LayerShellQt::Interface
    zirahuiplugin
)
install(TARGETS zirah-keyring-prompt RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/zirah)

# ---- systemd user units, D-Bus activation, PAM profile ------------------------------
configure_file(data/zirah-keyring.service.in ${CMAKE_CURRENT_BINARY_DIR}/zirah-keyring.service @ONLY)
configure_file(data/org.freedesktop.secrets.service.in ${CMAKE_CURRENT_BINARY_DIR}/org.freedesktop.secrets.service @ONLY)
configure_file(data/org.zirah.Keyring.service.in ${CMAKE_CURRENT_BINARY_DIR}/org.zirah.Keyring.service @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/zirah-keyring.service data/zirah-keyring.socket
        DESTINATION lib/systemd/user)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.freedesktop.secrets.service ${CMAKE_CURRENT_BINARY_DIR}/org.zirah.Keyring.service
        DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/services)
install(FILES data/pam-configs/zirah-keyring DESTINATION ${CMAKE_INSTALL_DATADIR}/pam-configs)
install(FILES org.zirah.Keyring.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/interfaces)

# ---- the PAM module -----------------------------------------------------------------
# Needs libpam0g-dev. Turn it off to build the rest on a machine without it.
option(ZIRAH_KEYRING_PAM "Build pam_zirah_keyring.so (needs libpam0g-dev)" ON)
if(ZIRAH_KEYRING_PAM)
    find_path(PAM_INCLUDE_DIR security/pam_modules.h)
    find_library(PAM_LIBRARY pam)
    if(NOT PAM_INCLUDE_DIR OR NOT PAM_LIBRARY)
        message(FATAL_ERROR "pam_zirah_keyring needs libpam0g-dev (or configure with -DZIRAH_KEYRING_PAM=OFF)")
    endif()
    add_library(pam_zirah_keyring MODULE pam/pam_zirah_keyring.c pam/handoff.c pam/handoff.h)
    set_target_properties(pam_zirah_keyring PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden)
    target_include_directories(pam_zirah_keyring PRIVATE ${PAM_INCLUDE_DIR})
    target_compile_definitions(pam_zirah_keyring PRIVATE ZIRAH_KEYRING_HELPER="${KEYRING_HELPER}")
    target_compile_options(pam_zirah_keyring PRIVATE -Wall -Wextra)
    target_link_libraries(pam_zirah_keyring PRIVATE ${PAM_LIBRARY})
    install(TARGETS pam_zirah_keyring LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/security)
endif()

# ---- tests (not installed) ----------------------------------------------------------
#   ninja zirah-keyring-tests zirah-keyring-ss-client zirah-keyring zirah-keyring-prompt
#   dbus-run-session -- ./src/keyring/zirah-keyring-tests
qt_add_executable(zirah-keyring-tests EXCLUDE_FROM_ALL tests/tests.cpp)
target_link_libraries(zirah-keyring-tests PRIVATE zirah-keyring-core)
target_compile_definitions(zirah-keyring-tests PRIVATE ZIRAH_KEYRING_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
# A libsecret client in C, as other programs talk to the keyring.
pkg_check_modules(LIBSECRET IMPORTED_TARGET libsecret-1)
if(LIBSECRET_FOUND)
    add_executable(zirah-keyring-ss-client EXCLUDE_FROM_ALL tests/ss-client.c)
    target_link_libraries(zirah-keyring-ss-client PRIVATE PkgConfig::LIBSECRET)
    target_compile_options(zirah-keyring-ss-client PRIVATE -Wall -Wextra)
endif()

if(ZIRAH_KEYRING_TEST_HOOKS)
    target_compile_definitions(zirah-keyring-core PUBLIC ZIRAH_KEYRING_TEST_HOOKS)
endif()

