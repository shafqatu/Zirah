# Live captions (docs/design.md, "Live captions"): whisper.cpp, built here
# from Debian's source package (whisper.cpp/) against Debian's ggml, the
# library the AI engine runs on; the walled engine (one per listener), the
# model download, and the listener the shell runs while captions are on.
include(ExternalProject)
include(GNUInstallDirs)
find_package(Qt6 REQUIRED COMPONENTS Core Network)
find_package(PkgConfig REQUIRED)
pkg_check_modules(CAPTIONS_PW REQUIRED IMPORTED_TARGET libpipewire-0.3)
find_package(Threads REQUIRED)
find_program(PATCH_EXE patch REQUIRED)   # used by whisper.cpp/apply-debian.sh

# ---- whisper.cpp 1.9.6 (Debian forky), against Debian's ggml 1.1.1 (trixie-backports)
set(WHISPER_VERSION 1.9.6)
set(WHISPER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/whisper.cpp)
set(WHISPER_LIBDIR ${CMAKE_INSTALL_FULL_LIBDIR}/whisper)
# One job per 2 GB of free memory, as the AI's llama.cpp
cmake_host_system_information(RESULT _mem QUERY AVAILABLE_PHYSICAL_MEMORY)
math(EXPR WHISPER_JOBS "${_mem} / 2000")
if(WHISPER_JOBS LESS 1)
    set(WHISPER_JOBS 1)
elseif(WHISPER_JOBS GREATER 2)
    set(WHISPER_JOBS 2)
endif()
ExternalProject_Add(whisper-cpp
    URL ${WHISPER_DIR}/whisper.cpp_${WHISPER_VERSION}+dfsg.orig.tar.xz
    URL_HASH SHA256=ac1da4664676a9c600f25bd3b329dec2cfb621c949326509d761f808ead4250f
    DOWNLOAD_EXTRACT_TIMESTAMP OFF
    # Debian's packaging and its patches, in its order
    PATCH_COMMAND ${CMAKE_COMMAND} -E env CMAKE=${CMAKE_COMMAND} sh ${WHISPER_DIR}/apply-debian.sh ${WHISPER_DIR}/whisper.cpp_${WHISPER_VERSION}+dfsg-2.debian.tar.xz
    CMAKE_ARGS
        -DCMAKE_BUILD_TYPE=Release
        -DCMAKE_INSTALL_PREFIX=/usr
        -DBUILD_SHARED_LIBS=ON
        # hardened as Zirah's own programs (src/CMakeLists.txt, ZIRAH_HARDEN)
        "-DCMAKE_C_FLAGS=${ZIRAH_HARDEN_C_FLAGS}"
        "-DCMAKE_CXX_FLAGS=${ZIRAH_HARDEN_C_FLAGS}"
        "-DCMAKE_EXE_LINKER_FLAGS=${ZIRAH_HARDEN_LINK_FLAGS}"
        "-DCMAKE_SHARED_LINKER_FLAGS=${ZIRAH_HARDEN_LINK_FLAGS}"
        "-DCMAKE_MODULE_LINKER_FLAGS=${ZIRAH_HARDEN_LINK_FLAGS}"
        -DWHISPER_USE_SYSTEM_GGML=ON
        -DWHISPER_BUILD_TESTS=OFF
        -DWHISPER_BUILD_EXAMPLES=OFF
        -DWHISPER_BUILD_SERVER=OFF
        -DWHISPER_SDL2=OFF
        -DWHISPER_CURL=OFF
        -DWHISPER_ALL_WARNINGS=OFF
        -DWHISPER_BUILD_NUMBER=0
        -DWHISPER_BUILD_COMMIT=Debian
        -G Ninja
    BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --target whisper --parallel ${WHISPER_JOBS}
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS <BINARY_DIR>/bin/libwhisper.so)
ExternalProject_Get_Property(whisper-cpp SOURCE_DIR BINARY_DIR)
# This version's library and its SONAME link, by name: the build folder is
# kept from one image build to the next (mkosi.builddir), so after a version
# move the older version's library still lies in bin/, and a "libwhisper.so*"
# pattern shipped it too (libwhisper.so.1.9.5 beside 1.9.6 in 0.9.10)
string(REGEX MATCH "^[0-9]+" WHISPER_SOVERSION ${WHISPER_VERSION})
install(DIRECTORY ${BINARY_DIR}/bin/ DESTINATION ${CMAKE_INSTALL_LIBDIR}/whisper USE_SOURCE_PERMISSIONS
        FILES_MATCHING PATTERN "libwhisper.so.${WHISPER_SOVERSION}" PATTERN "libwhisper.so.${WHISPER_VERSION}")

# ---- the engine (inside the walls; no Qt)
add_executable(zirah-captions-engine engine.cpp dictate.cpp)
set_target_properties(zirah-captions-engine PROPERTIES AUTOMOC OFF
    BUILD_RPATH ${BINARY_DIR}/bin INSTALL_RPATH ${WHISPER_LIBDIR})
add_dependencies(zirah-captions-engine whisper-cpp)
target_include_directories(zirah-captions-engine PRIVATE ${SOURCE_DIR}/include)
target_link_libraries(zirah-captions-engine PRIVATE ${BINARY_DIR}/bin/libwhisper.so ggml ggml-base Threads::Threads)
# Without their debugging information
install(CODE "
    file(GLOB _whisper \"\$ENV{DESTDIR}${WHISPER_LIBDIR}/lib*.so*\")
    foreach(_f \${_whisper})
        if(NOT IS_SYMLINK \"\${_f}\")
            execute_process(COMMAND ${CMAKE_STRIP} --strip-unneeded \"\${_f}\")
        endif()
    endforeach()")

# ---- the model download (as the system user zirah-captions) and the listener (the shell's)
add_executable(zirah-captions-fetch fetch.cpp)
target_link_libraries(zirah-captions-fetch PRIVATE Qt6::Core Qt6::Network)
add_executable(zirah-captions-listen listen.cpp)
target_link_libraries(zirah-captions-listen PRIVATE Qt6::Core Qt6::Network PkgConfig::CAPTIONS_PW)
set_target_properties(zirah-captions-fetch zirah-captions-listen PROPERTIES AUTOMOC OFF)

install(TARGETS zirah-captions-engine zirah-captions-fetch zirah-captions-listen RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/zirah)
install(FILES zirah-captions-engine.socket zirah-captions-engine@.service zirah-captions-fetch@.service zirah-captions-remove@.service
              zirah-voice-engine.socket zirah-voice-engine@.service
        DESTINATION lib/systemd/system)
install(FILES 71-zirah-captions.preset DESTINATION lib/systemd/system-preset)
install(FILES zirah-captions.sysusers DESTINATION lib/sysusers.d RENAME zirah-captions.conf)
install(FILES 60-zirah-captions.rules DESTINATION share/polkit-1/rules.d)
install(FILES models.json DESTINATION share/zirah/captions)
