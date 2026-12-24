// libqalculate first: Qt's signals/slots/emit macros must not reach its headers.
#include <libqalculate/qalculate.h>
#include "language.h"

#include "worker.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>
#include <QRegularExpression>
#include <QTimeZone>
#include <algorithm>
#include <cmath>
#include <set>

namespace
{
constexpr int LineTimeout = 1500;     // ms for one worksheet line or sum
constexpr int SolveTimeout = 4000;

QString tr(const char *text) { return QCoreApplication::translate("Calculator", text); }
std::string str(const QString &s) { return s.toStdString(); }
QString qstr(const std::string &s) { return QString::fromStdString(s); }

// ---- text in -----------------------------------------------------------------

// Typed or pasted signs to what libqalculate reads, and digit-group commas away.
QString normalise(QString s)
{
    s.replace(QChar(0x2212), u'-');   // − minus
    s.replace(QChar(0x2013), u'-');   // – en dash
    s.replace(QChar(0x00D7), u'*');   // ×
    s.replace(QChar(0x00B7), u'*');   // ·
    s.replace(QChar(0x22C5), u'*');   // ⋅
    s.replace(QChar(0x00F7), u'/');   // ÷
    s.replace(QChar(0x2215), u'/');   // ∕
    s.replace(QChar(0x00A0), u' ');
    s.replace(QChar(0x2009), u' ');
    s.replace(QChar(0x202F), u' ');
    // 1,240.50 → 1240.50 (only commas between groups of three digits)
    static const QRegularExpression groups(QStringLiteral(R"((?<![\w.,])\d{1,3}(?:,\d{3})+(?![\d,]))"));
    QString out;
    qsizetype last = 0;
    for (auto it = groups.globalMatch(s); it.hasNext();) {
        const auto m = it.next();
        out += s.mid(last, m.capturedStart() - last) + m.captured().remove(u',');
        last = m.capturedEnd();
    }
    return out + s.mid(last);
}

// Natural input: "15% of 240", "3 ft in cm", "solve x^2 = 2", "factor x^2 − 1"
QString prepare(const QString &text)
{
    QString s = normalise(text).trimmed();
    if (s.endsWith(u'=') && !s.endsWith(QStringLiteral("==")) && !s.endsWith(QStringLiteral("<=")) && !s.endsWith(QStringLiteral(">=")))
        s.chop(1);
    static const QRegularExpression solveWord(QStringLiteral(R"(^solve\s+(?!\())"), QRegularExpression::CaseInsensitiveOption);
    s.remove(solveWord);
    static const QRegularExpression verb(QStringLiteral(R"(^(factor|expand|simplify|integrate|diff|derivative)\s+(?!\()(.+)$)"),
                                         QRegularExpression::CaseInsensitiveOption);
    if (const auto m = verb.match(s); m.hasMatch()) {
        QString name = m.captured(1).toLower();
        if (name == QLatin1String("derivative")) name = QStringLiteral("diff");
        s = name + u'(' + m.captured(2) + u')';
    }
    static const QRegularExpression percentOf(QStringLiteral(R"((\d+(?:\.\d+)?)\s*%\s*of\s+)"), QRegularExpression::CaseInsensitiveOption);
    s.replace(percentOf, QStringLiteral("\\1% * "));
    static const QRegularExpression inTo(QStringLiteral(R"(^(.*[\w)%])\s+in\s+([A-Za-z°$€£¥µΩ][^\s]*)$)"));
    s.replace(inTo, QStringLiteral("\\1 to \\2"));
    return s.trimmed();
}

// ---- text out ----------------------------------------------------------------

QString superscript(const QString &digits)
{
    static const QString sup = QStringLiteral("⁰¹²³⁴⁵⁶⁷⁸⁹");
    QString out;
    for (QChar ch : digits) {
        if (ch.isDigit()) out += sup[ch.digitValue()];
        else if (ch == u'-' || ch == QChar(0x2212)) out += QChar(0x207B);
    }
    return out;
}

// 1234567 → 1,234,567 for runs of at least `from` digits (not after a decimal point)
QString groupDigits(const QString &s, int from)
{
    if (s.contains(QStringLiteral("0x")) || s.contains(QStringLiteral("0b")) || s.contains(QStringLiteral("0o"))) return s;
    static QHash<int, QRegularExpression> cache;
    if (!cache.contains(from)) cache.insert(from, QRegularExpression(QStringLiteral(R"((?<![\w.,])\d{%1,}(?![\d]))").arg(from)));
    QString out;
    qsizetype last = 0;
    for (auto it = cache[from].globalMatch(s); it.hasNext();) {
        const auto m = it.next();
        QString run = m.captured();
        for (qsizetype i = run.size() - 3; i > 0; i -= 3) run.insert(i, u',');
        out += s.mid(last, m.capturedStart() - last) + run;
        last = m.capturedEnd();
    }
    return out + s.mid(last);
}

QString pretty(QString s, int groupFrom)
{
    s.replace(QStringLiteral(" · 10^"), QStringLiteral(" × 10^"));
    static const QRegularExpression exp(QStringLiteral(R"(\^([−-]?\d+)(?![\d.]))"));
    QString out;
    qsizetype last = 0;
    for (auto it = exp.globalMatch(s); it.hasNext();) {
        const auto m = it.next();
        out += s.mid(last, m.capturedStart() - last) + superscript(m.captured(1));
        last = m.capturedEnd();
    }
    s = out + s.mid(last);
    static const QRegularExpression root(QStringLiteral(R"(√\((\d+(?:\.\d+)?)\))"));
    s.replace(root, QStringLiteral("√\\1"));
    // 360.0000000 → 360, 2.50000 → 2.5
    static const QRegularExpression zeros(QStringLiteral(R"((\d\.\d*?[1-9])0+(?![\d]))"));
    static const QRegularExpression allZeros(QStringLiteral(R"((\d)\.0+(?![\d]))"));
    s.replace(zeros, QStringLiteral("\\1"));
    s.replace(allZeros, QStringLiteral("\\1"));
    // (x = 3 or x = 2) → x = 3 or x = 2
    if (s.startsWith(u'(') && s.endsWith(u')') && (s.contains(QStringLiteral(" = ")) || s.contains(QStringLiteral(" ≈ ")))) {
        int depth = 0;
        bool outer = true;
        for (qsizetype i = 0; i < s.size() - 1; ++i) {
            if (s[i] == u'(') ++depth;
            else if (s[i] == u')' && --depth == 0) { outer = false; break; }
        }
        if (outer) s = s.mid(1, s.size() - 2);
    }
    return groupFrom > 0 ? groupDigits(s, groupFrom) : s;
}

// How an equation is shown: x^2 - 5x + 6 = 0 → x² − 5x + 6 = 0
QString prettyInput(QString s)
{
    s = normalise(s);
    static const QRegularExpression exp(QStringLiteral(R"(\^(-?\d+)(?![\d.]))"));
    QString out;
    qsizetype last = 0;
    for (auto it = exp.globalMatch(s); it.hasNext();) {
        const auto m = it.next();
        out += s.mid(last, m.capturedStart() - last) + superscript(m.captured(1));
        last = m.capturedEnd();
    }
    s = out + s.mid(last);
    s.replace(u'-', QChar(0x2212));
    s.replace(u'*', QChar(0x00B7));
    return s;
}

bool dividesByZero(const QString &s)
{
    static const QRegularExpression re(QStringLiteral(R"(/\s*0(?![\d.\w]))"));
    return re.match(s).hasMatch();
}

EvaluationOptions evalOptions(bool degrees)
{
    EvaluationOptions eo;
    eo.approximation = APPROXIMATION_TRY_EXACT;
    eo.parse_options.angle_unit = degrees ? ANGLE_UNIT_DEGREES : ANGLE_UNIT_RADIANS;
    eo.parse_options.read_precision = DONT_READ_PRECISION;
    eo.parse_options.limit_implicit_multiplication = false;
    eo.structuring = STRUCTURING_SIMPLIFY;
    eo.allow_complex = true;
    return eo;
}

PrintOptions printOptions()
{
    PrintOptions po;
    po.use_unicode_signs = true;
    po.multiplication_sign = MULTIPLICATION_SIGN_ALTDOT;
    po.division_sign = DIVISION_SIGN_SLASH;
    po.spacious = true;
    po.short_multiplication = true;
    po.exp_display = EXP_POWER_OF_10;
    po.lower_case_e = true;
    po.number_fraction_format = FRACTION_DECIMAL;
    po.interval_display = INTERVAL_DISPLAY_SIGNIFICANT_DIGITS;
    po.use_unit_prefixes = false;          // no "km/ms" or "Ymol"; units you ask for keep theirs
    po.spell_out_logical_operators = true;
    po.indicate_infinite_series = false;
    po.digit_grouping = DIGIT_GROUPING_NONE;
    po.hide_underscore_spaces = true;
    return po;
}

struct Messages
{
    QString error, warning;
};

Messages takeMessages()
{
    Messages out;
    while (CalculatorMessage *m = CALCULATOR->message()) {
        const QString text = qstr(m->message());
        // Rates age is shown by the app itself, and nothing is fetched behind your back.
        if (!text.contains(QStringLiteral("exchange rate"), Qt::CaseInsensitive)) {
            if (m->type() == MESSAGE_ERROR && out.error.isEmpty()) out.error = text;
            else if (m->type() == MESSAGE_WARNING && out.warning.isEmpty()) out.warning = text;
        }
        CALCULATOR->nextMessage();
    }
    return out;
}

bool timedOut(const std::string &out)
{
    return out == CALCULATOR->timedOutString() || out == CALCULATOR->abortedMessage() || CALCULATOR->aborted();
}

// The unknowns (x, y, …) in a structure
void unknowns(const MathStructure &m, std::vector<Variable *> &out)
{
    if (m.isVariable() && !m.variable()->isKnown()) {
        if (std::find(out.begin(), out.end(), m.variable()) == out.end()) out.push_back(m.variable());
        return;
    }
    for (size_t i = 0; i < m.size(); ++i) unknowns(m[i], out);
}

QString numText(const Number &n)
{
    PrintOptions po = printOptions();
    po.number_fraction_format = FRACTION_DECIMAL_EXACT;
    return pretty(qstr(n.print(po)), 5);
}

// a·x² + b·x + c, written the way people write it
QString polyText(const Number &a, const Number &b, const Number &c, const QString &x)
{
    const Number *coef[3] = {&a, &b, &c};
    const QString power[3] = {x + QStringLiteral("²"), x, QString()};
    QString out;
    for (int i = 0; i < 3; ++i) {
        const Number &k = *coef[i];
        if (k.isZero()) continue;
        Number mag(k);
        mag.abs();
        QString body;
        if (i < 2 && mag.isOne()) body = power[i];
        else {
            QString n = numText(mag);
            if (i < 2 && n.contains(u'/')) n = u'(' + n + u')';
            body = n + power[i];
        }
        if (out.isEmpty()) out = (k.isNegative() ? QStringLiteral("−") : QString()) + body;
        else out += (k.isNegative() ? QStringLiteral(" − ") : QStringLiteral(" + ")) + body;
    }
    return out.isEmpty() ? QStringLiteral("0") : out;
}

// (x − 2), (x + 3) or x for the root 0
QString factorText(const Number &root, const QString &x)
{
    if (root.isZero()) return x;
    Number mag(root);
    mag.abs();
    return u'(' + x + (root.isNegative() ? QStringLiteral(" + ") : QStringLiteral(" − ")) + numText(mag) + u')';
}

QString bracketed(const Number &n)
{
    return n.isNegative() ? u'(' + numText(n) + u')' : numText(n);
}

QString printExact(const std::string &expression, bool degrees)
{
    EvaluationOptions eo = evalOptions(degrees);
    eo.approximation = APPROXIMATION_EXACT;
    PrintOptions po = printOptions();
    po.number_fraction_format = FRACTION_FRACTIONAL;
    return pretty(qstr(CALCULATOR->calculateAndPrint(expression, SolveTimeout, eo, po, AUTOMATIC_FRACTION_OFF, AUTOMATIC_APPROXIMATION_OFF)), 5);
}

// Whether an exact answer is worth a decimal next to it: 1/3, √2, π/4 (not 2.5)
bool needsDecimal(const QString &exact)
{
    return exact.contains(u'/') || exact.contains(QStringLiteral("√")) || exact.contains(QStringLiteral("π"))
           || exact.contains(QStringLiteral("ln")) || exact.contains(QStringLiteral("log"));
}

QString printApprox(const std::string &expression, bool degrees, bool *exact = nullptr)
{
    EvaluationOptions eo = evalOptions(degrees);
    eo.approximation = APPROXIMATION_APPROXIMATE;
    PrintOptions po = printOptions();
    bool approx = false;
    po.is_approximate = &approx;
    const int precision = CALCULATOR->getPrecision();
    CALCULATOR->setPrecision(6);
    const QString out = pretty(qstr(CALCULATOR->calculateAndPrint(expression, SolveTimeout, eo, po)), 5);
    CALCULATOR->setPrecision(precision);
    if (exact) *exact = !approx;
    return out;
}

struct UnitExample
{
    const char *kind, *from;
};
const UnitExample unitExampleList[] = {
    {QT_TRANSLATE_NOOP("Calculator", "Length"), "5 ft 11 in to cm"},
    {QT_TRANSLATE_NOOP("Calculator", "Temperature"), "72 °F to °C"},
    {QT_TRANSLATE_NOOP("Calculator", "Data"), "1.5 GiB to MB"},
    {QT_TRANSLATE_NOOP("Calculator", "Speed"), "100 km/h to m/s"},
    {QT_TRANSLATE_NOOP("Calculator", "Energy"), "2 kWh to MJ"},
    {QT_TRANSLATE_NOOP("Calculator", "Currency"), "100 USD to EUR"},
};

struct Constant
{
    const char *title, *symbol;
};
const Constant constantList[] = {
    {QT_TRANSLATE_NOOP("Calculator", "Speed of light"), "c"},
    {QT_TRANSLATE_NOOP("Calculator", "Gravitational constant"), "G"},
    {QT_TRANSLATE_NOOP("Calculator", "Planck constant"), "planck"},
    {QT_TRANSLATE_NOOP("Calculator", "Avogadro constant"), "N_A"},
    {QT_TRANSLATE_NOOP("Calculator", "Boltzmann constant"), "k_B"},
    {QT_TRANSLATE_NOOP("Calculator", "Elementary charge"), "q_e"},
    {QT_TRANSLATE_NOOP("Calculator", "Standard gravity"), "g_0"},
    {QT_TRANSLATE_NOOP("Calculator", "Electron mass"), "m_e"},
};
} // namespace

