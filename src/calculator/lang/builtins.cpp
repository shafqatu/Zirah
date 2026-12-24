// The built-in functions (the plotting ones are in figures.cpp).
#include "internal.h"

#include <QRegularExpression>

#include <algorithm>
#include <cstring>
#include <limits>
#include <numeric>

namespace calclang {
namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

QString fn(const char *name) { return QLatin1String(name); }

double number(const Value &v, const char *name)
{
    if (v.empty())
        fail(QCoreApplication::translate("Program", "%1 needs a number here, but it was given an empty matrix.").arg(fn(name)));
    return v[0];
}

double wholeNumber(const Value &v, const char *name)
{
    const double x = number(v, name);
    if (std::isnan(x) || x != std::floor(x))
        fail(QCoreApplication::translate("Program", "%1 needs whole numbers here.").arg(fn(name)));
    return x;
}

qint64 sizeOf(const Value &v, const char *name)
{
    const double x = wholeNumber(v, name);
    return x < 0 ? 0 : qint64(std::min(x, 1e12));
}

// zeros(n), zeros(r, c), zeros([r c])
void dims(const Args &a, size_t from, const char *name, qint64 &r, qint64 &c)
{
    std::vector<const Value *> sizes;
    for (size_t k = from; k < a.size(); ++k)
        if (!a[k].isText())
            sizes.push_back(&a[k]);
    r = c = 1;
    if (sizes.empty())
        return;
    if (sizes.size() == 1) {
        const Value &v = *sizes[0];
        if (v.n() >= 2) {
            r = sizeOf(Value::num(v[0]), name);
            c = sizeOf(Value::num(v[1]), name);
        } else {
            r = c = sizeOf(v, name);
        }
        return;
    }
    r = sizeOf(*sizes[0], name);
    c = sizeOf(*sizes[1], name);
}

Value map(const Value &a, double (*f)(double))
{
    Value out = Value::make(a.r, a.c);
    double *o = out.w();
    const double *p = a.p();
    const qint64 n = a.n();
    for (qint64 i = 0; i < n; ++i)
        o[i] = f(p[i]);
    return out;
}

Value mapBool(const Value &a, bool (*f)(double))
{
    Value out = Value::make(a.r, a.c, Type::Bool);
    double *o = out.w();
    const double *p = a.p();
    for (qint64 i = 0; i < a.n(); ++i)
        o[i] = f(p[i]) ? 1 : 0;
    return out;
}

template <class F>
Value pair(const Value &a, const Value &b, const char *name, F f)
{
    if (a.scalar() && b.scalar())
        return Value::num(f(a[0], b[0]));
    int r, c;
    auto dim = [](int x, int y, int &o) {
        if (x == y || y == 1)
            o = x;
        else if (x == 1)
            o = y;
        else
            return false;
        return true;
    };
    if (!dim(a.r, b.r, r) || !dim(a.c, b.c, c))
        fail(QCoreApplication::translate("Program", "%1 was given %2 and %3, which aren't the same size.")
                 .arg(fn(name), sizeText(a), sizeText(b)));
    Value out = Value::make(r, c);
    double *o = out.w();
    for (qint64 j = 0; j < c; ++j)
        for (qint64 i = 0; i < r; ++i)
            o[i + j * r] = f(a.at(a.r == 1 ? 0 : i, a.c == 1 ? 0 : j), b.at(b.r == 1 ? 0 : i, b.c == 1 ? 0 : j));
    return out;
}

int firstDim(const Value &a) { return a.r != 1 ? 0 : 1; }

int dimArg(const Value &v, const char *name)
{
    const double d = number(v, name);
    if (d == 1)
        return 0;
    if (d == 2)
        return 1;
    fail(QCoreApplication::translate("Program", "%1 works down the columns (1) or along the rows (2).").arg(fn(name)));
}

// f(first, count, stride) for each column (dim 0) or row (dim 1)
template <class F>
Value reduce(const Value &a, int dim, F f, Type t = Type::Num)
{
    if (a.r == 0 && a.c == 0) {
        Value v = Value::num(f(a.p(), 0, 1));
        v.t = t;
        return v;
    }
    const double *p = a.p();
    if (dim == 0) {
        Value out = Value::make(1, a.c, t);
        double *o = out.w();
        for (qint64 j = 0; j < a.c; ++j)
            o[j] = f(p + j * a.r, a.r, 1);
        return out;
    }
    Value out = Value::make(a.r, 1, t);
    double *o = out.w();
    for (qint64 i = 0; i < a.r; ++i)
        o[i] = f(p + i, a.c, a.r);
    return out;
}

template <class F>
Value along(const Value &a, int dim, F f)   // the same shape: cumsum, cumprod
{
    Value out = Value::make(a.r, a.c);
    double *o = out.w();
    const double *p = a.p();
    if (dim == 0) {
        for (qint64 j = 0; j < a.c; ++j)
            f(p + j * a.r, o + j * a.r, a.r, 1);
    } else {
        for (qint64 i = 0; i < a.r; ++i)
            f(p + i, o + i, a.c, a.r);
    }
    return out;
}

// ---- sizes and making matrices ----

Outs bSize(Eval &, Args &a, int nout)
{
    const Value &v = a[0];
    if (a.size() > 1) {
        const double d = wholeNumber(a[1], "size");
        return {Value::num(d == 1 ? v.r : d == 2 ? v.c : 1)};
    }
    if (nout <= 1) {
        Value out = Value::make(1, 2);
        out.w()[0] = v.r;
        out.w()[1] = v.c;
        return {out};
    }
    Outs o{Value::num(v.r), Value::num(v.c)};
    for (int k = 2; k < nout; ++k)
        o.push_back(Value::num(1));
    return o;
}

Outs bNumel(Eval &, Args &a, int) { return {Value::num(double(a[0].n()))}; }
Outs bLength(Eval &, Args &a, int) { return {Value::num(a[0].empty() ? 0 : std::max(a[0].r, a[0].c))}; }
Outs bIsempty(Eval &, Args &a, int) { return {Value::boolean(a[0].empty())}; }

Value filled(const Args &a, const char *name, double x, Type t = Type::Num)
{
    qint64 r, c;
    dims(a, 0, name, r, c);
    Value v = Value::make(r, c, t);
    if (x != 0) {
        double *d = v.w();
        std::fill(d, d + v.n(), x);
    }
    return v;
}

Outs bZeros(Eval &, Args &a, int) { return {filled(a, "zeros", 0)}; }
Outs bOnes(Eval &, Args &a, int) { return {filled(a, "ones", 1)}; }
Outs bTrue(Eval &, Args &a, int) { return {filled(a, "true", 1, Type::Bool)}; }
Outs bFalse(Eval &, Args &a, int) { return {filled(a, "false", 0, Type::Bool)}; }
Outs bPi(Eval &, Args &a, int) { return {filled(a, "pi", M_PI)}; }
Outs bE(Eval &, Args &a, int) { return {filled(a, "e", M_E)}; }
Outs bInf(Eval &, Args &a, int) { return {filled(a, "Inf", kInf)}; }
Outs bNaN(Eval &, Args &a, int) { return {filled(a, "NaN", kNaN)}; }
Outs bEps(Eval &, Args &a, int)
{
    if (a.size() == 1 && !a[0].isText()) {   // eps(x): the gap after x
        Value out = map(a[0], [](double x) { return std::nextafter(std::abs(x), kInf) - std::abs(x); });
        return {out};
    }
    return {filled(a, "eps", std::numeric_limits<double>::epsilon())};
}

Outs bEye(Eval &, Args &a, int)
{
    qint64 r, c;
    dims(a, 0, "eye", r, c);
    Value v = Value::make(r, c);
    double *d = v.w();
    for (qint64 i = 0; i < std::min(r, c); ++i)
        d[i + i * r] = 1;
    return {v};
}

Outs bRand(Eval &ev, Args &a, int)
{
    qint64 r, c;
    dims(a, 0, "rand", r, c);
    Value v = Value::make(r, c);
    double *d = v.w();
    std::uniform_real_distribution<double> u(0.0, 1.0);
    for (qint64 i = 0; i < v.n(); ++i)
        d[i] = u(ev.m.rng);
    return {v};
}

Outs bRandn(Eval &ev, Args &a, int)
{
    qint64 r, c;
    dims(a, 0, "randn", r, c);
    Value v = Value::make(r, c);
    double *d = v.w();
    std::normal_distribution<double> g(0.0, 1.0);
    for (qint64 i = 0; i < v.n(); ++i)
        d[i] = g(ev.m.rng);
    return {v};
}

Outs bRandi(Eval &ev, Args &a, int)
{
    double lo = 1, hi;
    if (a[0].n() >= 2) {
        lo = wholeNumber(Value::num(a[0][0]), "randi");
        hi = wholeNumber(Value::num(a[0][1]), "randi");
    } else {
        hi = wholeNumber(a[0], "randi");
    }
    if (hi < lo)
        fail(QCoreApplication::translate("Program", "randi needs a top number that isn't below the bottom one."));
    qint64 r, c;
    dims(a, 1, "randi", r, c);
    Value v = Value::make(r, c);
    double *d = v.w();
    std::uniform_int_distribution<long long> u((long long)lo, (long long)hi);
    for (qint64 i = 0; i < v.n(); ++i)
        d[i] = double(u(ev.m.rng));
    return {v};
}

Outs bLinspace(Eval &, Args &a, int)
{
    const double x0 = number(a[0], "linspace"), x1 = number(a[1], "linspace");
    qint64 n = 100;
    if (a.size() > 2)
        n = qint64(std::floor(std::max(0.0, std::min(number(a[2], "linspace"), 1e12))));
    Value v = Value::make(1, n);
    double *d = v.w();
    for (qint64 k = 0; k < n; ++k)
        d[k] = n == 1 ? x1 : x0 + (x1 - x0) * double(k) / double(n - 1);
    if (n > 1)
        d[n - 1] = x1;
    return {v};
}

// ---- sums and statistics ----

int dimFrom(const Args &a, size_t k, const Value &v, const char *name)
{
    return a.size() > k && !a[k].empty() ? dimArg(a[k], name) : firstDim(v);
}

Outs bSum(Eval &, Args &a, int)
{
    return {reduce(a[0], dimFrom(a, 1, a[0], "sum"), [](const double *p, qint64 n, qint64 s) {
        double t = 0;
        for (qint64 i = 0; i < n; ++i)
            t += p[i * s];
        return t;
    })};
}

Outs bProd(Eval &, Args &a, int)
{
    return {reduce(a[0], dimFrom(a, 1, a[0], "prod"), [](const double *p, qint64 n, qint64 s) {
        double t = 1;
        for (qint64 i = 0; i < n; ++i)
            t *= p[i * s];
        return t;
    })};
}

Outs bMean(Eval &, Args &a, int)
{
    return {reduce(a[0], dimFrom(a, 1, a[0], "mean"), [](const double *p, qint64 n, qint64 s) {
        if (n == 0)
            return kNaN;
        double t = 0;
        for (qint64 i = 0; i < n; ++i)
            t += p[i * s];
        return t / double(n);
    })};
}

Outs bMedian(Eval &, Args &a, int)
{
    return {reduce(a[0], dimFrom(a, 1, a[0], "median"), [](const double *p, qint64 n, qint64 s) {
        if (n == 0)
            return kNaN;
        std::vector<double> v(static_cast<size_t>(n));
        for (qint64 i = 0; i < n; ++i) {
            v[size_t(i)] = p[i * s];
            if (std::isnan(v[size_t(i)]))
                return kNaN;
        }
        std::sort(v.begin(), v.end());
        return n % 2 ? v[size_t(n / 2)] : (v[size_t(n / 2 - 1)] + v[size_t(n / 2)]) / 2;
    })};
}

Value variance(const Args &a, const char *name, bool root)
{
    const bool population = a.size() > 1 && !a[1].empty() && number(a[1], name) == 1;
    return reduce(a[0], dimFrom(a, 2, a[0], name), [&](const double *p, qint64 n, qint64 s) {
        if (n == 0)
            return kNaN;
        if (n == 1)
            return 0.0;
        double mean = 0;
        for (qint64 i = 0; i < n; ++i)
            mean += p[i * s];
        mean /= double(n);
        double t = 0;
        for (qint64 i = 0; i < n; ++i)
            t += (p[i * s] - mean) * (p[i * s] - mean);
        t /= double(population ? n : n - 1);
        return root ? std::sqrt(t) : t;
    });
}

Outs bStd(Eval &, Args &a, int) { return {variance(a, "std", true)}; }
Outs bVar(Eval &, Args &a, int) { return {variance(a, "var", false)}; }

Outs bCumsum(Eval &, Args &a, int)
{
    return {along(a[0], dimFrom(a, 1, a[0], "cumsum"), [](const double *p, double *o, qint64 n, qint64 s) {
        double t = 0;
        for (qint64 i = 0; i < n; ++i)
            o[i * s] = t += p[i * s];
    })};
}

Outs bCumprod(Eval &, Args &a, int)
{
    return {along(a[0], dimFrom(a, 1, a[0], "cumprod"), [](const double *p, double *o, qint64 n, qint64 s) {
        double t = 1;
        for (qint64 i = 0; i < n; ++i)
            o[i * s] = t *= p[i * s];
    })};
}

Outs extreme(Args &a, int nout, const char *name, bool isMax)
{
    auto better = [isMax](double x, double y) { return isMax ? x > y : x < y; };
    if (a.size() >= 2 && !a[1].empty()) {   // max(a, b)
        return {pair(a[0], a[1], name, [&](double x, double y) {
            if (std::isnan(x))
                return y;
            if (std::isnan(y))
                return x;
            return better(y, x) ? y : x;
        })};
    }
    const Value &v = a[0];
    if (v.empty())
        return {Value(), Value()};
    const int dim = a.size() >= 3 ? dimArg(a[2], name) : firstDim(v);
    Value idx;
    const qint64 groups = dim == 0 ? v.c : v.r;
    const qint64 count = dim == 0 ? v.r : v.c;
    const qint64 stride = dim == 0 ? 1 : v.r;
    Value out = dim == 0 ? Value::make(1, v.c) : Value::make(v.r, 1);
    Value where = dim == 0 ? Value::make(1, v.c) : Value::make(v.r, 1);
    double *o = out.w(), *w = where.w();
    const double *p = v.p();
    for (qint64 g = 0; g < groups; ++g) {
        const double *q = dim == 0 ? p + g * v.r : p + g;
        qint64 best = -1;
        for (qint64 i = 0; i < count; ++i) {
            const double x = q[i * stride];
            if (std::isnan(x))
                continue;
            if (best < 0 || better(x, q[best * stride]))
                best = i;
        }
        o[g] = best < 0 ? kNaN : q[best * stride];
        w[g] = best < 0 ? 1 : double(best + 1);
    }
    if (nout >= 2)
        return {out, where};
    return {out};
}

Outs bMax(Eval &, Args &a, int nout) { return extreme(a, nout, "max", true); }
Outs bMin(Eval &, Args &a, int nout) { return extreme(a, nout, "min", false); }

// ---- number by number ----

#define MAP1(NAME, EXPR)                                                                                               \
    Outs NAME(Eval &, Args &a, int) { return {map(a[0], [](double x) -> double { return EXPR; })}; }

MAP1(bAbs, std::abs(x))
MAP1(bSqrt, std::sqrt(x))
MAP1(bExp, std::exp(x))
MAP1(bLog, std::log(x))
MAP1(bLog2, std::log2(x))
MAP1(bLog10, std::log10(x))
MAP1(bSin, std::sin(x))
MAP1(bCos, std::cos(x))
MAP1(bTan, std::tan(x))
MAP1(bAsin, std::asin(x))
MAP1(bAcos, std::acos(x))
MAP1(bAtan, std::atan(x))
MAP1(bSinh, std::sinh(x))
MAP1(bCosh, std::cosh(x))
MAP1(bTanh, std::tanh(x))
MAP1(bFloor, std::floor(x))
MAP1(bCeil, std::ceil(x))
MAP1(bFix, std::trunc(x))
MAP1(bSign, std::isnan(x) ? x : double((x > 0) - (x < 0)))
#undef MAP1

Outs bRound(Eval &, Args &a, int)
{
    if (a.size() < 2)
        return {map(a[0], [](double x) { return std::round(x); })};
    const double digits = wholeNumber(a[1], "round");
    const double scale = std::pow(10.0, digits);
    Value out = Value::make(a[0].r, a[0].c);
    double *o = out.w();
    for (qint64 i = 0; i < a[0].n(); ++i)
        o[i] = std::round(a[0][i] * scale) / scale;
    return {out};
}

Outs bAtan2(Eval &, Args &a, int) { return {pair(a[0], a[1], "atan2", [](double y, double x) { return std::atan2(y, x); })}; }

Outs bMod(Eval &, Args &a, int)
{
    return {pair(a[0], a[1], "mod", [](double x, double y) {
        if (y == 0)
            return x;
        if (std::isinf(y))
            return std::isinf(x) ? kNaN : ((x == 0 || (x > 0) == (y > 0)) ? x : y);
        double r = std::fmod(x, y);
        if (r != 0 && ((r < 0) != (y < 0)))
            r += y;
        return r;
    })};
}

Outs bRem(Eval &, Args &a, int)
{
    return {pair(a[0], a[1], "rem", [](double x, double y) { return std::fmod(x, y); })};
}

Outs bNthroot(Eval &, Args &a, int)
{
    return {pair(a[0], a[1], "nthroot", [](double x, double n) {
        const bool odd = n == std::floor(n) && std::fmod(n, 2) != 0;
        if (x < 0 && !odd)
            return kNaN;
        double r = std::pow(std::abs(x), 1 / n);
        const double whole = std::round(r);   // 27 → 3, not 3.0000000000000004
        if (std::pow(whole, n) == std::abs(x))
            r = whole;
        return x < 0 ? -r : r;
    })};
}

Outs bIsnan(Eval &, Args &a, int) { return {mapBool(a[0], [](double x) { return std::isnan(x); })}; }
Outs bIsinf(Eval &, Args &a, int) { return {mapBool(a[0], [](double x) { return std::isinf(x); })}; }

// ---- reordering and finding ----

Outs bSort(Eval &, Args &a, int nout)
{
    const Value &v = a[0];
    bool descend = false;
    int dim = firstDim(v);
    for (size_t k = 1; k < a.size(); ++k) {
        if (a[k].isText()) {
            const QString mode = a[k].str().toLower();
            if (mode == QLatin1String("descend"))
                descend = true;
            else if (mode != QLatin1String("ascend"))
                fail(QCoreApplication::translate("Program", "sort can go \"ascend\" or \"descend\"."));
        } else {
            dim = dimArg(a[k], "sort");
        }
    }
    Value out = Value::make(v.r, v.c, v.t);
    Value where = Value::make(v.r, v.c);
    double *o = out.w(), *w = where.w();
    const double *p = v.p();
    const qint64 groups = dim == 0 ? v.c : v.r;
    const qint64 count = dim == 0 ? v.r : v.c;
    const qint64 stride = dim == 0 ? 1 : v.r;
    std::vector<qint64> order(static_cast<size_t>(count));
    for (qint64 g = 0; g < groups; ++g) {
        const qint64 base = dim == 0 ? g * v.r : g;
        std::iota(order.begin(), order.end(), 0);
        std::stable_sort(order.begin(), order.end(), [&](qint64 i, qint64 j) {
            const double x = p[base + i * stride], y = p[base + j * stride];
            if (std::isnan(x) || std::isnan(y))   // NaN last going up, first going down
                return descend ? (std::isnan(x) && !std::isnan(y)) : (!std::isnan(x) && std::isnan(y));
            return descend ? x > y : x < y;
        });
        for (qint64 i = 0; i < count; ++i) {
            o[base + i * stride] = p[base + order[size_t(i)] * stride];
            w[base + i * stride] = double(order[size_t(i)] + 1);
        }
    }
    if (nout >= 2)
        return {out, where};
    return {out};
}

Outs bFind(Eval &, Args &a, int nout)
{
    const Value &v = a[0];
    qint64 limit = std::numeric_limits<qint64>::max();
    if (a.size() > 1)
        limit = sizeOf(a[1], "find");
    std::vector<double> hits;
    for (qint64 i = 0; i < v.n() && qint64(hits.size()) < limit; ++i)
        if (v[i] != 0)
            hits.push_back(double(i));
    const qint64 n = qint64(hits.size());
    const bool row = v.r == 1 && v.c != 1;
    auto shaped = [&](auto f) {
        Value out = row ? Value::make(1, n) : Value::make(n, 1);
        double *o = out.w();
        for (qint64 k = 0; k < n; ++k)
            o[k] = f(qint64(hits[size_t(k)]));
        return out;
    };
    if (nout >= 2) {
        const qint64 r = std::max(v.r, 1);
        return {shaped([&](qint64 i) { return double(i % r + 1); }), shaped([&](qint64 i) { return double(i / r + 1); })};
    }
    return {shaped([](qint64 i) { return double(i + 1); })};
}

Outs bAny(Eval &, Args &a, int)
{
    const Value &v = a[0];
    if (v.empty() && a.size() < 2)
        return {Value::boolean(false)};
    return {reduce(v, dimFrom(a, 1, v, "any"), [](const double *p, qint64 n, qint64 s) {
        for (qint64 i = 0; i < n; ++i)
            if (p[i * s] != 0 && !std::isnan(p[i * s]))
                return 1.0;
        return 0.0;
    }, Type::Bool)};
}

Outs bAll(Eval &, Args &a, int)
{
    const Value &v = a[0];
    if (v.empty() && a.size() < 2)
        return {Value::boolean(true)};
    return {reduce(v, dimFrom(a, 1, v, "all"), [](const double *p, qint64 n, qint64 s) {
        for (qint64 i = 0; i < n; ++i)
            if (p[i * s] == 0)
                return 0.0;
        return 1.0;
    }, Type::Bool)};
}

Outs bReshape(Eval &, Args &a, int)
{
    const Value &v = a[0];
    double r = -1, c = -1;
    if (a.size() == 2) {
        if (a[1].n() != 2)
            fail(QCoreApplication::translate("Program", "reshape needs the new rows and columns, like reshape(A, 2, 3)."));
        r = a[1][0];
        c = a[1][1];
    } else {
        if (!a[1].empty())
            r = wholeNumber(a[1], "reshape");
        if (a.size() > 2 && !a[2].empty())
            c = wholeNumber(a[2], "reshape");
    }
    const double n = double(v.n());
    if (r < 0 && c > 0)
        r = n / c;
    if (c < 0 && r > 0)
        c = n / r;
    if (r < 0 || c < 0 || r != std::floor(r) || c != std::floor(c) || r * c != n)
        fail(QCoreApplication::translate("Program", "reshape can't turn %1 numbers into %2×%3.")
                 .arg(v.n())
                 .arg(r < 0 ? QStringLiteral("?") : plainNumber(r))
                 .arg(c < 0 ? QStringLiteral("?") : plainNumber(c)));
    Value out = v;
    out.reshape(int(r), int(c));
    return {out};
}

Outs bRepmat(Eval &ev, Args &a, int)
{
    const Value &v = a[0];
    qint64 m, n;
    dims(a, 1, "repmat", m, n);
    Value out = Value::make(v.r * m, v.c * n, v.t);
    double *o = out.w();
    const qint64 R = out.r;
    for (qint64 bj = 0; bj < n; ++bj) {
        ev.tick();
        for (qint64 j = 0; j < v.c; ++j)
            for (qint64 bi = 0; bi < m; ++bi)
                std::memcpy(o + (bj * v.c + j) * R + bi * v.r, v.p() + j * v.r, size_t(v.r) * sizeof(double));
    }
    return {out};
}

Outs bFliplr(Eval &, Args &a, int)
{
    const Value &v = a[0];
    Value out = Value::make(v.r, v.c, v.t);
    double *o = out.w();
    for (qint64 j = 0; j < v.c; ++j)
        for (qint64 i = 0; i < v.r; ++i)
            o[i + j * v.r] = v.at(i, v.c - 1 - j);
    return {out};
}

Outs bFlipud(Eval &, Args &a, int)
{
    const Value &v = a[0];
    Value out = Value::make(v.r, v.c, v.t);
    double *o = out.w();
    for (qint64 j = 0; j < v.c; ++j)
        for (qint64 i = 0; i < v.r; ++i)
            o[i + j * v.r] = v.at(v.r - 1 - i, j);
    return {out};
}

Outs bDiff(Eval &, Args &a, int)
{
    Value v = a[0];
    const qint64 times = a.size() > 1 ? sizeOf(a[1], "diff") : 1;
    for (qint64 t = 0; t < times; ++t) {
        const int dim = firstDim(v);
        if (dim == 0) {
            const int r = std::max(v.r - 1, 0);
            Value out = Value::make(r, v.c);
            double *o = out.w();
            for (qint64 j = 0; j < v.c; ++j)
                for (qint64 i = 0; i < r; ++i)
                    o[i + j * r] = v.at(i + 1, j) - v.at(i, j);
            v = out;
        } else {
            const int c = std::max(v.c - 1, 0);
            Value out = Value::make(v.r, c);
            double *o = out.w();
            for (qint64 j = 0; j < c; ++j)
                for (qint64 i = 0; i < v.r; ++i)
                    o[i + j * v.r] = v.at(i, j + 1) - v.at(i, j);
            v = out;
        }
    }
    v.t = Type::Num;
    return {v};
}

// ---- linear algebra ----

Outs bDot(Eval &, Args &a, int)
{
    const Value &x = a[0], &y = a[1];
    if (x.n() != y.n())
        fail(QCoreApplication::translate("Program", "dot needs two lists of the same length, but they have %1 and %2 numbers.")
                 .arg(x.n())
                 .arg(y.n()));
    if (x.vector() && y.vector()) {
        double t = 0;
        for (qint64 i = 0; i < x.n(); ++i)
            t += x[i] * y[i];
        return {Value::num(t)};
    }
    if (x.r != y.r)
        fail(QCoreApplication::translate("Program", "%1 was given %2 and %3, which aren't the same size.")
                 .arg(fn("dot"), sizeText(x), sizeText(y)));
    Value out = Value::make(1, x.c);
    for (qint64 j = 0; j < x.c; ++j) {
        double t = 0;
        for (qint64 i = 0; i < x.r; ++i)
            t += x.at(i, j) * y.at(i, j);
        out.w()[j] = t;
    }
    return {out};
}

Outs bCross(Eval &, Args &a, int)
{
    const Value &x = a[0], &y = a[1];
    if (x.n() != 3 || y.n() != 3)
        fail(QCoreApplication::translate("Program", "cross needs two lists of 3 numbers."));
    Value out = Value::make(x.r, x.c);
    double *o = out.w();
    o[0] = x[1] * y[2] - x[2] * y[1];
    o[1] = x[2] * y[0] - x[0] * y[2];
    o[2] = x[0] * y[1] - x[1] * y[0];
    return {out};
}

// the eigenvalues of a symmetric matrix (Jacobi)
std::vector<double> symmetricEigen(Eval &ev, std::vector<double> m, qint64 n)
{
    for (int sweep = 0; sweep < 60; ++sweep) {
        ev.tick();
        double off = 0;
        for (qint64 j = 0; j < n; ++j)
            for (qint64 i = 0; i < n; ++i)
                if (i != j)
                    off += m[size_t(i + j * n)] * m[size_t(i + j * n)];
        if (off < 1e-30)
            break;
        for (qint64 p = 0; p < n; ++p) {
            for (qint64 q = p + 1; q < n; ++q) {
                const double apq = m[size_t(p + q * n)];
                if (apq == 0)
                    continue;
                const double app = m[size_t(p + p * n)], aqq = m[size_t(q + q * n)];
                const double theta = (aqq - app) / (2 * apq);
                const double t = (theta >= 0 ? 1 : -1) / (std::abs(theta) + std::sqrt(theta * theta + 1));
                const double c = 1 / std::sqrt(t * t + 1), s = t * c;
                for (qint64 k = 0; k < n; ++k) {
                    const double mkp = m[size_t(k + p * n)], mkq = m[size_t(k + q * n)];
                    m[size_t(k + p * n)] = c * mkp - s * mkq;
                    m[size_t(k + q * n)] = s * mkp + c * mkq;
                }
                for (qint64 k = 0; k < n; ++k) {
                    const double mpk = m[size_t(p + k * n)], mqk = m[size_t(q + k * n)];
                    m[size_t(p + k * n)] = c * mpk - s * mqk;
                    m[size_t(q + k * n)] = s * mpk + c * mqk;
                }
            }
        }
    }
    std::vector<double> d(static_cast<size_t>(n));
    for (qint64 i = 0; i < n; ++i)
        d[size_t(i)] = m[size_t(i + i * n)];
    return d;
}

Outs bNorm(Eval &ev, Args &a, int)
{
    const Value &v = a[0];
    double p = 2;
    bool fro = false;
    if (a.size() > 1) {
        if (a[1].isText()) {
            const QString s = a[1].str().toLower();
            if (s == QLatin1String("fro"))
                fro = true;
            else if (s == QLatin1String("inf"))
                p = kInf;
            else
                fail(QCoreApplication::translate("Program", "norm knows 1, 2, Inf and \"fro\"."));
        } else {
            p = number(a[1], "norm");
        }
    }
    if (v.empty())
        return {Value::num(0)};
    if (v.vector() || fro) {
        if (fro || p == 2) {
            double t = 0;
            for (qint64 i = 0; i < v.n(); ++i)
                t = std::hypot(t, v[i]);
            return {Value::num(t)};
        }
        double t = 0;
        if (std::isinf(p)) {
            t = p > 0 ? 0 : kInf;
            for (qint64 i = 0; i < v.n(); ++i)
                t = p > 0 ? std::max(t, std::abs(v[i])) : std::min(t, std::abs(v[i]));
            return {Value::num(t)};
        }
        for (qint64 i = 0; i < v.n(); ++i)
            t += std::pow(std::abs(v[i]), p);
        return {Value::num(std::pow(t, 1 / p))};
    }
    if (p == 1 || std::isinf(p)) {
        double best = 0;
        const qint64 groups = p == 1 ? v.c : v.r;
        for (qint64 g = 0; g < groups; ++g) {
            double t = 0;
            for (qint64 k = 0; k < (p == 1 ? v.r : v.c); ++k)
                t += std::abs(p == 1 ? v.at(k, g) : v.at(g, k));
            best = std::max(best, t);
        }
        return {Value::num(best)};
    }
    if (p != 2)
        fail(QCoreApplication::translate("Program", "norm knows 1, 2, Inf and \"fro\"."));
    const Value ata = matmul(ev, transposed(v), v);
    const std::vector<double> eig = symmetricEigen(ev, std::vector<double>(ata.p(), ata.p() + ata.n()), ata.r);
    double top = 0;
    for (double x : eig)
        top = std::max(top, x);
    return {Value::num(std::sqrt(top))};
}

void needSquare(const Value &v, const char *name)
{
    if (v.r != v.c)
        fail(QCoreApplication::translate("Program", "%1 needs a square matrix, but this one is %2.").arg(fn(name), sizeText(v)));
}

Outs bInv(Eval &ev, Args &a, int)
{
    needSquare(a[0], "inv");
    return {inverse(ev, a[0])};
}

Outs bDet(Eval &ev, Args &a, int)
{
    needSquare(a[0], "det");
    return {Value::num(determinant(ev, a[0]))};
}

Outs bTrace(Eval &, Args &a, int)
{
    needSquare(a[0], "trace");
    double t = 0;
    for (qint64 i = 0; i < a[0].r; ++i)
        t += a[0].at(i, i);
    return {Value::num(t)};
}

Outs bTranspose(Eval &, Args &a, int) { return {transposed(a[0])}; }

Outs bKron(Eval &ev, Args &a, int)
{
    const Value &x = a[0], &y = a[1];
    Value out = Value::make(qint64(x.r) * y.r, qint64(x.c) * y.c);
    double *o = out.w();
    const qint64 R = out.r;
    for (qint64 j = 0; j < x.c; ++j) {
        ev.tick();
        for (qint64 i = 0; i < x.r; ++i) {
            const double f = x.at(i, j);
            for (qint64 q = 0; q < y.c; ++q)
                for (qint64 p = 0; p < y.r; ++p)
                    o[(i * y.r + p) + (j * y.c + q) * R] = f * y.at(p, q);
        }
    }
    return {out};
}

// ---- whole numbers ----

using u64 = unsigned long long;
u64 mulmod(u64 a, u64 b, u64 m) { return u64((unsigned __int128)a * b % m); }
u64 powmod(u64 b, u64 e, u64 m)
{
    u64 r = 1;
    b %= m;
    while (e) {
        if (e & 1)
            r = mulmod(r, b, m);
        b = mulmod(b, b, m);
        e >>= 1;
    }
    return r;
}

bool prime(double x)
{
    if (!(x >= 2) || x != std::floor(x) || x > 1.8e19)
        return false;
    const u64 n = u64(x);
    for (u64 p : {2ull, 3ull, 5ull, 7ull, 11ull, 13ull, 17ull, 19ull, 23ull, 29ull, 31ull, 37ull}) {
        if (n % p == 0)
            return n == p;
    }
    u64 d = n - 1;
    int s = 0;
    while ((d & 1) == 0) {
        d >>= 1;
        ++s;
    }
    for (u64 a : {2ull, 3ull, 5ull, 7ull, 11ull, 13ull, 17ull, 19ull, 23ull, 29ull, 31ull, 37ull}) {
        u64 x2 = powmod(a, d, n);
        if (x2 == 1 || x2 == n - 1)
            continue;
        bool composite = true;
        for (int r = 1; r < s; ++r) {
            x2 = mulmod(x2, x2, n);
            if (x2 == n - 1) {
                composite = false;
                break;
            }
        }
        if (composite)
            return false;
    }
    return true;
}

Outs bIsprime(Eval &, Args &a, int) { return {mapBool(a[0], prime)}; }

Outs bPrimes(Eval &ev, Args &a, int)
{
    const double top = std::floor(number(a[0], "primes"));
    if (top < 2)
        return {Value::make(1, 0)};
    if (top > 3e7)
        checkSize(qint64(top / (std::log(top) - 1.1)));
    const qint64 n = qint64(top);
    std::vector<bool> composite(size_t(n) + 1, false);
    std::vector<double> found;
    for (qint64 k = 2; k <= n; ++k) {
        if (composite[size_t(k)])
            continue;
        found.push_back(double(k));
        if ((found.size() & 1023) == 0)
            ev.tick();
        if (k <= n / k)
            for (qint64 m = k * k; m <= n; m += k)
                composite[size_t(m)] = true;
    }
    return {Value::row(found)};
}

Outs bFactorial(Eval &, Args &a, int)
{
    return {map(a[0], [](double x) -> double {
        if (!(x >= 0) || x != std::floor(x))
            fail(QCoreApplication::translate("Program", "factorial works with whole numbers from 0 up."));
        return x > 170 ? kInf : std::round(std::tgamma(x + 1));
    })};
}

Outs bNchoosek(Eval &, Args &a, int)
{
    if (!a[0].scalar() || !a[1].scalar())
        fail(QCoreApplication::translate("Program", "nchoosek needs two single numbers, like nchoosek(5, 2)."));
    const double n = a[0][0], k0 = a[1][0];
    if (!(n >= 0) || !(k0 >= 0) || n != std::floor(n) || k0 != std::floor(k0))
        fail(QCoreApplication::translate("Program", "nchoosek works with whole numbers from 0 up."));
    if (k0 > n)
        return {Value::num(0)};
    const double k = std::min(k0, n - k0);
    double r = 1;
    for (double i = 1; i <= k; ++i)
        r = r * (n - k + i) / i;
    return {Value::num(std::round(r))};
}

double gcdOf(double x, double y)
{
    if (x != std::floor(x) || y != std::floor(y))
        fail(QCoreApplication::translate("Program", "gcd and lcm work with whole numbers only."));
    x = std::abs(x);
    y = std::abs(y);
    while (y != 0) {
        const double t = std::fmod(x, y);
        x = y;
        y = t;
    }
    return x;
}

Outs bGcd(Eval &, Args &a, int) { return {pair(a[0], a[1], "gcd", gcdOf)}; }
Outs bLcm(Eval &, Args &a, int)
{
    return {pair(a[0], a[1], "lcm", [](double x, double y) {
        const double g = gcdOf(x, y);
        return g == 0 ? 0 : std::abs(x / g * y);
    })};
}

// ---- text and output ----

Outs bDisp(Eval &ev, Args &a, int)
{
    const Value &v = a[0];
    if (v.isText()) {
        if (v.r == 0)
            ev.print(QString());
        for (int i = 0; i < v.r; ++i)
            ev.print(v.rowText(i));
    } else if (v.empty()) {
    } else if (v.scalar()) {
        ev.print(scalarText(v[0], ev.m.longFormat));
    } else {
        for (const QString &row : matrixRows(v, ev.m.longFormat))
            ev.print(row);
    }
    return {};
}

void needFormat(const Value &v, const char *name)
{
    if (!v.isText())
        fail(QCoreApplication::translate("Program", "%1 needs its pattern as text first, like %1(\"%d apples\", n).").arg(fn(name)));
}

Outs bPrintf(Eval &ev, Args &a, int)
{
    needFormat(a[0], "printf");
    ev.write(formatText(a[0].str(), a, 1));
    return {};
}

Outs bFprintf(Eval &ev, Args &a, int)
{
    size_t from = 0;
    if (a.size() > 1 && !a[0].isText() && a[0].scalar() && (a[0][0] == 1 || a[0][0] == 2))
        from = 1;   // fprintf(1, …): on the screen
    needFormat(a[from], "fprintf");
    ev.write(formatText(a[from].str(), a, from + 1));
    return {};
}

Outs bSprintf(Eval &, Args &a, int)
{
    needFormat(a[0], "sprintf");
    return {Value::text(formatText(a[0].str(), a, 1))};
}

Outs bNum2str(Eval &, Args &a, int)
{
    const QString s = num2str(a[0], a);
    if (!s.contains(QLatin1Char('\n')))
        return {Value::text(s)};
    // several rows: a block of text, as wide as the widest
    const QStringList lines = s.split(QLatin1Char('\n'));
    int width = 0;
    for (const QString &l : lines)
        width = std::max(width, int(l.size()));
    std::vector<Value> rows;
    for (const QString &l : lines)
        rows.push_back(Value::text(l.leftJustified(width)));
    return {vcat(rows, nullptr)};
}

Outs bMat2str(Eval &, Args &a, int)
{
    const int precision = a.size() > 1 ? std::clamp(int(number(a[1], "mat2str")), 1, 17) : 15;
    return {Value::text(mat2str(a[0], precision))};
}

Outs bIsnumeric(Eval &, Args &a, int) { return {Value::boolean(a[0].t == Type::Num)}; }
Outs bIschar(Eval &, Args &a, int) { return {Value::boolean(a[0].isText())}; }
Outs bIslogical(Eval &, Args &a, int) { return {Value::boolean(a[0].isBool())}; }

QString asText(const Value &v)
{
    if (v.isText())
        return v.str();
    Value t = v;
    t.t = Type::Char;
    return t.str();
}

Outs bStrcat(Eval &, Args &a, int)
{
    QString s;
    for (const Value &v : a)
        s += asText(v);
    return {Value::text(s)};
}

Outs bUpper(Eval &, Args &a, int) { return {a[0].isText() ? Value::text(a[0].str().toUpper()) : a[0]}; }
Outs bLower(Eval &, Args &a, int) { return {a[0].isText() ? Value::text(a[0].str().toLower()) : a[0]}; }

Outs bChar(Eval &, Args &a, int)
{
    Value v = a[0];
    v.t = Type::Char;
    return {v};
}

Outs bDouble(Eval &, Args &a, int)
{
    Value v = a[0];
    v.t = Type::Num;
    return {v};
}

bool same(const Value &x, const Value &y)
{
    if (x.r != y.r || x.c != y.c)
        return false;
    for (qint64 i = 0; i < x.n(); ++i)
        if (x[i] != y[i])
            return false;
    return true;
}

Outs bIsequal(Eval &, Args &a, int)
{
    for (size_t k = 1; k < a.size(); ++k)
        if (!same(a[0], a[k]))
            return {Value::boolean(false)};
    return {Value::boolean(true)};
}

Outs bStrcmp(Eval &, Args &a, int) { return {Value::boolean(a[0].isText() && a[1].isText() && same(a[0], a[1]))}; }

Outs bError(Eval &, Args &a, int)
{
    QString message = a[0].isText() ? a[0].str() : plainNumber(number(a[0], "error"));
    if (a.size() > 1 && a[0].isText())
        message = formatText(message, a, 1);
    fail(message);
}

Outs bWarning(Eval &ev, Args &a, int)
{
    QString message = asText(a[0]);
    if (a.size() > 1)
        message = formatText(message, a, 1);
    ev.warn(QCoreApplication::translate("Program", "Warning: %1").arg(message));
    return {};
}

Outs bClc(Eval &ev, Args &, int)
{
    ev.m.out.clear();
    ev.m.partial.clear();
    ev.m.outFull = false;
    return {};
}

Outs bClear(Eval &ev, Args &a, int)
{
    if (a.empty()) {
        ev.sc->vars.clear();
        return {};
    }
    for (const Value &v : a) {
        const QString name = asText(v);
        if (name == QLatin1String("all") || name == QLatin1String("-all") || name == QLatin1String("variables")
            || name == QLatin1String("-v")) {
            ev.sc->vars.clear();
            continue;
        }
        if (name.contains(QLatin1Char('*')) || name.contains(QLatin1Char('?'))) {
            const QRegularExpression re(QRegularExpression::wildcardToRegularExpression(name));
            for (auto it = ev.sc->vars.begin(); it != ev.sc->vars.end();) {
                if (re.match(ev.name(it.key())).hasMatch())
                    it = ev.sc->vars.erase(it);
                else
                    ++it;
            }
            continue;
        }
        auto id = ev.m.names.ids.constFind(name);
        if (id != ev.m.names.ids.cend())
            ev.sc->vars.remove(*id);
    }
    return {};
}

Outs bFormat(Eval &ev, Args &a, int)
{
    const QString mode = a.empty() ? QStringLiteral("short") : asText(a[0]).toLower();
    if (mode == QLatin1String("long"))
        ev.m.longFormat = true;
    else if (mode == QLatin1String("short"))
        ev.m.longFormat = false;
    else
        fail(QCoreApplication::translate("Program", "format can be short or long."));
    return {};
}

const Builtin kBuiltins[] = {
    {"size", 1, 2, bSize},
    {"numel", 1, 1, bNumel},
    {"length", 1, 1, bLength},
    {"isempty", 1, 1, bIsempty},
    {"zeros", 0, 3, bZeros},
    {"ones", 0, 3, bOnes},
    {"eye", 0, 2, bEye},
    {"rand", 0, 2, bRand},
    {"randn", 0, 2, bRandn},
    {"randi", 1, 3, bRandi},
    {"true", 0, 2, bTrue},
    {"false", 0, 2, bFalse},
    {"pi", 0, 2, bPi},
    {"e", 0, 2, bE},
    {"Inf", 0, 2, bInf},
    {"inf", 0, 2, bInf},
    {"NaN", 0, 2, bNaN},
    {"nan", 0, 2, bNaN},
    {"eps", 0, 2, bEps},
    {"linspace", 2, 3, bLinspace},
    {"sum", 1, 2, bSum},
    {"prod", 1, 2, bProd},
    {"cumsum", 1, 2, bCumsum},
    {"cumprod", 1, 2, bCumprod},
    {"mean", 1, 2, bMean},
    {"median", 1, 2, bMedian},
    {"std", 1, 3, bStd},
    {"var", 1, 3, bVar},
    {"max", 1, 3, bMax},
    {"min", 1, 3, bMin},
    {"abs", 1, 1, bAbs},
    {"sqrt", 1, 1, bSqrt},
    {"exp", 1, 1, bExp},
    {"log", 1, 1, bLog},
    {"log2", 1, 1, bLog2},
    {"log10", 1, 1, bLog10},
    {"sin", 1, 1, bSin},
    {"cos", 1, 1, bCos},
    {"tan", 1, 1, bTan},
    {"asin", 1, 1, bAsin},
    {"acos", 1, 1, bAcos},
    {"atan", 1, 1, bAtan},
    {"atan2", 2, 2, bAtan2},
    {"sinh", 1, 1, bSinh},
    {"cosh", 1, 1, bCosh},
    {"tanh", 1, 1, bTanh},
    {"floor", 1, 1, bFloor},
    {"ceil", 1, 1, bCeil},
    {"round", 1, 2, bRound},
    {"fix", 1, 1, bFix},
    {"mod", 2, 2, bMod},
    {"rem", 2, 2, bRem},
    {"sign", 1, 1, bSign},
    {"nthroot", 2, 2, bNthroot},
    {"isnan", 1, 1, bIsnan},
    {"isinf", 1, 1, bIsinf},
    {"sort", 1, 3, bSort},
    {"find", 1, 2, bFind},
    {"any", 1, 2, bAny},
    {"all", 1, 2, bAll},
    {"reshape", 2, 3, bReshape},
    {"repmat", 2, 3, bRepmat},
    {"fliplr", 1, 1, bFliplr},
    {"flipud", 1, 1, bFlipud},
    {"diff", 1, 2, bDiff},
    {"dot", 2, 2, bDot},
    {"cross", 2, 2, bCross},
    {"norm", 1, 2, bNorm},
    {"inv", 1, 1, bInv},
    {"det", 1, 1, bDet},
    {"trace", 1, 1, bTrace},
    {"transpose", 1, 1, bTranspose},
    {"kron", 2, 2, bKron},
    {"isprime", 1, 1, bIsprime},
    {"primes", 1, 1, bPrimes},
    {"factorial", 1, 1, bFactorial},
    {"nchoosek", 2, 2, bNchoosek},
    {"gcd", 2, 2, bGcd},
    {"lcm", 2, 2, bLcm},
    {"disp", 1, 1, bDisp},
    {"printf", 1, -1, bPrintf},
    {"fprintf", 1, -1, bFprintf},
    {"sprintf", 1, -1, bSprintf},
    {"num2str", 1, 2, bNum2str},
    {"mat2str", 1, 2, bMat2str},
    {"isnumeric", 1, 1, bIsnumeric},
    {"ischar", 1, 1, bIschar},
    {"islogical", 1, 1, bIslogical},
    {"strcat", 1, -1, bStrcat},
    {"upper", 1, 1, bUpper},
    {"lower", 1, 1, bLower},
    {"char", 1, 1, bChar},
    {"double", 1, 1, bDouble},
    {"isequal", 2, -1, bIsequal},
    {"strcmp", 2, 2, bStrcmp},
    {"error", 1, -1, bError},
    {"warning", 1, -1, bWarning},
    {"clc", 0, 0, bClc},
    {"clear", 0, -1, bClear},
    {"format", 0, 1, bFormat},
};

} // namespace

const Builtin *findBuiltin(const QString &name)
{
    static const QHash<QString, const Builtin *> table = [] {
        QHash<QString, const Builtin *> t;
        for (const Builtin &b : kBuiltins)
            t.insert(QLatin1String(b.name), &b);
        for (int i = 0; i < kFigureBuiltinCount; ++i)
            t.insert(QLatin1String(kFigureBuiltins[i].name), &kFigureBuiltins[i]);
        return t;
    }();
    return table.value(name);
}

} // namespace calclang
