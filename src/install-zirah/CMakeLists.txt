# Install Zirah: the window that puts Zirah from the install stick onto this
# computer's disk (whole disk, or beside Windows), and Repair for a Zirah that
# won't start; "Choose my own" (Own*.qml) picks the parts, Your files' kind and size
# and extra places. The disk work is zirah-install-helper's (src/admin), through pkexec.
#   zirah-install-system [--repair]
qt_add_executable(zirah-install-system
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
)
set_source_files_properties(Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# The metal mark, from branding/ (as the board draws it at large sizes)
set(INSTALL_ZIRAH_MARK "${CMAKE_SOURCE_DIR}/../branding/zirah-mark-metal.svg")
set_source_files_properties(${INSTALL_ZIRAH_MARK} PROPERTIES QT_RESOURCE_ALIAS zirah-mark-metal.svg)
qt_add_qml_module(zirah-install-system
    URI Zirah.InstallZirah
    VERSION 1.0
    QML_FILES
        Main.qml
        Look.qml
        Sidebar.qml
        Footer.qml
        Btn.qml
        Pill.qml
        Radio.qml
        IconBox.qml
        Tile.qml
        Hero.qml
        Deep.qml
        StepHeader.qml
        MarkPic.qml
        StickPic.qml
        SsdPic.qml
        LaptopPic.qml
        MokScreen.qml
        DiskBar.qml
        TopRounded.qml
        Digits.qml
        BeforePage.qml
        WherePage.qml
        SecureBootPage.qml
        InstallingPage.qml
        DonePage.qml
        RepairPage.qml
        CopyPage.qml
        ShrinkPage.qml
        FirstStartFrame.qml
        StickSteps.qml
        RestartPage.qml
        OwnPlan.qml
        OwnHead.qml
        OwnRoomPage.qml
        OwnPartsPage.qml
        OwnCheckPage.qml
        SwapSize.qml
        PageBody.qml
    RESOURCES
        ${INSTALL_ZIRAH_MARK}
    SOURCES
        setup.cpp setup.h
)
target_include_directories(zirah-install-system PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-install-system PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus
    zirahuiplugin
)
install(TARGETS zirah-install-system RUNTIME DESTINATION bin)
install(FILES org.zirah.InstallZirah.desktop DESTINATION share/applications)
