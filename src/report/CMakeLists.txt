# The professor's weekly report (CONTRACT.md): four lines on a Monday about last
# week on this computer, and the whole report for whoever wants it.
#
#   /usr/libexec/zirah/zirah-weekly   counts, as the person, a few times a day (zirah-weekly.timer)
#   /usr/bin/zirah-report              the report's windows
#
# The counting and the words (core/) and their QML side (client/) are in the
# shell (the Monday card, the professor) and Control Panel (his Mondays) too:
# the lists are ZIRAH_REPORT_CORE and ZIRAH_REPORT_CLIENT in sources.cmake.
find_package(Qt6 REQUIRED COMPONENTS DBus Test)
include(${CMAKE_CURRENT_SOURCE_DIR}/sources.cmake)

qt_add_executable(zirah-weekly
    counter/main.cpp
    core/count.cpp core/count.h core/gather.cpp core/gather.h core/weekly.cpp core/weekly.h core/store.cpp core/store.h core/places.cpp core/places.h
    ${CMAKE_SOURCE_DIR}/netmonitor/lookup.cpp ${CMAKE_SOURCE_DIR}/netmonitor/lookup.h
)
qt_add_resources(zirah-weekly "report_services" PREFIX "/netmonitor" BASE ${CMAKE_SOURCE_DIR}/netmonitor/data FILES ${CMAKE_SOURCE_DIR}/netmonitor/data/services.json)
target_include_directories(zirah-weekly PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_link_libraries(zirah-weekly PRIVATE Qt6::Core Qt6::DBus Qt6::Network)
target_compile_options(zirah-weekly PRIVATE -Wall -Wextra)
install(TARGETS zirah-weekly RUNTIME DESTINATION libexec/zirah)
install(FILES zirah-weekly.service zirah-weekly.timer DESTINATION lib/systemd/user)

qt_add_executable(zirah-report
    window/main.cpp
    ${ZIRAH_REPORT_CORE}
    ${CMAKE_SOURCE_DIR}/common/zirahapp.cpp ${CMAKE_SOURCE_DIR}/common/zirahapp.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/sysfacts.cpp ${CMAKE_SOURCE_DIR}/common/sysfacts.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
)
qt_add_resources(zirah-report "report_services" PREFIX "/netmonitor" BASE ${CMAKE_SOURCE_DIR}/netmonitor/data FILES ${CMAKE_SOURCE_DIR}/netmonitor/data/services.json)
set_source_files_properties(window/WeekLook.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set(ZIRAH_REPORT_QML Main WeekLook HeroCard PlainCard IconBox TwoLines LinkText AppPic PageBody HeadCard LookStrip Ribbons UsedCard FilesCard ComputerCard PlacesChart LentCard
                      ReportPage QuietPage LookPage WeeksPage HowPage)
foreach(qml IN LISTS ZIRAH_REPORT_QML)
    set_source_files_properties(window/${qml}.qml PROPERTIES QT_RESOURCE_ALIAS ${qml}.qml)
    list(APPEND ZIRAH_REPORT_QML_FILES window/${qml}.qml)
endforeach()
qt_add_qml_module(zirah-report
    URI Zirah.Report
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES ${ZIRAH_REPORT_QML_FILES}
    SOURCES window/reportapp.cpp window/reportapp.h ${ZIRAH_REPORT_CLIENT}
)
target_include_directories(zirah-report PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/window ${CMAKE_CURRENT_SOURCE_DIR}/core ${CMAKE_CURRENT_SOURCE_DIR}/client ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/language)
target_link_libraries(zirah-report PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Network
    zirahuiplugin
)
install(TARGETS zirah-report RUNTIME DESTINATION bin)
install(FILES org.zirah.WeeklyReport.desktop DESTINATION share/applications)

# Tests (not installed): make tests APP=report
qt_add_executable(zirah-report-tests EXCLUDE_FROM_ALL
    tests/tst_report.cpp
    core/count.cpp core/count.h core/gather.cpp core/gather.h
    ${ZIRAH_REPORT_CORE}
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/securityd/traffic.cpp ${CMAKE_SOURCE_DIR}/securityd/traffic.h
)
qt_add_resources(zirah-report-tests "report_services" PREFIX "/netmonitor" BASE ${CMAKE_SOURCE_DIR}/netmonitor/data FILES ${CMAKE_SOURCE_DIR}/netmonitor/data/services.json)
target_include_directories(zirah-report-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/securityd)
target_link_libraries(zirah-report-tests PRIVATE Qt6::Core Qt6::DBus Qt6::Network Qt6::Test zirahlanguagecore)
target_compile_options(zirah-report-tests PRIVATE -Wall -Wextra)
