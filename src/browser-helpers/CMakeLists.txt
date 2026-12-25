# Zirah Passwords and Zirah Downloads in Chrome-type browsers from the
# Zirah Store (Flathub's Chrome, Edge, Brave and Chromium). See README.md.
#
#   zirah-browser-shim         static, in each browser's sandbox: /etc/zirah/browser-helpers/
#                               (Chrome, Edge, Brave see it as /run/host/etc/...) and the
#                               Chromium extension's folder; its native-messaging host
#   zirah-browser-host         /usr/libexec/zirah/: one per connection to the browser socket,
#                               checks the browser, then becomes the extension's bridge
#   zirah-browser-helpers      /usr/lib/zirah/: setup, enable, disable, status (the Control
#                               Panel, Welcome and Zirah Store call it)
#   zirah-passwords.crx, zirah-downloads.crx, updates.xml
#                               the extensions, signed (tools/pack-crx.cpp), from the Firefox
#                               add-ons' own sources (passwords-firefox, downloads-firefox)
#   policies                    /etc/opt/chrome, /etc/opt/edge, /etc/brave: force-installed
#                               from those files; Chromium: its extension point's folder
#   zirah-browser-helpers.socket, zirah-browser-helpers@.service, tmpfiles.d
#
# Tests: tests/run-host-tests.sh BUILD_DIR (the socket, the host, both bridges,
# the keyring, in bwrap sandboxes playing the browsers) and
# tests/chrome-extensions-test.mjs (node: the extensions as Chrome runs them).
include(GNUInstallDirs)
enable_language(C)
find_package(OpenSSL 3.0 REQUIRED COMPONENTS Crypto)
find_program(ZIRAH_RSVG_CONVERT rsvg-convert REQUIRED)

set(ZIRAH_BROWSER_HELPERS_ETC "/etc/zirah/browser-helpers")
set(ZIRAH_BROWSER_HELPERS_CHROMIUM "${CMAKE_INSTALL_FULL_DATADIR}/zirah/browser-helpers/chromium")
set(ZIRAH_BROWSER_HELPERS_LIBEXEC "${CMAKE_INSTALL_FULL_LIBEXECDIR}/zirah")
# The extensions' signing keys: an extension's id comes from its key, so the
# same keys keep the same ids from one build to the next. Made here the first
# time (RSA-2048, mode 0600) when the folder has none; a release build can
# point this at keys kept with the release keys (README.md).
set(ZIRAH_CRX_KEY_DIR "${CMAKE_BINARY_DIR}/browser-helpers-keys" CACHE PATH
    "Where the Chrome-type extensions' signing keys are (made when missing)")
# Flatpak's name for this computer's kind of chip
set(ZIRAH_FLATPAK_ARCH "${CMAKE_SYSTEM_PROCESSOR}")
if(ZIRAH_FLATPAK_ARCH STREQUAL "arm64")
    set(ZIRAH_FLATPAK_ARCH "aarch64")
elseif(ZIRAH_FLATPAK_ARCH STREQUAL "amd64" OR ZIRAH_FLATPAK_ARCH STREQUAL "AMD64")
    set(ZIRAH_FLATPAK_ARCH "x86_64")
endif()

