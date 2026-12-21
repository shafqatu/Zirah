# Cloud drives in Files: zirah-clouds, the per-person service behind Files'
# Cloud drives and Control Panel › Accounts' Files part; the engine is
# Zirah's own rclone build (scripts/build-rclone.sh, /usr/libexec/zirah/zirah-rclone).
#
#   zirah-clouds             /usr/libexec; a user service (zirah-clouds.socket/.service)
#   zirah-clouds-ask         /usr/libexec; one question to the service (tests, checks)
#   zirah-clouds-client      the apps' side of the socket (Files, Control Panel):
#                             the Clouds singleton, module Zirah.Clouds
#
# Brought in by Files (and Control Panel), like Zirah PDF's safe reader.
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Network Qml DBus)

qt_add_executable(zirah-clouds
    service/main.cpp
    service/service.cpp service/service.h
    service/rclone.cpp service/rclone.h
    service/signin.cpp service/web.cpp
    common/cloudswire.h
    # The Accounts page's list (src/pim) and the keyring client and sign-in
    # helpers Mail's code has, under the service's own name ("org.zirah.Clouds")
    ${CMAKE_SOURCE_DIR}/pim/core/accountsfile.cpp ${CMAKE_SOURCE_DIR}/pim/core/accountsfile.h
    ${CMAKE_SOURCE_DIR}/mail/secrets.cpp ${CMAKE_SOURCE_DIR}/mail/secrets_keyring.cpp ${CMAKE_SOURCE_DIR}/mail/secrets.h
    ${CMAKE_SOURCE_DIR}/mail/oauth.cpp ${CMAKE_SOURCE_DIR}/mail/oauth.h
    ${CMAKE_SOURCE_DIR}/mail/accounts.cpp ${CMAKE_SOURCE_DIR}/mail/accounts.h
)
target_include_directories(zirah-clouds PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR}/service
                           ${CMAKE_SOURCE_DIR}/pim/core ${CMAKE_SOURCE_DIR}/mail ${CMAKE_SOURCE_DIR}/common)
target_compile_definitions(zirah-clouds PRIVATE ZIRAH_SECRETS_SCHEMA="org.zirah.Clouds" ZIRAH_SECRETS_LABEL="Zirah cloud drives: "
                           ZIRAH_SECRETS_FOLDER="clouds")
# (Qt DBus: the security service on the system bus, for the firewall's hosts)
target_link_libraries(zirah-clouds PRIVATE Qt6::Core Qt6::Network Qt6::DBus)
target_compile_options(zirah-clouds PRIVATE -Wall -Wextra)
install(TARGETS zirah-clouds RUNTIME DESTINATION libexec)
install(FILES data/zirah-clouds.service data/zirah-clouds.socket DESTINATION lib/systemd/user)

qt_add_executable(zirah-clouds-ask tests/ask.cpp common/cloudswire.h)
target_include_directories(zirah-clouds-ask PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/common)
target_link_libraries(zirah-clouds-ask PRIVATE Qt6::Core Qt6::Network)
install(TARGETS zirah-clouds-ask RUNTIME DESTINATION libexec)

add_library(zirah-clouds-client STATIC client/cloudsclient.cpp client/cloudsclient.h common/cloudswire.h)
target_include_directories(zirah-clouds-client PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/client ${CMAKE_CURRENT_SOURCE_DIR}/common PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(zirah-clouds-client PUBLIC Qt6::Core Qt6::Network Qt6::Qml)
set_target_properties(zirah-clouds-client PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(zirah-clouds-client PRIVATE -Wall -Wextra)