// ---- set-up -----------------------------------------------------------------

CalcWorker::CalcWorker(QObject *parent) : QObject(parent) {}

CalcWorker::~CalcWorker()
{
    if (m_loaded) {
        forgetDefinitions();
        delete CALCULATOR;
    }
}

bool CalcWorker::load()
{
    if (m_loaded) return true;
    new Calculator(true);   // English number format: 1,240.5 whatever the system locale
    CALCULATOR->setExchangeRatesWarningEnabled(false);
    // Rates already on disk (shipped with libqalculate, or from your last update). Never fetched here.
    CALCULATOR->loadExchangeRates();
    if (!CALCULATOR->loadGlobalDefinitions()) return false;
    CALCULATOR->loadLocalDefinitions();
    // What reaches outside a calculation: running commands, gnuplot, saving to
    // the person's definitions, reading and writing files. Sums reach here from
    // AI answers too (Ask Professor's "Open in Calculator", --add, the MCP
    // server), so none of them is there for anyone; the worksheet keeps its
    // own definitions (KnownVariable, sheet()), not save()'s
    for (MathFunction *f : {CALCULATOR->getFunctionById(FUNCTION_ID_COMMAND), CALCULATOR->getFunctionById(FUNCTION_ID_PLOT),
                            CALCULATOR->getFunctionById(FUNCTION_ID_SAVE), CALCULATOR->f_load, CALCULATOR->f_export})
        if (f) f->setActive(false);
    CALCULATOR->setPrecision(10);
    takeMessages();
    m_ratesStamp = CALCULATOR->getExchangeRatesTime(-1);
    m_loaded = true;
    return true;
}