set(GEN "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(PW_SRC "${CMAKE_SOURCE_DIR}/passwords-firefox/extension")
set(DL_SRC "${CMAKE_SOURCE_DIR}/downloads-firefox/extension")

# ---- packing an extension (build time only) ---------------------------------------------------------------
add_executable(zirah-pack-crx tools/pack-crx.cpp)
target_link_libraries(zirah-pack-crx PRIVATE OpenSSL::Crypto)
target_compile_options(zirah-pack-crx PRIVATE -Wall -Wextra)

function(zirah_version out manifest)
    file(READ "${manifest}" json)
    string(JSON version GET "${json}" version)
    set(${out} "${version}" PARENT_SCOPE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manifest}")
endfunction()
zirah_version(ZIRAH_PASSWORDS_CRX_VERSION "${PW_SRC}/manifest.chrome.json")
zirah_version(ZIRAH_DOWNLOADS_CRX_VERSION "${DL_SRC}/manifest.chrome.json")

# zirah_crx(NAME ICON SVG FILES dest=source...): stage, zip (fixed order and
# times, as the .xpi files) and sign zirah-NAME.crx; its id in NAME.id
function(zirah_crx name icon)
    set(stage "${CMAKE_CURRENT_BINARY_DIR}/${name}")
    set(staged "")
    set(names "")
    foreach(pair IN LISTS ARGN)
        string(REPLACE "=" ";" parts "${pair}")
        list(GET parts 0 dest)
        list(GET parts 1 source)
        add_custom_command(OUTPUT ${stage}/${dest}
            COMMAND ${CMAKE_COMMAND} -E copy ${source} ${stage}/${dest}
            DEPENDS ${source}
            VERBATIM)
        list(APPEND staged ${stage}/${dest})
        list(APPEND names ${dest})
    endforeach()
    # Chrome-type browsers want PNG icons
    foreach(size 16 32 48 128)
        set(png "icons/${name}-${size}.png")
        add_custom_command(OUTPUT ${stage}/${png}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${stage}/icons
            COMMAND ${ZIRAH_RSVG_CONVERT} -w ${size} -h ${size} ${icon} -o ${stage}/${png}
            DEPENDS ${icon}
            VERBATIM)
        list(APPEND staged ${stage}/${png})
        list(APPEND names ${png})
    endforeach()
    set(zip "${CMAKE_CURRENT_BINARY_DIR}/zirah-${name}.zip")
    add_custom_command(OUTPUT ${zip}
        COMMAND ${CMAKE_COMMAND} -E rm -f ${zip}
        # (zip keeps local times: TZ=UTC so every build machine writes the same ones)
        COMMAND ${CMAKE_COMMAND} -E env TZ=UTC ${CMAKE_COMMAND} -E tar cf ${zip} --format=zip "--mtime=2026-01-01 00:00:00 UTC"
                -- ${names}
        WORKING_DIRECTORY ${stage}
        DEPENDS ${staged}
        COMMENT "Packing zirah-${name} for Chrome-type browsers"
        VERBATIM)
    set(crx "${CMAKE_CURRENT_BINARY_DIR}/zirah-${name}.crx")
    add_custom_command(OUTPUT ${crx} ${CMAKE_CURRENT_BINARY_DIR}/${name}.id
        COMMAND ${CMAKE_COMMAND} -E make_directory ${ZIRAH_CRX_KEY_DIR}
        COMMAND zirah-pack-crx ${ZIRAH_CRX_KEY_DIR}/zirah-${name}.pem ${zip} ${crx} ${CMAKE_CURRENT_BINARY_DIR}/${name}.id
        DEPENDS ${zip} zirah-pack-crx
        COMMENT "Signing zirah-${name}.crx"
        VERBATIM)
endfunction()

zirah_crx(passwords "${PW_SRC}/icons/passwords.svg"
    "manifest.json=${PW_SRC}/manifest.chrome.json"
    "chrome-background.js=${PW_SRC}/chrome-background.js"
    "background.js=${PW_SRC}/background.js"
    "look.js=${PW_SRC}/look.js"
    "forms.js=${PW_SRC}/forms.js"
    "panels.js=${PW_SRC}/panels.js"
    "content.js=${PW_SRC}/content.js"
    "passkeys.js=${PW_SRC}/passkeys.js"
    "passkeys-page.js=${PW_SRC}/passkeys-page.js")
zirah_crx(downloads "${DL_SRC}/icons/downloads.svg"
    "manifest.json=${DL_SRC}/manifest.chrome.json"
    "chrome-background.js=${DL_SRC}/chrome-background.js"
    "background.js=${DL_SRC}/background.js"
    "look.js=${PW_SRC}/look.js"
    "checksum.js=${DL_SRC}/checksum.js"
    "panel.js=${DL_SRC}/panel.js")

# ---- what names the ids (generate.cmake) --------------------------------------------------------------------
set(ZIRAH_HELPERS_GENERATED
    ${GEN}/extension-ids.h
    ${GEN}/zirah-browser-helpers
    ${GEN}/etc/updates.xml ${GEN}/etc/policy.json
    ${GEN}/chromium/updates.xml ${GEN}/chromium/policy.json
    ${GEN}/chromium/native-messaging-hosts/org.zirah.passwords.json
    ${GEN}/chromium/native-messaging-hosts/org.zirah.downloads.json)
add_custom_command(OUTPUT ${GEN}/generated.stamp
    BYPRODUCTS ${ZIRAH_HELPERS_GENERATED}
    COMMAND ${CMAKE_COMMAND}
            -DPASSWORDS_ID_FILE=${CMAKE_CURRENT_BINARY_DIR}/passwords.id
            -DDOWNLOADS_ID_FILE=${CMAKE_CURRENT_BINARY_DIR}/downloads.id
            -DPASSWORDS_VERSION=${ZIRAH_PASSWORDS_CRX_VERSION}
            -DDOWNLOADS_VERSION=${ZIRAH_DOWNLOADS_CRX_VERSION}
            -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -DOUT_DIR=${GEN}
            -DHOST_ETC_DIR=${ZIRAH_BROWSER_HELPERS_ETC}
            -DCHROMIUM_DIR=${ZIRAH_BROWSER_HELPERS_CHROMIUM}
            -DHELPERS_LIBEXEC=${ZIRAH_BROWSER_HELPERS_LIBEXEC}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/generate.cmake
    COMMAND ${CMAKE_COMMAND} -E touch ${GEN}/generated.stamp
    DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/passwords.id ${CMAKE_CURRENT_BINARY_DIR}/downloads.id
            ${CMAKE_CURRENT_SOURCE_DIR}/generate.cmake ${CMAKE_CURRENT_SOURCE_DIR}/zirah-browser-helpers.in
            ${CMAKE_CURRENT_BINARY_DIR}/zirah-passwords.crx ${CMAKE_CURRENT_BINARY_DIR}/zirah-downloads.crx
    COMMENT "Naming the extensions' ids in the policies, updates.xml and zirah-browser-host"
    VERBATIM)
add_custom_target(zirah-browser-extensions ALL DEPENDS ${GEN}/generated.stamp)

# ---- the shim: static, so it runs in any browser's sandbox (whatever its runtime's C library) ----------
add_executable(zirah-browser-shim shim.c)
set_target_properties(zirah-browser-shim PROPERTIES AUTOMOC OFF)
target_compile_options(zirah-browser-shim PRIVATE -Os -Wall -Wextra)
# Static but position-independent (0.9.8): its place in memory differs each run
target_link_options(zirah-browser-shim PRIVATE -static-pie)

# ---- the host ---------------------------------------------------------------------------------------------
function(zirah_browser_host target)
    add_dependencies(${target} zirah-browser-extensions)
    set_target_properties(${target} PROPERTIES AUTOMOC OFF)
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${GEN})
    target_compile_definitions(${target} PRIVATE
        ZIRAH_PASSWORDS_BRIDGE="${ZIRAH_BROWSER_HELPERS_LIBEXEC}/zirah-passwords-bridge"
        ZIRAH_DOWNLOADS_BRIDGE="${ZIRAH_BROWSER_HELPERS_LIBEXEC}/zirah-downloads-bridge")
    target_compile_options(${target} PRIVATE -Wall -Wextra)
