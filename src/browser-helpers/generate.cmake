# cmake -P generate.cmake: everything that names the two extensions' ids,
# made at build time once zirah-pack-crx has signed the extensions (an id
# comes from its signing key, see tools/pack-crx.cpp).
#
#   -DPASSWORDS_ID_FILE= -DDOWNLOADS_ID_FILE=   the ids, as zirah-pack-crx wrote them
#   -DPASSWORDS_VERSION= -DDOWNLOADS_VERSION=   from manifest.chrome.json
#   -DSOURCE_DIR= -DOUT_DIR=
#   -DHOST_ETC_DIR=     where the files are in the image's /etc (/etc/zirah/browser-helpers)
#   -DCHROMIUM_DIR=     the Chromium extension's own folder (/usr/share/zirah/browser-helpers/chromium)
#   -DHELPERS_LIBEXEC=  zirah-browser-host's folder
#
# Writes into OUT_DIR:
#   extension-ids.h                 for zirah-browser-host
#   zirah-browser-helpers          the program the Control Panel, Welcome and the Store call
#   etc/updates.xml, etc/policy.json
#                                   Chrome, Edge and Brave (they see the computer's /etc as /run/host/etc)
#   chromium/updates.xml, chromium/policy.json, chromium/native-messaging-hosts/*.json
#                                   Flathub's Chromium (its extension point, at /app/chromium/extensions/zirah)
cmake_minimum_required(VERSION 3.25)

foreach(var PASSWORDS_ID_FILE DOWNLOADS_ID_FILE PASSWORDS_VERSION DOWNLOADS_VERSION SOURCE_DIR OUT_DIR HOST_ETC_DIR CHROMIUM_DIR HELPERS_LIBEXEC)
    if(NOT DEFINED ${var} OR "${${var}}" STREQUAL "")
        message(FATAL_ERROR "generate.cmake: ${var} is missing")
    endif()
endforeach()

file(READ "${PASSWORDS_ID_FILE}" PASSWORDS_ID)
file(READ "${DOWNLOADS_ID_FILE}" DOWNLOADS_ID)
string(STRIP "${PASSWORDS_ID}" PASSWORDS_ID)
string(STRIP "${DOWNLOADS_ID}" DOWNLOADS_ID)
foreach(id IN ITEMS "${PASSWORDS_ID}" "${DOWNLOADS_ID}")
    if(NOT id MATCHES "^[a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p][a-p]$")
        message(FATAL_ERROR "generate.cmake: \"${id}\" isn't an extension id")
    endif()
endforeach()
if(PASSWORDS_ID STREQUAL DOWNLOADS_ID)
    message(FATAL_ERROR "generate.cmake: both extensions have one id (one signing key for both?)")
endif()

# Only written when different, so nothing is built again for nothing
function(put path content)
    if(EXISTS "${path}")
        file(READ "${path}" old)
        if(old STREQUAL content)
            return()
        endif()
    endif()
    get_filename_component(dir "${path}" DIRECTORY)
    file(MAKE_DIRECTORY "${dir}")
    file(WRITE "${path}" "${content}")
endfunction()

put("${OUT_DIR}/extension-ids.h" "/* Made by generate.cmake from the extensions' signing keys: don't edit. */
#pragma once
#define ZIRAH_PASSWORDS_EXTENSION_ID \"${PASSWORDS_ID}\"
#define ZIRAH_DOWNLOADS_EXTENSION_ID \"${DOWNLOADS_ID}\"
")

# The update check's answer (Chrome's gupdate format): which version of each
# extension there is, and where its signed file is. Read again every few
# hours and at start-up, so an updated Zirah updates the extensions.
function(updates path base)
    put("${path}" "<?xml version='1.0' encoding='UTF-8'?>
<gupdate xmlns='http://www.google.com/update2/response' protocol='2.0'>
  <app appid='${PASSWORDS_ID}'>
    <updatecheck codebase='file://${base}/zirah-passwords.crx' version='${PASSWORDS_VERSION}' />
  </app>
  <app appid='${DOWNLOADS_ID}'>
    <updatecheck codebase='file://${base}/zirah-downloads.crx' version='${DOWNLOADS_VERSION}' />
  </app>
</gupdate>
")
endfunction()

# The browser's policy: both extensions installed and kept up to date from
# Zirah's files only (override_update_url: no other address, ever), and
# nothing else changed. The person can't remove them, only turn each off
# for this browser in Control Panel (zirah-browser-helpers disable).
function(policy path base)
    put("${path}" "{
  \"ExtensionSettings\": {
    \"${PASSWORDS_ID}\": {
      \"installation_mode\": \"force_installed\",
      \"update_url\": \"file://${base}/updates.xml\",
      \"override_update_url\": true
    },
    \"${DOWNLOADS_ID}\": {
      \"installation_mode\": \"force_installed\",
      \"update_url\": \"file://${base}/updates.xml\",
      \"override_update_url\": true
    }
  }
}
")
endfunction()

# Chrome, Edge and Brave: the computer's /etc is /run/host/etc in their sandbox
set(in_sandbox "/run/host${HOST_ETC_DIR}")
updates("${OUT_DIR}/etc/updates.xml" "${in_sandbox}")
policy("${OUT_DIR}/etc/policy.json" "${in_sandbox}")

# Chromium: its extension point is mounted at /app/chromium/extensions/zirah
set(in_chromium "/app/chromium/extensions/zirah")
updates("${OUT_DIR}/chromium/updates.xml" "${in_chromium}")
policy("${OUT_DIR}/chromium/policy.json" "${in_chromium}")
# Chromium reads native-messaging hosts from the extension point too (all
# its profiles, web apps' own included)
foreach(helper passwords downloads)
    string(TOUPPER "${helper}" HELPER)
    put("${OUT_DIR}/chromium/native-messaging-hosts/org.zirah.${helper}.json" "{
  \"name\": \"org.zirah.${helper}\",
  \"description\": \"Zirah ${helper} bridge, through Zirah's browser socket\",
  \"path\": \"${in_chromium}/zirah-browser-shim\",
  \"type\": \"stdio\",
  \"allowed_origins\": [\"chrome-extension://${${HELPER}_ID}/\"]
}
")
endforeach()

# The program
file(READ "${SOURCE_DIR}/zirah-browser-helpers.in" script)
string(REPLACE "@PASSWORDS_ID@" "${PASSWORDS_ID}" script "${script}")
string(REPLACE "@DOWNLOADS_ID@" "${DOWNLOADS_ID}" script "${script}")
string(REPLACE "@HOST_ETC_DIR@" "${HOST_ETC_DIR}" script "${script}")
string(REPLACE "@CHROMIUM_DIR@" "${CHROMIUM_DIR}" script "${script}")
string(REPLACE "@HELPERS_LIBEXEC@" "${HELPERS_LIBEXEC}" script "${script}")
put("${OUT_DIR}/zirah-browser-helpers" "${script}")
