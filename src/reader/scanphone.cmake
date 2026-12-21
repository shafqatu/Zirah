# Phone scanning and the scan helper link, for Zirah Reader. include()d from
# src/reader/CMakeLists.txt after qt_add_qml_module(zirah-reader …), so PhoneLink
# (QML_ELEMENT) joins the Zirah.Reader module. The helper program itself is
# scanhelper/ (add_subdirectory(scanhelper)).
#
# libsodium opens the pages the phone locked (nacl.secretbox ↔
# crypto_secretbox_open_easy); libqrencode draws the code.
find_package(PkgConfig REQUIRED)
pkg_check_modules(SODIUM REQUIRED IMPORTED_TARGET libsodium)
pkg_check_modules(QRENCODE REQUIRED IMPORTED_TARGET libqrencode)
target_sources(zirah-reader PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/helperlink.cpp ${CMAKE_CURRENT_LIST_DIR}/helperlink.h
    ${CMAKE_CURRENT_LIST_DIR}/phonelink.cpp ${CMAKE_CURRENT_LIST_DIR}/phonelink.h)
target_link_libraries(zirah-reader PRIVATE PkgConfig::SODIUM PkgConfig::QRENCODE)
