# Zirah's built-in AI (docs/design.md, "Built-in AI"): the service
# (zirah-aid), the engine's wall check, the engine itself (Debian's
# llama-server, built here from Debian's source package, llama.cpp/), its
# units, the list of models, the bus and polkit files.
include(ExternalProject)
include(GNUInstallDirs)
find_package(Qt6 REQUIRED COMPONENTS Network)
find_program(PATCH_EXE patch REQUIRED)   # used by llama.cpp/apply-debian.sh

# ---- the engine: Debian's llama.cpp 1.1.0, against Debian's ggml 1.1.1 (trixie-backports)
set(LLAMA_VERSION 1.1.0)
set(LLAMA_DIR ${CMAKE_CURRENT_SOURCE_DIR}/llama.cpp)
set(LLAMA_LIBDIR ${CMAKE_INSTALL_FULL_LIBDIR}/llama)
# Its own compile runs beside the rest: one job per 2 GB of free memory, as
# mkosi.build.chroot does (an emulated x86-64 build needs the room)
cmake_host_system_information(RESULT _mem QUERY AVAILABLE_PHYSICAL_MEMORY)
math(EXPR LLAMA_JOBS "${_mem} / 2000")
if(LLAMA_JOBS LESS 1)
    set(LLAMA_JOBS 1)
endif()
ExternalProject_Add(llama-cpp
    URL ${LLAMA_DIR}/llama.cpp_${LLAMA_VERSION}+dfsg.orig.tar.xz
    URL_HASH SHA256=87cb77fd756841d039532370ff466dba10261c6968fccc00f2a8f037ee42c90e
    DOWNLOAD_EXTRACT_TIMESTAMP OFF
    # Debian's packaging and its patches, in its order
    PATCH_COMMAND ${CMAKE_COMMAND} -E env CMAKE=${CMAKE_COMMAND} sh ${LLAMA_DIR}/apply-debian.sh ${LLAMA_DIR}/llama.cpp_${LLAMA_VERSION}+dfsg-2.debian.tar.xz
    CMAKE_ARGS
        -DCMAKE_BUILD_TYPE=Release
        -DCMAKE_INSTALL_PREFIX=/usr
        -DCMAKE_INSTALL_RPATH=${LLAMA_LIBDIR}
        # hardened as Zirah's own programs (src/CMakeLists.txt, ZIRAH_HARDEN)
        "-DCMAKE_C_FLAGS=${ZIRAH_HARDEN_C_FLAGS}"
        "-DCMAKE_CXX_FLAGS=${ZIRAH_HARDEN_C_FLAGS}"
        "-DCMAKE_EXE_LINKER_FLAGS=${ZIRAH_HARDEN_LINK_FLAGS}"
        "-DCMAKE_SHARED_LINKER_FLAGS=${ZIRAH_HARDEN_LINK_FLAGS}"
        "-DCMAKE_MODULE_LINKER_FLAGS=${ZIRAH_HARDEN_LINK_FLAGS}"
        -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON
        -DCMAKE_INSTALL_RPATH_USE_LINK_PATH=OFF
        -DLLAMA_USE_SYSTEM_GGML=ON
        -DLLAMA_BUILD_COMMIT=Debian
        -DLLAMA_BUILD_NUMBER=12774
        -DLLAMA_BUILD_IS_DEV=OFF
        -DLLAMA_BUILD_TESTS=OFF
        -DLLAMA_BUILD_EXAMPLES=OFF
        -DLLAMA_BUILD_TOOLS=ON
        -DLLAMA_BUILD_SERVER=ON
        -DLLAMA_BUILD_APP=OFF
        -DLLAMA_BUILD_UI=OFF
        -DLLAMA_USE_PREBUILT_UI=OFF
        -DLLAMA_OPENSSL=OFF
        -DLLAMA_SUBPROCESS=OFF
        -DLLAMA_CONNECT=OFF
        -G Ninja
    BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --target llama-server --parallel ${LLAMA_JOBS}
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS <BINARY_DIR>/bin/llama-server)
ExternalProject_Get_Property(llama-cpp BINARY_DIR)
install(PROGRAMS ${BINARY_DIR}/bin/llama-server DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/zirah)
# This version's libraries and their SONAME links, by name (as whisper.cpp's in
# src/captions: the kept build folder still holds an older version's after a
# version move, and "lib*.so*" shipped libllama.so.1.0.0 and the others beside
# 1.1.0); llama-server needs the server part, which has no version
string(REGEX MATCH "^[0-9]+" LLAMA_SOVERSION ${LLAMA_VERSION})
set(_llama_libs PATTERN "libllama-server-impl.so")
foreach(_lib llama llama-common mtmd)
    list(APPEND _llama_libs PATTERN "lib${_lib}.so.${LLAMA_SOVERSION}" PATTERN "lib${_lib}.so.${LLAMA_VERSION}")
