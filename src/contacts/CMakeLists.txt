# Zirah Contacts: everyone from every account in one list (designed and built
# 4 December 2026, must-have B). The people live in zirah-pim (src/pim); this
# is the window, in the desktop's look (Qt Quick, no GTK or KDE).
#
#   /usr/bin/zirah-contacts          the app (org.zirah.Contacts)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Qml Quick DBus)

qt_add_executable(zirah-contacts
    main.cpp
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
    ${CMAKE_SOURCE_DIR}/common/appactivation.cpp ${CMAKE_SOURCE_DIR}/common/appactivation.h ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
)
set_source_files_properties(Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(zirah-contacts
    URI Zirah.Contacts
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES
        Main.qml
        Look.qml
        IconBtn.qml
        Face.qml
        Sidebar.qml
        PeopleList.qml
        CardView.qml
        EditView.qml
        Sheet.qml
        ImportSheet.qml
        ExportSheet.qml
        DuplicatesSheet.qml
        LabelBox.qml
        FieldRow.qml
        ChoiceBox.qml
        FileDialog.qml
    SOURCES
        contactsapp.cpp contactsapp.h
        dirmodel.cpp dirmodel.h
)
target_include_directories(zirah-contacts PRIVATE ${CMAKE_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-contacts PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus
    zirah-pim-client
    zirahuiplugin
)
target_compile_options(zirah-contacts PRIVATE -Wall -Wextra)
install(TARGETS zirah-contacts RUNTIME DESTINATION bin)
install(FILES org.zirah.Contacts.desktop DESTINATION share/applications)
install(FILES org.zirah.Contacts.service DESTINATION share/dbus-1/services)
