# zirah-pdf-render: Zirah's safe PDF reader (main.cpp says what it is and
# how it seals itself), and the client Zirah Reader and Files talk to it with
# (src/common/pdfrender, library zirahpdfrender). Poppler and qpdf are linked
# here and nowhere else: zirah-reader and zirah-files parse no PDF themselves.
#
#   /usr/libexec/zirah-pdf-render   started by Zirah Reader (one per document) and
#                                    Files (one for previews); AppArmor: zirah.pdf-render
#
#   zirah-pdf-render --check-sandbox      what a taken-over reader would try, refused
#   zirah-pdf-render-bench FILE [scale]   drawing pages in-process vs. through the
#                                          reader (-DZIRAH_PDF_RENDER_BENCH=ON; not installed)
#
# Built from src/reader, or from src/files when Zirah Reader isn't being built
# (ZIRAH_ONLY=files), into <build>/reader/render either way; a program running
# from that build tree uses the reader built next to it.
find_package(PkgConfig REQUIRED)
pkg_check_modules(RENDER_POPPLER REQUIRED IMPORTED_TARGET poppler-qt6)
pkg_check_modules(RENDER_QPDF REQUIRED IMPORTED_TARGET libqpdf)
set(pdfrender_dir ${CMAKE_SOURCE_DIR}/common/pdfrender)

add_executable(zirah-pdf-render
    main.cpp
    server.cpp server.h
    popplerdoc.cpp popplerdoc.h
    qpdfops.cpp qpdfops.h
    sandbox.cpp sandbox.h
    warmup.cpp warmup.h
    ${pdfrender_dir}/wire.h)
target_include_directories(zirah-pdf-render PRIVATE ${pdfrender_dir})
# QtCore and QtGui (pictures) only: no Qt Quick, network or D-Bus
target_link_libraries(zirah-pdf-render PRIVATE Qt6::Core Qt6::Gui PkgConfig::RENDER_POPPLER PkgConfig::RENDER_QPDF)
target_compile_options(zirah-pdf-render PRIVATE -Wall -Wextra)
install(TARGETS zirah-pdf-render RUNTIME DESTINATION libexec)

add_library(zirahpdfrender STATIC ${pdfrender_dir}/client.cpp ${pdfrender_dir}/client.h ${pdfrender_dir}/wire.h)
target_include_directories(zirahpdfrender PUBLIC ${pdfrender_dir})
target_link_libraries(zirahpdfrender PUBLIC Qt6::Core Qt6::Gui)
target_compile_definitions(zirahpdfrender PRIVATE
    ZIRAH_PDF_RENDER_DEV="$<TARGET_FILE:zirah-pdf-render>"
    ZIRAH_BUILD_DIR="${CMAKE_BINARY_DIR}")
target_compile_options(zirahpdfrender PRIVATE -Wall -Wextra)
# Building an app that uses the reader builds the reader
add_dependencies(zirahpdfrender zirah-pdf-render)

option(ZIRAH_PDF_RENDER_BENCH "Build zirah-pdf-render-bench (links Poppler; never installed)" OFF)
if(ZIRAH_PDF_RENDER_BENCH)
    add_executable(zirah-pdf-render-bench bench.cpp)
    target_link_libraries(zirah-pdf-render-bench PRIVATE zirahpdfrender PkgConfig::RENDER_POPPLER)
endif()
