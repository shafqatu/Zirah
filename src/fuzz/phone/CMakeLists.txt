# The phone link (src/phone): what phones (and anything else) on the network send
#   fuzz-phone-hello   UDP identity packets and the pre-TLS identity line → LanProvider (engine/lan.cpp)
#   fuzz-phone-link    a linked phone's packets over TLS → Link, Packet::parse, the engine (engine/*.cpp)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Network)
find_package(OpenSSL 3 REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FUZZ_PHONE_SODIUM REQUIRED IMPORTED_TARGET libsodium)
set(PHONE ${CMAKE_SOURCE_DIR}/phone)
set(PHONE_CORE
    ${PHONE}/core/packet.cpp ${PHONE}/core/packet.h
    ${PHONE}/core/identity.cpp ${PHONE}/core/identity.h)

zirah_fuzz(phone-hello
    SOURCES phone-hello.cpp ${CMAKE_SOURCE_DIR}/fuzz/nearby/fuzznet.h
            ${PHONE}/engine/lan.cpp ${PHONE}/engine/lan.h ${PHONE_CORE}
    LIBS Qt6::Core Qt6::Network OpenSSL::Crypto
    INCLUDES ${PHONE}/engine ${PHONE}/core)

zirah_fuzz(phone-link
    SOURCES phone-link.cpp ${CMAKE_SOURCE_DIR}/fuzz/nearby/fuzznet.h
            ${PHONE}/engine/engine.cpp ${PHONE}/engine/engine.h ${PHONE}/engine/android.cpp ${PHONE}/engine/iphone.cpp
            ${PHONE}/engine/lan.cpp ${PHONE}/engine/lan.h ${PHONE}/engine/store.cpp ${PHONE}/engine/store.h
            ${PHONE_CORE}
            ${PHONE}/core/ancs.cpp ${PHONE}/core/ancs.h ${PHONE}/core/bmessage.cpp ${PHONE}/core/bmessage.h
            ${PHONE}/core/vault.cpp ${PHONE}/core/vault.h ${PHONE}/core/frames.cpp ${PHONE}/core/frames.h
    LIBS Qt6::Core Qt6::Gui Qt6::Network OpenSSL::Crypto PkgConfig::FUZZ_PHONE_SODIUM
    INCLUDES ${PHONE}/engine ${PHONE}/core ${CMAKE_SOURCE_DIR}/common)
