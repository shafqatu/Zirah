# The report's own parts that go into other programs (the shell, Control Panel):
# the counting, the store and the words, and their QML side. The program also
# needs common/opener.cpp and netmonitor/data/services.json as a resource under
# /netmonitor, and these folders to include from.
set(ZIRAH_REPORT_CORE
    ${CMAKE_SOURCE_DIR}/report/core/weekly.cpp ${CMAKE_SOURCE_DIR}/report/core/weekly.h
    ${CMAKE_SOURCE_DIR}/report/core/store.cpp ${CMAKE_SOURCE_DIR}/report/core/store.h
    ${CMAKE_SOURCE_DIR}/report/core/places.cpp ${CMAKE_SOURCE_DIR}/report/core/places.h
    ${CMAKE_SOURCE_DIR}/report/core/words.cpp ${CMAKE_SOURCE_DIR}/report/core/words.h
    ${CMAKE_SOURCE_DIR}/netmonitor/lookup.cpp ${CMAKE_SOURCE_DIR}/netmonitor/lookup.h
)
set(ZIRAH_REPORT_CLIENT
    ${CMAKE_SOURCE_DIR}/report/client/weeklyclient.cpp ${CMAKE_SOURCE_DIR}/report/client/weeklyclient.h
)
set(ZIRAH_REPORT_INCLUDES ${CMAKE_SOURCE_DIR}/report/core ${CMAKE_SOURCE_DIR}/report/client ${CMAKE_SOURCE_DIR}/language)
# The shell's: Monday's card, when it comes, an app's seven days, and the colours
set(ZIRAH_REPORT_SHELL_QML)
foreach(qml window/WeekLook shell/WeeklyCard shell/WeeklyTurn shell/WeekDays)
    get_filename_component(name ${qml} NAME)
    set_source_files_properties(${CMAKE_SOURCE_DIR}/report/${qml}.qml PROPERTIES QT_RESOURCE_ALIAS ${name}.qml)
    list(APPEND ZIRAH_REPORT_SHELL_QML ${CMAKE_SOURCE_DIR}/report/${qml}.qml)
endforeach()
set_source_files_properties(${CMAKE_SOURCE_DIR}/report/window/WeekLook.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# Control Panel's: the page (its cards are the ones "Check for viruses" lends it)
set_source_files_properties(${CMAKE_SOURCE_DIR}/report/panel/WeeklyPage.qml PROPERTIES QT_RESOURCE_ALIAS WeeklyPage.qml)
set(ZIRAH_REPORT_PANEL_QML ${CMAKE_SOURCE_DIR}/report/window/WeekLook.qml ${CMAKE_SOURCE_DIR}/report/panel/WeeklyPage.qml)