void CalcWorker::start()
{
    const bool ok = load();
    emit started(ok, ok ? unitExamples() : QVariantList(), ok ? constants() : QVariantList(), ok ? ratesInfo() : QVariantMap());
}

void CalcWorker::runSimple(int id, const QString &expression) { emit simpleDone(id, simple(expression)); }

void CalcWorker::runMemory(int id, const QString &expression) { emit memoryDone(id, simple(expression)); }

void CalcWorker::runSheet(int id, const QStringList &lines, bool degrees)
{
    Sheet s = sheet(lines, degrees);
    emit sheetDone(id, s.lines, s.functions, s.programs);
}

void CalcWorker::runSolve(int id, const QString &equation, bool degrees) { emit solveDone(id, solve(equation, degrees)); }

void CalcWorker::runConvert(int id, const QString &text) { emit convertDone(id, convert(text)); }

void CalcWorker::runFetchRates()
{
    QString why;
    const bool ok = fetchRates(&why);
    emit ratesDone(ok, why, unitExamples(), ratesInfo());
}

// ---- the simple keypad -------------------------------------------------------

QVariantMap CalcWorker::simple(const QString &expression)
{
    QVariantMap r{{QStringLiteral("expr"), expression}};
    QString expr = normalise(expression).trimmed();
    while (!expr.isEmpty() && QStringLiteral("+-*/").contains(expr.back())) expr.chop(1);   // "186 +" is 186 so far
    if (expr.isEmpty()) {
        r[QStringLiteral("display")] = QStringLiteral("0");
        r[QStringLiteral("plain")] = QStringLiteral("0");
        return r;
    }
    if (!load()) { r[QStringLiteral("error")] = tr("The calculator couldn't start."); return r; }
    EvaluationOptions eo = evalOptions(false);
    CALCULATOR->clearMessages();
    MathStructure m;
    const std::string in = CALCULATOR->unlocalizeExpression(str(expr), eo.parse_options);
    const bool done = CALCULATOR->calculate(&m, in, LineTimeout, eo);
    const Messages msgs = takeMessages();
    if (!done || CALCULATOR->aborted()) { r[QStringLiteral("error")] = tr("Too big to work out"); return r; }
    if (!msgs.error.isEmpty()) { r[QStringLiteral("error")] = tr("Not a number"); return r; }

    PrintOptions po = printOptions();
    po.multiplication_sign = MULTIPLICATION_SIGN_X;
    MathStructure shown(m);
    shown.format(po);
    const QString display = qstr(shown.print(po));
    if (!m.isNumber() || !m.number().isReal()) {
        r[QStringLiteral("error")] = dividesByZero(display) || m.isUndefined() ? tr("Can't divide by zero") : tr("Not a number");
        return r;
    }
    if (m.number().isInfinite()) { r[QStringLiteral("error")] = tr("Too big"); return r; }

    PrintOptions plain;
    plain.number_fraction_format = FRACTION_DECIMAL;
    plain.exp_display = EXP_UPPERCASE_E;
    plain.interval_display = INTERVAL_DISPLAY_SIGNIFICANT_DIGITS;
    plain.indicate_infinite_series = false;
    plain.digit_grouping = DIGIT_GROUPING_NONE;
    plain.use_unicode_signs = false;
    MathStructure raw(m);
    raw.format(plain);
    r[QStringLiteral("display")] = pretty(display, 4);
    r[QStringLiteral("plain")] = qstr(raw.print(plain));
    return r;
}

// ---- the worksheet -------------------------------------------------------------

void CalcWorker::forgetDefinitions()
{
    for (auto it = m_defs.rbegin(); it != m_defs.rend(); ++it)
        if (!(*it)->destroy()) (*it)->setActive(false);
    m_defs.clear();
    m_fns.clear();
}

bool CalcWorker::knownWord(const std::string &word) const
{
    static const std::set<std::string> keywords = {"to", "in", "of", "and", "or", "xor", "not", "mod", "rem", "per", "is", "dx", "dy", "dt"};
    if (keywords.count(word) || CALCULATOR->getActiveExpressionItem(word)) return true;
    // A prefix and a unit: km, MB, GiB, kWh
    for (size_t i = 0;; ++i) {
        Prefix *p = CALCULATOR->getPrefix(i);
        if (!p) break;
        for (const std::string &name : {p->shortName(false), p->longName(false), p->unicodeName(false)}) {
            if (!name.empty() && word.size() > name.size() && word.compare(0, name.size(), name) == 0
                && CALCULATOR->getActiveUnit(word.substr(name.size())))
                return true;
        }
    }
    return false;
}

// A word libqalculate doesn't know (it would read "price" as units p·r·i·c·e)
QString CalcWorker::unknownName(const QString &expression) const
{
    QString left = expression;
    static const QRegularExpression to(QStringLiteral(R"(\s(to|->|→)\s)"));
    if (const auto m = to.match(left); m.hasMatch()) left = left.left(m.capturedStart());
    static const QRegularExpression word(QStringLiteral(R"((?<![\w.\\'"])[A-Za-z_][A-Za-z0-9_]*)"));
    for (auto it = word.globalMatch(left); it.hasNext();) {
        const auto m = it.next();
        const QString w = m.captured();
        if (w.size() < 2 || knownWord(str(w))) continue;
        return w;
    }
    return {};
}

