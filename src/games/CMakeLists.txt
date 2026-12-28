# Games (0.9.11; the Gaming board of 28 Dec 2026, docs/design.md "Games"):
#
#   zirah-games     /usr/libexec; the person's game service (user unit zirah-games.service,
#                   D-Bus org.zirah.Games and com.feralinteractive.GameMode): a game starting,
#                   the controllers and their batteries, the week, "Will it play?"
#   zirah-xscreen   /usr/libexec; an X screen of one app's own (src/common/xscreen.h)
#   Valve's controller rules (60-steam-input.rules, MIT) and AreWeAntiCheatYet's
#   list (data/anticheat.json, scripts/anticheat-list.py)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core DBus Test)

set(GAMES_CORE anticheat.cpp anticheat.h pads.cpp pads.h detect.cpp detect.h)
qt_add_library(zirah-games-core STATIC ${GAMES_CORE})
target_include_directories(zirah-games-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-games-core PUBLIC Qt6::Core)
target_compile_options(zirah-games-core PRIVATE -Wall -Wextra)

qt_add_executable(zirah-games main.cpp service.cpp service.h gamemode.h)
target_link_libraries(zirah-games PRIVATE zirah-games-core Qt6::Core Qt6::DBus)
target_compile_options(zirah-games PRIVATE -Wall -Wextra)

# No Qt: it only starts the X screen and the app
add_executable(zirah-xscreen xscreen.cpp)
set_target_properties(zirah-xscreen PROPERTIES AUTOMOC OFF)
target_compile_options(zirah-xscreen PRIVATE -Wall -Wextra)

# Tests (not installed)
qt_add_executable(zirah-games-tests EXCLUDE_FROM_ALL tests/tests.cpp)
target_link_libraries(zirah-games-tests PRIVATE zirah-games-core Qt6::Test)
target_compile_definitions(zirah-games-tests PRIVATE ZIRAH_GAMES_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")

install(TARGETS zirah-games zirah-xscreen RUNTIME DESTINATION libexec/zirah)
install(FILES zirah-games.service DESTINATION lib/systemd/user)
install(FILES org.zirah.Games.service com.feralinteractive.GameMode.service DESTINATION share/dbus-1/services)
install(FILES data/anticheat.json DESTINATION share/zirah/games)
install(FILES data/60-steam-input.rules DESTINATION lib/udev/rules.d)
install(FILES data/LICENSE.steam-devices DESTINATION share/doc/zirah-games RENAME copyright)
install(FILES data/LICENSE.areweanticheatyet DESTINATION share/doc/zirah-games RENAME areweanticheatyet-licence.txt)
