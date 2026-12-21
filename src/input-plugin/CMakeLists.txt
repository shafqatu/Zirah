# Zirah's input plugin for Wayfire: Mac keyboards and touchpad gestures
# (input.cpp says how each works). C++, no Qt.
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYFIRE REQUIRED IMPORTED_TARGET wayfire)
pkg_check_modules(FXINPUT_DEPS REQUIRED IMPORTED_TARGET xkbcommon libinput)
pkg_get_variable(WAYFIRE_PLUGIN_DIR wayfire plugindir)
pkg_get_variable(WAYFIRE_METADATA_DIR wayfire metadatadir)

add_library(zirah-input MODULE input.cpp)
set_target_properties(zirah-input PROPERTIES AUTOMOC OFF PREFIX "lib")
target_compile_definitions(zirah-input PRIVATE WLR_USE_UNSTABLE WAYFIRE_PLUGIN)
target_link_libraries(zirah-input PRIVATE PkgConfig::WAYFIRE PkgConfig::FXINPUT_DEPS)

install(TARGETS zirah-input LIBRARY DESTINATION ${WAYFIRE_PLUGIN_DIR})
install(FILES zirah-input.xml DESTINATION ${WAYFIRE_METADATA_DIR})
