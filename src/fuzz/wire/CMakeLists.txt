# What any local app can send to Zirah's services over their sockets: frames
# (a 4-byte length and JSON) into each service's own takeFrames, and the pure
# request handling after it.
#   fuzz-clouds-wire    src/clouds/common/cloudswire.h (zirah-clouds)
#   fuzz-clocks-wire    src/clocks/common/clockswire.h + clockscore.cpp (zirah-clocks-agent)
#   fuzz-pim-wire       src/pim/core/wire.h + ical.cpp, vcard.cpp, holidays.cpp (zirah-pim)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core)

zirah_fuzz(clouds-wire
    SOURCES clouds_wire.cpp wirefeed.h
    LIBS Qt6::Core
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/clouds/common)

zirah_fuzz(clocks-wire
    SOURCES clocks_wire.cpp wirefeed.h ${CMAKE_SOURCE_DIR}/clocks/common/clockscore.cpp
    LIBS Qt6::Core
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/clocks/common)

# iCalendar is libical's, as zirah-pim's (left out where its headers aren't there)
find_package(PkgConfig)
if(PkgConfig_FOUND)
    pkg_check_modules(FUZZ_WIRE_ICAL IMPORTED_TARGET libical>=3.0)
endif()
if(FUZZ_WIRE_ICAL_FOUND)
    zirah_fuzz(pim-wire
        SOURCES pim_wire.cpp wirefeed.h
                ${CMAKE_SOURCE_DIR}/pim/core/ical.cpp ${CMAKE_SOURCE_DIR}/pim/core/vcard.cpp ${CMAKE_SOURCE_DIR}/pim/core/holidays.cpp
        LIBS Qt6::Core PkgConfig::FUZZ_WIRE_ICAL
        INCLUDES ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/pim/core)
else()
    message(STATUS "fuzz-pim-wire left out: it needs libical (libical-dev)")
endif()
