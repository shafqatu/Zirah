# Problem reports' parts that go into other programs (CONTRACT.md):
#   the shell: the store (the choice, Zirah's own programs, a crash to report)
#   Control Panel and Welcome: the client and the shared pages
set(ZIRAH_PROBLEMS_STORE
    ${CMAKE_SOURCE_DIR}/problems/core/store.cpp ${CMAKE_SOURCE_DIR}/problems/core/store.h
)
set(ZIRAH_PROBLEMS_CLIENT
    ${ZIRAH_PROBLEMS_STORE}
    ${CMAKE_SOURCE_DIR}/problems/core/sender.cpp ${CMAKE_SOURCE_DIR}/problems/core/sender.h
    ${CMAKE_SOURCE_DIR}/problems/client/problemsclient.cpp ${CMAKE_SOURCE_DIR}/problems/client/problemsclient.h
)
set(ZIRAH_PROBLEMS_INCLUDES ${CMAKE_SOURCE_DIR}/problems/core ${CMAKE_SOURCE_DIR}/problems/client)
# What's sent by itself, and the fourteen answers of the privacy page
set(ZIRAH_PROBLEMS_SHARED_QML)
foreach(qml ReportsSent ReportsPrivacy)
    set_source_files_properties(${CMAKE_SOURCE_DIR}/problems/shared/${qml}.qml PROPERTIES QT_RESOURCE_ALIAS ${qml}.qml)
    list(APPEND ZIRAH_PROBLEMS_SHARED_QML ${CMAKE_SOURCE_DIR}/problems/shared/${qml}.qml)
endforeach()
