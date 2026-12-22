# zirah-scan-helper: Zirah Scan's way to the network, under its own
# AppArmor profile (zirah.scan-helper): SANE's scanimage for scanners, the
# eSCL probe of USB scanners, and the door phones send pages through. Zirah
# Scan has no network at all and starts this as a child (README.md), or, sealed
# (src/seal), connects to zirah-scan-helper.socket and systemd --user starts it.
#
# Built from src/scan (add_subdirectory(helper)), or on its own with its
# tests: cmake -S src/scan/helper -B build -G Ninja && ninja -C build
cmake_minimum_required(VERSION 3.25)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(zirah-scan-helper LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_AUTOMOC ON)
    set(scanhelper_alone ON)
else()
    set(scanhelper_alone OFF)
endif()
option(ZIRAH_SCAN_HELPER_TESTS "Build the scan helper's tests" ${scanhelper_alone})

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Network DBus)

set(phone_dir ${CMAKE_CURRENT_SOURCE_DIR}/../phone)
add_library(zirah-scan-helper-core STATIC
    helper.cpp helper.h
    phonedoor.cpp phonedoor.h
    scanargs.cpp scanargs.h
    trustednet.cpp trustednet.h)
target_include_directories(zirah-scan-helper-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-scan-helper-core PUBLIC Qt6::Core Qt6::Network Qt6::DBus)
# The page the phone opens, served from inside the helper (nothing on disk to swap)
qt_add_resources(zirah-scan-helper-core phonepage
    PREFIX /phone
    BASE ${phone_dir}
    FILES ${phone_dir}/index.html ${phone_dir}/phone.css ${phone_dir}/phone.js ${phone_dir}/nacl-fast.min.js ${phone_dir}/mark.svg)

add_executable(zirah-scan-helper main.cpp)
target_link_libraries(zirah-scan-helper PRIVATE zirah-scan-helper-core)
if(NOT scanhelper_alone)
    # Next to zirah-scan in a build folder, where Zirah Scan looks first
    set_target_properties(zirah-scan-helper PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/..)
endif()
install(TARGETS zirah-scan-helper RUNTIME DESTINATION bin)
# Sealed Zirah Scan (src/seal) reaches it as a service of the session, one per
# connection on this socket (enabled for every account in mkosi.postinst.chroot)
install(FILES zirah-scan-helper.socket zirah-scan-helper@.service DESTINATION lib/systemd/user)

if(ZIRAH_SCAN_HELPER_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
