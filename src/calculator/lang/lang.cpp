// Interpreter: a run in a fresh workspace, one >> line in the kept one, and
// what each gives back (output, variables, figures, a mistake and its line).
#include "internal.h"

#include <algorithm>

namespace calclang {

struct Interpreter::State {
    Machine m;
};

Interpreter::Interpreter() : d(new State) {}

Interpreter::~Interpreter() = default;

static QVector<Variable> variables(const Machine &m)
{
    QVector<Variable> out;
    out.reserve(m.workspace.vars.size());
    for (auto it = m.workspace.vars.cbegin(); it != m.workspace.vars.cend(); ++it) {
        const Value &v = *it;
        Variable var;
        var.name = m.names.list.at(it.key());
        var.rows = v.r;
        var.cols = v.c;
        var.kind = v.isText() ? QStringLiteral("text") : v.scalar() ? QStringLiteral("number") : QStringLiteral("matrix");
        var.preview = preview(v);
        out << var;
    }
    std::sort(out.begin(), out.end(), [](const Variable &a, const Variable &b) {
        const int c = a.name.compare(b.name, Qt::CaseInsensitive);
        return c != 0 ? c < 0 : a.name < b.name;
    });
    return out;
}

static QString seconds(int ms)
{
    return plainNumber(std::round(ms / 100.0) / 10.0);
}

static Result execute(Machine &m, const QString &text, bool isCommand, const std::atomic<bool> *stop, int timeLimitMs)
{
    Budget *const savedBudget = tBudget;
    tBudget = &m.budget;
    m.out.clear();
    m.partial.clear();
    m.outFull = false;
    m.stop = stop;
    m.limitMs = std::max(timeLimitMs, 0);
    m.ticks = 0;
    m.timer.start();

    Result r;
    Eval ev(m);
    try {
        Program prog = parse(text, m.names);
        for (const auto &f : prog.functions)
            m.functions.insert(f->id, f);
        ev.exec(prog.stmts);   // a return up here just ends the program
    } catch (Error &e) {
        r.ok = false;
        r.errorLine = e.line;
        r.errorColumn = e.column;
        r.error = e.message;
        if (!e.inFunction.isEmpty()) {
            if (isCommand)
                r.error = QCoreApplication::translate("Program", "%1 (In %2.)").arg(e.message, e.inFunction);
            else
                r.error = QCoreApplication::translate("Program", "%1 (In %2, called on line %3.)")
                              .arg(e.message, e.inFunction)
                              .arg(e.calledFrom);
        }
    } catch (Stop &s) {
        r.ok = false;
        r.stopped = true;
        r.errorLine = s.line;
        r.error = s.timedOut ? QCoreApplication::translate("Program", "Stopped: it ran longer than %1 seconds.").arg(seconds(timeLimitMs))
                             : QCoreApplication::translate("Program", "Stopped.");
    } catch (std::bad_alloc &) {
        r.ok = false;
        r.errorLine = ev.line;
        r.error = QCoreApplication::translate("Program", "There isn't enough memory for that.");
    }
    if (!m.partial.isEmpty())
        ev.write(QStringLiteral("\n"));
    r.output = m.out;
    r.variables = variables(m);
    r.figures = m.figures;
    m.out.clear();
    m.stop = nullptr;
    tBudget = savedBudget;
    return r;
}

Result Interpreter::run(const QString &program, const std::atomic<bool> *stop, int timeLimitMs)
{
    d->m.reset();
    return execute(d->m, program, false, stop, timeLimitMs);
}

Result Interpreter::command(const QString &line, const std::atomic<bool> *stop, int timeLimitMs)
{
    return execute(d->m, line, true, stop, timeLimitMs);
}

void Interpreter::clear()
{
    d->m.reset();
}

} // namespace calclang
