# Zirah Workflows (canvas boards "Workflows" and "WorkflowsDesktop", designed
# and decided 4 December 2026): workflows drawn as diagrams. Boxes are actions
# Zirah's own apps offer (Files, Zirah Pictures, Zirah Reader first), wires
# carry files between them, and starters run them: files dropped on its icon,
# right-click in Files, new files in a folder, a USB drive, set times (a job
# in Zirah Jobs, Zirah's only scheduler), logging in, a Wi-Fi network.
#
#   /usr/bin/zirah-workflows                 the app (org.zirah.Workflows);
#                                             `--run ID [FILE…]` hands over to the runner
#   /usr/libexec/zirah-workflow-run          runs (or tries) one workflow
#   /usr/libexec/zirah-workflow-web          sends to a web address the workflow was allowed
#   /usr/bin/zirah-workflow                  the command: list, run, try, show, runs, again
#   /usr/libexec/zirah-workflows-agent       in the session: folders, drives, Wi-Fi, logging in
#
# Tests: ninja zirah-workflows-tests && ./workflows/zirah-workflows-tests
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui DBus Qml Quick Concurrent)
find_package(PkgConfig REQUIRED)
pkg_check_modules(WF_ARCHIVE REQUIRED IMPORTED_TARGET libarchive)

# The apps' own engines: Zirah Pictures' (picturesengine) and Zirah Reader's safe reader
if(NOT TARGET picturesengine)
    include(${CMAKE_SOURCE_DIR}/pictures/engine.cmake)
endif()
if(NOT TARGET zirah-pdf-render)
    add_subdirectory(${CMAKE_SOURCE_DIR}/reader/render ${CMAKE_BINARY_DIR}/reader/render)
endif()

# Zirah Jobs' schedule and job code, for "At set times": Jobs' own library
# when Jobs is built alongside (it comes first), else a copy of it, so a
# Workflows-only dev build works too
if(TARGET zirah-jobs-core)
    set(WF_JOBS_CORE zirah-jobs-core)
else()
    add_library(wf-jobscore STATIC
        ${CMAKE_SOURCE_DIR}/jobs/core/schedule.cpp ${CMAKE_SOURCE_DIR}/jobs/core/schedule.h
        ${CMAKE_SOURCE_DIR}/jobs/core/job.cpp ${CMAKE_SOURCE_DIR}/jobs/core/job.h
        ${CMAKE_SOURCE_DIR}/jobs/core/control.cpp ${CMAKE_SOURCE_DIR}/jobs/core/control.h
    )
    target_include_directories(wf-jobscore PUBLIC ${CMAKE_SOURCE_DIR}/jobs/core)
    target_link_libraries(wf-jobscore PUBLIC Qt6::Core)
    set_target_properties(wf-jobscore PROPERTIES POSITION_INDEPENDENT_CODE ON AUTOMOC ON)
    set(WF_JOBS_CORE wf-jobscore)
endif()

