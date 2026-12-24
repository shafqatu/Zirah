// Operators: + - * / \ ^, their number-by-number forms, comparisons,
// joining matrices together, and the linear algebra behind * \ / ^ inv det.
#include "internal.h"

#include <cstring>
#include <limits>

namespace calclang {

QString sizeText(const Value &v)
{
    return QStringLiteral("%1×%2").arg(v.r).arg(v.c);
}

double truthOf(double x)
{
    if (std::isnan(x))
        fail(QCoreApplication::translate("Program", "NaN (not a number) can't be used as true or false."));
    return x != 0;
}

static QString side(const Node *where, int k, const Value &v)
{
    if (where && int(where->kids.size()) > k) {
        const QString s = snippet(where->kids[k].get());
        if (!s.isEmpty())
            return s;
    }
    return sizeText(v);
}

[[noreturn]] static void mismatch(const Value &a, const Value &b, int op, const Node *where)
{
    fail(QCoreApplication::translate("Program", "%1 and %2 aren't the same size, so %3 can't pair them up.")
             .arg(side(where, 0, a), side(where, 1, b), QLatin1String(opText(op))));
}

static bool broadcast(const Value &a, const Value &b, int &r, int &c)
{
    auto dim = [](int x, int y, int &o) {
        if (x == y || y == 1)
            o = x;
        else if (x == 1)
            o = y;
        else
            return false;
        return true;
    };
    return dim(a.r, b.r, r) && dim(a.c, b.c, c);
}

template <class F>
static Value pairwise(const Value &a, const Value &b, Type t, int op, const Node *where, F f)
{
    if (a.scalar() && b.scalar()) {
        Value v = Value::num(f(a[0], b[0]));
        v.t = t;
        return v;
    }
    int r = 0, c = 0;
    if (!broadcast(a, b, r, c))
        mismatch(a, b, op, where);
    Value out = Value::make(r, c, t);
    double *o = out.w();
    const double *pa = a.p(), *pb = b.p();
    const qint64 n = out.n();
    if (a.r == r && a.c == c && b.r == r && b.c == c) {
        for (qint64 i = 0; i < n; ++i)
            o[i] = f(pa[i], pb[i]);
    } else if (b.scalar()) {
        const double y = pb[0];
        for (qint64 i = 0; i < n; ++i)
            o[i] = f(pa[i], y);
    } else if (a.scalar()) {
        const double x = pa[0];
        for (qint64 i = 0; i < n; ++i)
            o[i] = f(x, pb[i]);
    } else {
        for (qint64 j = 0; j < c; ++j) {
            for (qint64 i = 0; i < r; ++i) {
                const qint64 ia = (a.r == 1 ? 0 : i) + (a.c == 1 ? 0 : j) * a.r;
                const qint64 ib = (b.r == 1 ? 0 : i) + (b.c == 1 ? 0 : j) * b.r;
                o[i + j * r] = f(pa[ia], pb[ib]);
            }
        }
    }
    return out;
}

static Value identity(qint64 n)
{
    Value v = Value::make(n, n);
    double *d = v.w();
    for (qint64 i = 0; i < n; ++i)
        d[i + i * n] = 1;
    return v;
}

Value matmul(Eval &ev, const Value &a, const Value &b)
{
    const qint64 n = a.r, m = a.c, p = b.c;
    Value out = Value::make(n, p);
    double *o = out.w();
    const double *pa = a.p(), *pb = b.p();
    for (qint64 j = 0; j < p; ++j) {
        ev.tick();
        double *oc = o + j * n;
        for (qint64 k = 0; k < m; ++k) {
            const double bk = pb[k + j * m];
            const double *ac = pa + k * n;
            for (qint64 i = 0; i < n; ++i)
                oc[i] += ac[i] * bk;
        }
    }
    return out;
}

namespace {
struct LU {
    std::vector<double> m;   // column-major n×n: L below the diagonal, U on and above
    std::vector<qint64> piv;
    qint64 n = 0;
    int sign = 1;
    bool singular = false;
    double smallest = 0, largest = 0;   // pivots
};

LU decompose(Eval &ev, const Value &a)
{
    LU lu;
    lu.n = a.r;
    const qint64 n = lu.n;
    lu.m.assign(a.p(), a.p() + a.n());
    lu.piv.resize(size_t(n));
    double *m = lu.m.data();
    lu.smallest = std::numeric_limits<double>::infinity();
    for (qint64 k = 0; k < n; ++k) {
        ev.tick();
        qint64 best = k;
        for (qint64 i = k + 1; i < n; ++i)
            if (std::abs(m[i + k * n]) > std::abs(m[best + k * n]))
                best = i;
        lu.piv[size_t(k)] = best;
        if (best != k) {
            lu.sign = -lu.sign;
            for (qint64 j = 0; j < n; ++j)
                std::swap(m[k + j * n], m[best + j * n]);
        }
        const double pivot = m[k + k * n];
        lu.smallest = std::min(lu.smallest, std::abs(pivot));
        lu.largest = std::max(lu.largest, std::abs(pivot));
        if (pivot == 0 || std::isnan(pivot)) {
            lu.singular = true;
            continue;
        }
        for (qint64 i = k + 1; i < n; ++i)
            m[i + k * n] /= pivot;
        for (qint64 j = k + 1; j < n; ++j) {
            const double f = m[k + j * n];
            if (f == 0)
                continue;
            double *col = m + j * n;
            const double *l = m + k * n;
            for (qint64 i = k + 1; i < n; ++i)
                col[i] -= l[i] * f;
        }
    }
    return lu;
}

// x = A \ b for every column of b, A given as its LU
void luSolve(Eval &ev, const LU &lu, double *x, qint64 cols)
{
    const qint64 n = lu.n;
    const double *m = lu.m.data();
    for (qint64 c = 0; c < cols; ++c) {
        ev.tick();
        double *v = x + c * n;
        for (qint64 k = 0; k < n; ++k)
            std::swap(v[k], v[lu.piv[size_t(k)]]);
        for (qint64 k = 0; k < n; ++k) {
            const double f = v[k];
            if (f != 0)
                for (qint64 i = k + 1; i < n; ++i)
                    v[i] -= m[i + k * n] * f;
        }
        for (qint64 k = n - 1; k >= 0; --k) {
            v[k] /= m[k + k * n];
            const double f = v[k];
            if (f != 0)
                for (qint64 i = 0; i < k; ++i)
                    v[i] -= m[i + k * n] * f;
        }
    }
}

bool shaky(const LU &lu)
{
    return lu.singular || lu.smallest <= lu.largest * double(lu.n) * std::numeric_limits<double>::epsilon();
}
} // namespace

Value inverse(Eval &ev, const Value &a)
{
    const qint64 n = a.r;
    if (n == 0)
        return Value();
    const LU lu = decompose(ev, a);
    if (shaky(lu))
        ev.warn(QCoreApplication::translate("Program",
                                            "Warning: this matrix is singular or close to it, so its inverse can't "
                                            "be trusted."));
    if (lu.singular) {
        Value out = Value::make(n, n);
        double *o = out.w();
        for (qint64 i = 0; i < n * n; ++i)
            o[i] = std::numeric_limits<double>::infinity();
        return out;
    }
    Value out = identity(n);
    luSolve(ev, lu, out.w(), n);
    return out;
}

double determinant(Eval &ev, const Value &a)
{
    if (a.r == 0)
        return 1;
    const LU lu = decompose(ev, a);
    double d = lu.sign;
    for (qint64 k = 0; k < lu.n; ++k)
        d *= lu.m[size_t(k + k * lu.n)];
    return d;
}

// Least squares for a tall A (m ≥ n), by Householder QR.
static Value leastSquares(Eval &ev, const Value &a, const Value &b)
{
    const qint64 m = a.r, n = a.c, p = b.c;
    std::vector<double> q(a.p(), a.p() + a.n());
    std::vector<double> x(b.p(), b.p() + b.n());
    std::vector<double> diag(static_cast<size_t>(n));
    bool deficient = false;
    for (qint64 k = 0; k < n; ++k) {
        ev.tick();
        double norm = 0;
        for (qint64 i = k; i < m; ++i)
            norm = std::hypot(norm, q[size_t(i + k * m)]);
        if (norm == 0) {
            diag[size_t(k)] = 0;
            deficient = true;
            continue;
        }
        if (q[size_t(k + k * m)] < 0)
            norm = -norm;
        for (qint64 i = k; i < m; ++i)
            q[size_t(i + k * m)] /= norm;
        q[size_t(k + k * m)] += 1;
        for (qint64 j = k + 1; j < n; ++j) {
            double s = 0;
            for (qint64 i = k; i < m; ++i)
                s += q[size_t(i + k * m)] * q[size_t(i + j * m)];
            s = -s / q[size_t(k + k * m)];
            for (qint64 i = k; i < m; ++i)
                q[size_t(i + j * m)] += s * q[size_t(i + k * m)];
        }
        for (qint64 j = 0; j < p; ++j) {
            double s = 0;
            for (qint64 i = k; i < m; ++i)
                s += q[size_t(i + k * m)] * x[size_t(i + j * m)];
            s = -s / q[size_t(k + k * m)];
            for (qint64 i = k; i < m; ++i)
                x[size_t(i + j * m)] += s * q[size_t(i + k * m)];
        }
        diag[size_t(k)] = -norm;
    }
    if (deficient)
        ev.warn(QCoreApplication::translate("Program", "Warning: this matrix is singular or close to it, so the answer can't be trusted."));
    Value out = Value::make(n, p);
    double *o = out.w();
    for (qint64 j = 0; j < p; ++j) {
        for (qint64 k = n - 1; k >= 0; --k) {
            double s = x[size_t(k + j * m)];
            for (qint64 i = k + 1; i < n; ++i)
                s -= q[size_t(k + i * m)] * o[i + j * n];
            o[k + j * n] = s / diag[size_t(k)];
        }
    }
    return out;
}

Value solve(Eval &ev, const Value &a, const Value &b)
{
    if (a.r == a.c) {
        if (a.r == 0)
            return Value::make(0, b.c);
        const LU lu = decompose(ev, a);
        if (shaky(lu))
            ev.warn(QCoreApplication::translate("Program", "Warning: this matrix is singular or close to it, so the answer can't be trusted."));
        Value out = Value::make(b.r, b.c);
        std::memcpy(out.w(), b.p(), size_t(b.n()) * sizeof(double));
        luSolve(ev, lu, out.w(), b.c);
        return out;
    }
    if (a.r > a.c)
        return leastSquares(ev, a, b);
    // wide: the smallest answer, x = A' (A A') \ b
    const Value at = transposed(a);
    const Value aat = matmul(ev, a, at);
    return matmul(ev, at, solve(ev, aat, b));
}

static Value matrixPower(Eval &ev, const Value &a, double k)
{
    Value base = k < 0 ? inverse(ev, a) : a;
    double e = std::abs(k);
    Value result = identity(a.r);
    while (e > 0) {
        ev.tick();
        if (std::fmod(e, 2) == 1)
            result = matmul(ev, result, base);
        e = std::floor(e / 2);
        if (e > 0)
            base = matmul(ev, base, base);
    }
    return result;
}

Value binary(Eval &ev, int op, const Value &a, const Value &b, const Node *where)
{
    switch (op) {
    case OAdd:
        return pairwise(a, b, Type::Num, op, where, [](double x, double y) { return x + y; });
    case OSub:
        return pairwise(a, b, Type::Num, op, where, [](double x, double y) { return x - y; });
    case OEMul:
        return pairwise(a, b, Type::Num, op, where, [](double x, double y) { return x * y; });
    case OEDiv:
        return pairwise(a, b, Type::Num, op, where, [](double x, double y) { return x / y; });
    case OELDiv:
        return pairwise(a, b, Type::Num, op, where, [](double x, double y) { return y / x; });
    case OEPow:
        return pairwise(a, b, Type::Num, op, where, [](double x, double y) { return std::pow(x, y); });
    case OLt:
        return pairwise(a, b, Type::Bool, op, where, [](double x, double y) { return double(x < y); });
    case OLe:
        return pairwise(a, b, Type::Bool, op, where, [](double x, double y) { return double(x <= y); });
    case OGt:
        return pairwise(a, b, Type::Bool, op, where, [](double x, double y) { return double(x > y); });
    case OGe:
        return pairwise(a, b, Type::Bool, op, where, [](double x, double y) { return double(x >= y); });
    case OEq:
        return pairwise(a, b, Type::Bool, op, where, [](double x, double y) { return double(x == y); });
    case ONe:
        return pairwise(a, b, Type::Bool, op, where, [](double x, double y) { return double(x != y); });
    case OAnd:
        return pairwise(a, b, Type::Bool, op, where, [](double x, double y) { return double(truthOf(x) && truthOf(y)); });
    case OOr:
        return pairwise(a, b, Type::Bool, op, where, [](double x, double y) { return double(truthOf(x) || truthOf(y)); });
    case OMul:
        if (a.scalar() || b.scalar())
            return pairwise(a, b, Type::Num, op, where, [](double x, double y) { return x * y; });
        if (a.c != b.r)
            fail(QCoreApplication::translate("Program",
                                             "%1 is %2 and %3 is %4, so %1 * %3 can't be worked out. To multiply "
                                             "number by number, use .* instead.")
                     .arg(side(where, 0, a), sizeText(a), side(where, 1, b), sizeText(b)));
        return matmul(ev, a, b);
    case ODiv:
        if (b.scalar())
            return pairwise(a, b, Type::Num, op, where, [](double x, double y) { return x / y; });
        if (a.c != b.c)
            fail(QCoreApplication::translate("Program",
                                             "%1 is %2 and %3 is %4, so %1 / %3 can't be worked out. To divide number "
                                             "by number, use ./ instead.")
                     .arg(side(where, 0, a), sizeText(a), side(where, 1, b), sizeText(b)));
        return transposed(solve(ev, transposed(b), transposed(a)));
    case OLDiv:
        if (a.scalar())
            return pairwise(a, b, Type::Num, op, where, [](double x, double y) { return y / x; });
        if (a.r != b.r)
            fail(QCoreApplication::translate("Program",
                                             "%1 is %2 and %3 is %4, so %1 \\ %3 can't be worked out: both need the "
                                             "same number of rows.")
                     .arg(side(where, 0, a), sizeText(a), side(where, 1, b), sizeText(b)));
        return solve(ev, a, b);
    case OPow:
        if (a.scalar() && b.scalar())
            return Value::num(std::pow(a[0], b[0]));
        if (!b.scalar())
            fail(QCoreApplication::translate("Program", "With ^ the power has to be one number; to raise number by number, use .^ instead."));
        if (a.r != a.c)
            fail(QCoreApplication::translate("Program", "Only a square matrix can be raised to a power with ^; to raise each number, use .^ instead."));
        if (b[0] != std::floor(b[0]))
            fail(QCoreApplication::translate("Program", "A matrix can only be raised to a whole power with ^; to raise each number, use .^ instead."));
        return matrixPower(ev, a, b[0]);
    }
    return Value();
}

Value unary(int op, const Value &a)
{
    if (op == OPlus) {
        Value v = a;
        v.t = Type::Num;
        return v;
    }
    Value out = Value::make(a.r, a.c, op == ONot ? Type::Bool : Type::Num);
    double *o = out.w();
    const double *p = a.p();
    const qint64 n = a.n();
    if (op == ONeg) {
        for (qint64 i = 0; i < n; ++i)
            o[i] = -p[i];
    } else {
        for (qint64 i = 0; i < n; ++i)
            o[i] = truthOf(p[i]) ? 0 : 1;
    }
    return out;
}

Value transposed(const Value &a)
{
    Value out;
    if (a.vector()) {
        out = a;
        out.reshape(a.c, a.r);
        return out;
    }
    out = Value::make(a.c, a.r, a.t);
    double *o = out.w();
    const double *p = a.p();
    for (qint64 j = 0; j < a.c; ++j)
        for (qint64 i = 0; i < a.r; ++i)
            o[j + i * a.c] = p[i + j * a.r];
    return out;
}

bool rangeCount(double a, double step, double b, qint64 &count)
{
    if (std::isnan(a) || std::isnan(step) || std::isnan(b))
        fail(QCoreApplication::translate("Program", "A range can't use NaN."));
    if (step == 0 || (step > 0 && a > b) || (step < 0 && a < b)) {
        count = 0;
        return true;
    }
    const double q = (b - a) / step;
    if (!(q < 9e15)) {
        count = std::numeric_limits<qint64>::max() / 2;
        return false;
    }
    count = qint64(std::floor(q + 1e-10 * std::max(1.0, std::abs(q)))) + 1;
    return true;
}

Value range(const Value &a, const Value &step, const Value &b)
{
    if (a.empty() || step.empty() || b.empty())
        return Value::make(1, 0);
    const double x0 = a[0], s = step[0], x1 = b[0];
    qint64 n = 0;
    if (!rangeCount(x0, s, x1, n))
        checkSize(n);
    Value out = Value::make(1, n, a.isText() && b.isText() ? Type::Char : Type::Num);
    double *o = out.w();
    for (qint64 k = 0; k < n; ++k)
        o[k] = x0 + double(k) * s;
    if (n > 1 && ((s > 0 && o[n - 1] > x1) || (s < 0 && o[n - 1] < x1)))
        o[n - 1] = x1;
    return out;
}

static Type joinedType(const std::vector<Value> &parts)
{
    bool allBool = !parts.empty();
    for (const Value &v : parts) {
        if (v.isText())
            return Type::Char;
        if (!v.isBool())
            allBool = false;
    }
    return allBool ? Type::Bool : Type::Num;
}

Value hcat(std::vector<Value> &parts, const Node *where)
{
    if (parts.size() == 1)
        return parts[0];
    const Type t = joinedType(parts);
    int rows = -1;
    qint64 cols = 0;
    for (const Value &v : parts) {
        if (v.n() == 0)
            continue;
        if (rows < 0)
            rows = v.r;
        else if (v.r != rows)
            fail(QCoreApplication::translate("Program", "%1 can't be built: its parts have %2 and %3 rows.")
                     .arg(snippet(where))
                     .arg(rows)
                     .arg(v.r));
        cols += v.c;
    }
    if (rows < 0) {
        for (const Value &v : parts)
            if (v.isText())
                return Value::make(1, 0, Type::Char);
        return Value::make(0, 0, t);
    }
    Value out = Value::make(rows, cols, t);
    double *o = out.w();
    for (const Value &v : parts) {
        if (v.n() == 0)
            continue;
        std::memcpy(o, v.p(), size_t(v.n()) * sizeof(double));
        o += v.n();
    }
    return out;
}

Value vcat(std::vector<Value> &rows, const Node *where)
{
    if (rows.size() == 1)
        return rows[0];
    const Type t = joinedType(rows);
    int cols = -1;
    qint64 total = 0;
    for (const Value &v : rows) {
        if (v.n() == 0)
            continue;
        if (cols < 0) {
            cols = v.c;
        } else if (v.c != cols) {
            if (t == Type::Char)
                fail(QCoreApplication::translate("Program", "%1 can't be built: its rows of text have %2 and %3 characters.")
                         .arg(snippet(where))
                         .arg(cols)
                         .arg(v.c));
            fail(QCoreApplication::translate("Program", "%1 can't be built: its rows have %2 and %3 numbers.")
                     .arg(snippet(where))
                     .arg(cols)
                     .arg(v.c));
        }
        total += v.r;
    }
    if (cols < 0)
        return Value::make(0, 0, t);
    Value out = Value::make(total, cols, t);
    double *o = out.w();
    qint64 at = 0;
    for (const Value &v : rows) {
        if (v.n() == 0)
            continue;
        const double *p = v.p();
        for (qint64 j = 0; j < cols; ++j)
            for (qint64 i = 0; i < v.r; ++i)
                o[at + i + j * total] = p[i + j * v.r];
        at += v.r;
    }
    return out;
}

} // namespace calclang
