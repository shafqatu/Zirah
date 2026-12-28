// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-doctor-tests: the reading and deciding in core/ (make tests APP=doctor).
#include <QCoreApplication>

int run_log(int argc, char **argv);      // tst_log.cpp: the Doctor's log, the check-ups kept, the monthly plan
int run_space(int argc, char **argv);    // tst_space.cpp: space, exact copies, temporary files
int run_speed(int argc, char **argv);    // tst_speed.cpp: speed and start-up
int run_around(int argc, char **argv);   // tst_around.cpp: safety, repair, disk & battery, internet
int run_pc(int argc, char **argv);       // tst_pc.cpp: "Will Zirah work on this computer?"

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    int failed = 0;
    failed += run_log(argc, argv) != 0;
    failed += run_space(argc, argv) != 0;
    failed += run_speed(argc, argv) != 0;
    failed += run_around(argc, argv) != 0;
    failed += run_pc(argc, argv) != 0;
    return failed;
}
