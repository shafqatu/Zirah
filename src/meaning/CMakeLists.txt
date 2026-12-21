# Search by meaning (docs/design.md, "Search by meaning"; CONTRACT.md here):
#
#   core/      the numbers, the passages, the fixed lists, the tables in search's index
#   search/    finds and reads through the model, inside zirah-search (src/search)
#   engine/    fetches the model and runs its engine, inside zirah-aid (src/ai)
#   zirah-ai-meaning.service, meaning-model.json    installed by src/ai
#
# Nothing of its own is installed from here; the test program is built from
# the same files.
find_package(Qt6 6.8 REQUIRED COMPONENTS Core DBus Network Test)
find_package(PkgConfig REQUIRED)
pkg_check_modules(MEANING_SQLITE REQUIRED IMPORTED_TARGET sqlite3>=3.43)

add_executable(zirah-meaning-tests EXCLUDE_FROM_ALL
    tests/tst_meaning.cpp
    core/vectors.cpp core/passages.cpp core/when.cpp core/tongue.cpp core/topics.cpp core/store.cpp
    search/embedder.cpp search/embedder.h search/away.cpp search/away.h search/meaning.cpp search/meaning.h
    engine/fetcher.cpp engine/fetcher.h
    ../search/service/index.cpp ../search/service/settings.cpp ../search/service/picturesdoor.cpp ../search/service/picturesdoor.h)
target_include_directories(zirah-meaning-tests PRIVATE core search engine ../search/service ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-meaning-tests PRIVATE Qt6::Core Qt6::DBus Qt6::Network Qt6::Test PkgConfig::MEANING_SQLITE zirahlanguagecore)
target_compile_options(zirah-meaning-tests PRIVATE -Wall -Wextra)
