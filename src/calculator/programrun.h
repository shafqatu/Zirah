#pragma once
// The Program tab's programs run here: one calclang::Interpreter (lang.h) on
// a thread of its own, never on libqalculate's. A run starts a fresh
// workspace; commands from the >> line run in the kept one. The engine
// (engine.h) sends the work and gets each Result back as a signal; its stop
// flag cuts a long program short.
#include "lang.h"

#include <QMetaType>
#include <QObject>
#include <atomic>

Q_DECLARE_METATYPE(calclang::Result)

class ProgramRunner : public QObject
{
    Q_OBJECT

  public:
    explicit ProgramRunner(const std::atomic<bool> *stop, QObject *parent = nullptr);

    void run(int id, const QString &program);
    void command(int id, const QString &line);

  signals:
    /** run: true for a whole program, false for one >> command */
    void done(int id, bool run, const calclang::Result &result);

  private:
    calclang::Interpreter m_interpreter;
    const std::atomic<bool> *m_stop;
};
