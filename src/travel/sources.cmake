# Travel mode's parts that go into other programs (Control Panel, the shell):
# what's away and the stricter locks (client/travelinfo.h: the Travel
# singleton), the colours and pictures, and Control Panel's page. The cards
# are the ones "Check for viruses" lends (src/viruscheck/window).
set(ZIRAH_TRAVEL_CLIENT
    ${CMAKE_SOURCE_DIR}/travel/client/travelinfo.cpp ${CMAKE_SOURCE_DIR}/travel/client/travelinfo.h
    ${CMAKE_SOURCE_DIR}/travel/client/tripwords.h ${CMAKE_SOURCE_DIR}/common/travelstate.h
)
# (src/common too, which each of them has already: named here it would come before their own
# folder, and src/common/once.h would hide the shell's once.h)
set(ZIRAH_TRAVEL_INCLUDES ${CMAKE_SOURCE_DIR}/travel/client)
set(ZIRAH_TRAVEL_PANEL_QML)
foreach(qml window/TravelLook window/Line window/Door window/HomeArt window/TopRound panel/TravelPage panel/TravelTrip panel/TravelLocks panel/TravelWrong)
    get_filename_component(name ${qml} NAME)
    set_source_files_properties(${CMAKE_SOURCE_DIR}/travel/${qml}.qml PROPERTIES QT_RESOURCE_ALIAS ${name}.qml)
    list(APPEND ZIRAH_TRAVEL_PANEL_QML ${CMAKE_SOURCE_DIR}/travel/${qml}.qml)
endforeach()
set_source_files_properties(${CMAKE_SOURCE_DIR}/travel/window/TravelLook.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# The shell's: the suitcase, its card, and the locks the desktop holds
set(ZIRAH_TRAVEL_SHELL ${CMAKE_SOURCE_DIR}/travel/shell/travelguard.cpp ${CMAKE_SOURCE_DIR}/travel/shell/travelguard.h)
set(ZIRAH_TRAVEL_SHELL_QML)
foreach(qml travel/window/TravelLook travel/window/Line travel/shell/TravelLight travel/shell/TravelPanel viruscheck/window/VirusLook viruscheck/window/IconBox)
    get_filename_component(name ${qml} NAME)
    set_source_files_properties(${CMAKE_SOURCE_DIR}/${qml}.qml PROPERTIES QT_RESOURCE_ALIAS ${name}.qml)
    list(APPEND ZIRAH_TRAVEL_SHELL_QML ${CMAKE_SOURCE_DIR}/${qml}.qml)
endforeach()
set_source_files_properties(${CMAKE_SOURCE_DIR}/viruscheck/window/VirusLook.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