endforeach()
install(DIRECTORY ${BINARY_DIR}/bin/ DESTINATION ${CMAKE_INSTALL_LIBDIR}/llama USE_SOURCE_PERMISSIONS
        FILES_MATCHING ${_llama_libs})
# Without their debugging information (the libraries are ~250 MB with it)
install(CODE "
    file(GLOB _llama \"\$ENV{DESTDIR}${LLAMA_LIBDIR}/lib*.so*\")
    foreach(_f \${_llama} \"\$ENV{DESTDIR}/usr/${CMAKE_INSTALL_LIBEXECDIR}/zirah/llama-server\")
        if(NOT IS_SYMLINK \"\${_f}\")
            execute_process(COMMAND ${CMAKE_STRIP} --strip-unneeded \"\${_f}\")
        endif()
    endforeach()")

# ---- the service and the wall check
add_executable(zirah-aid aid/main.cpp aid/aid.cpp aid/aid.h aid/engine.cpp aid/engine.h aid/pace.h aid/trouble.h aid/painter.cpp aid/painter.h
               aid/wishes.h aid/gguf.h aid/hfpage.h aid/memshare.h
               # Ask Professor's sums, worked out by the Calculator (zirah-ai-calculator@.service)
               aid/calculator.cpp aid/calculator.h
               # Search by meaning's model and engine (src/meaning)
               ../meaning/engine/meaningservice.cpp ../meaning/engine/meaningservice.h ../meaning/engine/fetcher.cpp ../meaning/engine/fetcher.h
               ../meaning/engine/embedclient.cpp ../meaning/engine/embedclient.h
               # who asked, in the bus's one answer
               ${CMAKE_SOURCE_DIR}/common/buscaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.h)
target_include_directories(zirah-aid PRIVATE ${CMAKE_SOURCE_DIR}/meaning/engine)
target_link_libraries(zirah-aid PRIVATE Qt6::Core Qt6::DBus Qt6::Network)
add_executable(zirah-ai-wallcheck wallcheck.cpp)
set_target_properties(zirah-ai-wallcheck PROPERTIES AUTOMOC OFF)
install(TARGETS zirah-aid zirah-ai-wallcheck RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/zirah)

# Tests for the pure parts (the person's wishes, own models' .gguf headers):
# scripts/dev.sh --in-vm tests ai
find_package(Qt6 6.8 QUIET COMPONENTS Test)
if(Qt6Test_FOUND)
    qt_add_executable(zirah-ai-tests aid/tests/tst_ai.cpp aid/wishes.h aid/gguf.h aid/hfpage.h aid/memshare.h aid/pace.h aid/trouble.h)
    set_target_properties(zirah-ai-tests PROPERTIES EXCLUDE_FROM_ALL TRUE)
    target_include_directories(zirah-ai-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/aid)
    target_link_libraries(zirah-ai-tests PRIVATE Qt6::Core Qt6::Test)
    # Ask Professor's Calculator: the sums read from tool calls, and a real
    # zirah-calculator --mcp behind a socket (ZIRAH_CALCULATOR=path; skipped without)
    qt_add_executable(zirah-ai-calc-tests aid/tests/tst_calc.cpp aid/calculator.cpp aid/calculator.h)
    set_target_properties(zirah-ai-calc-tests PROPERTIES EXCLUDE_FROM_ALL TRUE)
    target_include_directories(zirah-ai-calc-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/aid)
    target_link_libraries(zirah-ai-calc-tests PRIVATE Qt6::Core Qt6::Network Qt6::Test)
endif()
install(FILES zirah-aid.service zirah-aid-resume.service zirah-ai-engine.service zirah-ai-engine-gpu.service
              zirah-ai-paint.service zirah-ai-paint-gpu.service
              zirah-ai-calculator.socket zirah-ai-calculator@.service DESTINATION lib/systemd/system)
# Walled in (0.9.9, docs/design.md "Services walled in")
install(FILES zirah-aid-resume.service.d/50-zirah-hardening.conf DESTINATION lib/systemd/system/zirah-aid-resume.service.d)
install(FILES org.zirah.AI.conf DESTINATION share/dbus-1/system.d)
install(FILES org.zirah.AI.service DESTINATION share/dbus-1/system-services)
install(FILES org.zirah.ai.policy DESTINATION share/polkit-1/actions)
install(FILES ${CMAKE_SOURCE_DIR}/meaning/zirah-ai-meaning.service DESTINATION lib/systemd/system)
install(FILES models.json ${CMAKE_SOURCE_DIR}/meaning/meaning-model.json DESTINATION share/zirah/ai)
