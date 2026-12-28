# The language Zirah speaks (docs/design.md, "Urdu and Pashto"): part of every
# program with windows, through zirahuiplugin (src/ui), which puts these
# objects into each of them, so their start-up function runs by itself.
add_library(zirahlanguage OBJECT
    language.cpp language.h
    languagegui.cpp
    turner.cpp turner.h
)
target_include_directories(zirahlanguage PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirahlanguage PUBLIC Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick PRIVATE Qt6::QuickPrivate)
target_sources(zirahuiplugin INTERFACE $<TARGET_OBJECTS:zirahlanguage>)
# What's mirrored and what isn't: zirah-turner-tests (scripts/dev.sh tests turner)
find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(zirah-turner-tests EXCLUDE_FROM_ALL tests/tst_turner.cpp turner.cpp turner.h)
target_include_directories(zirah-turner-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-turner-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::Test)
# 12 or 24 hours (clockrule.h): zirah-clockrule-tests (scripts/dev.sh tests clockrule)
add_executable(zirah-clockrule-tests EXCLUDE_FROM_ALL tests/tst_clockrule.cpp clockrule.h)
target_include_directories(zirah-clockrule-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-clockrule-tests PRIVATE Qt6::Core Qt6::Test)
# English's counting texts (englishcounts.h): zirah-englishcounts-tests (scripts/dev.sh tests englishcounts)
add_executable(zirah-englishcounts-tests EXCLUDE_FROM_ALL tests/tst_englishcounts.cpp englishcounts.h)
target_include_directories(zirah-englishcounts-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(zirah-englishcounts-tests PROPERTIES AUTOMOC ON)
target_link_libraries(zirah-englishcounts-tests PRIVATE Qt6::Core Qt6::Test)
# The session's LANG (sessionlocale.h): zirah-sessionlocale-tests (scripts/dev.sh tests sessionlocale)
add_executable(zirah-sessionlocale-tests EXCLUDE_FROM_ALL tests/tst_sessionlocale.cpp sessionlocale.h)
target_include_directories(zirah-sessionlocale-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(zirah-sessionlocale-tests PRIVATE ZIRAH_SOURCE_DIR="${CMAKE_SOURCE_DIR}/..")
set_target_properties(zirah-sessionlocale-tests PROPERTIES AUTOMOC ON)
target_link_libraries(zirah-sessionlocale-tests PRIVATE Qt6::Core Qt6::Test)
# The same words for programs without windows (src/CMakeLists.txt, ZIRAH_WINDOWLESS)
add_library(zirahlanguagecore OBJECT language.cpp language.h languagecore.cpp)
target_include_directories(zirahlanguagecore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirahlanguagecore PUBLIC Qt6::Core)
target_include_directories(zirahuiplugin INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})

# The words in other languages: zirah_<language>.qm for each folder of
# translations/ (words.py's LANGS) and programs.txt (which programs speak
# which), made by words.py, into /usr/share/zirah/translations
find_package(Python3 REQUIRED COMPONENTS Interpreter)
file(GLOB ZIRAH_WORDS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/translations/*/*.json)
set(ZIRAH_WORDS_OUT ${CMAKE_CURRENT_BINARY_DIR}/translations)
add_custom_command(
    OUTPUT ${ZIRAH_WORDS_OUT}/programs.txt
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/words.py build ${ZIRAH_WORDS_OUT}
    DEPENDS ${ZIRAH_WORDS} ${CMAKE_CURRENT_SOURCE_DIR}/translations/programs.txt ${CMAKE_CURRENT_SOURCE_DIR}/words.py
    COMMENT "Zirah's words in other languages"
    VERBATIM)
add_custom_target(zirahwords ALL DEPENDS ${ZIRAH_WORDS_OUT}/programs.txt)
install(DIRECTORY ${ZIRAH_WORDS_OUT}/ DESTINATION share/zirah/translations)
