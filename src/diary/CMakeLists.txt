# The locker diary and its ways back (CONTRACT.md): what every app in a locker
# did, and its whole locker put back to an earlier day.
#
#   zirah-diary-core    the records and the ways back, for all of them and the tests
#   zirah-diaryd        /usr/libexec/zirah; root, started at boot: keeps the records
#   zirah-diary         /usr/bin; as the person: what the pages ask, and the ways back
#   zirah-diary-tests   `ninja zirah-diary-tests`, not installed
find_package(Qt6 6.8 REQUIRED COMPONENTS Core DBus Qml Test)

add_library(zirah-diary-core STATIC core/keys.cpp core/keys.h core/book.cpp core/book.h core/tree.cpp core/tree.h core/ways.cpp core/ways.h)
target_include_directories(zirah-diary-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-diary-core PUBLIC Qt6::Core)
set_target_properties(zirah-diary-core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(zirah-diary-core PRIVATE -Wall -Wextra)

# Whose a process is, the app firewall's way (src/securityd/identity.cpp), and
# the shell told apart by the kernel (src/capture/trust.cpp)
add_executable(zirah-diaryd service/main.cpp service/service.cpp service/service.h service/opens.cpp service/opens.h service/who.cpp service/who.h
               ${CMAKE_SOURCE_DIR}/securityd/identity.cpp ${CMAKE_SOURCE_DIR}/securityd/identity.h
               ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/common/protectedcaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.cpp)
set_target_properties(zirah-diaryd PROPERTIES AUTOMOC ON)
target_include_directories(zirah-diaryd PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-diaryd PRIVATE zirah-diary-core Qt6::DBus)
target_compile_options(zirah-diaryd PRIVATE -Wall -Wextra)
install(TARGETS zirah-diaryd RUNTIME DESTINATION libexec/zirah)
install(FILES data/zirah-diaryd.service DESTINATION lib/systemd/system)
install(FILES data/org.zirah.Diary.conf DESTINATION share/dbus-1/system.d)
install(FILES data/org.zirah.diary.policy DESTINATION share/polkit-1/actions)

add_executable(zirah-diary tool/main.cpp tool/lockers.cpp tool/lockers.h tool/sample.cpp tool/sample.h
               ${CMAKE_SOURCE_DIR}/lockers/boxuse.cpp ${CMAKE_SOURCE_DIR}/lockers/boxuse.h)
target_link_libraries(zirah-diary PRIVATE zirah-diary-core Qt6::DBus)
target_compile_options(zirah-diary PRIVATE -Wall -Wextra)
install(TARGETS zirah-diary RUNTIME DESTINATION bin)
install(FILES data/zirah-diary-tidy.service data/zirah-diary-tidy.timer DESTINATION lib/systemd/user)

add_executable(zirah-diary-tests EXCLUDE_FROM_ALL tests/tests.cpp)
set_target_properties(zirah-diary-tests PROPERTIES AUTOMOC ON)
target_link_libraries(zirah-diary-tests PRIVATE zirah-diary-core Qt6::Test)
