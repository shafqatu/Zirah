# The Calculator's Programs (.calc files, the Program tab, --mcp): the
# language in src/calculator/lang, parsed and run with its time limit.
#   fuzz-calculator-program
find_package(Qt6 6.8 REQUIRED COMPONENTS Core)

set(_lang ${CMAKE_SOURCE_DIR}/calculator/lang)
zirah_fuzz(calculator-program
    SOURCES calculator_program.cpp
            ${_lang}/lang.cpp ${_lang}/value.cpp ${_lang}/parse.cpp ${_lang}/eval.cpp ${_lang}/ops.cpp
            ${_lang}/builtins.cpp ${_lang}/figures.cpp ${_lang}/format.cpp ${_lang}/examples.cpp
    LIBS Qt6::Core
    INCLUDES ${_lang})