QVariantMap CalcWorker::evaluateLine(const QString &text, bool degrees, std::shared_ptr<MathStructure> *value)
{
    QVariantMap r{{QStringLiteral("input"), text}};
    const QString expr = prepare(text);
    if (expr.isEmpty()) { r[QStringLiteral("kind")] = QStringLiteral("empty"); return r; }

    // name(…) that isn't a function: say so rather than reading it as units
    static const QRegularExpression call(QStringLiteral(R"((?<![\w.\\]|d/)([A-Za-z_][A-Za-z0-9_]*)\s*\()"));
    for (auto it = call.globalMatch(expr); it.hasNext();) {
        const QString name = it.next().captured(1);
        if (!CALCULATOR->getActiveExpressionItem(str(name))) {
            r[QStringLiteral("kind")] = QStringLiteral("error");
            r[QStringLiteral("error")] = tr("There's no function called %1").arg(name);
            return r;
        }
    }

    EvaluationOptions eo = evalOptions(degrees);
    PrintOptions po = printOptions();
    bool approx = false, comparison = false;
    po.is_approximate = &approx;
    CALCULATOR->clearMessages();
    CALCULATOR->resetExchangeRatesUsed();
    const std::string in = CALCULATOR->unlocalizeExpression(str(expr), eo.parse_options);
    const std::string out = CALCULATOR->calculateAndPrint(in, LineTimeout, eo, po, AUTOMATIC_FRACTION_OFF, AUTOMATIC_APPROXIMATION_AUTO,
                                                          nullptr, -1, &comparison);
    const bool slow = timedOut(out);
    const Messages msgs = takeMessages();
    const bool rates = CALCULATOR->exchangeRatesUsed() != 0;
    if (slow) {
        r[QStringLiteral("kind")] = QStringLiteral("error");
        r[QStringLiteral("error")] = tr("This took too long, so it was stopped");
        return r;
    }
    if (!msgs.error.isEmpty()) {
        r[QStringLiteral("kind")] = QStringLiteral("error");
        r[QStringLiteral("error")] = msgs.error;
        return r;
    }
    QString result = qstr(out);
    if (dividesByZero(result)) {
        r[QStringLiteral("kind")] = QStringLiteral("error");
        r[QStringLiteral("error")] = tr("Can't divide by zero");
        return r;
    }
    result = pretty(result, 5);
    if (approx && !result.contains(QStringLiteral("≈"))) result = QStringLiteral("≈ ") + result;
    std::vector<Variable *> vars;
    if (result == QLatin1String("false") && expr.contains(u'=')) {
        MathStructure parsed;
        CALCULATOR->parse(&parsed, in, eo.parse_options);
        unknowns(parsed, vars);
        if (!vars.empty()) result = tr("no real solution");
    }
    r[QStringLiteral("kind")] = comparison ? QStringLiteral("equation") : QStringLiteral("value");
    r[QStringLiteral("result")] = result;

    QString note;
    if (rates) {
        const QDateTime when = QDateTime::fromSecsSinceEpoch(CALCULATOR->getExchangeRatesTime(-1));
        note = tr("currency rates from %1").arg(zirah::language::date(when.date(), QStringLiteral("d MMM yyyy")));
    } else if (const QString unknown = unknownName(expr); !unknown.isEmpty()) {
        note = tr("not sure what “%1” is").arg(unknown);
    } else if (!msgs.warning.isEmpty()) {
        note = msgs.warning;
    }
    r[QStringLiteral("note")] = note;

    if (value) {
        auto m = std::make_shared<MathStructure>();
        CALCULATOR->calculate(m.get(), in, LineTimeout, eo);
        takeMessages();
        *value = m;
    }
    return r;
}

CalcWorker::Sheet CalcWorker::sheet(const QStringList &lines, bool degrees)
{
    Sheet out;
    if (!load()) return out;
    forgetDefinitions();
    if (m_cache.size() > 4000) m_cache.clear();

    // What the lines above have defined: a line's answer depends on them.
    QString context = QStringLiteral("%1|%2\n").arg(degrees).arg(m_ratesStamp);
    int colour = 0;
    static const QRegularExpression fnDef(QStringLiteral(R"(^([A-Za-z][A-Za-z0-9_]*)\s*\(\s*([A-Za-z][A-Za-z0-9_]*)\s*\)\s*:?=\s*([^=].*)$)"));
    static const QRegularExpression assign(QStringLiteral(R"(^([A-Za-z_][A-Za-z0-9_]*)\s*:?=\s*([^=].*)$)"));
    static const QStringList reserved = {QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z"), QStringLiteral("e"),
                                         QStringLiteral("i"), QStringLiteral("pi")};

    auto ours = [this](ExpressionItem *item) { return std::find(m_defs.begin(), m_defs.end(), item) != m_defs.end(); };
    auto drop = [this](ExpressionItem *item) {
        m_defs.erase(std::remove(m_defs.begin(), m_defs.end(), item), m_defs.end());
        if (!item->destroy()) item->setActive(false);
    };

    // Ans (the scientific keys): the answer of the last line above that has one
    static const QRegularExpression ansWord(QStringLiteral(R"((?<![\w.\\])ans(?![\w(]))"), QRegularExpression::CaseInsensitiveOption);
    QString previous;

    for (const QString &raw : lines) {
        QString text = raw.trimmed();
        if (!previous.isEmpty() && !text.startsWith(u'#') && !text.startsWith(QStringLiteral("//"))) text.replace(ansWord, previous);
        QVariantMap r;
        if (text.isEmpty()) {
            r[QStringLiteral("kind")] = QStringLiteral("empty");
        } else if (text.startsWith(u'#') || text.startsWith(QStringLiteral("//"))) {
            r[QStringLiteral("kind")] = QStringLiteral("comment");
        } else if (const auto def = fnDef.match(normalise(text));
                   def.hasMatch() && !reserved.contains(def.captured(1)) && def.captured(1) != def.captured(2)
                   && [&] {
                          ExpressionItem *item = CALCULATOR->getActiveExpressionItem(str(def.captured(1)));
                          // sin(x) = 0.5 is an equation, not a new sin
                          return !item || ours(item) || item->type() != TYPE_FUNCTION;
                      }()) {
            // f(x) = sin(x)·e^(−x/5): a function, on the graph
            const QString name = def.captured(1), param = def.captured(2);
            const QString body = prepare(def.captured(3));
            if (ExpressionItem *old = CALCULATOR->getActiveExpressionItem(str(name)); old && ours(old)) drop(old);
            static const QRegularExpression standaloneX(QStringLiteral(R"((?<![A-Za-z_\\])x(?![A-Za-z0-9_]))"));
            const QRegularExpression paramRe(QStringLiteral(R"((?<![A-Za-z_\\])%1(?![A-Za-z0-9_]))").arg(QRegularExpression::escape(param)));
            QString formula = body;
            formula.replace(paramRe, QStringLiteral("\\x"));
            auto *fn = new UserFunction("", str(name), str(formula));
            CALCULATOR->addFunction(fn);
            m_defs.push_back(fn);

            QString why;
            ProgramPtr program;
            if (param != QLatin1String("x") && standaloneX.match(body).hasMatch()) {
                why = tr("uses both %1 and x").arg(param);
            } else {
                QString plotBody = body;
                plotBody.replace(paramRe, QStringLiteral("x"));
                program = compile(str(plotBody), degrees, &why);
                if (program) {
                    FnDef f;
                    f.body = str(plotBody);
                    f.parsed = std::make_shared<MathStructure>();
                    CALCULATOR->parse(f.parsed.get(), f.body, evalOptions(degrees).parse_options);
                    takeMessages();
                    m_fns[str(name)] = f;
                    out.programs.insert(name, program);
                }
            }
            r[QStringLiteral("kind")] = QStringLiteral("function");
            r[QStringLiteral("name")] = name;
            r[QStringLiteral("colour")] = program ? colour : -1;
            r[QStringLiteral("result")] = program ? tr("%1 is on the graph").arg(name) : tr("%1 is defined").arg(name);
            r[QStringLiteral("note")] = program ? QString() : tr("can't draw it: %1").arg(why);
            out.functions << QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("param"), param},
                                         {QStringLiteral("colour"), program ? colour : -1}, {QStringLiteral("drawable"), bool(program)}};
            if (program) ++colour;
            context += QStringLiteral("fn ") + text + u'\n';
        } else if (const auto set = assign.match(normalise(text));
                   set.hasMatch() && !reserved.contains(set.captured(1))
                   && [&] {
                          ExpressionItem *item = CALCULATOR->getActiveExpressionItem(str(set.captured(1)));
                          return !item || ours(item) || item->type() != TYPE_FUNCTION;
                      }()) {
            // price = 240: a name for a value, for the lines below
            const QString name = set.captured(1);
            const QString key = context + QStringLiteral("= ") + text;
            ExpressionItem *existing = CALCULATOR->getActiveExpressionItem(str(name));
            Line line;
            if (existing && !ours(existing) && existing->type() == TYPE_UNIT) {
                // m = 2 kg would quietly turn cm and km into nonsense on the lines below
                line.result = {{QStringLiteral("kind"), QStringLiteral("error")},
                               {QStringLiteral("error"), tr("%1 is already a unit; pick another name, like %1_1").arg(name)}};
            } else if (auto it = m_cache.constFind(key); it != m_cache.constEnd()) {
                line = *it;
            } else {
                line.result = evaluateLine(set.captured(2), degrees, &line.value);
                if (!line.result.value(QStringLiteral("error")).toString().contains(QStringLiteral("too long"))) m_cache.insert(key, line);
            }
            r = line.result;
            if (r.value(QStringLiteral("kind")) != QLatin1String("error") && line.value) {
                QString instead;
                if (ExpressionItem *old = CALCULATOR->getActiveExpressionItem(str(name))) {
                    if (ours(old)) drop(old);
                    else instead = qstr(old->title(true));
                }
                auto *v = new KnownVariable("", str(name), *line.value);
                CALCULATOR->addVariable(v);
                takeMessages();
                m_defs.push_back(v);
                r[QStringLiteral("kind")] = QStringLiteral("variable");
                r[QStringLiteral("name")] = name;
                r[QStringLiteral("note")] = instead.isEmpty() ? tr("saved as %1").arg(name)
                                                              : tr("saved as %1, in place of %2").arg(name, instead.toLower());
            }
            context += QStringLiteral("= ") + text + u'\n';
        } else {
            const QString key = context + text;
            if (auto it = m_cache.constFind(key); it != m_cache.constEnd()) r = it->result;
            else {
                r = evaluateLine(text, degrees);
                // (a line stopped for taking too long gets another go next time)
                if (!r.value(QStringLiteral("error")).toString().contains(QStringLiteral("too long"))) m_cache.insert(key, Line{r, nullptr});
            }
        }
        const QString kind = r.value(QStringLiteral("kind")).toString();
        if (kind == QLatin1String("value")) previous = u'(' + text + u')';
        else if (kind == QLatin1String("variable")) previous = r.value(QStringLiteral("name")).toString();
        r[QStringLiteral("input")] = raw;
        out.lines << r;
    }
    return out;
}

