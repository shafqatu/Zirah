# Zirah's installer: the window a software package opens in. It shows the
# app inside (its own name and icon, read from the package), offers Zirah
# Store's walled copy first when the store has the same app, asks one
# question in plain words, and installs it into the person's own Linux box
# (the Debian apps box for .deb and single-file apps, the Fedora box for
# .rpm; src/lockers/appsbox.cpp), never into Zirah's sealed system.
#   zirah-installer FILE             the package's window
#   zirah-installer --install FILE   straight to the question (a package dropped on Applications)
#   zirah-installer --probe FILE     what Zirah reads from it, as JSON (no window)
qt_add_executable(zirah-installer
    ${CMAKE_SOURCE_DIR}/common/installedpackages.cpp ${CMAKE_SOURCE_DIR}/common/installedpackages.h
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/packageinfo.cpp ${CMAKE_SOURCE_DIR}/common/packageinfo.h
    ${CMAKE_SOURCE_DIR}/common/peinfo.cpp ${CMAKE_SOURCE_DIR}/common/peinfo.h
    ${CMAKE_SOURCE_DIR}/common/packagekind.h ${CMAKE_SOURCE_DIR}/common/debversion.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    # Starting apps over the session bus, as zirah-open does (the Installer is confined too)
    ${CMAKE_SOURCE_DIR}/open/launch.cpp ${CMAKE_SOURCE_DIR}/open/launch.h
    # …and comparing one from the internet with the list of known viruses
    ${CMAKE_SOURCE_DIR}/common/viruscheck.cpp ${CMAKE_SOURCE_DIR}/common/viruscheck.h
)
set_source_files_properties(Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# While this computer is lent (src/lend): a child, or a lending without new apps, installs nothing
include(${CMAKE_SOURCE_DIR}/lend/sources.cmake)
qt_add_qml_module(zirah-installer
    URI Zirah.Installer
    VERSION 1.0
    QML_FILES
        Main.qml
        PackageView.qml
        AskView.qml
        Header.qml
        PackageIcon.qml
        ProgressBar.qml
        Radio.qml
        Look.qml
        BoxTag.qml
        TickRow.qml
        StoreView.qml
        WallsDiagram.qml
        CantView.qml
        BusyView.qml
        DoneView.qml
        LockedView.qml
        PartView.qml
        OriginLine.qml
        SuggestedChip.qml
        WindowsView.qml
        # "Check for viruses" of a program from the internet (src/viruscheck)
        VirusLine.qml
        VirusView.qml
        LentView.qml
        PrintBoxView.qml
    SOURCES
        installer.cpp installer.h
        storematch.cpp storematch.h
        ${ZIRAH_LEND_CLIENT}
)
target_include_directories(zirah-installer PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/open ${CMAKE_CURRENT_SOURCE_DIR} ${ZIRAH_LEND_INCLUDES})
target_link_libraries(zirah-installer PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Concurrent
    zirahuiplugin
)
# Windows programs' signatures (Authenticode, src/common/peinfo.cpp)
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
target_link_libraries(zirah-installer PRIVATE OpenSSL::Crypto)
# Zirah Store's AppStream data is gzip'd; RPM payloads are read with libarchive
find_package(ZLIB REQUIRED)
target_link_libraries(zirah-installer PRIVATE ZLIB::ZLIB)
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(INSTALLER_ARCHIVE QUIET IMPORTED_TARGET libarchive)
endif()
if(INSTALLER_ARCHIVE_FOUND)
    target_link_libraries(zirah-installer PRIVATE PkgConfig::INSTALLER_ARCHIVE)
    target_compile_definitions(zirah-installer PRIVATE ZIRAH_HAVE_ARCHIVE)
endif()
install(TARGETS zirah-installer RUNTIME DESTINATION bin)

# Tests of the Windows program reader (not installed): make tests APP=installer.
# Real installers, when the build VM has them (never run, only read), are in
# /var/tmp/zirah-windows-tests (ZIRAH_WINDOWS_TESTS= another folder).
find_package(Qt6 REQUIRED COMPONENTS Test)
qt_add_executable(zirah-installer-tests EXCLUDE_FROM_ALL
    tests/tst_peinfo.cpp
    ${CMAKE_SOURCE_DIR}/common/peinfo.cpp ${CMAKE_SOURCE_DIR}/common/peinfo.h ${CMAKE_SOURCE_DIR}/common/packagekind.h
)
target_include_directories(zirah-installer-tests PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-installer-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Test OpenSSL::Crypto)
install(FILES org.zirah.Installer.desktop DESTINATION share/applications)
