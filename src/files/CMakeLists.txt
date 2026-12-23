# Zirah Files: the file manager, in the shell's look (Qt Quick, no GTK).
qt_add_executable(zirah-files
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/packageinfo.cpp ${CMAKE_SOURCE_DIR}/common/packageinfo.h
    ${CMAKE_SOURCE_DIR}/common/peinfo.cpp ${CMAKE_SOURCE_DIR}/common/peinfo.h
    ${CMAKE_SOURCE_DIR}/common/packagekind.h ${CMAKE_SOURCE_DIR}/common/debversion.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/installedpackages.cpp ${CMAKE_SOURCE_DIR}/common/installedpackages.h
)
include(${CMAKE_SOURCE_DIR}/lend/sources.cmake)
qt_add_qml_module(zirah-files
    URI Zirah.Files
    VERSION 1.0
    QML_FILES
        Main.qml
        Sidebar.qml
        LentBar.qml
        Toolbar.qml
        FileGrid.qml
        FileList.qml
        ItemIcon.qml
        # What means the same as what's typed (src/meaning), above the status line
        MeaningStrip.qml
        DetailsPane.qml
        GuidePane.qml
        EmptyState.qml
        ToolButton.qml
        FormatDialog.qml
        JobPanel.qml
        QuickLook.qml
        QuickLookMedia.qml
        OpenWithDialog.qml
        RenameDialog.qml
        ReplaceDialog.qml
        UnlockDialog.qml
        TabBar.qml
        # Two sides: this computer and a server (or any two folders), compared
        SideBySide.qml
        SideFolder.qml
        SidePlaces.qml
        JobStrip.qml
        Toast.qml
        NetworkView.qml
        ConnectDialog.qml
        # Cloud drives (src/clouds)
        CloudBadge.qml
        CloudSection.qml
        CloudBanner.qml
        CloudCard.qml
        CloudUploads.qml
        CloudDrives.qml
        CloudBin.qml
        ShareSheet.qml
        # Where a file came from (src/once)
        OriginSheet.qml
        CloudParts.js
        # Older versions (src/versions)
        VersionsView.qml
        VersionsShelf.qml
        VersionsSection.qml
        VersionPage.qml
        VersionTable.qml
        VersionWipe.qml
        VersionPdf.qml
        LittlePage.qml
    SOURCES
        folder.cpp folder.h
        origin.h ${CMAKE_SOURCE_DIR}/common/once.h
        fileops.cpp fileops.h fileops-drives.cpp
        jobs.cpp jobs.h
        quicklook.cpp quicklook.h
        archives.cpp archives.h
        recent.cpp recent.h
        places.cpp
        tags.cpp
        network.cpp network.h netmounts.h
        foldercompare.cpp foldercompare.h
        details.cpp details.h
        thumbnails.cpp thumbnails.h
        pdfpreview.cpp pdfpreview.h
        ${CMAKE_SOURCE_DIR}/common/officepeek.cpp ${CMAKE_SOURCE_DIR}/common/officepeek.h
        fileworkflows.cpp fileworkflows.h
        # Search by meaning (the Meaning singleton asks zirah-search)
        ${CMAKE_SOURCE_DIR}/meaning/client/meaningclient.cpp ${CMAKE_SOURCE_DIR}/meaning/client/meaningclient.h
        # Older versions of a file (src/versions)
        oldfile.cpp oldfile.h
        olderversions.cpp olderversions.h
        ${CMAKE_SOURCE_DIR}/backup/backupcore.cpp ${CMAKE_SOURCE_DIR}/backup/backupcore.h
        # While this computer is lent (src/lend): the borrower's sidebar shows the owner's files walled off
        ${ZIRAH_LEND_CLIENT}
)
# (healthwords.h: each drive's health, from Zirah's disk watcher)
target_include_directories(zirah-files PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/diskhealth ${CMAKE_SOURCE_DIR}/backup ${CMAKE_SOURCE_DIR}/meaning/client ${CMAKE_CURRENT_SOURCE_DIR}
    ${ZIRAH_LEND_INCLUDES})
target_link_libraries(zirah-files PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::Concurrent Qt6::DBus
    zirahuiplugin
)
# Windows programs are read by peinfo.cpp (their signatures with OpenSSL)
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
target_link_libraries(zirah-files PRIVATE OpenSSL::Crypto)
# Cloud drives: the service (zirah-clouds) and its client, the Clouds
# singleton Files' sidebar, folders and details pane ask (src/clouds)
if(NOT TARGET zirah-clouds-client)
    add_subdirectory(${CMAKE_SOURCE_DIR}/clouds ${CMAKE_BINARY_DIR}/clouds)
