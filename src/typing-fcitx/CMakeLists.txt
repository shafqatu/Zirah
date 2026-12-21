# Zirah's add-on inside Fcitx 5 (zirahtyping.cpp): the shell's private link
# to the typing service. No Qt. Installed beside Fcitx's own add-ons.
find_package(Fcitx5Core REQUIRED)
include(GNUInstallDirs)

add_library(zirah-typing-fcitx MODULE zirahtyping.cpp)
set_target_properties(zirah-typing-fcitx PROPERTIES AUTOMOC OFF PREFIX "" OUTPUT_NAME "libzirah")
target_link_libraries(zirah-typing-fcitx PRIVATE Fcitx5::Core)
target_compile_options(zirah-typing-fcitx PRIVATE -Wall -Wextra)

install(TARGETS zirah-typing-fcitx LIBRARY DESTINATION ${FCITX_INSTALL_ADDONDIR})
install(FILES zirah.conf DESTINATION ${FCITX_INSTALL_PKGDATADIR}/addon)
