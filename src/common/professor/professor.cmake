# The professor's look-up (ProfessorFacts.js) for a QML module that also has
# Zirah Help's pages (help/pages.cmake): include() this after that one, list
# ${PROFESSOR_FACTS} under QML_FILES, and in QML: import "ProfessorFacts.js" as Facts
set_source_files_properties(${CMAKE_SOURCE_DIR}/common/professor/ProfessorFacts.js PROPERTIES QT_RESOURCE_ALIAS ProfessorFacts.js)
set(PROFESSOR_FACTS ${CMAKE_SOURCE_DIR}/common/professor/ProfessorFacts.js)
