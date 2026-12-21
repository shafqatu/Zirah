# zirah-reader-book: Zirah Reader's safe book reader (main.cpp says what it
# is and how it seals itself). MuPDF lays out and draws EPUB books here and
# nowhere else: zirah-reader and zirah-files parse no book themselves. It
# speaks the PDF reader's wire (src/common/pdfrender), so the app talks to it
# with the same client (zirahpdfrender, pointed at this program).
#
#   /usr/libexec/zirah-reader-book   started by Zirah Reader (one per open book,
#                                     one per library scan); AppArmor: zirah.reader-book
#
#   zirah-reader-book --check-sandbox   what a taken-over reader would try, refused
#
# MuPDF is AGPL-3.0: linked into this helper only. In images it is Zirah's
# lean build of Debian's libmupdf25.1 (scripts/build-mupdf.sh: no fonts for
# other scripts; bookdoc.cpp takes those from the system) or Debian's own.
# Found by hand: Debian's mupdf.pc (1.25.1+ds1-6) begins "refix=/usr", so
# pkg-config gives "/include" and CMake refuses it
find_path(BOOK_MUPDF_INCLUDE mupdf/fitz.h REQUIRED)
find_library(BOOK_MUPDF_LIBRARY mupdf REQUIRED)
set(pdfrender_dir ${CMAKE_SOURCE_DIR}/common/pdfrender)

add_executable(zirah-reader-book
    main.cpp
    bookdoc.cpp bookdoc.h
    server.cpp server.h
    sandbox.cpp sandbox.h
    ${pdfrender_dir}/wire.h)
target_include_directories(zirah-reader-book PRIVATE ${pdfrender_dir} ${BOOK_MUPDF_INCLUDE})
# QtCore only (CBOR, files): no Qt Gui, Quick, network or D-Bus
target_link_libraries(zirah-reader-book PRIVATE Qt6::Core ${BOOK_MUPDF_LIBRARY})
# -Wno-clobbered: MuPDF reports errors with setjmp/longjmp (fz_try). Every
# value read after a fz_catch is set again inside it or not changed inside
# the fz_try, which GCC can't see.
target_compile_options(zirah-reader-book PRIVATE -Wall -Wextra -Wno-clobbered)
install(TARGETS zirah-reader-book RUNTIME DESTINATION libexec)

# zirah-reader-book-probe BOOK.epub [DIR]: the reader tried from outside, as the
# app uses it (open, layout, a place kept across layouts, pages, search). Not installed.
option(ZIRAH_READER_BOOK_TESTS "Build zirah-reader-book-probe (not installed)" OFF)
if(ZIRAH_READER_BOOK_TESTS)
    if(NOT TARGET zirahpdfrender)
        add_subdirectory(${CMAKE_SOURCE_DIR}/reader/render ${CMAKE_BINARY_DIR}/reader/render)
    endif()
    find_package(Qt6 6.8 REQUIRED COMPONENTS Gui)
    add_executable(zirah-reader-book-probe tests/probe.cpp)
    target_link_libraries(zirah-reader-book-probe PRIVATE Qt6::Core Qt6::Gui zirahpdfrender)
    add_dependencies(zirah-reader-book-probe zirah-reader-book)
endif()