// ---- graphs: worksheet functions as Programs ----------------------------------

ProgramPtr CalcWorker::compile(const std::string &body, bool degrees, QString *why)
{
    auto p = std::make_shared<Program>();
    const ParseOptions po = evalOptions(degrees).parse_options;
    MathStructure m;
    CALCULATOR->parse(&m, CALCULATOR->unlocalizeExpression(body, po), po);
    if (const Messages msgs = takeMessages(); !msgs.error.isEmpty()) {
        *why = msgs.error;
        return nullptr;
    }
    std::vector<int> binding{-1};
    std::vector<std::string> inlining;
    int depth = 0;
    if (!compileNode(*p, m, degrees, binding, depth, inlining, why)) return nullptr;
    return p;
}

bool CalcWorker::compileNode(Program &p, const MathStructure &m, bool degrees, std::vector<int> &x, int &depth,
                             std::vector<std::string> &inlining, QString *why)
{
    auto emit_ = [&](Program::Op op, double value = 0, unsigned char fn = 0, unsigned short slot = 0) {
        p.steps.push_back(Program::Step{op, fn, slot, value});
        switch (op) {
        case Program::Const: case Program::X: case Program::Load: ++depth; break;
        case Program::Store: case Program::Add: case Program::Sub: case Program::Mul: case Program::Div:
        case Program::Pow: case Program::Fn2: --depth; break;
        default: break;
        }
        p.stackNeeded = std::max(p.stackNeeded, depth);
        return depth < Program::MaxStack;
    };

    // Angle units inside trigonometric functions (the parser adds them): radians are what we compute in
    if (m.isUnit()) {
        const std::string u = m.unit()->referenceName();
        if (u == "rad") return emit_(Program::Const, 1.0);
        if (u == "deg") return emit_(Program::Const, M_PI / 180.0);
        if (u == "gra") return emit_(Program::Const, M_PI / 200.0);
        *why = tr("it has units (%1)").arg(qstr(u));
        return false;
    }
    const bool sheetFn = m.isFunction() && m_fns.count(m.function()->referenceName());
    // Anything without x in it is just a number: work it out once.
    if (!m.containsUnknowns() && !sheetFn) {
        EvaluationOptions eo = evalOptions(degrees);
        eo.approximation = APPROXIMATION_APPROXIMATE;
        MathStructure v = CALCULATOR->calculate(m, eo);
        takeMessages();
        if (v.isNumber() && v.number().isReal()) return emit_(Program::Const, v.number().floatValue());
        *why = v.isNumber() ? tr("it has complex values") : tr("part of it isn't a number");
        return false;
    }

    auto children = [&](Program::Op op) {
        for (size_t i = 0; i < m.size(); ++i) {
            if (!compileNode(p, m[i], degrees, x, depth, inlining, why)) return false;
            if (i > 0 && !emit_(op)) return false;
        }
        return true;
    };

    switch (m.type()) {
    case STRUCT_VARIABLE:
        if (m.variable()->referenceName() == "x") return x.back() < 0 ? emit_(Program::X) : emit_(Program::Load, 0, 0, x.back());
        *why = tr("it uses %1").arg(qstr(m.variable()->referenceName()));
        return false;
    case STRUCT_ADDITION: return children(Program::Add);
    case STRUCT_MULTIPLICATION: return children(Program::Mul);
    case STRUCT_NEGATE: return compileNode(p, m[0], degrees, x, depth, inlining, why) && emit_(Program::Neg);
    case STRUCT_INVERSE:
        return emit_(Program::Const, 1.0) && compileNode(p, m[0], degrees, x, depth, inlining, why) && emit_(Program::Div);
    case STRUCT_DIVISION:
        return compileNode(p, m[0], degrees, x, depth, inlining, why) && compileNode(p, m[1], degrees, x, depth, inlining, why)
               && emit_(Program::Div);
    case STRUCT_POWER:
        return compileNode(p, m[0], degrees, x, depth, inlining, why) && compileNode(p, m[1], degrees, x, depth, inlining, why)
               && emit_(Program::Pow);
    case STRUCT_FUNCTION: break;
    default:
        *why = tr("graphs can't show this kind of expression");
        return false;
    }

    const std::string name = m.function()->referenceName();
    // Another worksheet function: work out its argument, then its body with x bound to it
    if (sheetFn) {
        if (std::find(inlining.begin(), inlining.end(), name) != inlining.end() || inlining.size() > 8) {
            *why = tr("%1 uses itself").arg(qstr(name));
            return false;
        }
        if (m.size() != 1 || p.registers >= Program::MaxRegisters) {
            *why = tr("%1 takes one value").arg(qstr(name));
            return false;
        }
        if (!compileNode(p, m[0], degrees, x, depth, inlining, why)) return false;
        const int slot = p.registers++;
        if (!emit_(Program::Store, 0, 0, slot)) return false;
        x.push_back(slot);
        inlining.push_back(name);
        const bool ok = compileNode(p, *m_fns[name].parsed, degrees, x, depth, inlining, why);
        inlining.pop_back();
        x.pop_back();
        return ok;
    }

    static const std::map<std::string, Program::Fn> one = {
        {"sin", Program::Sin}, {"cos", Program::Cos}, {"tan", Program::Tan}, {"sec", Program::Sec}, {"csc", Program::Csc},
        {"cot", Program::Cot}, {"asin", Program::Asin}, {"arcsin", Program::Asin}, {"acos", Program::Acos}, {"arccos", Program::Acos},
        {"atan", Program::Atan}, {"arctan", Program::Atan}, {"sinh", Program::Sinh}, {"cosh", Program::Cosh}, {"tanh", Program::Tanh},
        {"asinh", Program::Asinh}, {"arsinh", Program::Asinh}, {"arcsinh", Program::Asinh}, {"acosh", Program::Acosh},
        {"arcosh", Program::Acosh}, {"arccosh", Program::Acosh}, {"atanh", Program::Atanh}, {"artanh", Program::Atanh},
        {"arctanh", Program::Atanh}, {"exp", Program::Exp}, {"ln", Program::Ln}, {"log10", Program::Log10}, {"log2", Program::Log2},
        {"sqrt", Program::Sqrt}, {"cbrt", Program::Cbrt}, {"abs", Program::Abs}, {"floor", Program::Floor}, {"ceil", Program::Ceil},
        {"round", Program::Round}, {"trunc", Program::Trunc}, {"sgn", Program::Sign}, {"signum", Program::Sign},
        {"gamma", Program::Gamma}, {"erf", Program::Erf}, {"erfc", Program::Erfc}};
    static const std::map<std::string, Program::Fn> two = {
        {"atan2", Program::Atan2}, {"arctan2", Program::Atan2}, {"mod", Program::Mod}, {"rem", Program::Rem},
        {"root", Program::Root}, {"log", Program::LogBase}, {"hypot", Program::Hypot}};
    const bool inverseTrig = name == "asin" || name == "arcsin" || name == "acos" || name == "arccos" || name == "atan"
                             || name == "arctan" || name == "atan2" || name == "arctan2";
    auto args = [&](size_t n) {
        for (size_t i = 0; i < n; ++i)
            if (!compileNode(p, m[i], degrees, x, depth, inlining, why)) return false;
        return true;
    };
    auto inDegrees = [&] { return !(degrees && inverseTrig) || (emit_(Program::Const, 180.0 / M_PI) && emit_(Program::Mul)); };

    if (name == "log" && m.size() == 1) return args(1) && emit_(Program::Fn1, 0, Program::Ln);
    if (name == "factorial" && m.size() == 1)
        return args(1) && emit_(Program::Const, 1.0) && emit_(Program::Add) && emit_(Program::Fn1, 0, Program::Gamma);
    if ((name == "min" || name == "max") && m.size() >= 1) {
        for (size_t i = 0; i < m.size(); ++i) {
            if (!compileNode(p, m[i], degrees, x, depth, inlining, why)) return false;
            if (i > 0 && !emit_(Program::Fn2, 0, name == "min" ? Program::Min : Program::Max)) return false;
        }
        return true;
    }
    if (auto it = one.find(name); it != one.end() && m.size() == 1)
        return args(1) && emit_(Program::Fn1, 0, it->second) && inDegrees();
    if (auto it = two.find(name); it != two.end() && m.size() == 2)
        return args(2) && emit_(Program::Fn2, 0, it->second) && inDegrees();
    *why = tr("graphs can't use %1()").arg(qstr(name));
    return false;
}

