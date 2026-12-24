#include "programrun.h"

ProgramRunner::ProgramRunner(const std::atomic<bool> *stop, QObject *parent) : QObject(parent), m_stop(stop) {}

void ProgramRunner::run(int id, const QString &program)
{
    // (no time limit in the window: Stop and Esc are there for a program that goes on and on)
    emit done(id, true, m_interpreter.run(program, m_stop, 0));
}

void ProgramRunner::command(int id, const QString &line)
{
    emit done(id, false, m_interpreter.command(line, m_stop, 0));
}
