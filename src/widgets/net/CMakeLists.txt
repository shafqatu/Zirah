# zirah-widget-net, a widget's courier (../CONTRACT.md, "Keys for widgets"):
# the requests of a widget that uses a key, with the key added for its own
# site only. Started by the widget host (zirah-widgets); walled like an
# online widget (../walled/wall.h, Kind::Courier; AppArmor zirah.widget-net).
# rules.cpp and framelink.cpp are compiled into the walled program and the host
# as well.
#
#   zirah-widget-net --check-wall     what its wall refuses, and that it still works
find_package(Qt6 REQUIRED COMPONENTS Core Network Test)
qt_add_executable(zirah-widget-net
    main.cpp
    courier.cpp courier.h
    framelink.cpp framelink.h
    rules.cpp rules.h
    ../walled/wall.cpp ../walled/wall.h
)
target_include_directories(zirah-widget-net PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../walled)
target_link_libraries(zirah-widget-net PRIVATE Qt6::Core Qt6::Network)
target_compile_options(zirah-widget-net PRIVATE -Wall -Wextra)
install(TARGETS zirah-widget-net RUNTIME DESTINATION libexec/zirah)

# make tests APP=widgets: the rules for a key and a request, the frames
add_executable(zirah-widget-net-tests EXCLUDE_FROM_ALL
    tests/tst_rules.cpp
    rules.cpp rules.h framelink.cpp framelink.h)
set_target_properties(zirah-widget-net-tests PROPERTIES AUTOMOC ON)
target_include_directories(zirah-widget-net-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-widget-net-tests PRIVATE Qt6::Core Qt6::Test)