endfunction()
add_executable(zirah-browser-host host.c)
zirah_browser_host(zirah-browser-host)
# Test builds only (never installed): ZIRAH_BROWSER_TEST_*_BRIDGE start a build folder's bridges
add_executable(zirah-browser-host-test EXCLUDE_FROM_ALL host.c)
zirah_browser_host(zirah-browser-host-test)
target_compile_definitions(zirah-browser-host-test PRIVATE ZIRAH_BROWSER_HOST_TEST=1)

# ---- installing -------------------------------------------------------------------------------------------
install(TARGETS zirah-browser-host RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/zirah)
install(PROGRAMS ${GEN}/zirah-browser-helpers DESTINATION lib/zirah)

# Chrome, Edge and Brave: the computer's /etc is /run/host/etc in their sandbox,
# and each one's Flathub wrapper takes the policy files it finds there
install(TARGETS zirah-browser-shim RUNTIME DESTINATION ${ZIRAH_BROWSER_HELPERS_ETC})
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/zirah-passwords.crx ${CMAKE_CURRENT_BINARY_DIR}/zirah-downloads.crx ${GEN}/etc/updates.xml
        DESTINATION ${ZIRAH_BROWSER_HELPERS_ETC})
foreach(dir /etc/opt/chrome/policies/managed /etc/opt/edge/policies/managed /etc/brave/policies/managed)
    install(FILES ${GEN}/etc/policy.json DESTINATION ${dir} RENAME zirah-helpers.json)
    # Spell check everywhere: they check spelling with their own lists, and
    # "Enhanced spell check" (what you type sent to Google's service) stays off
    install(FILES data/zirah-spelling.json DESTINATION ${dir})
endforeach()

# Chromium: its extension point's folder (tmpfiles.d links it into /var/lib/flatpak/extension)
install(TARGETS zirah-browser-shim RUNTIME DESTINATION ${ZIRAH_BROWSER_HELPERS_CHROMIUM})
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/zirah-passwords.crx ${CMAKE_CURRENT_BINARY_DIR}/zirah-downloads.crx ${GEN}/chromium/updates.xml
        DESTINATION ${ZIRAH_BROWSER_HELPERS_CHROMIUM})
install(FILES ${GEN}/chromium/policy.json DESTINATION ${ZIRAH_BROWSER_HELPERS_CHROMIUM}/policies/managed RENAME zirah-helpers.json)
install(FILES data/zirah-spelling.json DESTINATION ${ZIRAH_BROWSER_HELPERS_CHROMIUM}/policies/managed)
install(FILES ${GEN}/chromium/native-messaging-hosts/org.zirah.passwords.json ${GEN}/chromium/native-messaging-hosts/org.zirah.downloads.json
        DESTINATION ${ZIRAH_BROWSER_HELPERS_CHROMIUM}/native-messaging-hosts)
set(FLATPAK_ARCH "${ZIRAH_FLATPAK_ARCH}")
set(CHROMIUM_DIR "${ZIRAH_BROWSER_HELPERS_CHROMIUM}")
configure_file(data/zirah-browser-helpers.tmpfiles.in ${CMAKE_CURRENT_BINARY_DIR}/zirah-browser-helpers.tmpfiles @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/zirah-browser-helpers.tmpfiles DESTINATION lib/tmpfiles.d RENAME zirah-browser-helpers.conf)

# The socket (enabled for everyone in mkosi.postinst.chroot) and one service per connection
set(ZIRAH_BROWSER_HOST "${ZIRAH_BROWSER_HELPERS_LIBEXEC}/zirah-browser-host")
configure_file(data/zirah-browser-helpers@.service.in ${CMAKE_CURRENT_BINARY_DIR}/zirah-browser-helpers@.service @ONLY)
install(FILES data/zirah-browser-helpers.socket ${CMAKE_CURRENT_BINARY_DIR}/zirah-browser-helpers@.service
        DESTINATION lib/systemd/user)
