# ScanImaging (the pictures of scanning in Zirah Reader) on its own, for tests:
# a project of its own so it builds apart from the app. Not installed.
#   cmake -G Ninja -S src/reader/tests -B <build dir> && cmake --build <build dir>
#   <build dir>/scanimaging-test <folder for the PNGs>
cmake_minimum_required(VERSION 3.25)
project(scanimaging-test LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Timings are part of what this reports: optimised unless asked otherwise.
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
find_package(Qt6 6.8 REQUIRED COMPONENTS Gui)
set(P ${CMAKE_CURRENT_SOURCE_DIR}/..)
add_executable(scanimaging-test
    scanimaging-test.cpp
    ${P}/scanimaging.cpp ${P}/scanimaging.h
)
target_include_directories(scanimaging-test PRIVATE ${P})
target_link_libraries(scanimaging-test PRIVATE Qt6::Gui)
target_compile_options(scanimaging-test PRIVATE -Wall -Wextra)
