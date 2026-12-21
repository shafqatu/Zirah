# The parts of "Get help from a friend" that go into other programs: the
# desktop's side (shell/) and the record of the visits, which Security Center
# shows too. What's shared with the windows is taken from window/.
set(ZIRAH_FRIEND_VISITS ${CMAKE_SOURCE_DIR}/friend/visits.cpp ${CMAKE_SOURCE_DIR}/friend/visits.h)
set(ZIRAH_FRIEND_SHELL
    ${CMAKE_SOURCE_DIR}/friend/shell/friendhelp.cpp ${CMAKE_SOURCE_DIR}/friend/shell/friendhelp.h
    ${CMAKE_SOURCE_DIR}/friend/threepictures.cpp ${CMAKE_SOURCE_DIR}/friend/picturenames.cpp ${CMAKE_SOURCE_DIR}/friend/pictures.h
)
set(ZIRAH_FRIEND_SHELL_QML)
foreach(qml shell/FriendHost shell/FriendEdge shell/FriendMarks shell/FriendBar shell/FriendAsk shell/FriendFace shell/FriendShadow window/FriendLook window/NoteBubble window/ArtBox window/ArtPath)
    get_filename_component(name ${qml} NAME)
    set_source_files_properties(${CMAKE_SOURCE_DIR}/friend/${qml}.qml PROPERTIES QT_RESOURCE_ALIAS ${name}.qml)
    list(APPEND ZIRAH_FRIEND_SHELL_QML ${CMAKE_SOURCE_DIR}/friend/${qml}.qml)
endforeach()
set_source_files_properties(${CMAKE_SOURCE_DIR}/friend/window/FriendLook.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# Control Panel's: the card under Sharing and the visits in Security Center
# (panel/friendvisits.h: the FriendVisits singleton)
set(ZIRAH_FRIEND_PANEL ${CMAKE_SOURCE_DIR}/friend/panel/friendvisits.cpp ${CMAKE_SOURCE_DIR}/friend/panel/friendvisits.h)
set(ZIRAH_FRIEND_PANEL_QML)
foreach(qml panel/FriendSharing panel/FriendVisitsPage panel/FriendVisitsSummary window/FriendLook window/ArtBox window/ArtPath window/PeopleArt window/VisitBar)
    get_filename_component(name ${qml} NAME)
    set_source_files_properties(${CMAKE_SOURCE_DIR}/friend/${qml}.qml PROPERTIES QT_RESOURCE_ALIAS ${name}.qml)
    list(APPEND ZIRAH_FRIEND_PANEL_QML ${CMAKE_SOURCE_DIR}/friend/${qml}.qml)
endforeach()
