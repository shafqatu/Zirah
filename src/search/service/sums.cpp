#include "sums.h"
#include "language.h"

#include <QDate>
#include <QDateTime>
#include <QHash>
#include <QLocale>
#include <QRegularExpression>
#include <QTimeZone>

#include <libqalculate/qalculate.h>

namespace
{
constexpr int kMsecs = 400;

std::string str(const QString &s) { return s.toStdString(); }
QString qstr(const std::string &s) { return QString::fromStdString(s); }

// Cities people type, to the time zones they're in
const QHash<QString, QByteArray> &cities()
{
    static const QHash<QString, QByteArray> c{
        {"london", "Europe/London"}, {"uk", "Europe/London"}, {"dublin", "Europe/Dublin"}, {"lisbon", "Europe/Lisbon"},
        {"paris", "Europe/Paris"}, {"berlin", "Europe/Berlin"}, {"madrid", "Europe/Madrid"}, {"rome", "Europe/Rome"},
        {"amsterdam", "Europe/Amsterdam"}, {"stockholm", "Europe/Stockholm"}, {"zurich", "Europe/Zurich"}, {"athens", "Europe/Athens"},
        {"istanbul", "Europe/Istanbul"}, {"moscow", "Europe/Moscow"}, {"cairo", "Africa/Cairo"}, {"lagos", "Africa/Lagos"},
        {"nairobi", "Africa/Nairobi"}, {"johannesburg", "Africa/Johannesburg"}, {"dubai", "Asia/Dubai"}, {"karachi", "Asia/Karachi"},
        {"lahore", "Asia/Karachi"}, {"islamabad", "Asia/Karachi"}, {"delhi", "Asia/Kolkata"}, {"mumbai", "Asia/Kolkata"},
        {"bangalore", "Asia/Kolkata"}, {"dhaka", "Asia/Dhaka"}, {"bangkok", "Asia/Bangkok"}, {"jakarta", "Asia/Jakarta"},
        {"singapore", "Asia/Singapore"}, {"hong kong", "Asia/Hong_Kong"}, {"shanghai", "Asia/Shanghai"}, {"beijing", "Asia/Shanghai"},
        {"taipei", "Asia/Taipei"}, {"seoul", "Asia/Seoul"}, {"tokyo", "Asia/Tokyo"}, {"manila", "Asia/Manila"},
        {"sydney", "Australia/Sydney"}, {"melbourne", "Australia/Melbourne"}, {"perth", "Australia/Perth"},
        {"auckland", "Pacific/Auckland"}, {"honolulu", "Pacific/Honolulu"}, {"anchorage", "America/Anchorage"},
        {"los angeles", "America/Los_Angeles"}, {"la", "America/Los_Angeles"}, {"san francisco", "America/Los_Angeles"},
        {"seattle", "America/Los_Angeles"}, {"vancouver", "America/Vancouver"}, {"denver", "America/Denver"},
        {"chicago", "America/Chicago"}, {"mexico city", "America/Mexico_City"}, {"new york", "America/New_York"}, {"nyc", "America/New_York"},
        {"boston", "America/New_York"}, {"toronto", "America/Toronto"}, {"montreal", "America/Toronto"}, {"sao paulo", "America/Sao_Paulo"},
        {"buenos aires", "America/Argentina/Buenos_Aires"}, {"utc", "UTC"}, {"gmt", "UTC"},
    };
    return c;
}

QJsonObject timeZones(const QString &text)
{
    static const QRegularExpression re(QStringLiteral(R"(^(\d{1,2})(?::(\d{2}))?\s*(am|pm)?\s+([a-z .]+?)\s+(?:in|to)\s+([a-z .]+)$)"),
                                       QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(text.trimmed());
    if (!m.hasMatch()) return {};
    const QString from = m.captured(4).trimmed().toLower(), to = m.captured(5).trimmed().toLower();
    if (!cities().contains(from) || !cities().contains(to)) return {};
    int h = m.captured(1).toInt();
    const int min = m.captured(2).toInt();
    const QString ampm = m.captured(3).toLower();
    if (ampm == QLatin1String("pm") && h < 12) h += 12;
    if (ampm == QLatin1String("am") && h == 12) h = 0;
    if (h > 23 || min > 59) return {};
    const QTimeZone fz(cities().value(from)), tz(cities().value(to));
    if (!fz.isValid() || !tz.isValid()) return {};
    const QDate today = QDateTime::currentDateTime(fz).date();
    const QDateTime there = QDateTime(today, QTime(h, min), fz).toTimeZone(tz);
    const QString shown = zirah::language::date(there, QStringLiteral("HH:mm ddd d MMM"));
    return {{"expr", text.trimmed()}, {"result", shown}, {"copy", there.toString(QStringLiteral("HH:mm"))}, {"kind", "time"}};
}

QDate parseDay(QString s)
{
    s = s.trimmed();
    const QDate today = QDate::currentDate();
    if (s.compare(QLatin1String("christmas"), Qt::CaseInsensitive) == 0) return QDate(today.year(), 12, 25);
    for (const char *f : {"yyyy-MM-dd", "d MMM yyyy", "d MMMM yyyy", "MMM d yyyy", "MMMM d yyyy", "d/M/yyyy"}) {
        const QDate d = QLocale::c().toDate(s, QString::fromLatin1(f));
        if (d.isValid()) return d;
    }
    for (const char *f : {"d MMM", "d MMMM", "MMM d", "MMMM d"}) {
        QDate d = QLocale::c().toDate(s + QStringLiteral(" %1").arg(today.year()), QString::fromLatin1(f) + QStringLiteral(" yyyy"));
        if (d.isValid()) return d;
    }
    return {};
}

QJsonObject dates(const QString &text)
{
    static const QRegularExpression re(QStringLiteral(R"(^days?\s+(until|till|to|since|from)\s+(.+)$)"), QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(text.trimmed());
    if (!m.hasMatch()) return {};
    QDate d = parseDay(m.captured(2));
    if (!d.isValid()) return {};
    const QDate today = QDate::currentDate();
    const bool until = !m.captured(1).startsWith(QLatin1String("s"), Qt::CaseInsensitive) && m.captured(1).compare(QLatin1String("from"), Qt::CaseInsensitive) != 0;
    // "25 Dec" that has gone by this year: next year's
    if (until && d < today && !m.captured(2).contains(QRegularExpression(QStringLiteral("\\d{4}")))) d = d.addYears(1);
    const qint64 days = until ? today.daysTo(d) : d.daysTo(today);
    const QString shown = days == 1 ? QStringLiteral("1 day") : QStringLiteral("%1 days").arg(days);
    return {{"expr", text.trimmed()}, {"result", shown}, {"copy", QString::number(days)}, {"kind", "date"}};
}

bool mentionsCurrency(const QString &text)
{
    if (text.contains(QRegularExpression(QStringLiteral("[$€£¥₹₩₽]")))) return true;
    static const QRegularExpression word(QStringLiteral("[A-Za-z]+"));
    for (auto it = word.globalMatch(text); it.hasNext();) {
        const QString w = it.next().captured(0);
        if (w.size() < 2) continue;
        Unit *u = CALCULATOR->getActiveUnit(str(w));
        if (u && u->isCurrency()) return true;
    }
    return false;
}
}

Sums::~Sums()
{
    if (m_loaded) delete CALCULATOR;
}

bool Sums::load()
{
    if (m_loaded) return true;
    if (m_failed) return false;
    new Calculator(true);
    CALCULATOR->setExchangeRatesWarningEnabled(false);
    // No exchange rates at all: nothing is ever fetched, and currencies are refused
    if (!CALCULATOR->loadGlobalDefinitions()) {
        m_failed = true;
        delete CALCULATOR;
        return false;
    }
    CALCULATOR->setPrecision(10);
    while (CALCULATOR->message()) CALCULATOR->nextMessage();
    m_loaded = true;
    return true;
}

QJsonObject Sums::calc(const QString &input)
{
    QString text = input.trimmed();
    if (text.isEmpty() || text.size() > 200 || !text.contains(QRegularExpression(QStringLiteral("\\d")))) return {};
    if (QJsonObject t = timeZones(text); !t.isEmpty()) return t;
    if (QJsonObject d = dates(text); !d.isEmpty()) return d;
    // A plain number, a year, a file name with a number in it: not a sum
    static const QRegularExpression needs(QStringLiteral(R"([-+*/×÷^%−]|\b(to|in|of|sqrt|sin|cos|tan|log|ln)\b|\d\s*[a-zA-Zµ°]+)"),
                                          QRegularExpression::CaseInsensitiveOption);
    if (!needs.match(text).hasMatch()) return {};
    if (text.contains(QRegularExpression(QStringLiteral(R"(\.\w{2,4}$|[_\\]|/\w+/)")))) return {};   // a file name or a path
    if (!load()) return {};
    if (mentionsCurrency(text))
        return {{"expr", text}, {"refused", "Not here: currency rates change daily and would need the internet. Calculator converts with the rates it has."}};

    QString expr = text;
    expr.replace(QChar(0x2212), QLatin1Char('-')).replace(QChar(0xD7), QLatin1Char('*')).replace(QChar(0xF7), QLatin1Char('/'));
    // 4,200 → 4200 (the comma is a thousands mark here, not a list)
    static const QRegularExpression thousands(QStringLiteral(R"((\d),(\d{3})(?!\d))"));
    while (expr.contains(thousands)) expr.replace(thousands, QStringLiteral("\\1\\2"));
    // 18% of 2450 → (18/100)*2450
    static const QRegularExpression percentOf(QStringLiteral(R"((\d+(?:\.\d+)?)\s*%\s*of\s+)"), QRegularExpression::CaseInsensitiveOption);
    expr.replace(percentOf, QStringLiteral("(\\1/100)*"));
    // "… in cm", "… in hex": the last "in" before a unit or a base means "to"
    QString kind = QStringLiteral("sum");
    static const QRegularExpression inUnit(QStringLiteral(R"(^(.*\S)\s+(?:in|to|as|->)\s+([A-Za-zµ°/²³ ]+)$)"), QRegularExpression::CaseInsensitiveOption);
    if (const auto m = inUnit.match(expr); m.hasMatch()) {
        const QString target = m.captured(2).trimmed().toLower();
        const QHash<QString, QString> bases{{"decimal", ""}, {"dec", ""}, {"hex", "hex"}, {"hexadecimal", "hex"}, {"binary", "bin"},
                                            {"bin", "bin"}, {"octal", "oct"}, {"oct", "oct"}, {"roman", "roman"}};
        if (bases.contains(target)) {
            expr = bases.value(target).isEmpty() ? m.captured(1) : m.captured(1) + QStringLiteral(" to ") + bases.value(target);
            kind = QStringLiteral("number");
        } else {
            expr = m.captured(1) + QStringLiteral(" to ") + m.captured(2).trimmed();
            kind = QStringLiteral("units");
        }
    } else if (expr.contains(QLatin1Char('%'))) {
        kind = QStringLiteral("percent");
    } else if (expr.contains(QRegularExpression(QStringLiteral("0x[0-9a-f]+|0b[01]+"), QRegularExpression::CaseInsensitiveOption))) {
        kind = QStringLiteral("number");
    }

    EvaluationOptions eo;
    eo.approximation = APPROXIMATION_TRY_EXACT;
    eo.parse_options.read_precision = DONT_READ_PRECISION;
    eo.parse_options.limit_implicit_multiplication = false;
    eo.structuring = STRUCTURING_SIMPLIFY;
    PrintOptions po;
    po.use_unicode_signs = true;
    po.multiplication_sign = MULTIPLICATION_SIGN_X;
    po.number_fraction_format = FRACTION_DECIMAL;
    po.use_unit_prefixes = false;
    po.digit_grouping = DIGIT_GROUPING_STANDARD;
    po.max_decimals = 6;
    po.use_max_decimals = true;
    po.spacious = true;

    CALCULATOR->clearMessages();
    MathStructure parsed;
    MathStructure result;
    const std::string in = CALCULATOR->unlocalizeExpression(str(expr), eo.parse_options);
    if (!CALCULATOR->calculate(&result, in, kMsecs, eo, &parsed) || CALCULATOR->aborted()) return {};
    bool error = false;
    while (CalculatorMessage *msg = CALCULATOR->message()) {
        if (msg->type() == MESSAGE_ERROR) error = true;
        CALCULATOR->nextMessage();
    }
    if (error || result.containsUnknowns() || parsed.containsUnknowns() || result.isAborted()) return {};
    QString shown = qstr(result.print(po));
    if (shown.isEmpty() || shown == text) return {};
    // The plain number to copy, without grouping marks
    PrintOptions plain = po;
    plain.digit_grouping = DIGIT_GROUPING_NONE;
    plain.use_unicode_signs = false;
    QString copy = qstr(result.print(plain));
    return {{"expr", text}, {"result", shown}, {"copy", copy}, {"kind", kind}};
}
