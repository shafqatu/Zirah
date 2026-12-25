# Fuzz tests (0.9.8): each folder here holds one or more fuzz-<name> programs
# that feed changed inputs to one of Zirah's parsers of outside input (the
# network, other apps, downloaded files). Built only with ZIRAH_FUZZ=ON, by
# scripts/fuzz.sh with ASan + UBSan; never in an image.
#   ZIRAH_FUZZ_ENGINE=driver (gcc, driver.cpp) or libfuzzer (clang's -fsanitize=fuzzer)
set(ZIRAH_FUZZ_ENGINE "driver" CACHE STRING "driver (gcc) or libfuzzer (clang)")
add_custom_target(fuzz-all)

# zirah_fuzz(NAME SOURCES a.cpp b.cpp… [LIBS Qt6::Core…] [INCLUDES dir…] [CORPUS dir])
function(zirah_fuzz name)
    cmake_parse_arguments(F "" "CORPUS" "SOURCES;LIBS;INCLUDES" ${ARGN})
    add_executable(fuzz-${name} ${F_SOURCES})
    set_target_properties(fuzz-${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/fuzz")
    if(ZIRAH_FUZZ_ENGINE STREQUAL "libfuzzer")
        target_compile_options(fuzz-${name} PRIVATE -fsanitize=fuzzer)
        target_link_options(fuzz-${name} PRIVATE -fsanitize=fuzzer)
    else()
        target_sources(fuzz-${name} PRIVATE "${CMAKE_SOURCE_DIR}/fuzz/driver.cpp")
    endif()
    target_include_directories(fuzz-${name} PRIVATE ${F_INCLUDES} "${CMAKE_SOURCE_DIR}")
    target_link_libraries(fuzz-${name} PRIVATE ${F_LIBS})
    add_dependencies(fuzz-all fuzz-${name})
    if(NOT F_CORPUS)
        set(F_CORPUS "${CMAKE_CURRENT_SOURCE_DIR}/corpus-${name}")
    endif()
    # scripts/fuzz.sh reads this list: name, then its seed folder
    set_property(GLOBAL APPEND PROPERTY ZIRAH_FUZZ_LIST "${name}=${F_CORPUS}")
endfunction()

file(GLOB _fuzz_dirs LIST_DIRECTORIES true RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/*")
foreach(_d ${_fuzz_dirs})
    if(IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/${_d}" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_d}/CMakeLists.txt")
        add_subdirectory(${_d})
    endif()
endforeach()
get_property(_list GLOBAL PROPERTY ZIRAH_FUZZ_LIST)
string(REPLACE ";" "\n" _list "${_list}")
file(WRITE "${CMAKE_BINARY_DIR}/fuzz/targets.txt" "${_list}\n")
