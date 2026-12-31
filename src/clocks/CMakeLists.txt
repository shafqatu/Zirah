# Zirah Clocks: alarms, timers, a stopwatch, world clocks (designed and built
# 6 December 2026, canvas "Next: Clocks and Weather").
#
#   /usr/bin/zirah-clocks                the app (org.zirah.Clocks)
#   /usr/libexec/zirah-clocks-agent      per person, with the session: keeps and rings
#                                         alarms and timers (sealed: spec "clocks")
#   /usr/libexec/zirah-wake-helper       root, from zirah-wake.socket: the one timer that
#                                         wakes the computer (zirah-wake.timer, "Wake for alarms")
#   /usr/share/sounds/zirah/alarms       Zirah's five alarm sounds (sounds/make-sounds.py)
#
# The arithmetic (common/) and the socket's client (client/) are shared with
# the shell and the lock screen:  ninja zirah-clocks-tests && ./clocks/zirah-clocks-tests
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Network Qml)

add_library(zirah-clocks-core STATIC common/clockscore.cpp common/clockscore.h common/clockswire.h)
target_include_directories(zirah-clocks-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/common)
target_link_libraries(zirah-clocks-core PUBLIC Qt6::Core)
set_target_properties(zirah-clocks-core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(zirah-clocks-core PRIVATE -Wall -Wextra)

add_library(zirah-clocks-client STATIC client/clocksclient.cpp client/clocksclient.h)
target_include_directories(zirah-clocks-client PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/client)
target_link_libraries(zirah-clocks-client PUBLIC zirah-clocks-core Qt6::Network Qt6::Qml)
set_target_properties(zirah-clocks-client PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(zirah-clocks-client PRIVATE -Wall -Wextra)

add_executable(zirah-clocks-agent agent/main.cpp agent/agent.cpp agent/agent.h)
target_include_directories(zirah-clocks-agent PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-clocks-agent PRIVATE zirah-clocks-core Qt6::Network)

add_executable(zirah-wake-helper wake/helper.cpp)
target_link_libraries(zirah-wake-helper PRIVATE Qt6::Core)

foreach(tool zirah-clocks-agent zirah-wake-helper)
    target_compile_options(${tool} PRIVATE -Wall -Wextra)
endforeach()
install(TARGETS zirah-clocks-agent zirah-wake-helper RUNTIME DESTINATION libexec)
install(FILES data/zirah-clocks-agent.service DESTINATION lib/systemd/user)
install(FILES data/zirah-wake.socket data/zirah-wake-helper.service data/zirah-wake.timer data/zirah-wake.service data/zirah-wake-apply.service
        DESTINATION lib/systemd/system)
# Walled in (0.9.9, docs/design.md "Services walled in")
install(FILES data/zirah-wake.service.d/50-zirah-hardening.conf DESTINATION lib/systemd/system/zirah-wake.service.d)
install(FILES data/zirah-wake-apply.service.d/50-zirah-hardening.conf DESTINATION lib/systemd/system/zirah-wake-apply.service.d)
install(FILES sounds/harbour-bell.oga sounds/steel-chime.oga sounds/beacon.oga sounds/soft-rise.oga sounds/classic-bell.oga
        DESTINATION share/sounds/zirah/alarms)

# The app
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/app/CMakeLists.txt)
    add_subdirectory(app)
endif()

find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(zirah-clocks-tests EXCLUDE_FROM_ALL tests/tst_clocks.cpp)
target_link_libraries(zirah-clocks-tests PRIVATE zirah-clocks-client Qt6::Test)
# The agent going away with the shell's connections open (31 Dec 2026: the
# finger broker's fault, here too): run under the memory checker by make asan-check
add_executable(zirah-clocksagent-tests EXCLUDE_FROM_ALL tests/tst_clocksagent.cpp agent/agent.cpp agent/agent.h)
target_include_directories(zirah-clocksagent-tests PRIVATE ${CMAKE_SOURCE_DIR}/common agent)
target_link_libraries(zirah-clocksagent-tests PRIVATE zirah-clocks-core Qt6::Network Qt6::Test)
