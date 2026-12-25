// Running a parsed program: statements, expressions, picking and storing
// numbers by place, calling functions, and what gets printed.
#include "internal.h"

#include <cstring>

namespace calclang {

// ---- picking by place ------------------------------------------------------

static bool fromOneUp(const Idx &ix)
{
    for (size_t k = 0; k < ix.v.size(); ++k)
        if (ix.v[k] != qint64(k))
            return false;
    return !ix.mask && ix.v.size() > 1;
}

static qint64 biggest(const Idx &ix)
{
    qint64 m = -1;
    for (qint64 x : ix.v)
        m = std::max(m, x);
    return m;
}

[[noreturn]] static void pastEnd(const Idx &ix, qint64 have, const Node *where, const QString &what)
{
    if (fromOneUp(ix))
        fail(QCoreApplication::translate("Program", "%1 asks for %2 numbers, but %3 has only %4.")
                 .arg(snippet(where))
                 .arg(ix.v.size())
                 .arg(what)
                 .arg(have));
    fail(QCoreApplication::translate("Program", "%1 asks for number %2, but %3 has only %4.")
             .arg(snippet(where))
             .arg(biggest(ix) + 1)
             .arg(what)
             .arg(have));
}

static std::vector<qint64> everything(qint64 n)
{
    std::vector<qint64> v(static_cast<size_t>(n));
    for (qint64 i = 0; i < n; ++i)
        v[size_t(i)] = i;
    return v;
}

Value indexGet(const Value &v, std::vector<Idx> &idx, const Node *where, const QString &what)
{
    if (idx.size() == 1) {
        const Idx &ix = idx[0];
        const qint64 n = v.n();
        if (ix.all) {
            Value out = v;
            out.reshape(int(n), 1);
            return out;
        }
        if (biggest(ix) >= n)
            pastEnd(ix, n, where, what);
        const qint64 k = qint64(ix.v.size());
        qint64 rows, cols;
        if (ix.mask) {
            const bool row = v.r == 1 && ix.r == 1;
            rows = row ? 1 : k;
            cols = row ? k : 1;
        } else if (v.vector() && !v.scalar() && (ix.r == 1 || ix.c == 1)) {
            rows = v.r == 1 ? 1 : k;
            cols = v.r == 1 ? k : 1;
        } else {
            rows = ix.r;
            cols = ix.c;
        }
        if (k == 1) {
            Value out = Value::num(v[ix.v[0]]);
            out.t = v.t;
            return out;
        }
        Value out = Value::make(rows, cols, v.t);
        double *o = out.w();
        const double *p = v.p();
        for (qint64 i = 0; i < k; ++i)
            o[i] = p[ix.v[size_t(i)]];
        return out;
    }
    Idx &R = idx[0], &C = idx[1];
    if (R.all)
        R.v = everything(v.r);
    if (C.all)
        C.v = everything(v.c);
    const qint64 mr = biggest(R), mc = biggest(C);
    if (mr >= v.r)
        fail(QCoreApplication::translate("Program", "%1 asks for row %2, but the rows of %3 stop at %4.")
                 .arg(snippet(where))
                 .arg(mr + 1)
                 .arg(what)
                 .arg(v.r));
    if (mc >= v.c)
        fail(QCoreApplication::translate("Program", "%1 asks for column %2, but the columns of %3 stop at %4.")
                 .arg(snippet(where))
                 .arg(mc + 1)
                 .arg(what)
                 .arg(v.c));
    const qint64 nr = qint64(R.v.size()), nc = qint64(C.v.size());
    if (nr == 1 && nc == 1) {
        Value out = Value::num(v.at(R.v[0], C.v[0]));
        out.t = v.t;
        return out;
    }
    Value out = Value::make(nr, nc, v.t);
    double *o = out.w();
    const double *p = v.p();
    for (qint64 j = 0; j < nc; ++j) {
        const qint64 cj = C.v[size_t(j)] * v.r;
        for (qint64 i = 0; i < nr; ++i)
            o[i + j * nr] = p[R.v[size_t(i)] + cj];
    }
    return out;
}

static Type storedType(const Value &dst, const Value &rhs, bool fresh)
{
    if (fresh || (dst.r == 0 && dst.c == 0))
        return rhs.t;
    if (dst.t == Type::Char)
        return Type::Char;
    if (dst.t == Type::Bool && rhs.t == Type::Bool)
        return Type::Bool;
    return Type::Num;
}

[[noreturn]] static void noRoom(const Node *where, qint64 room, qint64 given)
{
    if (room == 1)
        fail(QCoreApplication::translate("Program", "%1 holds one number, but %2 were given.").arg(snippet(where)).arg(given));
    fail(QCoreApplication::translate("Program", "%1 has room for %2 numbers, but %3 were given.")
             .arg(snippet(where))
             .arg(room)
             .arg(given));
}

void indexSet(Value &dst, std::vector<Idx> &idx, const Value &rhs, const Node *where, bool fresh)
{
    const Type t = storedType(dst, rhs, fresh);
    const bool one = rhs.n() == 1;
    if (idx.size() == 1) {
        const Idx &ix = idx[0];
        if (ix.all) {
            if (one) {
                double *d = dst.w();
                std::fill(d, d + dst.n(), rhs[0]);
            } else if (rhs.n() == dst.n()) {
                if (dst.n())
                    std::memcpy(dst.w(), rhs.p(), size_t(rhs.n()) * sizeof(double));
            } else {
                noRoom(where, dst.n(), rhs.n());
            }
            dst.t = t;
            return;
        }
        const qint64 k = qint64(ix.v.size());
        if (!one && rhs.n() != k)
            noRoom(where, k, rhs.n());
        const qint64 need = biggest(ix) + 1;
        if (need > dst.n()) {
            checkSize(need);
            if (dst.r == 1 || (dst.r == 0 && dst.c == 0))
                dst.grow(1, int(need));
            else if (dst.c == 1)
                dst.grow(int(need), 1);
            else
                fail(QCoreApplication::translate("Program",
                                                 "%1 is past the end of a matrix; a matrix grows with A(row, column) = …")
                         .arg(snippet(where)));
        }
        double *d = dst.w();
        if (one) {
            const double x = rhs[0];
            for (qint64 i : ix.v)
                d[i] = x;
        } else {
            const double *p = rhs.p();
            for (qint64 i = 0; i < k; ++i)
                d[ix.v[size_t(i)]] = p[i];
        }
        dst.t = t;
        return;
    }
    Idx &R = idx[0], &C = idx[1];
    // A(:, j) = … into an empty A: the rows come from what's stored
    if (R.all && dst.r == 0)
        R.v = everything(one ? 1 : (!C.all && C.v.size() == 1 && rhs.vector()) ? rhs.n() : rhs.r);
    else if (R.all)
        R.v = everything(dst.r);
    if (C.all && dst.c == 0)
        C.v = everything(one ? 1 : (R.v.size() == 1 && rhs.vector()) ? rhs.n() : rhs.c);
    else if (C.all)
        C.v = everything(dst.c);
    const qint64 nr = qint64(R.v.size()), nc = qint64(C.v.size());
    if (!one && rhs.n() != nr * nc)
        noRoom(where, nr * nc, rhs.n());
    const qint64 rows = std::max<qint64>(dst.r, biggest(R) + 1), cols = std::max<qint64>(dst.c, biggest(C) + 1);
    if (rows != dst.r || cols != dst.c) {
        if (double(rows) * double(cols) > double(kMaxOne) || rows > kMaxOne || cols > kMaxOne)
            (void)Value::make(rows, cols);   // too big: says so
        if (rows == dst.r || dst.n() == 0) {
            if (dst.n() == 0)
                dst = Value::make(rows, cols, dst.t);
            else
                dst.grow(int(rows), int(cols));
        } else {
            Value bigger = Value::make(rows, cols, dst.t);
            double *b = bigger.w();
            for (qint64 j = 0; j < dst.c; ++j)
                std::memcpy(b + j * rows, dst.p() + j * dst.r, size_t(dst.r) * sizeof(double));
            dst = bigger;
        }
    }
    double *d = dst.w();
    const qint64 R0 = dst.r;
    const double *p = rhs.p();
    for (qint64 j = 0; j < nc; ++j)
        for (qint64 i = 0; i < nr; ++i)
            d[R.v[size_t(i)] + C.v[size_t(j)] * R0] = one ? p[0] : p[i + j * nr];
    dst.t = t;
}

static bool coversAll(const Idx &ix, qint64 extent)
{
    if (ix.all)
        return true;
    std::vector<bool> seen(size_t(extent), false);
    for (qint64 x : ix.v)
        if (x < extent)
            seen[size_t(x)] = true;
    return std::all_of(seen.begin(), seen.end(), [](bool b) { return b; });
}

void indexDelete(Value &dst, std::vector<Idx> &idx, const Node *where, const QString &what)
{
    auto keep = [](qint64 n, const std::vector<qint64> &gone) {
        std::vector<bool> drop(size_t(n), false);
        for (qint64 x : gone)
            drop[size_t(x)] = true;
        std::vector<qint64> kept;
        for (qint64 i = 0; i < n; ++i)
            if (!drop[size_t(i)])
                kept.push_back(i);
        return kept;
    };
    if (idx.size() == 1) {
        const Idx &ix = idx[0];
        if (ix.all) {
            dst = Value::make(0, 0, dst.t);
            return;
        }
        if (biggest(ix) >= dst.n())
            pastEnd(ix, dst.n(), where, what);
        const std::vector<qint64> kept = keep(dst.n(), ix.v);
        const qint64 m = qint64(kept.size());
        const bool column = dst.c == 1 && dst.r != 1;
        Value out = column ? Value::make(m, 1, dst.t) : Value::make(1, m, dst.t);
        double *o = out.w();
        for (qint64 i = 0; i < m; ++i)
            o[i] = dst[kept[size_t(i)]];
        dst = out;
        return;
    }
    Idx &R = idx[0], &C = idx[1];
    if (!R.all && biggest(R) >= dst.r)
        fail(QCoreApplication::translate("Program", "%1 asks for row %2, but the rows of %3 stop at %4.")
                 .arg(snippet(where))
                 .arg(biggest(R) + 1)
                 .arg(what)
                 .arg(dst.r));
    if (!C.all && biggest(C) >= dst.c)
        fail(QCoreApplication::translate("Program", "%1 asks for column %2, but the columns of %3 stop at %4.")
                 .arg(snippet(where))
                 .arg(biggest(C) + 1)
                 .arg(what)
                 .arg(dst.c));
    if (coversAll(R, dst.r)) {   // whole columns go
        const std::vector<qint64> kept = C.all ? std::vector<qint64>() : keep(dst.c, C.v);
        Value out = Value::make(dst.r, qint64(kept.size()), dst.t);
        double *o = out.w();
        for (size_t j = 0; j < kept.size(); ++j)
            std::memcpy(o + qint64(j) * dst.r, dst.p() + kept[j] * dst.r, size_t(dst.r) * sizeof(double));
        dst = out;
        return;
    }
    if (coversAll(C, dst.c)) {   // whole rows go
        const std::vector<qint64> kept = keep(dst.r, R.v);
        const qint64 m = qint64(kept.size());
        Value out = Value::make(m, dst.c, dst.t);
        double *o = out.w();
        for (qint64 j = 0; j < dst.c; ++j)
            for (qint64 i = 0; i < m; ++i)
                o[i + j * m] = dst.at(kept[size_t(i)], j);
        dst = out;
        return;
    }
    fail(QCoreApplication::translate("Program", "Only whole rows or columns can be taken out of a matrix, like A(2, :) = []."));
}

// ---- Eval ------------------------------------------------------------------

// Every sum, sign, bracket, block and call inside another goes one level down the
// stack: a long chain written out (1+1+1+… is a tree as deep as it is long) or a
// call at the bottom of a deep one, repeated by recursion, ran the thread out of
// stack and the Calculator crashed. Near the stack's end the run stops instead (25 Dec 2026)
void Eval::checkStack()
{
    if (m.stackFloor && quintptr(__builtin_frame_address(0)) < m.stackFloor)
        fail(QCoreApplication::translate("Program", "This goes too many levels deep (sums, brackets or calls inside one another), so it was stopped."));
}

void Eval::tick()
{
    if (m.stop && m.stop->load(std::memory_order_relaxed))
        throw Stop{false, line};
    if (m.limitMs > 0 && (++m.ticks & 15) == 0 && m.timer.elapsed() > m.limitMs)
        throw Stop{true, line};
}

void Eval::pushLine(const QString &text)
{
    if (m.outFull)
        return;
    if (m.out.size() >= kMaxLines) {
        m.out << QCoreApplication::translate("Program", "… and more");
        m.outFull = true;
        return;
    }
    m.out << text;
}

void Eval::write(const QString &text)
{
    if (m.outFull)
        return;
    qsizetype start = 0;
    for (;;) {
        const qsizetype nl = text.indexOf(QLatin1Char('\n'), start);
        if (nl < 0) {
            m.partial += QStringView(text).mid(start);
            break;
        }
        m.partial += QStringView(text).mid(start, nl - start);
        pushLine(m.partial);
        m.partial.clear();
        if (m.outFull)
            return;
        start = nl + 1;
    }
    if (m.partial.size() > 4000) {   // a very long line: break it
        pushLine(m.partial);
        m.partial.clear();
    }
}

void Eval::warn(const QString &text)
{
    if (!m.partial.isEmpty())
        write(QStringLiteral("\n"));
    print(text);
}

void Eval::display(const QString &name, const Value &v)
{
    if (v.isText() && v.r <= 1) {
        print(name + QStringLiteral(" = ") + v.str());
        return;
    }
    if (v.empty()) {
        print(name + QStringLiteral(" = []"));
        return;
    }
    if (v.scalar()) {
        print(name + QStringLiteral(" = ") + scalarText(v[0], m.longFormat));
        return;
    }
    print(name + QStringLiteral(" ="));
    for (const QString &row : matrixRows(v, m.longFormat))
        print(row);
}

bool Eval::truth(const Value &v)
{
    if (v.empty())
        return false;
    const double *p = v.p();
    for (qint64 i = 0; i < v.n(); ++i) {
        if (std::isnan(p[i]))
            fail(QCoreApplication::translate("Program", "This condition is NaN (not a number), so it is neither true nor false."));
        if (p[i] == 0)
            return false;
    }
    return true;
}

bool Eval::caseMatches(const Value &v, const Value &c)
{
    if (v.isText() || c.isText())
        return v.isText() && c.isText() && v.str() == c.str();
    if (v.n() != c.n())
        return false;
    for (qint64 i = 0; i < v.n(); ++i)
        if (v[i] != c[i])
            return false;
    return !v.empty();
}

Flow Eval::exec(const Block &block)
{
    for (const StmtP &s : block) {
        const Flow f = execOne(*s);
        if (f != Flow::Next)
            return f;
    }
    return Flow::Next;
}

static bool isCallLike(const Node *n) { return n->k == N::Id || n->k == N::Index; }

Flow Eval::execOne(const Stmt &s)
{
    line = s.line;
    col = s.col;
    try {
        checkStack();
        switch (s.k) {
        case S::Expr: {
            const Node *e = s.expr.get();
            if (e->k == N::Id) {
                auto it = sc->vars.constFind(e->id);
                if (it != sc->vars.cend()) {
                    if (s.print)
                        display(name(e->id), *it);
                    return Flow::Next;
                }
            }
            Outs o = isCallLike(e) ? evalMulti(e, 0) : Outs{eval(e)};
            if (o.empty())
                return Flow::Next;
            sc->vars.insert(m.ansId, o[0]);
            if (s.print)
                display(QStringLiteral("ans"), o[0]);
            return Flow::Next;
        }
        case S::Assign: {
            const LValue &lv = s.lhs[0];
            Value v;
            if (isCallLike(s.expr.get())) {
                Outs o = evalMulti(s.expr.get(), 1);
                if (o.empty()) {
                    at(s.expr.get());
                    fail(QCoreApplication::translate("Program", "%1 doesn't give back a value, so nothing can be stored in %2.")
                             .arg(snippet(s.expr.get()), lv.name));
                }
                v = std::move(o[0]);
            } else {
                v = eval(s.expr.get());
            }
            line = s.line;
            col = s.col;
            assign(lv, v);
            if (s.print)
                display(lv.name, sc->vars.value(lv.id));
            return Flow::Next;
        }
        case S::Multi: {
            const int want = int(s.lhs.size());
            Outs o = isCallLike(s.expr.get()) ? evalMulti(s.expr.get(), want) : Outs{eval(s.expr.get())};
            int needed = 0;
            for (int i = 0; i < want; ++i)
                if (!s.lhs[size_t(i)].skip)
                    needed = i + 1;
            if (int(o.size()) < needed) {
                line = s.line;
                col = s.col;
                if (o.size() == 1)
                    fail(QCoreApplication::translate("Program", "%1 gives only one answer, but %2 were asked for.")
                             .arg(snippet(s.expr.get()))
                             .arg(needed));
                fail(QCoreApplication::translate("Program", "%1 gives %2 answers, but %3 were asked for.")
                         .arg(snippet(s.expr.get()))
                         .arg(o.size())
                         .arg(needed));
            }
            line = s.line;
            col = s.col;
            for (int i = 0; i < want && i < int(o.size()); ++i) {
                const LValue &lv = s.lhs[size_t(i)];
                if (lv.skip)
                    continue;
                assign(lv, o[size_t(i)]);
                if (s.print)
                    display(lv.name, sc->vars.value(lv.id));
            }
            return Flow::Next;
        }
        case S::If:
            for (const Clause &c : s.clauses) {
                if (c.cond) {
                    at(c.cond.get());
                    if (!truth(eval(c.cond.get())))
                        continue;
                }
                return exec(c.body);
            }
            return Flow::Next;
        case S::Switch: {
            const Value v = eval(s.expr.get());
            for (const Clause &c : s.clauses) {
                bool hit = c.cases.empty();
                for (const NodeP &k : c.cases) {
                    if (caseMatches(v, eval(k.get()))) {
                        hit = true;
                        break;
                    }
                }
                if (hit)
                    return exec(c.body);
            }
            return Flow::Next;
        }
        case S::For: {
            const LValue &lv = s.lhs[0];
            const Node *e = s.expr.get();
            if (e->k == N::Range) {
                // counted without making the list
                const Value a = eval(e->kids[0].get());
                const Value st = e->kids.size() == 3 ? eval(e->kids[1].get()) : Value::num(1);
                const Value b = eval(e->kids.back().get());
                at(e);
                if (!a.isText() && !a.empty() && !st.empty() && !b.empty()) {
                    const double x0 = a[0], step = st[0], x1 = b[0];
                    qint64 count = 0;
                    rangeCount(x0, step, x1, count);
                    for (qint64 i = 0; i < count; ++i) {
                        tick();
                        double x = x0 + double(i) * step;
                        if (i == count - 1 && ((step > 0 && x > x1) || (step < 0 && x < x1)))
                            x = x1;
                        sc->vars.insert(lv.id, Value::num(x));
                        const Flow f = exec(s.body);
                        if (f == Flow::Break)
                            break;
                        if (f == Flow::Return)
                            return f;
                    }
                    return Flow::Next;
                }
            }
            const Value all = eval(e);
            const qint64 cols = all.empty() ? 0 : all.c;
            for (qint64 j = 0; j < cols; ++j) {
                tick();
                Value item;
                if (all.r == 1) {
                    item = Value::num(all[j]);
                    item.t = all.t;
                } else {
                    item = Value::make(all.r, 1, all.t);
                    std::memcpy(item.w(), all.p() + j * all.r, size_t(all.r) * sizeof(double));
                }
                sc->vars.insert(lv.id, item);
                const Flow f = exec(s.body);
                if (f == Flow::Break)
                    break;
                if (f == Flow::Return)
                    return f;
            }
            return Flow::Next;
        }
        case S::While:
            for (;;) {
                line = s.line;
                col = s.col;
                if (!truth(eval(s.expr.get())))
                    break;
                tick();
                const Flow f = exec(s.body);
                if (f == Flow::Break)
                    break;
                if (f == Flow::Return)
                    return f;
            }
            return Flow::Next;
        case S::Break:
            return Flow::Break;
        case S::Continue:
            return Flow::Continue;
        case S::Return:
            return Flow::Return;
        case S::Command: {
            Args args;
            for (const QString &w : s.words)
                args.push_back(Value::text(w));
            call(m.names.intern(s.name), args, 0);
            return Flow::Next;
        }
        }
    } catch (Error &e) {
        if (e.line == 0) {
            e.line = line;
            e.column = col;
        }
        throw;
    }
    return Flow::Next;
}

void Eval::assign(const LValue &lv, const Value &v)
{
    const Node *n = lv.node.get();
    if (n->k == N::Id) {
        sc->vars.insert(lv.id, v);
        return;
    }
    auto it = sc->vars.find(lv.id);
    const bool fresh = it == sc->vars.end();
    const qint64 r0 = fresh ? 0 : it->r, c0 = fresh ? 0 : it->c;
    const size_t na = n->kids.size() - 1;
    if (na == 0) {
        sc->vars.insert(lv.id, v);
        return;
    }
    if (na > 2) {
        at(n);
        fail(QCoreApplication::translate("Program", "%1 uses %2 places, but a matrix has only rows and columns.")
                 .arg(snippet(n))
                 .arg(na));
    }
    std::vector<Idx> idx(na);
    for (size_t k = 0; k < na; ++k) {
        const Node *a = n->kids[k + 1].get();
        if (a->k == N::Colon) {
            idx[k].all = true;
            continue;
        }
        ends.push_back({r0, c0, int(k), int(na)});
        const Value iv = eval(a);
        ends.pop_back();
        toIdx(iv, idx[k], n);
    }
    at(n);
    const bool remove = v.r == 0 && v.c == 0 && v.t == Type::Num;
    Value &dst = sc->vars[lv.id];
    try {
        if (remove)
            indexDelete(dst, idx, n, lv.name);
        else
            indexSet(dst, idx, v, n, fresh);
    } catch (...) {
        if (fresh)
            sc->vars.remove(lv.id);
        throw;
    }
}

void Eval::toIdx(const Value &iv, Idx &ix, const Node *where)
{
    ix.r = iv.r;
    ix.c = iv.c;
    const qint64 n = iv.n();
    const double *p = iv.p();
    ix.v.clear();
    if (iv.isBool()) {
        ix.mask = true;
        for (qint64 i = 0; i < n; ++i)
            if (p[i] != 0)
                ix.v.push_back(i);
        return;
    }
    ix.v.reserve(size_t(n));
    for (qint64 i = 0; i < n; ++i) {
        double x = p[i];
        if (!(x >= 1) || x != std::floor(x)) {
            at(where);
            fail(QCoreApplication::translate("Program", "%1 asks for place %2, but places are whole numbers from 1 up.")
                     .arg(snippet(where), plainNumber(x)));
        }
        if (x > 1e15)
            x = 1e15;
        ix.v.push_back(qint64(x) - 1);
    }
}

Value Eval::indexValue(const Value &v, const Node *n, const QString &what)
{
    const size_t na = n->kids.size() - 1;
    if (na == 0)
        return v;
    if (na > 2) {
        at(n);
        fail(QCoreApplication::translate("Program", "%1 uses %2 places, but a matrix has only rows and columns.")
                 .arg(snippet(n))
                 .arg(na));
    }
    std::vector<Idx> idx(na);
    for (size_t k = 0; k < na; ++k) {
        const Node *a = n->kids[k + 1].get();
        if (a->k == N::Colon) {
            idx[k].all = true;
            continue;
        }
        ends.push_back({v.r, v.c, int(k), int(na)});
        const Value iv = eval(a);
        ends.pop_back();
        toIdx(iv, idx[k], n);
    }
    at(n);
    return indexGet(v, idx, n, what);
}

Outs Eval::evalMulti(const Node *n, int nargout)
{
    const Node *base = n->k == N::Index ? n->kids[0].get() : n;
    if (base->k == N::Id) {
        auto it = sc->vars.constFind(base->id);
        if (it != sc->vars.cend()) {
            if (n->k == N::Id)
                return {*it};
            const Value v = *it;
            return {indexValue(v, n, name(base->id))};
        }
        Args args;
        if (n->k == N::Index) {
            args.reserve(n->kids.size() - 1);
            for (size_t k = 1; k < n->kids.size(); ++k) {
                const Node *a = n->kids[k].get();
                if (a->k == N::Colon) {
                    at(a);
                    fail(QCoreApplication::translate("Program", "A : on its own only picks from a matrix, like A(:, 1); %1 is a function.")
                             .arg(name(base->id)));
                }
                args.push_back(eval(a));
            }
        }
        at(n);
        return call(base->id, args, nargout);
    }
    Value v = eval(base);
    if (n->k == N::Index)
        return {indexValue(v, n, snippet(base))};
    return {v};
}

Value Eval::eval(const Node *n)
{
    checkStack();
    switch (n->k) {
    case N::Num:
    case N::Str:
        return n->konst;
    case N::Id:
    case N::Index: {
        if (n->k == N::Id) {   // the quick way for a variable
            auto it = sc->vars.constFind(n->id);
            if (it != sc->vars.cend())
                return *it;
        }
        Outs o = evalMulti(n, 1);
        if (o.empty()) {
            at(n);
            fail(QCoreApplication::translate("Program", "%1 doesn't give back a value.").arg(snippet(n)));
        }
        return std::move(o[0]);
    }
    case N::Colon:
        at(n);
        fail(QCoreApplication::translate("Program", "A : on its own only works inside an index, like A(:, 1)."));
    case N::End: {
        if (ends.empty()) {
            at(n);
            fail(QCoreApplication::translate("Program", "end only works inside an index, like v(end)."));
        }
        const EndCtx &c = ends.back();
        return Value::num(double(c.n == 1 ? c.r * c.c : (c.k == 0 ? c.r : c.c)));
    }
    case N::Bin: {
        const Value a = eval(n->kids[0].get());
        const Value b = eval(n->kids[1].get());
        at(n);
        return binary(*this, n->op, a, b, n);
    }
    case N::Un: {
        const Value a = eval(n->kids[0].get());
        at(n);
        return unary(n->op, a);
    }
    case N::Post:
        return transposed(eval(n->kids[0].get()));
    case N::Range: {
        const Value a = eval(n->kids[0].get());
        const Value s = n->kids.size() == 3 ? eval(n->kids[1].get()) : Value::num(1);
        const Value b = eval(n->kids.back().get());
        at(n);
        return range(a, s, b);
    }
    case N::Matrix: {
        if (n->rows.empty())
            return Value();
        std::vector<Value> rows;
        rows.reserve(n->rows.size());
        for (const auto &row : n->rows) {
            std::vector<Value> parts;
            parts.reserve(row.size());
            for (const NodeP &el : row)
                parts.push_back(eval(el.get()));
            at(n);
            rows.push_back(hcat(parts, n));
        }
        at(n);
        return vcat(rows, n);
    }
    case N::AndAnd: {
        if (!truth(eval(n->kids[0].get())))
            return Value::boolean(false);
        return Value::boolean(truth(eval(n->kids[1].get())));
    }
    case N::OrOr: {
        if (truth(eval(n->kids[0].get())))
            return Value::boolean(true);
        return Value::boolean(truth(eval(n->kids[1].get())));
    }
    }
    return Value();
}

static QString valueWord(int n)
{
    return n == 1 ? QCoreApplication::translate("Program", "1 value") : QCoreApplication::translate("Program", "%1 values").arg(n);
}

Outs Eval::call(int id, Args &args, int nargout)
{
    const QString &fname = name(id);
    if (auto f = m.functions.value(id))
        return callUser(*f, args, nargout);
    auto cached = m.builtins.constFind(id);
    const Builtin *b = cached != m.builtins.cend() ? *cached : nullptr;
    if (cached == m.builtins.cend()) {
        b = findBuiltin(fname);
        m.builtins.insert(id, b);
    }
    if (!b)
        fail(QCoreApplication::translate("Program", "%1 isn't defined yet.").arg(fname));
    const int given = int(args.size());
    if (given < b->minIn || (b->maxIn >= 0 && given > b->maxIn)) {
        if (b->maxIn == 0)
            fail(QCoreApplication::translate("Program", "%1 doesn't take any values, but it was given %2.").arg(fname).arg(given));
        if (b->minIn == b->maxIn)
            fail(QCoreApplication::translate("Program", "%1 needs %2, but it was given %3.").arg(fname, valueWord(b->minIn)).arg(given));
        if (b->maxIn < 0)
            fail(QCoreApplication::translate("Program", "%1 needs at least %2, but it was given %3.")
                     .arg(fname, valueWord(b->minIn))
                     .arg(given));
        fail(QCoreApplication::translate("Program", "%1 needs %2 to %3 values, but it was given %4.")
                 .arg(fname)
                 .arg(b->minIn)
                 .arg(b->maxIn)
                 .arg(given));
    }
    return b->fn(*this, args, nargout);
}

Outs Eval::callUser(const Function &f, Args &args, int nargout)
{
    const int given = int(args.size());
    const int takes = int(f.params.size());
    if (given > takes) {
        if (takes == 0)
            fail(QCoreApplication::translate("Program", "%1 doesn't take any values, but it was given %2.").arg(f.name).arg(given));
        fail(QCoreApplication::translate("Program", "%1 needs %2, but it was given %3.").arg(f.name, valueWord(takes)).arg(given));
    }
    if (nargout > std::max<int>(1, int(f.outs.size()))) {
        if (f.outs.size() <= 1)
            fail(QCoreApplication::translate("Program", "%1 gives only one answer, but %2 were asked for.").arg(f.name).arg(nargout));
        fail(QCoreApplication::translate("Program", "%1 gives %2 answers, but %3 were asked for.")
                 .arg(f.name)
                 .arg(f.outs.size())
                 .arg(nargout));
    }
    if (depth >= kMaxDepth)
        fail(QCoreApplication::translate("Program", "%1 went more than 200 calls deep, so it was stopped. Does it call itself with no way out?")
                 .arg(f.name));
    tick();
    Scope local;
    for (int i = 0; i < given; ++i)
        if (f.params[size_t(i)] >= 0)
            local.vars.insert(f.params[size_t(i)], std::move(args[size_t(i)]));
    local.vars.insert(m.narginId, Value::num(given));
    local.vars.insert(m.nargoutId, Value::num(nargout));
    Scope *savedScope = sc;
    std::vector<EndCtx> savedEnds;
    savedEnds.swap(ends);
    const int savedLine = line, savedCol = col;
    auto restore = [&]() {
        sc = savedScope;
        ends.swap(savedEnds);
        --depth;
        line = savedLine;
        col = savedCol;
    };
    sc = &local;
    ++depth;
    try {
        exec(f.body);
    } catch (Error &e) {
        if (e.line == 0) {
            e.line = line;
            e.column = col;
        }
        if (e.inFunction.isEmpty())
            e.inFunction = f.name;
        e.calledFrom = savedLine;
        restore();
        throw;
    } catch (...) {
        restore();
        throw;
    }
    restore();
    Outs outs;
    const int want = std::max(nargout, 1);
    for (int i = 0; i < want && i < int(f.outs.size()); ++i) {
        auto it = local.vars.constFind(f.outs[size_t(i)]);
        if (it == local.vars.cend()) {
            if (nargout == 0)
                break;
            fail(QCoreApplication::translate("Program", "%1 didn't give %2 a value.").arg(f.name, f.outNames.value(i)));
        }
        outs.push_back(*it);
    }
    return outs;
}

} // namespace calclang
