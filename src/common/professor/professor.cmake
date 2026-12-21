# The professor's look-up (ProfessorFacts.js) for a QML module that also has
# Zirah Help's pages (help/pages.cmake): include() this after that one, list
# ${PROFESSOR_FACTS} under QML_FILES, and in QML: import "ProfessorFacts.js" as Facts
# His pictures (ProfessorPicture.js: the one place that says where they are,
# or that the stand-in shows): import "ProfessorPicture.js" as Picture
set_source_files_properties(${CMAKE_SOURCE_DIR}/common/professor/ProfessorFacts.js PROPERTIES QT_RESOURCE_ALIAS ProfessorFacts.js)
set_source_files_properties(${CMAKE_SOURCE_DIR}/common/professor/ProfessorPicture.js PROPERTIES QT_RESOURCE_ALIAS ProfessorPicture.js)
set(PROFESSOR_FACTS ${CMAKE_SOURCE_DIR}/common/professor/ProfessorFacts.js ${CMAKE_SOURCE_DIR}/common/professor/ProfessorPicture.js)
