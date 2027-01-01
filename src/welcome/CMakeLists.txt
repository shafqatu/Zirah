# Welcome: the first start. greetd runs it instead of the login screen while
# nobody has an account on this computer yet (system/): Welcome, Language &
# region, Your account, Security level, Recovery key, Look, Your web browser,
# Privacy (with problem reports' choice when this Zirah has a report server),
# AI assistant, Done. On the install stick it asks first: install
# (Install Zirah runs inside it, --stick), try (a guest desktop) or keep
# Zirah on the stick (the steps above).
# Its root side is admin's zirah-welcome-helper (and zirah-disk-helper).
#   zirah-welcome [--demo] [--step NAME] [--disk encrypted|plain] [--size WxH]
qt_add_executable(zirah-welcome
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
)

# Shared, as they are: Install Zirah's pieces (the same family of screens,
# the board's install and update tokens: Look), Control Panel's world map and
# picker, and its Language & Region and keyboard readers; the login screen's
# greetd client, to log the new person in.
set(WELCOME_INSTALLER ${CMAKE_SOURCE_DIR}/install-zirah)
set(WELCOME_CP ${CMAKE_SOURCE_DIR}/controlpanel)
set(WELCOME_SHARED)
foreach(name Look Btn Footer Pill Radio IconBox Tile Hero Deep StepHeader MarkPic TopRounded PageBody
             # The first-start screen's frame and the stick's steps, shared with Install Zirah --stick
             FirstStartFrame StickSteps)
    set_source_files_properties(${WELCOME_INSTALLER}/${name}.qml PROPERTIES QT_RESOURCE_ALIAS ${name}.qml)
    list(APPEND WELCOME_SHARED ${WELCOME_INSTALLER}/${name}.qml)
endforeach()
set_source_files_properties(${WELCOME_INSTALLER}/Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
foreach(name WorldMapView.qml PickerPopup.qml WorldMap.js Paint.js
             # The AI assistant's step: Control Panel's walls picture, examples and colours
             AiWalls.qml AiAsks.qml AiPaint.js)
    set_source_files_properties(${WELCOME_CP}/${name} PROPERTIES QT_RESOURCE_ALIAS ${name})
    list(APPEND WELCOME_SHARED ${WELCOME_CP}/${name})
endforeach()
# Problem reports (src/problems): what's sent by itself, and what's kept and why
include(${CMAKE_SOURCE_DIR}/problems/sources.cmake)
# Lend it safely's client, for the greeter's code below (src/lend/sources.cmake)
include(${CMAKE_SOURCE_DIR}/lend/sources.cmake)
list(APPEND WELCOME_SHARED ${ZIRAH_PROBLEMS_SHARED_QML})
set(WELCOME_MARK "${CMAKE_SOURCE_DIR}/../branding/zirah-mark-metal.svg")
set_source_files_properties(${WELCOME_MARK} PROPERTIES QT_RESOURCE_ALIAS zirah-mark-metal.svg)

qt_add_qml_module(zirah-welcome
    URI Zirah.Welcome
    VERSION 1.0
    QML_FILES
        Main.qml
        Sidebar.qml
        Check.qml
        ThemePic.qml
        KeyboardPic.qml
        WelcomePage.qml
        RegionPage.qml
        AccountPage.qml
        SecurityPage.qml
        KeyPage.qml
        LookPage.qml
        PrivacyPage.qml
        UpdatesStep.qml
        BrowserPage.qml
        BrowserTile.qml
        ChoicePage.qml
        StickLanguagePage.qml
        AssistantPage.qml
        DonePage.qml
        ${WELCOME_SHARED}
    RESOURCES
        ${WELCOME_MARK}
    SOURCES
        welcome.cpp welcome.h
        cpappshim.cpp
        ${WELCOME_CP}/region.cpp ${WELCOME_CP}/region.h
        ${WELCOME_CP}/inputsettings.cpp ${WELCOME_CP}/inputsettings.h
        # The AI service (Ai): the models that fit this computer, for step 8
        ${CMAKE_SOURCE_DIR}/common/aiclient.cpp ${CMAKE_SOURCE_DIR}/common/aiclient.h
        ${CMAKE_SOURCE_DIR}/greeter/greeter.cpp ${CMAKE_SOURCE_DIR}/greeter/greeter.h
        # (the greeter's code asks Lend it safely's client; nothing is lent at the first start)
        ${ZIRAH_LEND_CLIENT}
)
target_include_directories(zirah-welcome PRIVATE
    ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR} ${WELCOME_CP} ${CMAKE_SOURCE_DIR}/greeter ${ZIRAH_LEND_INCLUDES})
target_link_libraries(zirah-welcome PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus
    zirahuiplugin
)
install(TARGETS zirah-welcome RUNTIME DESTINATION bin)

# Running it at the first start: greetd's start picks Welcome's configuration
# while nobody has an account; Welcome runs in cage as zirah-welcome
install(PROGRAMS system/zirah-welcome-session DESTINATION bin)
install(PROGRAMS system/zirah-greetd-start DESTINATION libexec/zirah)
install(FILES system/zirah-carried.service DESTINATION lib/systemd/system)
# Walled in (0.9.9, docs/design.md "Services walled in")
install(FILES system/zirah-carried.service.d/50-zirah-hardening.conf DESTINATION lib/systemd/system/zirah-carried.service.d)
# The check of this computer the install stick carried (Zirah Doctor's report, an add-on tried with it)
install(FILES system/zirah-check-carried.service DESTINATION lib/systemd/system)
install(FILES system/zirah-check-carried.service.d/50-zirah-hardening.conf DESTINATION lib/systemd/system/zirah-check-carried.service.d)
install(FILES system/greetd.toml DESTINATION share/zirah/welcome)
install(FILES system/greetd-zirah-welcome.conf DESTINATION lib/systemd/system/greetd.service.d RENAME zirah-welcome.conf)
install(FILES system/zirah-welcome.sysusers DESTINATION lib/sysusers.d RENAME zirah-welcome.conf)
install(FILES system/zirah-welcome.tmpfiles DESTINATION lib/tmpfiles.d RENAME zirah-welcome.conf)