endif()
target_link_libraries(zirah-files PRIVATE zirah-clouds-client)
# Older versions: the Versions singleton and the comparing of two of them
if(NOT TARGET zirah-versions-client)
    add_subdirectory(${CMAKE_SOURCE_DIR}/versions ${CMAKE_BINARY_DIR}/versions)
endif()
target_link_libraries(zirah-files PRIVATE zirah-versions-client zirah-versions-compare)
# (folder.cpp is built by the file picker portal and Pictures too, without them)
target_compile_definitions(zirah-files PRIVATE ZIRAH_FILES_CLOUDS=1)
# PDF previews (a PDF's first page, Quick Look's pages, page counts) come
# from Zirah's safe reader, zirah-pdf-render, which Zirah Reader brings anyway
# (src/reader/render): Files parses no PDF itself and links no Poppler. Files
# comes before Zirah Reader, so the reader is brought in from here (into the
# same build folder Zirah Reader would use).
if(NOT TARGET zirah-pdf-render)
    add_subdirectory(${CMAKE_SOURCE_DIR}/reader/render ${CMAKE_BINARY_DIR}/reader/render)
endif()
target_link_libraries(zirah-files PRIVATE zirahpdfrender)
find_package(PkgConfig QUIET)
# Zip, tar and rar (libarchive): unpacking and making zips; without it,
# archives open in their app
if(PkgConfig_FOUND)
    pkg_check_modules(FILES_ARCHIVE QUIET IMPORTED_TARGET libarchive)
endif()
if(FILES_ARCHIVE_FOUND)
    target_link_libraries(zirah-files PRIVATE PkgConfig::FILES_ARCHIVE)
    target_compile_definitions(zirah-files PRIVATE ZIRAH_HAVE_ARCHIVE)
endif()
install(TARGETS zirah-files RUNTIME DESTINATION bin)
install(FILES org.zirah.Files.desktop DESTINATION share/applications)

# Copying, moving, replacing and putting folders together (not installed)
find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(zirah-files-tests EXCLUDE_FROM_ALL tests/tst_transfer.cpp jobs.cpp jobs.h)
set_target_properties(zirah-files-tests PROPERTIES AUTOMOC ON)
target_include_directories(zirah-files-tests PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(zirah-files-tests PRIVATE -Wall -Wextra)
target_link_libraries(zirah-files-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Test)

# The window's side of it: the one question, the line of waiting copies, Undo
# (built as the file picker builds Files' code, without the cloud drives)
add_executable(zirah-files-window-tests EXCLUDE_FROM_ALL
    tests/tst_fileops.cpp tests/tst_sides.h
    fileops.cpp fileops.h fileops-drives.cpp places.cpp tags.cpp
    folder.cpp folder.h foldercompare.cpp foldercompare.h netmounts.h jobs.cpp jobs.h archives.cpp archives.h recent.cpp recent.h
    thumbnails.cpp thumbnails.h pdfpreview.cpp pdfpreview.h quicklook.cpp quicklook.h
    ${CMAKE_SOURCE_DIR}/common/officepeek.cpp ${CMAKE_SOURCE_DIR}/common/officepeek.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/packageinfo.cpp ${CMAKE_SOURCE_DIR}/common/packageinfo.h
    ${CMAKE_SOURCE_DIR}/common/peinfo.cpp ${CMAKE_SOURCE_DIR}/common/peinfo.h
    ${CMAKE_SOURCE_DIR}/common/installedpackages.cpp ${CMAKE_SOURCE_DIR}/common/installedpackages.h
)
set_target_properties(zirah-files-window-tests PROPERTIES AUTOMOC ON)
target_include_directories(zirah-files-window-tests PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/diskhealth ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(zirah-files-window-tests PRIVATE -Wall -Wextra)
target_link_libraries(zirah-files-window-tests PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::Concurrent Qt6::DBus Qt6::Test
    zirahpdfrender zirahuiplugin OpenSSL::Crypto
)
if(FILES_ARCHIVE_FOUND)
    target_link_libraries(zirah-files-window-tests PRIVATE PkgConfig::FILES_ARCHIVE)
    target_compile_definitions(zirah-files-window-tests PRIVATE ZIRAH_HAVE_ARCHIVE)
endif()
