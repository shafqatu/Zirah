# Ludo (0.9.11): Zirah's own small board game, at one computer or with people
# on the same network. Other Zirah computers find a game by themselves (own
# UDP announcements on the LAN, net/finder.h) and join it over TLS pinned to
# the host's key; phones and any browser join through a page the host serves
# (net/host.h). The host rolls every dice and checks every move (engine/).
# Its door, port 8150, is opened by securityd only for /usr/bin/zirah-ludo,
# only while it hosts, on a trusted network or "Open here for this game".
find_package(Qt6 6.8 REQUIRED COMPONENTS Network DBus)
find_package(OpenSSL 3 REQUIRED)

# The game and the network, without a window (the tests use it too)
add_library(zirah-ludo-core STATIC
    engine/rules.cpp engine/rules.h
    engine/match.cpp engine/match.h
    engine/lines.cpp engine/lines.h
    net/wire.cpp net/wire.h
    net/finder.cpp net/finder.h
    net/host.cpp net/host.h
    net/link.cpp net/link.h
    # Nearby Share's own key and certificate (its fingerprint is what a joiner checks)
    ${CMAKE_SOURCE_DIR}/nearby/identity.cpp ${CMAKE_SOURCE_DIR}/nearby/identity.h
)
qt_add_resources(zirah-ludo-core "ludo-phone" PREFIX "/ludo-phone" BASE phone
    FILES phone/index.html phone/page.js phone/page.css phone/mark.svg)
set_target_properties(zirah-ludo-core PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
target_include_directories(zirah-ludo-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/nearby)
target_link_libraries(zirah-ludo-core PUBLIC Qt6::Core Qt6::Network OpenSSL::Crypto)

qt_add_executable(zirah-ludo
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
)
# The window's QML (the window tests build it too)
set(LUDO_QML
    Main.qml
    StartPage.qml
    NewGamePage.qml
    RoomPage.qml
    PlayPage.qml
    RulesSheet.qml
    WonCard.qml
    DropBanner.qml
    Board.qml
    Token.qml
    Glyph.qml
    Dice.qml
    Words.qml
    Section.qml
    LinkText.qml
    IconBox.qml
    FactCard.qml
    Strip.qml
    Tag.qml
    PlayerRow.qml
    SeatTile.qml
    WhoSees.qml
    palette.js
    icons.js
)
set(LUDO_SOUNDS sounds/roll.wav sounds/step.wav sounds/sent.wav sounds/home.wav sounds/win.wav)
qt_add_qml_module(zirah-ludo
    URI Zirah.Ludo
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES ${LUDO_QML}
    RESOURCES ${LUDO_SOUNDS}
    SOURCES
        table.cpp table.h
)
target_include_directories(zirah-ludo PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-ludo PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Network
    zirah-ludo-core
    zirahuiplugin
)
install(TARGETS zirah-ludo RUNTIME DESTINATION bin)
install(FILES org.zirah.Ludo.desktop DESTINATION share/applications)

find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(zirah-ludo-tests EXCLUDE_FROM_ALL tests/tst_ludo.cpp)
target_link_libraries(zirah-ludo-tests PRIVATE zirah-ludo-core Qt6::Test)

# The window itself, offscreen: the turn card's buttons and the keys on the
# playing page (make tests APP=ludo-window). Its own copy of the QML module,
# in a folder of its own, so the app's is left as it is.
qt_add_executable(zirah-ludo-window-tests tests/tst_window.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
)
set_target_properties(zirah-ludo-window-tests PROPERTIES EXCLUDE_FROM_ALL ON)
qt_add_qml_module(zirah-ludo-window-tests
    URI Zirah.Ludo
    VERSION 1.0
    DEPENDENCIES QtQuick
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/window-tests/Zirah/Ludo
    QML_FILES ${LUDO_QML}
    RESOURCES ${LUDO_SOUNDS}
    SOURCES
        table.cpp table.h
)
target_include_directories(zirah-ludo-window-tests PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-ludo-window-tests PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Network Qt6::Test
    zirah-ludo-core
    zirahuiplugin
)