// ---- solve, step by step --------------------------------------------------------

QVariantMap CalcWorker::solve(const QString &equation, bool degrees)
{
    QVariantMap r;
    const QString text = prepare(equation);
    r[QStringLiteral("input")] = equation;
    if (text.isEmpty()) return r;
    if (!load()) { r[QStringLiteral("error")] = tr("The calculator couldn't start."); return r; }

    // Split at the first lone "="; with none, "… = 0"
    static const QRegularExpression eq(QStringLiteral(R"((?<![<>!=])=(?!=))"));
    QString lhs = text, rhs = QStringLiteral("0");
    if (const auto m = eq.match(text); m.hasMatch()) {
        lhs = text.left(m.capturedStart()).trimmed();
        rhs = text.mid(m.capturedEnd()).trimmed();
    }
    if (lhs.isEmpty() || rhs.isEmpty()) { r[QStringLiteral("error")] = tr("Type both sides of the equation"); return r; }
    r[QStringLiteral("equation")] = prettyInput(lhs) + QStringLiteral(" = ") + prettyInput(rhs);

    EvaluationOptions eo = evalOptions(degrees);
    eo.approximation = APPROXIMATION_EXACT;
    CALCULATOR->clearMessages();
    MathStructure diff;
    const std::string both = "(" + str(lhs) + ")-(" + str(rhs) + ")";
    const bool ok = CALCULATOR->calculate(&diff, CALCULATOR->unlocalizeExpression(both, eo.parse_options), SolveTimeout, eo);
    const Messages msgs = takeMessages();
    if (!ok || CALCULATOR->aborted()) { r[QStringLiteral("error")] = tr("This took too long, so it was stopped"); return r; }
    if (!msgs.error.isEmpty()) { r[QStringLiteral("error")] = msgs.error; return r; }

    std::vector<Variable *> vars;
    unknowns(diff, vars);
    MathStructure parsedBoth;
    CALCULATOR->parse(&parsedBoth, both, eo.parse_options);
    unknowns(parsedBoth, vars);
    takeMessages();

    QVariantList steps;
    auto step = [&](const QString &math, const QString &why) {
        steps << QVariantMap{{QStringLiteral("n"), QString::number(steps.size() + 1)}, {QStringLiteral("math"), math}, {QStringLiteral("why"), why}};
    };

    // Nothing unknown: it's a check, true or false
    if (vars.empty()) {
        r[QStringLiteral("kind")] = QStringLiteral("check");
        r[QStringLiteral("answer")] = diff.isZero() ? tr("True: both sides are equal") : tr("False: the two sides differ");
        return r;
    }

    const bool single = vars.size() == 1;
    Variable *var = vars.front();
    const QString x = qstr(var->referenceName());
    MathStructure xv(var);
    Number coef[3];
    int degree = -1;
    if (single && diff.isRationalPolynomial()) {
        const Number &d = diff.degree(xv);
        if (d.isInteger() && !d.isGreaterThan(Number(2, 1)) && d.isPositive()) {
            degree = d.isOne() ? 1 : 2;
            for (int i = 0; i <= degree; ++i) {
                MathStructure c;
                diff.coefficient(xv, Number(i, 1), c);
                if (!c.isNumber() || !c.number().isRational()) { degree = -1; break; }
                coef[i] = c.number();
            }
        }
    }

    // Plug a root back into both sides
    auto sidesAt = [&](const Number &root) {
        MathStructure l, rr;
        CALCULATOR->parse(&l, str(lhs), eo.parse_options);
        CALCULATOR->parse(&rr, str(rhs), eo.parse_options);
        l.replace(var, MathStructure(root));
        rr.replace(var, MathStructure(root));
        l = CALCULATOR->calculate(l, eo);
        rr = CALCULATOR->calculate(rr, eo);
        takeMessages();
        PrintOptions po = printOptions();
        po.number_fraction_format = FRACTION_DECIMAL_EXACT;
        return std::make_pair(pretty(qstr(l.print(po)), 5), pretty(qstr(rr.print(po)), 5));
    };

    if (degree == 1) {
        // b·x + c = 0  →  b·x = −c  →  x = −c / b
        const Number &b = coef[1], &c = coef[0];
        step(r[QStringLiteral("equation")].toString(), tr("the equation"));
        Number minusC(c);
        minusC.negate();
        const QString collected = polyText(Number(), b, Number(), x) + QStringLiteral(" = ") + numText(minusC);
        const QString gather = tr("gather the %1 terms on the left and the numbers on the right").arg(x);
        const bool gathered = collected != r[QStringLiteral("equation")].toString();
        // (with one x left, gathering already gives the answer)
        if (gathered && !b.isOne()) step(collected, gather);
        Number root(minusC);
        root.divide(b);
        if (!b.isOne()) step(x + QStringLiteral(" = ") + numText(minusC) + QStringLiteral(" / ") + bracketed(b), tr("divide both sides by %1").arg(numText(b)));
        const auto [l, rr] = sidesAt(root);
        const QString check = l == rr ? tr("check: both sides are %1 ✓").arg(l) : tr("check: %1 and %2").arg(l, rr);
        step(x + QStringLiteral(" = ") + numText(root), gathered && b.isOne() ? gather + QStringLiteral("; ") + check : check);
        r[QStringLiteral("answer")] = x + QStringLiteral(" = ") + numText(root);
        if (needsDecimal(numText(root))) r[QStringLiteral("approx")] = x + QStringLiteral(" ≈ ") + printApprox(str(numText(root).replace(QChar(0x2212), u'-')), degrees);
        r[QStringLiteral("kind")] = QStringLiteral("steps");
        r[QStringLiteral("steps")] = steps;
        return r;
    }

    if (degree == 2) {
        const Number &a = coef[2], &b = coef[1], &c = coef[0];
        step(r[QStringLiteral("equation")].toString(), tr("the equation"));
        const QString standard = polyText(a, b, c, x) + QStringLiteral(" = 0");
        if (standard != r[QStringLiteral("equation")].toString()) step(standard, tr("move everything to one side"));

        // D = b² − 4ac
        Number D(b), fourAC(a);
        D.square();
        fourAC.multiply(c);
        fourAC.multiply(Number(4, 1));
        D.subtract(fourAC);
        Number sqrtD(D);
        const bool rationalRoots = !D.isNegative() && sqrtD.sqrt() && sqrtD.isRational() && !sqrtD.isApproximate();
        Number twoA(a);
        twoA.multiply(Number(2, 1));
        Number minusB(b);
        minusB.negate();

        if (rationalRoots) {
            Number r1(minusB), r2(minusB);
            r1.subtract(sqrtD);
            r1.divide(twoA);
            r2.add(sqrtD);
            r2.divide(twoA);
            if (r2.isLessThan(r1)) std::swap(r1, r2);
            // check: a·r² + b·r + c = 0, term by term
            auto checkText = [&](const Number &root) {
                Number t2(root), t1(root);
                t2.square();
                t2.multiply(a);
                t1.multiply(b);
                const Number *terms[3] = {&t2, &t1, &c};
                QString s;
                for (const Number *t : terms) {
                    if (t->isZero()) continue;
                    Number mag(*t);
                    mag.abs();
                    if (s.isEmpty()) s = (t->isNegative() ? QStringLiteral("−") : QString()) + numText(mag);
                    else s += (t->isNegative() ? QStringLiteral(" − ") : QStringLiteral(" + ")) + numText(mag);
                }
                return tr("check: %1 = 0 ✓").arg(s.isEmpty() ? QStringLiteral("0") : s);
            };
            const bool simpleFactors = a.isOne() && r1.isInteger() && r2.isInteger();
            if (simpleFactors && D.isZero()) {
                step(factorText(r1, x) + QStringLiteral("² = 0"), tr("it is a perfect square"));
                step(x + QStringLiteral(" = ") + numText(r1), checkText(r1));
                r[QStringLiteral("answer")] = x + QStringLiteral(" = ") + numText(r1);
            } else if (simpleFactors) {
                Number n1(r1), n2(r2), prod(r1), sum(r1);
                n1.negate();
                n2.negate();
                prod.multiply(r2);
                sum.add(r2);
                sum.negate();
                step(factorText(r1, x) + factorText(r2, x) + QStringLiteral(" = 0"),
                     tr("factor: %1 × %2 = %3 and %1 + %2 = %4").arg(bracketed(n1), bracketed(n2), numText(c), numText(b)));
                auto zero = [&](const Number &root) { return root.isZero() ? x + QStringLiteral(" = 0") : factorText(root, x).mid(1).chopped(1) + QStringLiteral(" = 0"); };
                step(zero(r1) + QStringLiteral("  or  ") + zero(r2), tr("a product is zero when one of its factors is"));
                step(x + QStringLiteral(" = ") + numText(r1) + QStringLiteral("  or  ") + x + QStringLiteral(" = ") + numText(r2), checkText(r1.isZero() ? r2 : r1));
                r[QStringLiteral("answer")] = x + QStringLiteral(" = ") + numText(r1) + QStringLiteral("  or  ") + x + QStringLiteral(" = ") + numText(r2);
            } else {
                step(QStringLiteral("a = %1,  b = %2,  c = %3").arg(numText(a), numText(b), numText(c)), tr("read off a, b and c"));
                step(QStringLiteral("D = b² − 4ac = ") + numText(D), D.isZero() ? tr("the discriminant: zero, so one answer") : tr("the discriminant"));
                if (D.isZero()) {
                    step(x + QStringLiteral(" = −b / 2a = ") + numText(r1), checkText(r1));
                    r[QStringLiteral("answer")] = x + QStringLiteral(" = ") + numText(r1);
                } else {
                    step(x + QStringLiteral(" = (") + numText(minusB) + QStringLiteral(" ± ") + numText(sqrtD) + QStringLiteral(") / ") + numText(twoA),
                         tr("the quadratic formula, with √D = %1").arg(numText(sqrtD)));
                    r[QStringLiteral("answer")] = x + QStringLiteral(" = ") + numText(r1) + QStringLiteral("  or  ") + x + QStringLiteral(" = ") + numText(r2);
                }
                if (needsDecimal(numText(r1)) || needsDecimal(numText(r2))) {
                    r[QStringLiteral("approx")] = x + QStringLiteral(" ≈ ") + printApprox(str(numText(r1).replace(QChar(0x2212), u'-')), degrees)
                                                  + (D.isZero() ? QString() : QStringLiteral("  or  ") + x + QStringLiteral(" ≈ ") + printApprox(str(numText(r2).replace(QChar(0x2212), u'-')), degrees));
                }
            }
        } else {
            // Irrational or complex: the formula, with exact answers from libqalculate
            step(QStringLiteral("a = %1,  b = %2,  c = %3").arg(numText(a), numText(b), numText(c)), tr("read off a, b and c"));
            step(QStringLiteral("D = b² − 4ac = ") + numText(D),
                 D.isNegative() ? tr("the discriminant is below zero: no real answers, two complex ones") : tr("the discriminant"));
            step(x + QStringLiteral(" = (") + numText(minusB) + QStringLiteral(" ± √") + bracketed(D) + QStringLiteral(") / ") + numText(twoA),
                 tr("the quadratic formula"));
            auto plain = [](const Number &n) {
                PrintOptions po;
                po.number_fraction_format = FRACTION_FRACTIONAL;
                return "(" + n.print(po) + ")";
            };
            const bool up = a.isPositive();
            const std::string first = "(" + plain(minusB) + (up ? "-" : "+") + "sqrt(" + plain(D) + "))/" + plain(twoA);
            const std::string second = "(" + plain(minusB) + (up ? "+" : "-") + "sqrt(" + plain(D) + "))/" + plain(twoA);
            const QString e1 = printExact(first, degrees), e2 = printExact(second, degrees);
            r[QStringLiteral("answer")] = x + QStringLiteral(" = ") + e1 + QStringLiteral("  or  ") + x + QStringLiteral(" = ") + e2;
            if (needsDecimal(e1) || needsDecimal(e2))
                r[QStringLiteral("approx")] = x + QStringLiteral(" ≈ ") + printApprox(first, degrees) + QStringLiteral("  or  ") + x
                                              + QStringLiteral(" ≈ ") + printApprox(second, degrees);
        }
        r[QStringLiteral("kind")] = QStringLiteral("steps");
        r[QStringLiteral("steps")] = steps;
        return r;
    }

    // Anything else: the solver's answer, without steps
    EvaluationOptions eoSolve = evalOptions(degrees);
    PrintOptions po = printOptions();
    const std::string whole = str(lhs) + " = " + str(rhs);
    CALCULATOR->clearMessages();
    const std::string out = CALCULATOR->calculateAndPrint(CALCULATOR->unlocalizeExpression(whole, eoSolve.parse_options), SolveTimeout,
                                                          eoSolve, po, AUTOMATIC_FRACTION_AUTO, AUTOMATIC_APPROXIMATION_AUTO);
    const bool slow = timedOut(out);
    const Messages solved = takeMessages();
    r[QStringLiteral("kind")] = QStringLiteral("solver");
    if (slow) { r[QStringLiteral("error")] = tr("This took too long, so it was stopped"); return r; }
    QString answer = pretty(qstr(out), 5);
    if (answer == QLatin1String("false")) answer = tr("No real solution");
    else if (answer.contains(QStringLiteral("solve(")) || (!answer.contains(u'=') && !answer.contains(QStringLiteral("≈")))) {
        r[QStringLiteral("error")] = tr("The solver couldn't find an exact answer to this one.");
        if (!solved.error.isEmpty()) r[QStringLiteral("error")] = solved.error;
        return r;
    }
    r[QStringLiteral("answer")] = answer.replace(QStringLiteral(" or "), QStringLiteral("  or  "));
    QString note = single ? tr("No steps for this kind of equation: this is the solver's answer.")
                          : tr("More than one unknown: solved for %1, without steps.").arg(x);
    if (answer.contains(QStringLiteral("n ")) || answer.contains(QStringLiteral("n)"))) note += u' ' + tr("n stands for any whole number.");
    if (!solved.warning.isEmpty()) note += u' ' + solved.warning;
    r[QStringLiteral("note")] = note;
    return r;
}

