# Zirah Scan: the one scanner app (scanners' glass and feeder, phones), saving
# a PDF with searchable text or pictures; Zirah Reader's Scan button and
# Control Panel's Scan… open it. No network of its own: scanimage for network
# scanners and the phone's page run in zirah-scan-helper (helper/), and PDFs
# are made through Zirah Reader's safe reader, zirah-pdf-render.
find_package(PkgConfig REQUIRED)
# Searchable text (the same Tesseract Screenshot uses)
pkg_check_modules(TESSERACT REQUIRED IMPORTED_TARGET tesseract)
# libsodium opens the pages the phone locked (nacl.secretbox ↔
# crypto_secretbox_open_easy); libqrencode draws the code
pkg_check_modules(SODIUM REQUIRED IMPORTED_TARGET libsodium)
pkg_check_modules(QRENCODE REQUIRED IMPORTED_TARGET libqrencode)
find_package(Qt6 6.8 REQUIRED COMPONENTS Network)
if(NOT TARGET zirah-pdf-render)
    add_subdirectory(${CMAKE_SOURCE_DIR}/reader/render ${CMAKE_BINARY_DIR}/reader/render)
endif()

# Making PDFs from pictures, reading their text and the pictures of scanning are
# Zirah Reader's too (Make Text Searchable, Straighten's Auto): one copy of each
set(reader_dir ${CMAKE_SOURCE_DIR}/reader)
qt_add_executable(zirah-scan
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
)
qt_add_qml_module(zirah-scan
    URI Zirah.Scan
    VERSION 1.0
    QML_FILES
        Main.qml
        Icons.js
        ScanTile.qml
        ScanColumn.qml
        ScanStage.qml
        ScanGlass.qml
        ScanSettings.qml
        ScanSaveAs.qml
        ScanWhere.qml
        ScanSaved.qml
        ScanPhone.qml
        FileChooser.qml
    SOURCES
        scanapp.cpp scanapp.h
        scanner.cpp scanner.h
        scansession.cpp scansession.h
        helperlink.cpp helperlink.h
        phonelink.cpp phonelink.h
        selftest.cpp selftest.h
        ${reader_dir}/filemodel.cpp ${reader_dir}/filemodel.h
        ${reader_dir}/pdfops.cpp ${reader_dir}/pdfops.h
        ${reader_dir}/scanocr.cpp ${reader_dir}/scanocr.h
        ${reader_dir}/scanimaging.cpp ${reader_dir}/scanimaging.h
)
target_compile_definitions(zirah-scan PRIVATE ZIRAH_SCANIMAGING)
target_include_directories(zirah-scan PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR} ${reader_dir})
target_link_libraries(zirah-scan PRIVATE
    Qt6::Core Qt6::Gui Qt6::GuiPrivate Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::Concurrent Qt6::Network
    PkgConfig::TESSERACT PkgConfig::SODIUM PkgConfig::QRENCODE
    zirahuiplugin zirahpdfrender
)
# The confined helper that does Zirah Scan's networking: scanimage for network
# scanners, and the phone's page
add_subdirectory(helper)
install(TARGETS zirah-scan RUNTIME DESTINATION bin)
install(FILES org.zirah.Scan.desktop DESTINATION share/applications)
