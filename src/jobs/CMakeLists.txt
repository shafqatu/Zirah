# Zirah Jobs: your scheduled jobs, in plain words (designed and built
# 4 December 2026). There is no cron on Zirah: every job is a systemd timer.
#
#   /usr/bin/zirah-jobs                 the app (org.zirah.Jobs)
#   /usr/bin/crontab                     Zirah's own crontab: your jobs as cron lines
#   /usr/libexec/zirah-job-run          runs one job for its service; keeps its history
#   /usr/libexec/zirah-jobs-agent       in the session: notifications, the dock's count, login jobs
#   /usr/libexec/zirah-jobs-helper      root helper for system jobs (pkexec, org.zirah.jobs.system)
#
# The schedule, job and control code is one small library (core/), shared by
# all five and the tests (with what the app makes of systemd's signals):
#   ninja zirah-jobs-tests && ./jobs/zirah-jobs-tests
find_package(Qt6 REQUIRED COMPONENTS Core DBus Concurrent)

add_library(zirah-jobs-core STATIC
    core/schedule.cpp core/schedule.h
    core/job.cpp core/job.h
    core/control.cpp core/control.h
    core/watch.cpp core/watch.h
)
target_include_directories(zirah-jobs-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_link_libraries(zirah-jobs-core PUBLIC Qt6::Core)
set_target_properties(zirah-jobs-core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(zirah-jobs-core PRIVATE -Wall -Wextra)

add_executable(zirah-job-run runner/run.cpp)
target_link_libraries(zirah-job-run PRIVATE zirah-jobs-core)

add_executable(zirah-jobs-helper helper/helper.cpp)
target_link_libraries(zirah-jobs-helper PRIVATE zirah-jobs-core)

add_executable(zirah-jobs-agent agent/agent.cpp)
target_link_libraries(zirah-jobs-agent PRIVATE zirah-jobs-core Qt6::DBus)

add_executable(zirah-crontab crontab/crontab.cpp)
set_target_properties(zirah-crontab PROPERTIES OUTPUT_NAME crontab)
target_link_libraries(zirah-crontab PRIVATE zirah-jobs-core)

foreach(tool zirah-job-run zirah-jobs-helper zirah-jobs-agent zirah-crontab)
    target_compile_options(${tool} PRIVATE -Wall -Wextra)
endforeach()
install(TARGETS zirah-job-run zirah-jobs-helper zirah-jobs-agent RUNTIME DESTINATION libexec)
install(TARGETS zirah-crontab RUNTIME DESTINATION bin)

# The app
add_subdirectory(app)

install(FILES data/org.zirah.jobs.policy DESTINATION share/polkit-1/actions)
install(FILES data/zirah-jobs.conf DESTINATION lib/tmpfiles.d)

find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(zirah-jobs-tests EXCLUDE_FROM_ALL tests/tst_schedule.cpp)
target_link_libraries(zirah-jobs-tests PRIVATE zirah-jobs-core Qt6::Test)
