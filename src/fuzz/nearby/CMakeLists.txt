# Nearby Share (src/nearby): what other devices on the network send
#   fuzz-nearby-protocol   LocalSend's JSON (announcements, /register, prepare-upload) → protocol.cpp
#   fuzz-nearby-http       HTTP/1.1 over TLS into the real HttpServer (httpserver.cpp)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Network)
find_package(OpenSSL 3 REQUIRED)
set(NEARBY ${CMAKE_SOURCE_DIR}/nearby)

zirah_fuzz(nearby-protocol
    SOURCES nearby-protocol.cpp ${NEARBY}/protocol.cpp ${NEARBY}/protocol.h
    LIBS Qt6::Core Qt6::Network
    INCLUDES ${NEARBY})

zirah_fuzz(nearby-http
    SOURCES nearby-http.cpp fuzznet.h
            ${NEARBY}/httpserver.cpp ${NEARBY}/httpserver.h
            ${NEARBY}/identity.cpp ${NEARBY}/identity.h
            ${NEARBY}/protocol.cpp ${NEARBY}/protocol.h
    LIBS Qt6::Core Qt6::Network OpenSSL::Crypto
    INCLUDES ${NEARBY})

#   fuzz-nearby-engine     a device sending files, through the real engine (engine.cpp and all it uses)
find_package(Qt6 6.8 REQUIRED COMPONENTS DBus)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FUZZ_NEARBY_SODIUM REQUIRED IMPORTED_TARGET libsodium)
pkg_check_modules(FUZZ_NEARBY_QRENCODE REQUIRED IMPORTED_TARGET libqrencode)
zirah_fuzz(nearby-engine
    SOURCES nearby-engine.cpp fuzznet.h
            ${NEARBY}/engine.cpp ${NEARBY}/engine-send.cpp ${NEARBY}/engine.h
            ${NEARBY}/httpserver.cpp ${NEARBY}/httpserver.h
            ${NEARBY}/identity.cpp ${NEARBY}/identity.h
            ${NEARBY}/protocol.cpp ${NEARBY}/protocol.h
            ${NEARBY}/store.cpp ${NEARBY}/store.h
            ${NEARBY}/linkdoor.cpp ${NEARBY}/linkdoor.h
    LIBS Qt6::Core Qt6::Network Qt6::DBus OpenSSL::Crypto PkgConfig::FUZZ_NEARBY_SODIUM PkgConfig::FUZZ_NEARBY_QRENCODE
    INCLUDES ${NEARBY})
