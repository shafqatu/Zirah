# Zirah Help's pages (src/help/pages) for a QML module: include() this, then
# list ${HELP_PAGES} under QML_FILES, and in QML: import "help/Pages.js" as Pages
set(HELP_PAGES)
foreach(_page Pages PagesStart PagesFiles PagesApps PagesNet PagesLook PagesMedia PagesSafe PagesFix)
    set_source_files_properties(${CMAKE_SOURCE_DIR}/help/pages/${_page}.js PROPERTIES QT_RESOURCE_ALIAS help/${_page}.js)
    list(APPEND HELP_PAGES ${CMAKE_SOURCE_DIR}/help/pages/${_page}.js)
endforeach()
