# Web apps: Netflix, Teams, WhatsApp or any site as an app of its own (docs/design.md, "Web apps").
#
#   zirah-site                       /usr/bin: list, turn on and off, start (the .desktop Exec),
#                                     the top bar's commands, Make App, Google's video module
#   catalog/<id>.json                 /usr/share/zirah/sites: the apps Control Panel lists
#   zirah-webapps-bridge             /usr/libexec/zirah: zirah-site again, as the native
#                                     host of the Make App add-on (it checks its own name)
#   org.zirah.webapps.json           /usr/lib/mozilla/native-messaging-hosts
#   zirah-webapps.xpi                /usr/share/zirah/firefox, force-installed by policies.json
# The walls are /etc/apparmor.d/zirah.sites (mkosi.extra, made by make-apparmor.py from the
# catalog); the look of an app's window is site-app.css and zirah.cfg's web-app mode.
include(GNUInstallDirs)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SITES_ARCHIVE REQUIRED IMPORTED_TARGET libarchive)
find_package(Qt6 REQUIRED COMPONENTS Network)

qt_add_executable(zirah-site
    main.cpp
    site.cpp site.h
    widevine.cpp widevine.h
    icon.cpp icon.h
    net.cpp net.h
    # Firefox's native-messaging framing, as the Downloads bridge has it
    ../downloads-firefox/bridge/framing.cpp ../downloads-firefox/bridge/framing.h
    # Your browser: web apps open in Chrome, Edge, Brave or Chromium too
    ${CMAKE_SOURCE_DIR}/common/browsers.cpp ${CMAKE_SOURCE_DIR}/common/browsers.h
    ${CMAKE_SOURCE_DIR}/common/chromiumflags.cpp ${CMAKE_SOURCE_DIR}/common/chromiumflags.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
)
target_include_directories(zirah-site PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-site PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::DBus PkgConfig::SITES_ARCHIVE)
target_compile_options(zirah-site PRIVATE -Wall -Wextra)
install(TARGETS zirah-site RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# Your browser (src/common/browsers.h, Control Panel › Browser): zirah-browser gets
# Chrome, Edge, Brave or Chromium through Zirah Store's helper, at sign-in for the
# one picked in Welcome (wayfire.ini's autostart), and makes it the default
qt_add_executable(zirah-browser
    browser.cpp
    ${CMAKE_SOURCE_DIR}/common/browsers.cpp ${CMAKE_SOURCE_DIR}/common/browsers.h
    ${CMAKE_SOURCE_DIR}/common/chromiumflags.cpp ${CMAKE_SOURCE_DIR}/common/chromiumflags.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
)
target_include_directories(zirah-browser PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-browser PRIVATE Qt6::Core Qt6::DBus)
# (no windows: the person's language through src/language's loader without its window parts)
if(TARGET zirahlanguagecore)
    target_link_libraries(zirah-browser PRIVATE zirahlanguagecore)
endif()
target_compile_options(zirah-browser PRIVATE -Wall -Wextra)
install(TARGETS zirah-browser RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

file(GLOB ZIRAH_SITES_CATALOG ${CMAKE_CURRENT_SOURCE_DIR}/catalog/*.json)
install(FILES ${ZIRAH_SITES_CATALOG} DESTINATION ${CMAKE_INSTALL_DATADIR}/zirah/sites)

# The add-on's host is the same program under another name
install(CODE "file(MAKE_DIRECTORY \"\$ENV{DESTDIR}${CMAKE_INSTALL_FULL_LIBEXECDIR}/zirah\")
    file(CREATE_LINK ${CMAKE_INSTALL_FULL_BINDIR}/zirah-site \"\$ENV{DESTDIR}${CMAKE_INSTALL_FULL_LIBEXECDIR}/zirah/zirah-webapps-bridge\" SYMBOLIC)")
set(ZIRAH_WEBAPPS_BRIDGE "${CMAKE_INSTALL_FULL_LIBEXECDIR}/zirah/zirah-webapps-bridge")
configure_file(org.zirah.webapps.json.in ${CMAKE_CURRENT_BINARY_DIR}/org.zirah.webapps.json @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.zirah.webapps.json DESTINATION lib/mozilla/native-messaging-hosts)

# ---- the Make App add-on (packed as the Downloads add-on is: fixed order and times)
set(ZIRAH_WA_XPI_FILES manifest.json popup.html popup.css popup.js icons/webapps.svg)
set(ZIRAH_WA_XPI_STAGE "${CMAKE_CURRENT_BINARY_DIR}/xpi")
set(ZIRAH_WA_XPI_STAGED "")
foreach(file IN LISTS ZIRAH_WA_XPI_FILES)
    add_custom_command(OUTPUT ${ZIRAH_WA_XPI_STAGE}/${file}
        COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/extension/${file} ${ZIRAH_WA_XPI_STAGE}/${file}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/extension/${file}
        VERBATIM)
    list(APPEND ZIRAH_WA_XPI_STAGED ${ZIRAH_WA_XPI_STAGE}/${file})
endforeach()
set(ZIRAH_WA_XPI "${CMAKE_CURRENT_BINARY_DIR}/zirah-webapps.xpi")
add_custom_command(OUTPUT ${ZIRAH_WA_XPI}
    COMMAND ${CMAKE_COMMAND} -E rm -f ${ZIRAH_WA_XPI}
    COMMAND ${CMAKE_COMMAND} -E env TZ=UTC ${CMAKE_COMMAND} -E tar cf ${ZIRAH_WA_XPI} --format=zip "--mtime=2026-01-01 00:00:00 UTC"
            -- ${ZIRAH_WA_XPI_FILES}
    WORKING_DIRECTORY ${ZIRAH_WA_XPI_STAGE}
    DEPENDS ${ZIRAH_WA_XPI_STAGED}
    COMMENT "Packing zirah-webapps.xpi"
    VERBATIM)
add_custom_target(zirah-webapps-xpi ALL DEPENDS ${ZIRAH_WA_XPI})
install(FILES ${ZIRAH_WA_XPI} DESTINATION ${CMAKE_INSTALL_DATADIR}/zirah/firefox)
