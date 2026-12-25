# The AI service's (zirah-aid, root) readers of what comes from outside:
#   ai-gguf    a .gguf model file's header (src/ai/aid/gguf.h): the person's
#              own file (AddFile) or one downloaded from Hugging Face
#   ai-hfpage  Hugging Face's answers about a model page and its copies
#              (src/ai/aid/hfpage.h, from lookUp() and copiesOf())
# Both header-only: the service's own code, without its D-Bus and network.
# (A number too big for the whole number it becomes is UB that gcc's
# -fsanitize=undefined leaves out; clang's has it.)
set(_ai_strict -fsanitize=float-cast-overflow -fno-sanitize-recover=float-cast-overflow)
zirah_fuzz(ai-gguf SOURCES gguf.cpp LIBS Qt6::Core INCLUDES ${CMAKE_SOURCE_DIR}/ai/aid)
target_compile_options(fuzz-ai-gguf PRIVATE ${_ai_strict})
zirah_fuzz(ai-hfpage SOURCES hfpage.cpp LIBS Qt6::Core INCLUDES ${CMAKE_SOURCE_DIR}/ai/aid)
target_compile_options(fuzz-ai-hfpage PRIVATE ${_ai_strict})
