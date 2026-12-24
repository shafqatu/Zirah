# Read aloud (docs/design.md, "Read aloud"): libpiper, built here from a copy
# of piper1-gpl's (piper/ZIRAH.md) against Debian's ONNX Runtime and eSpeak NG;
# the walled engine (one per player), the voice download and the player the
# shell runs while it reads.
include(GNUInstallDirs)
find_package(Qt6 REQUIRED COMPONENTS Core Network)
find_package(PkgConfig REQUIRED)
pkg_check_modules(READ_PW REQUIRED IMPORTED_TARGET libpipewire-0.3)
pkg_check_modules(READ_ORT REQUIRED IMPORTED_TARGET libonnxruntime)
find_path(ESPEAK_NG_INCLUDE espeak-ng/speak_lib.h REQUIRED)
find_library(ESPEAK_NG_LIB espeak-ng REQUIRED)
find_package(nlohmann_json REQUIRED)

# ---- libpiper 1.9.2 (static, only for the engine; no Qt)
add_library(zirah-piper STATIC
    piper/src/piper.cpp
    piper/src/chinese_phonemizer.cpp
    piper/zirah/no_japanese.cpp)
set_target_properties(zirah-piper PROPERTIES AUTOMOC OFF CXX_STANDARD 17 POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(zirah-piper PRIVATE PIPER_VERSION="1.9.2")
# Upstream's own code, as it is: its warnings are upstream's
target_compile_options(zirah-piper PRIVATE -w)
target_include_directories(zirah-piper PUBLIC piper/include PRIVATE piper/src piper/zirah ${ESPEAK_NG_INCLUDE})
target_link_libraries(zirah-piper PUBLIC PkgConfig::READ_ORT ${ESPEAK_NG_LIB} nlohmann_json::nlohmann_json)

# ---- the engine (inside the walls; no Qt)
add_executable(zirah-read-engine engine.cpp)
set_target_properties(zirah-read-engine PROPERTIES AUTOMOC OFF)
target_include_directories(zirah-read-engine PRIVATE piper/include ${ESPEAK_NG_INCLUDE})
target_link_libraries(zirah-read-engine PRIVATE zirah-piper)

# ---- the voice download (as the system user zirah-read) and the player (the shell's)
add_executable(zirah-read-fetch fetch.cpp)
target_link_libraries(zirah-read-fetch PRIVATE Qt6::Core Qt6::Network)
add_executable(zirah-read-play play.cpp)
target_link_libraries(zirah-read-play PRIVATE Qt6::Core Qt6::Network PkgConfig::READ_PW)
set_target_properties(zirah-read-fetch zirah-read-play PROPERTIES AUTOMOC OFF)

install(TARGETS zirah-read-engine zirah-read-fetch zirah-read-play RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/zirah)
install(FILES zirah-read-engine.socket zirah-read-engine@.service zirah-read-fetch@.service zirah-read-remove@.service
        DESTINATION lib/systemd/system)
install(FILES 71-zirah-read.preset DESTINATION lib/systemd/system-preset)
install(FILES zirah-read.sysusers DESTINATION lib/sysusers.d RENAME zirah-read.conf)
install(FILES 60-zirah-read.rules DESTINATION share/polkit-1/rules.d)
install(FILES voices.json DESTINATION share/zirah/read)
# Who made each voice, and its licence (CC BY and CC BY-SA ask for the credit)
install(FILES voices-credits.txt DESTINATION share/doc/zirah RENAME read-aloud-voices.txt)