// ---- units, constants and currency -------------------------------------------------

QVariantMap CalcWorker::convert(const QString &text)
{
    QVariantMap r{{QStringLiteral("input"), text}};
    if (text.trimmed().isEmpty()) return r;
    if (!load()) return r;
    const QString expr = prepare(text);
    EvaluationOptions eo = evalOptions(false);
    PrintOptions po = printOptions();
    bool approx = false;
    po.is_approximate = &approx;
    const int precision = CALCULATOR->getPrecision();
    CALCULATOR->setPrecision(6);   // a conversion reads best rounded: 22.2222 °C
    CALCULATOR->clearMessages();
    CALCULATOR->resetExchangeRatesUsed();
    const std::string out = CALCULATOR->calculateAndPrint(CALCULATOR->unlocalizeExpression(str(expr), eo.parse_options), LineTimeout, eo, po,
                                                          AUTOMATIC_FRACTION_OFF, AUTOMATIC_APPROXIMATION_OFF);
    CALCULATOR->setPrecision(precision);
    const bool slow = timedOut(out);
    const Messages msgs = takeMessages();
    if (slow) r[QStringLiteral("error")] = tr("This took too long, so it was stopped");
    else if (!msgs.error.isEmpty()) r[QStringLiteral("error")] = msgs.error;
    else {
        r[QStringLiteral("result")] = pretty(qstr(out), 5);
        if (const QString unknown = unknownName(expr); !unknown.isEmpty()) r[QStringLiteral("note")] = tr("not sure what “%1” is").arg(unknown);
        else if (CALCULATOR->exchangeRatesUsed()) r[QStringLiteral("note")] = tr("with the stored currency rates");
    }
    return r;
}

