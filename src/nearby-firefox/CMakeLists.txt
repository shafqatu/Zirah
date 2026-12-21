# Zirah Nearby Share for Firefox: the add-on (nearby@zirah) with "Send to a
# Nearby Device…" on pages, links, tabs and the toolbar, and its native-messaging
# bridge, which hands the address to Nearby Share's window. See README.md.
#
#   zirah-nearby-bridge     /usr/libexec/zirah/, started by Firefox for the add-on
#   org.zirah.nearby.json   /usr/lib/mozilla/native-messaging-hosts/ (Firefox looks
#                            only in /usr/lib and /usr/lib64 there, whatever the prefix)
#   zirah-nearby.xpi        /usr/share/zirah/firefox/, force-installed by policies.json
#
# Reuses the Downloads bridge's framing (as src/sites does), the Passwords add-on's
# theme reader and table (bridge/look.cpp, extension/look.js, as the Downloads
# add-on does: the toolbar button follows the desktop's theme) and opener.cpp to
# start Nearby Share's window when it isn't open.
include(GNUInstallDirs)

set(ZIRAH_FIREFOX_EXE "/usr/lib/firefox-esr/firefox-esr" CACHE STRING
    "Firefox's own program: the bridges run only as its child")
set(ZIRAH_NEARBY_FRAMING_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../downloads-firefox/bridge")
set(ZIRAH_NEARBY_LOOK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../passwords-firefox")

# ---- the bridge -----------------------------------------------------------------------------
set(ZIRAH_NEARBY_BRIDGE_SOURCES
    bridge/main.cpp
    ${ZIRAH_NEARBY_FRAMING_DIR}/framing.cpp ${ZIRAH_NEARBY_FRAMING_DIR}/framing.h
    ${ZIRAH_NEARBY_LOOK_DIR}/bridge/look.cpp ${ZIRAH_NEARBY_LOOK_DIR}/bridge/look.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
)
function(zirah_nearby_bridge target)
    target_include_directories(${target} PRIVATE ${ZIRAH_NEARBY_FRAMING_DIR} ${ZIRAH_NEARBY_LOOK_DIR}/bridge ${CMAKE_SOURCE_DIR}/common)
    target_link_libraries(${target} PRIVATE Qt6::Core Qt6::DBus)
    target_compile_definitions(${target} PRIVATE ZIRAH_FIREFOX_EXE="${ZIRAH_FIREFOX_EXE}")
    target_compile_options(${target} PRIVATE -Wall -Wextra)
endfunction()

qt_add_executable(zirah-nearby-bridge ${ZIRAH_NEARBY_BRIDGE_SOURCES})
zirah_nearby_bridge(zirah-nearby-bridge)
install(TARGETS zirah-nearby-bridge RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/zirah)

set(ZIRAH_NEARBY_BRIDGE "${CMAKE_INSTALL_FULL_LIBEXECDIR}/zirah/zirah-nearby-bridge")
configure_file(bridge/org.zirah.nearby.json.in ${CMAKE_CURRENT_BINARY_DIR}/org.zirah.nearby.json @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.zirah.nearby.json DESTINATION lib/mozilla/native-messaging-hosts)

# ---- the add-on (packed as the Downloads add-on is: fixed order and times) -------------------
set(ZIRAH_NB_XPI_FILES manifest.json look.js background.js icons/nearby.svg)
set(ZIRAH_NB_XPI_STAGE "${CMAKE_CURRENT_BINARY_DIR}/xpi")
set(ZIRAH_NB_XPI_STAGED "")
foreach(file IN LISTS ZIRAH_NB_XPI_FILES)
    if(file STREQUAL "look.js")
        set(source "${ZIRAH_NEARBY_LOOK_DIR}/extension/look.js")
    else()
        set(source "${CMAKE_CURRENT_SOURCE_DIR}/extension/${file}")
    endif()
    add_custom_command(OUTPUT ${ZIRAH_NB_XPI_STAGE}/${file}
        COMMAND ${CMAKE_COMMAND} -E copy ${source} ${ZIRAH_NB_XPI_STAGE}/${file}
        DEPENDS ${source}
        VERBATIM)
    list(APPEND ZIRAH_NB_XPI_STAGED ${ZIRAH_NB_XPI_STAGE}/${file})
endforeach()
set(ZIRAH_NB_XPI "${CMAKE_CURRENT_BINARY_DIR}/zirah-nearby.xpi")
add_custom_command(OUTPUT ${ZIRAH_NB_XPI}
    COMMAND ${CMAKE_COMMAND} -E rm -f ${ZIRAH_NB_XPI}
    COMMAND ${CMAKE_COMMAND} -E env TZ=UTC ${CMAKE_COMMAND} -E tar cf ${ZIRAH_NB_XPI} --format=zip "--mtime=2026-01-01 00:00:00 UTC"
            -- ${ZIRAH_NB_XPI_FILES}
    WORKING_DIRECTORY ${ZIRAH_NB_XPI_STAGE}
    DEPENDS ${ZIRAH_NB_XPI_STAGED}
    COMMENT "Packing zirah-nearby.xpi"
    VERBATIM)
add_custom_target(zirah-nearby-xpi ALL DEPENDS ${ZIRAH_NB_XPI})
install(FILES ${ZIRAH_NB_XPI} DESTINATION ${CMAKE_INSTALL_DATADIR}/zirah/firefox)

# ---- tests (not installed) ------------------------------------------------------------------
#   tests/run-bridge-tests.sh BUILD_DIR
# The same bridge plus ZIRAH_NEARBY_TEST_PARENT (a test can't run it as Firefox's child).
qt_add_executable(zirah-nearby-bridge-test EXCLUDE_FROM_ALL ${ZIRAH_NEARBY_BRIDGE_SOURCES})
zirah_nearby_bridge(zirah-nearby-bridge-test)
target_compile_definitions(zirah-nearby-bridge-test PRIVATE ZIRAH_NEARBY_BRIDGE_TEST=1)

qt_add_executable(zirah-nearby-window-fake EXCLUDE_FROM_ALL tests/fake-window.cpp)
target_link_libraries(zirah-nearby-window-fake PRIVATE Qt6::Core Qt6::DBus)
