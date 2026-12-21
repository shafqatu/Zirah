# Zirah's accessibility plugin for Wayfire: sticky, slow and bounce keys and
# the screen reader's key monitor (a11y.cpp says how each works). C++, no Qt.
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYFIRE REQUIRED IMPORTED_TARGET wayfire)
pkg_check_modules(A11Y_XKB REQUIRED IMPORTED_TARGET xkbcommon)
pkg_get_variable(WAYFIRE_PLUGIN_DIR wayfire plugindir)
pkg_get_variable(WAYFIRE_METADATA_DIR wayfire metadatadir)

add_library(zirah-a11y MODULE a11y.cpp)
set_target_properties(zirah-a11y PROPERTIES AUTOMOC OFF PREFIX "lib")
target_compile_definitions(zirah-a11y PRIVATE WLR_USE_UNSTABLE WAYFIRE_PLUGIN)
target_link_libraries(zirah-a11y PRIVATE PkgConfig::WAYFIRE PkgConfig::A11Y_XKB)

install(TARGETS zirah-a11y LIBRARY DESTINATION ${WAYFIRE_PLUGIN_DIR})
install(FILES zirah-a11y.xml DESTINATION ${WAYFIRE_METADATA_DIR})
