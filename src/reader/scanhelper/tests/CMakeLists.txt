# The scan helper's tests, and Zirah Reader's side of it (helperlink, phonelink)
# against the real helper. Not installed.
find_package(Qt6 6.8 REQUIRED COMPONENTS Test Gui Qml Quick)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SODIUM REQUIRED IMPORTED_TARGET libsodium)
pkg_check_modules(QRENCODE REQUIRED IMPORTED_TARGET libqrencode)

add_executable(tst_scanhelper tst_scanhelper.cpp)
target_link_libraries(tst_scanhelper PRIVATE zirah-reader-scanhelper-core Qt6::Test PkgConfig::SODIUM)
target_compile_definitions(tst_scanhelper PRIVATE
    HELPER_PATH="$<TARGET_FILE:zirah-reader-scanhelper>" TESTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
add_dependencies(tst_scanhelper zirah-reader-scanhelper)
add_test(NAME scanhelper COMMAND tst_scanhelper)

set(pdf_dir ${CMAKE_CURRENT_SOURCE_DIR}/../..)
add_executable(tst_phonelink tst_phonelink.cpp
    ${pdf_dir}/helperlink.cpp ${pdf_dir}/helperlink.h ${pdf_dir}/phonelink.cpp ${pdf_dir}/phonelink.h)
target_include_directories(tst_phonelink PRIVATE ${pdf_dir})
target_link_libraries(tst_phonelink PRIVATE Qt6::Test Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Network PkgConfig::SODIUM PkgConfig::QRENCODE)
target_compile_definitions(tst_phonelink PRIVATE HELPER_PATH="$<TARGET_FILE:zirah-reader-scanhelper>")
add_dependencies(tst_phonelink zirah-reader-scanhelper)
add_test(NAME phonelink COMMAND tst_phonelink -platform offscreen)
