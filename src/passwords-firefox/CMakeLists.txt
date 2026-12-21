# Zirah Passwords for Firefox: the add-on (passwords@zirah) and its
# native-messaging bridge to the keyring. See README.md.
#
#   zirah-passwords-bridge     /usr/libexec/zirah/, started by Firefox for the add-on
#   org.zirah.passwords.json   /usr/lib/mozilla/native-messaging-hosts/ (Firefox looks
#                               only in /usr/lib and /usr/lib64 there, whatever the prefix)
#   zirah-passwords.xpi        /usr/share/zirah/firefox/, force-installed by policies.json
#
# Tests (not installed): tests/run-bridge-tests.sh runs the bridge against the
# real keyring daemon on a private bus; tests/content-test.html checks form
# detection and the panels in a browser.
include(GNUInstallDirs)

if(NOT TARGET zirah-keyring-client)
    message(FATAL_ERROR "passwords-firefox links the keyring's client library: build keyring too "
                        "(ZIRAH_ONLY=\"keyring;passwords-firefox\", keyring listed first)")
endif()
# Imported targets are per folder: find it here too (the bridge wipes buffers with it).
find_package(OpenSSL 3.2 REQUIRED COMPONENTS Crypto)

# ---- the bridge -----------------------------------------------------------------------------
set(ZIRAH_PASSWORDS_APP "${CMAKE_INSTALL_FULL_BINDIR}/zirah-passwords" CACHE STRING
    "The Passwords app, started by the add-on's “Open Passwords…”")
qt_add_executable(zirah-passwords-bridge
    bridge/main.cpp
    bridge/bridge.cpp bridge/bridge.h
    bridge/framing.cpp bridge/framing.h
    bridge/look.cpp bridge/look.h
)
target_link_libraries(zirah-passwords-bridge PRIVATE Qt6::Core Qt6::DBus OpenSSL::Crypto zirah-keyring-client)
target_include_directories(zirah-passwords-bridge PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_compile_definitions(zirah-passwords-bridge PRIVATE
    ZIRAH_PASSWORDS_APP="${ZIRAH_PASSWORDS_APP}")
target_compile_options(zirah-passwords-bridge PRIVATE -Wall -Wextra)
install(TARGETS zirah-passwords-bridge RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/zirah)

set(ZIRAH_PASSWORDS_BRIDGE "${CMAKE_INSTALL_FULL_LIBEXECDIR}/zirah/zirah-passwords-bridge")
configure_file(bridge/org.zirah.passwords.json.in ${CMAKE_CURRENT_BINARY_DIR}/org.zirah.passwords.json @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.zirah.passwords.json DESTINATION lib/mozilla/native-messaging-hosts)

# ---- the add-on -----------------------------------------------------------------------------
# An .xpi is a zip with manifest.json at its root. Fixed file order and times,
# so the same sources give the same file.
set(ZIRAH_XPI_FILES
    manifest.json
    background.js
    look.js
    forms.js
    panels.js
    content.js
    passkeys.js
    passkeys-page.js
    icons/passwords.svg
)
list(TRANSFORM ZIRAH_XPI_FILES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/extension/" OUTPUT_VARIABLE ZIRAH_XPI_SOURCES)
set(ZIRAH_XPI "${CMAKE_CURRENT_BINARY_DIR}/zirah-passwords.xpi")
add_custom_command(OUTPUT ${ZIRAH_XPI}
    COMMAND ${CMAKE_COMMAND} -E rm -f ${ZIRAH_XPI}
    # (zip keeps local times: TZ=UTC so every build machine writes the same ones)
    COMMAND ${CMAKE_COMMAND} -E env TZ=UTC ${CMAKE_COMMAND} -E tar cf ${ZIRAH_XPI} --format=zip "--mtime=2026-01-01 00:00:00 UTC"
            -- ${ZIRAH_XPI_FILES}
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/extension
    DEPENDS ${ZIRAH_XPI_SOURCES}
    COMMENT "Packing zirah-passwords.xpi"
    VERBATIM)
add_custom_target(zirah-passwords-xpi ALL DEPENDS ${ZIRAH_XPI})
install(FILES ${ZIRAH_XPI} DESTINATION ${CMAKE_INSTALL_DATADIR}/zirah/firefox)
