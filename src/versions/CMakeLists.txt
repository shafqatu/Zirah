# Older versions of people's files: zirah-versiond, the system service that
# sets a file's old state aside whenever a program is about to change it
# (fanotify), and its client, the Versions singleton behind Files' "Older
# versions" view and Control Panel › Backup's card.
#
#   zirah-versiond          /usr/libexec/zirah; root, started at boot
#   zirah-versions-core     the store and the rules, for the service and its tests
#   zirah-versions-compare  what's different between two versions: words, cells
#   zirah-versions-client   the apps' side (D-Bus)
#   zirah-versions-tests    `ninja zirah-versions-tests`, not installed
#   zirah-versions-trial    the watching, tried on a folder by hand; not installed
find_package(Qt6 6.8 REQUIRED COMPONENTS Core DBus Qml Test)
find_package(PkgConfig REQUIRED)
pkg_check_modules(VERSIONS_SQLITE REQUIRED IMPORTED_TARGET sqlite3>=3.43)

add_library(zirah-versions-core STATIC core/rules.cpp core/rules.h core/store.cpp core/store.h core/opens.cpp core/opens.h)
target_include_directories(zirah-versions-core PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-versions-core PUBLIC Qt6::Core PkgConfig::VERSIONS_SQLITE)
target_compile_options(zirah-versions-core PRIVATE -Wall -Wextra)

add_library(zirah-versions-watch STATIC EXCLUDE_FROM_ALL service/gate.cpp service/gate.h service/watch.cpp service/watch.h)
target_link_libraries(zirah-versions-watch PUBLIC zirah-versions-core)
target_compile_options(zirah-versions-watch PRIVATE -Wall -Wextra)

add_executable(zirah-versiond service/main.cpp service/service.cpp service/service.h ${CMAKE_SOURCE_DIR}/capture/trust.cpp
               ${CMAKE_SOURCE_DIR}/common/buscaller.cpp)
target_include_directories(zirah-versiond PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-versiond PRIVATE zirah-versions-watch Qt6::DBus)
target_compile_options(zirah-versiond PRIVATE -Wall -Wextra)
install(TARGETS zirah-versiond RUNTIME DESTINATION libexec/zirah)
install(FILES data/zirah-versiond.service DESTINATION lib/systemd/system)
install(FILES data/org.zirah.Versions.conf DESTINATION share/dbus-1/system.d)
install(FILES data/org.zirah.versions.policy DESTINATION share/polkit-1/actions)

# What's different between two versions (Files and the tests)
add_library(zirah-versions-compare STATIC EXCLUDE_FROM_ALL client/compare.cpp client/compare.h)
target_include_directories(zirah-versions-compare PUBLIC client)
target_link_libraries(zirah-versions-compare PUBLIC Qt6::Core)
target_compile_options(zirah-versions-compare PRIVATE -Wall -Wextra)

# The Versions singleton (module Zirah.Versions): Files, Control Panel
add_library(zirah-versions-client STATIC EXCLUDE_FROM_ALL client/versionsclient.cpp client/versionsclient.h)
target_include_directories(zirah-versions-client PUBLIC client PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-versions-client PUBLIC Qt6::Core Qt6::DBus Qt6::Qml)
set_target_properties(zirah-versions-client zirah-versions-compare PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(zirah-versions-client PRIVATE -Wall -Wextra)

add_executable(zirah-versions-tests EXCLUDE_FROM_ALL tests/tests.cpp tests/compare.cpp)
target_link_libraries(zirah-versions-tests PRIVATE zirah-versions-core zirah-versions-compare Qt6::Test)
add_executable(zirah-versions-trial EXCLUDE_FROM_ALL tests/trial.cpp)
target_link_libraries(zirah-versions-trial PRIVATE zirah-versions-watch)
