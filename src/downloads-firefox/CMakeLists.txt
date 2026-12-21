# Zirah Downloads for Firefox: the add-on (downloads@zirah) that hands big
# downloads over to Zirah Downloads, and its native-messaging bridge. See README.md.
#
#   zirah-downloads-bridge     /usr/libexec/zirah/, started by Firefox for the add-on
#   org.zirah.downloads.json   /usr/lib/mozilla/native-messaging-hosts/ (Firefox looks
#                               only in /usr/lib and /usr/lib64 there, whatever the prefix)
#   zirah-downloads.xpi        /usr/share/zirah/firefox/, force-installed by policies.json
#
# Shared with ../passwords-firefox: the theme reader (bridge/look.cpp) and the
# theme table the panel draws with (extension/look.js).
#
# Tests (not installed): tests/run-bridge-tests.sh runs the bridge against a
# stand-in Downloads on a private bus; node tests/background-test.mjs checks
# the add-on's rules and the checksum finder.
include(GNUInstallDirs)

set(ZIRAH_FIREFOX_EXE "/usr/lib/firefox-esr/firefox-esr" CACHE STRING
    "Firefox's own program: the downloads bridge runs only as its child")
set(ZIRAH_PASSWORDS_FIREFOX_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../passwords-firefox")

# ---- the bridge -----------------------------------------------------------------------------
set(ZIRAH_DOWNLOADS_BRIDGE_SOURCES
    bridge/main.cpp
    bridge/bridge.cpp bridge/bridge.h
    bridge/framing.cpp bridge/framing.h
    ${ZIRAH_PASSWORDS_FIREFOX_DIR}/bridge/look.cpp ${ZIRAH_PASSWORDS_FIREFOX_DIR}/bridge/look.h
)
function(zirah_downloads_bridge target)
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/bridge ${ZIRAH_PASSWORDS_FIREFOX_DIR}/bridge ${CMAKE_SOURCE_DIR}/common)
    target_link_libraries(${target} PRIVATE Qt6::Core Qt6::DBus)
    target_compile_definitions(${target} PRIVATE
        ZIRAH_FIREFOX_EXE="${ZIRAH_FIREFOX_EXE}")
    target_compile_options(${target} PRIVATE -Wall -Wextra)
endfunction()

qt_add_executable(zirah-downloads-bridge ${ZIRAH_DOWNLOADS_BRIDGE_SOURCES})
zirah_downloads_bridge(zirah-downloads-bridge)
install(TARGETS zirah-downloads-bridge RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/zirah)

set(ZIRAH_DOWNLOADS_BRIDGE "${CMAKE_INSTALL_FULL_LIBEXECDIR}/zirah/zirah-downloads-bridge")
configure_file(bridge/org.zirah.downloads.json.in ${CMAKE_CURRENT_BINARY_DIR}/org.zirah.downloads.json @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.zirah.downloads.json DESTINATION lib/mozilla/native-messaging-hosts)

# ---- the add-on -----------------------------------------------------------------------------
# An .xpi is a zip with manifest.json at its root. The files are gathered in
# one folder (look.js comes from passwords-firefox), then packed with fixed
# file order and times, so the same sources give the same file.
set(ZIRAH_DL_XPI_FILES
    manifest.json
    look.js
    checksum.js
    background.js
    panel.js
    icons/downloads.svg
)
set(ZIRAH_DL_XPI_STAGE "${CMAKE_CURRENT_BINARY_DIR}/xpi")
set(ZIRAH_DL_XPI_STAGED "")
foreach(file IN LISTS ZIRAH_DL_XPI_FILES)
    if(file STREQUAL "look.js")
        set(source "${ZIRAH_PASSWORDS_FIREFOX_DIR}/extension/look.js")
    else()
        set(source "${CMAKE_CURRENT_SOURCE_DIR}/extension/${file}")
    endif()
    add_custom_command(OUTPUT ${ZIRAH_DL_XPI_STAGE}/${file}
        COMMAND ${CMAKE_COMMAND} -E copy ${source} ${ZIRAH_DL_XPI_STAGE}/${file}
        DEPENDS ${source}
        VERBATIM)
    list(APPEND ZIRAH_DL_XPI_STAGED ${ZIRAH_DL_XPI_STAGE}/${file})
endforeach()
set(ZIRAH_DL_XPI "${CMAKE_CURRENT_BINARY_DIR}/zirah-downloads.xpi")
add_custom_command(OUTPUT ${ZIRAH_DL_XPI}
    COMMAND ${CMAKE_COMMAND} -E rm -f ${ZIRAH_DL_XPI}
    # (zip keeps local times: TZ=UTC so every build machine writes the same ones)
    COMMAND ${CMAKE_COMMAND} -E env TZ=UTC ${CMAKE_COMMAND} -E tar cf ${ZIRAH_DL_XPI} --format=zip "--mtime=2026-01-01 00:00:00 UTC"
            -- ${ZIRAH_DL_XPI_FILES}
    WORKING_DIRECTORY ${ZIRAH_DL_XPI_STAGE}
    DEPENDS ${ZIRAH_DL_XPI_STAGED}
    COMMENT "Packing zirah-downloads.xpi"
    VERBATIM)
add_custom_target(zirah-downloads-xpi ALL DEPENDS ${ZIRAH_DL_XPI})
install(FILES ${ZIRAH_DL_XPI} DESTINATION ${CMAKE_INSTALL_DATADIR}/zirah/firefox)

# ---- tests (not installed) ------------------------------------------------------------------
#   tests/run-bridge-tests.sh BUILD_DIR
# The test bridge is the same program plus ZIRAH_DOWNLOADS_TEST_PARENT and
# ZIRAH_DOWNLOADS_TEST_TIMEOUT_MS (a test can't run it as Firefox's child);
# the installed bridge never reads them.
qt_add_executable(zirah-downloads-bridge-test EXCLUDE_FROM_ALL ${ZIRAH_DOWNLOADS_BRIDGE_SOURCES})
zirah_downloads_bridge(zirah-downloads-bridge-test)
target_compile_definitions(zirah-downloads-bridge-test PRIVATE ZIRAH_DOWNLOADS_BRIDGE_TEST=1)

qt_add_executable(zirah-downloads-fake EXCLUDE_FROM_ALL tests/fake-downloads.cpp)
target_link_libraries(zirah-downloads-fake PRIVATE Qt6::Core Qt6::DBus)
target_include_directories(zirah-downloads-fake PRIVATE ${CMAKE_SOURCE_DIR}/browser-helpers)
