# Cast (src/cast): what a TV sends to the media server
#   fuzz-cast-media   HTTP request heads into the real MediaServer (httpserver.cpp)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Network)
set(CAST ${CMAKE_SOURCE_DIR}/cast)

zirah_fuzz(cast-media
    SOURCES cast-media.cpp ${CMAKE_SOURCE_DIR}/fuzz/nearby/fuzznet.h
            ${CAST}/httpserver.cpp ${CAST}/httpserver.h
            ${CAST}/livestream.cpp ${CAST}/livestream.h
            ${CAST}/pipereader.cpp ${CAST}/pipereader.h
    LIBS Qt6::Core Qt6::Network
    INCLUDES ${CAST})
