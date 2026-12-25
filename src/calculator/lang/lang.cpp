// Interpreter: a run in a fresh workspace, one >> line in the kept one, and
// what each gives back (output, variables, figures, a mistake and its line).
#include "internal.h"

#include <algorithm>

#include <pthread.h>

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

// The lowest a run's stack may go (Eval::checkStack): kStackMargin short of the
// end of this thread's stack (the Program tab's thread, --mcp's, a test's), or
// kMaxStack below here when the thread can't say where that is (25 Dec 2026)
static quintptr stackFloor()
{
    const quintptr here = quintptr(__builtin_frame_address(0));
    pthread_attr_t attr;
    if (pthread_getattr_np(pthread_self(), &attr) == 0) {
        void *low = nullptr;
        size_t size = 0;
        const bool known = pthread_attr_getstack(&attr, &low, &size) == 0;
        pthread_attr_destroy(&attr);
        const quintptr bottom = quintptr(low), margin = std::min<quintptr>(kStackMargin, size / 4);
        if (known && here > bottom + margin && here - bottom <= size)
            return bottom + margin;
    }
    return here > quintptr(kMaxStack) ? here - quintptr(kMaxStack) : 0;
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
    m.stackFloor = stackFloor();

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
