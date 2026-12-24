// Values and their storage: the limits on how many numbers a program holds.
#include "internal.h"

#include <climits>

namespace calclang {

thread_local Budget *tBudget = nullptr;

void fail(const QString &message)
{
    Error e;
    e.message = message;
    throw e;
}

static void failTooBig(double count)
{
    fail(QCoreApplication::translate("Program", "That needs %1 numbers in one matrix, but the most is 10 million.")
             .arg(QString::number(count, 'f', 0)));
}

void checkSize(qint64 count)
{
    if (count > kMaxOne)
        failTooBig(double(count));
}

static void checkAll(Budget *b, qint64 more)
{
    if (b && b->live + b->plotted + more > kMaxAll)
        fail(QCoreApplication::translate("Program", "That needs more numbers than a program may hold in all (50 million)."));
}

Buf::Buf(qint64 n) : budget(tBudget)
{
    checkSize(n);
    checkAll(budget, n);
    d.resize(size_t(n));
    if (budget)
        budget->live += n;
}

Buf::Buf(const Buf &other) : budget(tBudget ? tBudget : other.budget)
{
    checkAll(budget, qint64(other.d.size()));
    d = other.d;
    if (budget)
        budget->live += qint64(d.size());
}

Buf::~Buf()
{
    if (budget)
        budget->live -= qint64(d.size());
}

void Buf::resize(qint64 n)
{
    const qint64 old = qint64(d.size());
    if (n > old) {
        checkSize(n);
        checkAll(budget, n - old);
    }
    d.resize(size_t(n));
    if (budget)
        budget->live += n - old;
}

Value Value::make(qint64 rows, qint64 cols, Type type)
{
    rows = std::max<qint64>(rows, 0);
    cols = std::max<qint64>(cols, 0);
    const double count = double(rows) * double(cols);
    if (count > kMaxOne || rows > kMaxOne || cols > kMaxOne)
        failTooBig(std::max(count, double(std::max(rows, cols))));
    Value v;
    v.r = int(rows);
    v.c = int(cols);
    v.t = type;
    if (count > 1)
        v.b = std::make_shared<Buf>(qint64(count));
    return v;
}

Value Value::text(const QString &s)
{
    const QList<uint> codes = s.toUcs4();
    Value v = make(1, codes.size(), Type::Char);
    double *d = v.w();
    for (qsizetype i = 0; i < codes.size(); ++i)
        d[i] = codes[i];
    return v;
}

Value Value::row(const std::vector<double> &xs, Type type)
{
    Value v = make(1, qint64(xs.size()), type);
    if (!xs.empty())
        std::copy(xs.begin(), xs.end(), v.w());
    return v;
}

double *Value::w()
{
    if (b && b.use_count() > 1)
        b = std::make_shared<Buf>(*b);
    return b ? b->d.data() : &s;
}

static QString codesToText(const double *d, qint64 n, qint64 stride)
{
    std::u32string out;
    out.reserve(size_t(n));
    for (qint64 i = 0; i < n; ++i) {
        const double x = d[i * stride];
        if (x >= 0 && x <= 0x10FFFF && x == std::floor(x) && !(x >= 0xD800 && x <= 0xDFFF))
            out.push_back(char32_t(x));
        else
            out.push_back(U'?');
    }
    return QString::fromUcs4(out.data(), qsizetype(out.size()));
}

QString Value::rowText(int row) const
{
    if (row < 0 || row >= r)
        return {};
    return codesToText(p() + row, c, r);
}

QString Value::str() const
{
    if (r <= 1)
        return codesToText(p(), n(), 1);
    QStringList rows;
    for (int i = 0; i < r; ++i)
        rows << rowText(i);
    return rows.join(QLatin1Char('\n'));
}

void Value::grow(int rows, int cols)
{
    const qint64 n0 = n();
    const double count = double(rows) * double(cols);
    if (count > kMaxOne)
        failTooBig(count);
    const qint64 n1 = qint64(count);
    if (n1 <= 1) {
        if (n0 == 0)
            s = 0;
        r = rows, c = cols;
        return;
    }
    if (!b) {
        auto nb = std::make_shared<Buf>(n1);
        if (n0 == 1)
            nb->d[0] = s;
        b = nb;
        s = 0;
    } else {
        w();
        b->resize(n1);
    }
    r = rows, c = cols;
}

int Names::intern(const QString &name)
{
    auto it = ids.constFind(name);
    if (it != ids.cend())
        return *it;
    const int id = int(list.size());
    ids.insert(name, id);
    list << name;
    return id;
}

QString snippet(const Node *n)
{
    if (!n || !n->src || n->e <= n->b)
        return {};
    QString t = n->src->mid(n->b, n->e - n->b).simplified();
    if (t.size() > 32)
        t = t.left(31) + QStringLiteral("…");
    return t;
}

const char *opText(int op)
{
    switch (op) {
    case OAdd: return "+";
    case OSub: return "-";
    case OMul: return "*";
    case ODiv: return "/";
    case OLDiv: return "\\";
    case OPow: return "^";
    case OEMul: return ".*";
    case OEDiv: return "./";
    case OELDiv: return ".\\";
    case OEPow: return ".^";
    case OLt: return "<";
    case OLe: return "<=";
    case OGt: return ">";
    case OGe: return ">=";
    case OEq: return "==";
    case ONe: return "~=";
    case OAnd: return "&";
    case OOr: return "|";
    case ONeg: return "-";
    case OPlus: return "+";
    case ONot: return "~";
    case OTrans: return "'";
    }
    return "?";
}

// The same numbers from rand() on every run, so a program gives the same
// answers each time it runs.
static constexpr quint64 kSeed = 5489u;

Machine::Machine()
{
    rng.seed(kSeed);
    ansId = names.intern(QStringLiteral("ans"));
    narginId = names.intern(QStringLiteral("nargin"));
    nargoutId = names.intern(QStringLiteral("nargout"));
}

void Machine::reset()
{
    workspace.vars.clear();
    functions.clear();
    figures.clear();
    autoDash.clear();
    current = -1;
    hold = false;
    longFormat = false;
    budget.plotted = 0;
    rng.seed(kSeed);
}

} // namespace calclang
