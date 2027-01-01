# Earbuds: AirPods and Galaxy Buds in their makers' own words, and earbuds and
# headphones of any other make as far as Bluetooth goes (docs/design.md,
# "Earbuds"; README.md). The pictures and pages are in Control Panel and the shell.
#
#   zirah-earbuds          /usr/libexec; the service: D-Bus org.zirah.Earbuds, BlueZ, the
#                           music apps (user unit zirah-earbuds.service, only while needed)
#   zirah-earbuds-mic      /usr/libexec; started by the service behind walls of its own:
#                           AirPods' microphone as one of the computer's, music in stereo
find_package(Qt6 6.8 REQUIRED COMPONENTS Core DBus)
find_package(OpenSSL 3 REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(EARBUDS_PW REQUIRED IMPORTED_TARGET libpipewire-0.3)
option(ZIRAH_EARBUDS_TESTING "Let any program use the service and play the earbuds (tests only; never for an image)" OFF)

# What they say and how Zirah acts on it: no Qt, no Bluetooth, so it's tested on its own.
# Control Panel and the shell build models.cpp in, to know earbuds when they see them
set(EARBUDS_CORE
    core/state.h
    core/models.cpp core/models.h
    core/apple.cpp core/apple.h
    core/galaxy.cpp core/galaxy.h
    core/plain.h
    core/advert.cpp core/advert.h
    core/rules.cpp core/rules.h
)
qt_add_library(zirah-earbuds-core STATIC ${EARBUDS_CORE})
target_include_directories(zirah-earbuds-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_link_libraries(zirah-earbuds-core PUBLIC OpenSSL::Crypto)
target_compile_options(zirah-earbuds-core PRIVATE -Wall -Wextra)

set(EARBUDS_SERVICE
    service/service.cpp service/service.h
    service/bluez.cpp service/bluez.h
    service/channel.cpp service/channel.h
    service/players.cpp service/players.h
    service/sound.cpp service/sound.h
    service/mic.cpp service/mic.h
    service/store.cpp service/store.h
)
qt_add_executable(zirah-earbuds service/main.cpp ${EARBUDS_SERVICE}
    ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/capture/trust.hpp
    ${CMAKE_SOURCE_DIR}/common/protectedcaller.cpp ${CMAKE_SOURCE_DIR}/common/protectedcaller.h ${CMAKE_SOURCE_DIR}/common/buscaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.h
)
target_include_directories(zirah-earbuds PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/service ${CMAKE_SOURCE_DIR}/capture)
target_link_libraries(zirah-earbuds PRIVATE zirah-earbuds-core Qt6::Core Qt6::DBus)
target_compile_options(zirah-earbuds PRIVATE -Wall -Wextra)
if(ZIRAH_EARBUDS_TESTING)
    target_compile_definitions(zirah-earbuds PRIVATE ZIRAH_EARBUDS_TESTING)
endif()

# Where the "aac" add-on puts Fraunhofer's library: only with it does the service use the AirPods' own microphone
if(NOT CMAKE_LIBRARY_ARCHITECTURE)
    message(FATAL_ERROR "earbuds: no CMAKE_LIBRARY_ARCHITECTURE (Debian's /usr/lib/<the chip's folder>)")
endif()
target_compile_definitions(zirah-earbuds PRIVATE ZIRAH_AAC_LIBRARY="/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}/libfdk-aac.so.2")

# MIT, not GPL (mic/LICENSE.mit): it loads Fraunhofer's libfdk-aac. Link nothing under the GPL into it:
# not zirah-earbuds-core, not Qt, nothing else of Zirah's (the licence check of 21 Dec 2026)
add_executable(zirah-earbuds-mic mic/main.cpp mic/voice.h)
set_target_properties(zirah-earbuds-mic PROPERTIES AUTOMOC OFF)
# (Fraunhofer's AAC library is loaded while running, from the "aac" add-on: mic/voice.h)
target_link_libraries(zirah-earbuds-mic PRIVATE PkgConfig::EARBUDS_PW ${CMAKE_DL_LIBS})
target_compile_options(zirah-earbuds-mic PRIVATE -Wall -Wextra)

# Tests (not installed): the bytes and rules, the microphone's sound, and the
# whole service against pretend earbuds on a private bus
qt_add_executable(zirah-earbuds-core-tests EXCLUDE_FROM_ALL tests/unit.cpp)
target_link_libraries(zirah-earbuds-core-tests PRIVATE zirah-earbuds-core)
add_executable(zirah-earbuds-voice-tests EXCLUDE_FROM_ALL tests/voice.cpp mic/voice.h)
target_include_directories(zirah-earbuds-voice-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/mic)
target_compile_definitions(zirah-earbuds-voice-tests PRIVATE ZIRAH_TONE="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/tone.eld")
target_link_libraries(zirah-earbuds-voice-tests PRIVATE ${CMAKE_DL_LIBS})
qt_add_executable(zirah-earbuds-tests EXCLUDE_FROM_ALL tests/service.cpp ${EARBUDS_SERVICE})
target_include_directories(zirah-earbuds-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/service)
target_compile_definitions(zirah-earbuds-tests PRIVATE ZIRAH_EARBUDS_TESTING ZIRAH_AAC_LIBRARY="/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}/libfdk-aac.so.2")
target_link_libraries(zirah-earbuds-tests PRIVATE zirah-earbuds-core Qt6::Core Qt6::DBus)
target_compile_options(zirah-earbuds-tests PRIVATE -Wall -Wextra)

install(TARGETS zirah-earbuds zirah-earbuds-mic RUNTIME DESTINATION libexec)
install(FILES mic/LICENSE.mit DESTINATION share/doc/zirah RENAME earbuds-mic-licence.txt)
install(FILES zirah-earbuds.service DESTINATION lib/systemd/user)
install(FILES org.zirah.Earbuds.service DESTINATION share/dbus-1/services)
