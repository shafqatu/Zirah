# zirah-widget-walled (src/widgets/CONTRACT.md): a person's widget, Control
# Panel's live pictures of one, or a bar script, each walled off (wall.h:
# Landlock, limits, seccomp; AppArmor zirah.widget-walled in
# mkosi/mkosi.extra/etc/apparmor.d). Started by the widget host
# (zirah-widgets) or Control Panel; never by a person.
#
#   zirah-widget-walled --check-wall     what each wall refuses, and that it still works
find_package(Qt6 REQUIRED COMPONENTS Core Gui Qml Quick Network)
qt_add_executable(zirah-widget-walled
    main.cpp
    wall.cpp wall.h
    runtime.cpp runtime.h
    # the rules for a request and the courier's frames (0.9.7)
    ../net/rules.cpp ../net/rules.h
    ../net/framelink.cpp ../net/framelink.h
)
target_include_directories(zirah-widget-walled PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../net)
target_link_libraries(zirah-widget-walled PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Network
    zirahwidgetkit zirahwidgetkitplugin zirahuiplugin LayerShellQt::Interface
)
target_compile_options(zirah-widget-walled PRIVATE -Wall -Wextra)
install(TARGETS zirah-widget-walled RUNTIME DESTINATION libexec/zirah)
