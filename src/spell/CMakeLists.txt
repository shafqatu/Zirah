# Spell check everywhere (wish 12 for 0.9.6, designed and approved 21 Dec
# 2026; docs/design.md "Spell check everywhere"): one spelling service for
# every Zirah app with a writing field. The apps' side (the wavy lines, the
# right-click menu, F7's card) is src/ui (SpellCheck.qml, spellwatcher.cpp).
#
#   /usr/libexec/zirah-spelld       the service, started by zirah-spell.socket
#                                   (a user socket, enabled for every account)
#   zirah-spell-tests               the checker, the words and the socket's
#                                   answers (`ninja zirah-spell-tests`; not installed)
#
# The word lists: hunspell's (libhunspell-1.7-0 in the image; English's lists
# copied in by mkosi.build.chroot, the other languages' in their packs:
# scripts/language-addons.py) and Voikko's for Finnish (in Finnish's pack).
# Both libraries are opened when a list is first needed, so nothing here
# links against them and no development package is needed to build it.
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Network)

add_library(zirah-spell-core STATIC
    core/languages.cpp core/languages.h
    core/lists.cpp core/lists.h
    core/engine.cpp core/engine.h
    core/words.cpp core/words.h
    service/server.cpp service/server.h
)
target_include_directories(zirah-spell-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core ${CMAKE_CURRENT_SOURCE_DIR}/service)
target_link_libraries(zirah-spell-core PUBLIC Qt6::Core Qt6::Network ${CMAKE_DL_LIBS})
target_compile_options(zirah-spell-core PRIVATE -Wall -Wextra)

add_executable(zirah-spelld service/main.cpp)
target_link_libraries(zirah-spelld PRIVATE zirah-spell-core)
target_compile_options(zirah-spelld PRIVATE -Wall -Wextra)
set_target_properties(zirah-spelld PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/service)
install(TARGETS zirah-spelld RUNTIME DESTINATION libexec)
# (enabled for every account in mkosi.postinst.chroot)
install(FILES data/zirah-spell.socket data/zirah-spell.service DESTINATION lib/systemd/user)

# Tests: tiny lists of our own in tests/lists (so they don't hang on Debian's),
# and Debian's English and German when the computer has them
find_package(Qt6 6.8 REQUIRED COMPONENTS Test)
qt_add_executable(zirah-spell-tests EXCLUDE_FROM_ALL tests/tst_spell.cpp)
target_link_libraries(zirah-spell-tests PRIVATE zirah-spell-core Qt6::Test)
target_compile_definitions(zirah-spell-tests PRIVATE ZIRAH_SPELL_TEST_LISTS="${CMAKE_CURRENT_SOURCE_DIR}/tests/lists")
