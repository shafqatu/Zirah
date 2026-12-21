# zirah-migrate: moves a person's settings to names an update changed, once,
# at log-in before the shell starts (wayfire.ini's autostart runs it). 0.21:
# Zirah PDF became Zirah Reader (main.cpp lists what moves). QtCore only.
add_executable(zirah-migrate main.cpp)
target_link_libraries(zirah-migrate PRIVATE Qt6::Core)
target_compile_options(zirah-migrate PRIVATE -Wall -Wextra)
install(TARGETS zirah-migrate RUNTIME DESTINATION libexec)
