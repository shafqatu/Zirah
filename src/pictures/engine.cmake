# Zirah Pictures' editing engine (editengine, imagesave) with the details code
# (meta.cpp, Exiv2) and Paint's pixel helpers, as a static library the app and
# its self-test link. Included from src/pictures/CMakeLists.txt.
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Concurrent)
find_package(PkgConfig REQUIRED)
pkg_check_modules(EXIV2 REQUIRED IMPORTED_TARGET exiv2)

set(PICTURES_ENGINE_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(PICTURES_PAINT_DIR "${CMAKE_CURRENT_LIST_DIR}/../paint")
add_library(picturesengine STATIC
    ${PICTURES_ENGINE_DIR}/editengine.cpp ${PICTURES_ENGINE_DIR}/editengine.h
    ${PICTURES_ENGINE_DIR}/imagesave.cpp ${PICTURES_ENGINE_DIR}/imagesave.h
    ${PICTURES_ENGINE_DIR}/enginetest.cpp ${PICTURES_ENGINE_DIR}/enginetest.h
    ${PICTURES_ENGINE_DIR}/meta.cpp ${PICTURES_ENGINE_DIR}/meta.h
    ${PICTURES_PAINT_DIR}/pixels.cpp ${PICTURES_PAINT_DIR}/pixels.h
)
target_include_directories(picturesengine PUBLIC ${PICTURES_ENGINE_DIR} ${PICTURES_PAINT_DIR})
target_link_libraries(picturesengine PUBLIC Qt6::Core Qt6::Gui Qt6::Concurrent PkgConfig::EXIV2)
target_compile_options(picturesengine PRIVATE -Wall -Wextra)
# The pixel loops are what editing waits on: optimised even in a debug build
set_source_files_properties(${PICTURES_ENGINE_DIR}/editengine.cpp ${PICTURES_ENGINE_DIR}/imagesave.cpp ${PICTURES_PAINT_DIR}/pixels.cpp
    TARGET_DIRECTORY picturesengine PROPERTIES COMPILE_OPTIONS "-O2")
