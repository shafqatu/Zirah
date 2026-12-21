# make tests APP=widgets: what Zirah's own widgets are fed (../host/zirah/feeds.cpp).
# Included by ../host/zirah/files.cmake; no screen, no sockets.
if(NOT TARGET zirah-feeds-tests)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Test)
    add_executable(zirah-feeds-tests EXCLUDE_FROM_ALL
        ${CMAKE_CURRENT_LIST_DIR}/tst_feeds.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../host/zirah/feeds.cpp ${CMAKE_CURRENT_LIST_DIR}/../host/zirah/feeds.h)
    set_target_properties(zirah-feeds-tests PROPERTIES AUTOMOC ON)
    target_include_directories(zirah-feeds-tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../host/zirah
        ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/language)
    # (an object library: language.cpp's objects, without the window parts)
    target_link_libraries(zirah-feeds-tests PRIVATE zirahlanguagecore zirah-weather-core zirah-pim-client zirah-clocks-client
        Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Test)
endif()
