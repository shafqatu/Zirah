# The Calculator's Programs (Program tab, zirah-calculator --mcp): a small
# language for numbers, lists and tables of numbers, with if/for/while,
# functions and plots. Plain C++ on QtCore, no libqalculate.
add_library(zirah-calc-lang STATIC
    lang.cpp lang.h
    internal.h
    value.cpp
    parse.cpp
    eval.cpp
    ops.cpp
    builtins.cpp
    figures.cpp
    format.cpp
    examples.cpp
)
target_include_directories(zirah-calc-lang PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zirah-calc-lang PUBLIC Qt6::Core)
set_target_properties(zirah-calc-lang PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(zirah-calc-lang PRIVATE -Wall -Wextra)
