# Search everything (docs/design.md, "Search"): Zirah's own index of the
# person's files on SQLite FTS5, and its sealed reader.
#
#   zirah-search                   /usr/bin; the user service (D-Bus: org.zirah.Search),
#                                   started by D-Bus activation from the shell
#   zirah-search-read              /usr/libexec; reads one file at a time, sealed
#                                   (seccomp + Landlock, reader/sandbox.h)
#   zirah-search-read --check-sandbox --root DIR
#   zirah-search.service           user unit: no network, idle priority
#   org.zirah.Search.service       D-Bus activation file for the session bus
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui DBus Network)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SEARCH_SQLITE REQUIRED IMPORTED_TARGET sqlite3>=3.43)
pkg_check_modules(SEARCH_QALC REQUIRED IMPORTED_TARGET libqalculate)
pkg_check_modules(SEARCH_POPPLER REQUIRED IMPORTED_TARGET poppler-qt6)
pkg_check_modules(SEARCH_ARCHIVE REQUIRED IMPORTED_TARGET libarchive)
pkg_check_modules(SEARCH_EXIV2 REQUIRED IMPORTED_TARGET exiv2)
pkg_check_modules(SEARCH_TAGLIB REQUIRED IMPORTED_TARGET taglib>=2.0)
pkg_check_modules(SEARCH_TESSERACT REQUIRED IMPORTED_TARGET tesseract)

# ---- the sealed reader: QtCore and QtGui (pictures) only, no network or D-Bus ----
add_executable(zirah-search-read
    reader/main.cpp
    reader/extract.cpp reader/extract.h
    reader/sandbox.cpp reader/sandbox.h)
target_link_libraries(zirah-search-read PRIVATE Qt6::Core Qt6::Gui
    PkgConfig::SEARCH_POPPLER PkgConfig::SEARCH_ARCHIVE PkgConfig::SEARCH_EXIV2 PkgConfig::SEARCH_TAGLIB PkgConfig::SEARCH_TESSERACT)
target_compile_options(zirah-search-read PRIVATE -Wall -Wextra)
install(TARGETS zirah-search-read RUNTIME DESTINATION libexec)

# ---- the service ----
add_executable(zirah-search
    service/main.cpp
    service/service.cpp service/service.h
    service/servicemeaning.cpp
    service/picturesdoor.cpp service/picturesdoor.h
    service/index.cpp service/index.h
    service/crawler.cpp service/crawler.h
    service/reader.cpp service/reader.h
    service/settings.cpp service/settings.h
    service/sums.cpp service/sums.h
    service/kinds.h
    # Search by meaning (src/meaning): reads and finds through the model, which zirah-aid runs
    ../meaning/core/vectors.cpp ../meaning/core/passages.cpp ../meaning/core/when.cpp ../meaning/core/tongue.cpp
    ../meaning/core/topics.cpp ../meaning/core/store.cpp
    ../meaning/search/embedder.cpp ../meaning/search/embedder.h ../meaning/search/away.cpp ../meaning/search/away.h
    ../meaning/search/meaning.cpp ../meaning/search/meaning.h)
# (Qt6::Network: QLocalServer only, Zirah Pictures' door; the unit lets it open no other kind of socket)
target_link_libraries(zirah-search PRIVATE Qt6::Core Qt6::DBus Qt6::Network PkgConfig::SEARCH_SQLITE PkgConfig::SEARCH_QALC)
# Search compares text as Zirah does (textfold.h, foldtokenizer.h): Urdu and Arabic letter forms alike
target_include_directories(zirah-search PRIVATE ${CMAKE_SOURCE_DIR}/common ../meaning/core ../meaning/search service)
target_compile_options(zirah-search PRIVATE -Wall -Wextra)
# A service running from the build tree uses the reader built next to it
target_compile_definitions(zirah-search PRIVATE ZIRAH_SEARCH_READ_DEV="$<TARGET_FILE:zirah-search-read>")
add_dependencies(zirah-search zirah-search-read)
install(TARGETS zirah-search RUNTIME DESTINATION bin)
install(FILES zirah-search.service DESTINATION lib/systemd/user)
install(FILES org.zirah.Search.service DESTINATION share/dbus-1/services)