QVariantList CalcWorker::unitExamples()
{
    QVariantList out;
    for (const UnitExample &e : unitExampleList) {
        const QVariantMap c = convert(QString::fromUtf8(e.from));
        out << QVariantMap{{QStringLiteral("kind"), tr(e.kind)}, {QStringLiteral("from"), prettyInput(QString::fromUtf8(e.from))},
                           {QStringLiteral("expr"), QString::fromUtf8(e.from)}, {QStringLiteral("to"), c.value(QStringLiteral("result"))}};
    }
    return out;
}

QVariantList CalcWorker::constants()
{
    QVariantList out;
    EvaluationOptions eo = evalOptions(false);
    PrintOptions po = printOptions();
    for (const Constant &k : constantList) {
        const std::string value = CALCULATOR->calculateAndPrint(k.symbol, LineTimeout, eo, po);
        takeMessages();
        out << QVariantMap{{QStringLiteral("title"), tr(k.title)}, {QStringLiteral("symbol"), QString::fromUtf8(k.symbol)},
                           {QStringLiteral("value"), pretty(qstr(value), 5)}};
    }
    return out;
}

QVariantMap CalcWorker::ratesInfo()
{
    const time_t when = CALCULATOR->getExchangeRatesTime(-1);
    const QDateTime at = QDateTime::fromSecsSinceEpoch(when);
    return {{QStringLiteral("date"), zirah::language::date(at.date(), QStringLiteral("d MMM yyyy"))},
            {QStringLiteral("days"), int(at.daysTo(QDateTime::currentDateTime()))},
            {QStringLiteral("canFetch"), CALCULATOR->canFetch()}};
}

bool CalcWorker::fetchRates(QString *why)
{
    if (!load()) return false;
    if (!CALCULATOR->canFetch()) { *why = tr("This copy of libqalculate can't download rates."); return false; }
    CALCULATOR->clearMessages();
    const bool ok = CALCULATOR->fetchExchangeRates(20);
    const Messages msgs = takeMessages();
    CALCULATOR->loadExchangeRates();
    takeMessages();
    m_ratesStamp = CALCULATOR->getExchangeRatesTime(-1);
    m_cache.clear();
    if (!ok) *why = msgs.error.isEmpty() ? tr("Couldn't download the rates. Are you online?") : msgs.error;
    return ok;
}
