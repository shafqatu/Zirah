# Zirah Chat (README.md): messages sealed end to end through chatmail relays,
# on Delta Chat's core (deltachat-rpc-server, built from source by
# scripts/build-deltachat.sh into out/prebuilt, installed in
# /usr/libexec/zirah). Here:
#   /usr/bin/zirah-chat          the window (sealed: no network, no D-Bus)
#   /usr/libexec/zirah-chatd     the service that runs the core and says when
#                                messages come (user unit zirah-chat.service,
#                                started by zirah-chat.socket)
find_package(Qt6 REQUIRED COMPONENTS Core Network DBus)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SQLITE3 REQUIRED IMPORTED_TARGET sqlite3)

# The JSON-RPC line both halves speak
add_library(zirah-chat-core STATIC core/rpcline.cpp core/rpcline.h)
target_include_directories(zirah-chat-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-chat-core PUBLIC Qt6::Core)
target_compile_options(zirah-chat-core PRIVATE -Wall -Wextra)

add_executable(zirah-chatd daemon/main.cpp daemon/chatd.cpp daemon/chatd.h daemon/corewords.cpp daemon/corewords.h)
target_include_directories(zirah-chatd PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-chatd PRIVATE zirah-chat-core Qt6::Core Qt6::Network Qt6::DBus PkgConfig::SQLITE3)
target_compile_options(zirah-chatd PRIVATE -Wall -Wextra)
install(TARGETS zirah-chatd RUNTIME DESTINATION libexec)
install(FILES daemon/zirah-chat.service daemon/zirah-chat.socket DESTINATION lib/systemd/user)
install(FILES daemon/org.zirah.ChatService.service DESTINATION share/dbus-1/services)

add_subdirectory(app)

# Unit tests (not installed): the JSON-RPC line, and the service between a
# window and a stand-in core (tests/fakecore.py)
add_executable(zirah-chat-unit tests/unit.cpp daemon/chatd.cpp daemon/chatd.h daemon/corewords.cpp daemon/corewords.h)
target_include_directories(zirah-chat-unit PRIVATE ${CMAKE_SOURCE_DIR}/common daemon)
target_link_libraries(zirah-chat-unit PRIVATE zirah-chat-core Qt6::Core Qt6::Network Qt6::DBus PkgConfig::SQLITE3)
