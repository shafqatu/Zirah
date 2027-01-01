# Zirah Downloads: the download manager. Fetches a file in pieces over several
# connections at once when the site allows it, keeps going after a restart, and
# checks checksums. See README.md.
#
#   zirah-downloads                 /usr/bin; the window, and the background service
#   org.zirah.Downloads.desktop     the app (launcher, dock)
#   zirah-downloads.service         user unit, started by D-Bus activation (Firefox's
#                                    hand-over) and at login while there is work left
#   org.zirah.Downloads.service     D-Bus activation file for the session bus
#   zirah-downloads-others.path     user unit: starts it when the security service has seen an
#                                    app in a Linux box, or a store app, save a big file into
#                                    Downloads (otherapps.h)
find_package(Qt6 6.8 REQUIRED COMPONENTS Network Concurrent)

qt_add_library(zirah-downloads-engine STATIC
    engine.cpp engine.h
    worker.cpp worker.h
    httputil.cpp httputil.h
    settings.cpp settings.h
    conditions.cpp conditions.h
    store.cpp store.h
    otherapps.cpp otherapps.h
)
target_include_directories(zirah-downloads-engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(zirah-downloads-engine PRIVATE ${CMAKE_SOURCE_DIR}/common)   # once.h: where a file came from
target_link_libraries(zirah-downloads-engine PUBLIC Qt6::Core Qt6::Network Qt6::Concurrent)
target_compile_options(zirah-downloads-engine PRIVATE -Wall -Wextra)

# The engine on its own, from the command line (tests and measurements; not installed)
qt_add_executable(zirah-downloads-fetch tests/fetch.cpp)
target_link_libraries(zirah-downloads-fetch PRIVATE zirah-downloads-engine)
if(ZIRAH_DOWNLOADS_ENGINE_ONLY)
    return()
endif()

qt_add_executable(zirah-downloads
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/packagekind.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
)
qt_add_qml_module(zirah-downloads
    URI Zirah.Downloads
    VERSION 1.0
    QML_FILES
        Main.qml
        DownloadRow.qml
        Details.qml
        Lanes.qml
        FileTile.qml
        AddSheet.qml
        SettingsSheet.qml
        Sheet.qml
        Glyph.qml
    SOURCES
        app.cpp app.h
        listmodel.cpp listmodel.h
        service.cpp service.h
        ${CMAKE_SOURCE_DIR}/common/buscaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.h
)
target_include_directories(zirah-downloads PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/browser-helpers)   # peer.h, browsers.h: the Chrome-type browsers it takes hand-overs from
target_link_libraries(zirah-downloads PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Network
    zirah-downloads-engine zirahuiplugin
)
target_compile_options(zirah-downloads PRIVATE -Wall -Wextra)
install(TARGETS zirah-downloads RUNTIME DESTINATION bin)
install(FILES org.zirah.Downloads.desktop DESTINATION share/applications)
install(FILES zirah-downloads.service zirah-downloads-others.path DESTINATION lib/systemd/user)
install(FILES org.zirah.Downloads.service DESTINATION share/dbus-1/services)

# Tests (not installed): the engine against a local test server
#   tests/testserver.py   ranges or not, per-connection speed caps, ETag, redirects, checksums
#   tests/run-engine-tests.sh