# The workflow, its actions' list, trust, run records and starters: what the
# app, the runner, the agent and Files all read
add_library(zirah-workflows-core STATIC
    core/flow.cpp core/flow.h
    core/catalog.cpp core/catalog.h
    core/trust.cpp core/trust.h
    core/records.cpp core/run.h
    core/starters.cpp core/starters.h
    core/templates.cpp core/templates.h
)
target_include_directories(zirah-workflows-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_link_libraries(zirah-workflows-core PUBLIC Qt6::Core ${WF_JOBS_CORE})
set_target_properties(zirah-workflows-core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(zirah-workflows-core PRIVATE -Wall -Wextra)

# What the boxes do, and running them (the runner and the tests)
add_library(zirah-workflows-engine STATIC
    engine/run.cpp
    engine/actions.cpp engine/actions.h
    engine/actions_text.cpp
    engine/actions_more.cpp
    engine/session.cpp engine/session.h
)
target_include_directories(zirah-workflows-engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/engine ${CMAKE_SOURCE_DIR}/common/pdfrender ${CMAKE_SOURCE_DIR}/pictures)
target_link_libraries(zirah-workflows-engine PUBLIC zirah-workflows-core picturesengine zirahpdfrender PkgConfig::WF_ARCHIVE Qt6::Gui Qt6::DBus)
target_compile_options(zirah-workflows-engine PRIVATE -Wall -Wextra)

add_executable(zirah-workflow-run engine/main.cpp)
target_link_libraries(zirah-workflow-run PRIVATE zirah-workflows-engine)
target_compile_options(zirah-workflow-run PRIVATE -Wall -Wextra)
install(TARGETS zirah-workflow-run RUNTIME DESTINATION libexec)

# The only part that goes online: Send to a web address, to addresses the
# workflow was allowed (web/main.cpp; AppArmor zirah.workflow-web)
find_package(Qt6 6.8 REQUIRED COMPONENTS Network)
add_executable(zirah-workflow-web web/main.cpp)
target_link_libraries(zirah-workflow-web PRIVATE zirah-workflows-core Qt6::Network)
target_compile_options(zirah-workflow-web PRIVATE -Wall -Wextra)
install(TARGETS zirah-workflow-web RUNTIME DESTINATION libexec)

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/agent/agent.cpp)
    # (the trust helpers: Run and Stop know the kernel-protected shell, src/shell/workflowbridge.cpp)
    add_executable(zirah-workflows-agent agent/agent.cpp agent/folderwatch.cpp agent/folderwatch.h agent/phones.cpp agent/phones.h
                   agent/hooks.cpp agent/hooks.h
                   ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/capture/trust.hpp
                   ${CMAKE_SOURCE_DIR}/common/protectedcaller.cpp ${CMAKE_SOURCE_DIR}/common/protectedcaller.h
                   ${CMAKE_SOURCE_DIR}/common/buscaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.h)
    target_link_libraries(zirah-workflows-agent PRIVATE zirah-workflows-core Qt6::DBus Qt6::Network)
    target_include_directories(zirah-workflows-agent PRIVATE ${CMAKE_SOURCE_DIR}/common)   # mountwatch.h
    target_compile_options(zirah-workflows-agent PRIVATE -Wall -Wextra)
    install(TARGETS zirah-workflows-agent RUNTIME DESTINATION libexec)
endif()

# zirah-workflow: list, run, try and read workflows from a terminal (0.9.7);
# the runner does the work, so it runs only what's allowed
add_executable(zirah-workflow cli/main.cpp)
target_link_libraries(zirah-workflow PRIVATE zirah-workflows-core)
target_compile_options(zirah-workflow PRIVATE -Wall -Wextra)
install(TARGETS zirah-workflow RUNTIME DESTINATION bin)
install(FILES cli/_zirah-workflow DESTINATION share/zsh/vendor-completions)

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/app/CMakeLists.txt)
    add_subdirectory(app)
endif()

install(FILES data/zirah-workflows.xml DESTINATION share/mime/packages)

find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(zirah-workflows-tests EXCLUDE_FROM_ALL tests/tst_workflows.cpp agent/folderwatch.cpp agent/folderwatch.h agent/hooks.cpp agent/hooks.h agent/phones.cpp agent/phones.h)
target_include_directories(zirah-workflows-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/agent)
target_link_libraries(zirah-workflows-tests PRIVATE zirah-workflows-engine Qt6::Test Qt6::Network)

# Who asked, when the asker left the bus already (src/common/buscaller.h; scripts/dev.sh tests buscaller),
# and that nobody is never the kernel-protected shell (protectedcaller.h)
add_executable(zirah-buscaller-tests EXCLUDE_FROM_ALL tests/tst_buscaller.cpp
               ${CMAKE_SOURCE_DIR}/common/buscaller.cpp ${CMAKE_SOURCE_DIR}/common/buscaller.h
               ${CMAKE_SOURCE_DIR}/common/protectedcaller.cpp ${CMAKE_SOURCE_DIR}/common/protectedcaller.h
               ${CMAKE_SOURCE_DIR}/capture/trust.cpp ${CMAKE_SOURCE_DIR}/capture/trust.hpp)
target_link_libraries(zirah-buscaller-tests PRIVATE Qt6::Core Qt6::DBus Qt6::Test)
