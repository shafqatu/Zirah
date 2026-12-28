#include "language.h"
#include "clockrule.h"
#include "englishcounts.h"

#include <QRegularExpression>

#include <QCalendar>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMutex>
#include <QStandardPaths>
#include <QTranslator>
#include <unistd.h>

namespace zirah::language
{
namespace
{
QString s_current = QStringLiteral("en");
bool s_rightToLeft = false;

/** "ur_PK.UTF-8" for a locale category, from the session's environment. */
QString category(const char *name)
{
    for (const char *v : {"LC_ALL", name, "LANG"})
        if (const QString s = qEnvironmentVariable(v); !s.isEmpty()) return s;
    return {};
}

/** Names are the formats' language, whatever the digits are. */
const QLocale &names()
{
    static const QLocale l = [] {
        const QString s = category("LC_TIME").section(u'.', 0, 0);
        return s.isEmpty() || s == u"C" || s == u"POSIX" ? QLocale() : QLocale(s);
    }();
    return l;
}

/** The person's zero (LC_NUMERIC): 0, or Urdu and Pashto's ۰, Arabic's ٠ or
 *  Hindi's ०. */
char16_t zero()
{
    static const char16_t z = [] {
        const QString s = category("LC_NUMERIC").section(u'.', 0, 0);
        if (s.isEmpty() || s == u"C" || s == u"POSIX") return u'0';
        const QString d = QLocale(s).zeroDigit();
        const char16_t c = d.size() == 1 ? d[0].unicode() : u'0';
        return c == 0x06F0 || c == 0x0660 || c == 0x0966 ? c : u'0';
    }();
    return z;
}
bool easternDigits() { return zero() != u'0'; }

/** What people in Pakistan call the days, for Qt's own names for them. */
QString pashtoWords(QString s)
{
    static const std::pair<QString, QString> words[] = {
        {QStringLiteral("پينځنۍ"), QStringLiteral("زيارت")}, {QStringLiteral("څلرنۍ"), QStringLiteral("شورو")},
        {QStringLiteral("درېنۍ"), QStringLiteral("نهه")},    {QStringLiteral("دونۍ"), QStringLiteral("ګل")},
        {QStringLiteral("يونۍ"), QStringLiteral("اتوار")},   {QStringLiteral("اونۍ"), QStringLiteral("خالي")},
        {QStringLiteral("غ.م."), QStringLiteral("AM")},      {QStringLiteral("غ.و."), QStringLiteral("PM")}};
    for (const auto &[from, to] : words) s.replace(from, to);
    // and Pakistan's spelling of the months (Qt writes Afghanistan's): whole
    // words only, "مۍ" is a part of other words
    static const std::pair<QRegularExpression, QString> months[] = {
        {QRegularExpression(QStringLiteral("(?<![\\p{L}\\p{M}])(?:اپریل|اپرېل)(?![\\p{L}\\p{M}])")), QStringLiteral("اپرېل")},
        {QRegularExpression(QStringLiteral("(?<![\\p{L}\\p{M}])مۍ(?![\\p{L}\\p{M}])")), QStringLiteral("مئ")},
        {QRegularExpression(QStringLiteral("(?<![\\p{L}\\p{M}])جولای(?![\\p{L}\\p{M}])")), QStringLiteral("جولائي")},
        {QRegularExpression(QStringLiteral("(?<![\\p{L}\\p{M}])(?:سېپتمبر|سپتمبر)(?![\\p{L}\\p{M}])")), QStringLiteral("سېپټمبر")},
        {QRegularExpression(QStringLiteral("(?<![\\p{L}\\p{M}])فېبروري(?![\\p{L}\\p{M}])")), QStringLiteral("فبروري")}};
    for (const auto &[from, to] : months) s.replace(from, to);
    return s;
}

/** The languages a program speaks: "zirah-files ur ps" in programs.txt. */
QStringList spokenBy(const QString &program, const QString &folder)
{
    QFile f(folder + QStringLiteral("/programs.txt"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QStringList lines = QString::fromUtf8(f.readAll()).split(u'\n');
    for (const QString &line : lines)
        if (const QStringList w = line.simplified().split(u' '); w.first() == program) return w.mid(1);
    return {};
}

/** The translations, with the digits written in them (always 0-9 there) as the
 *  person reads them. What belongs to a name or an address stays: "SHA-256",
 *  "Ctrl+1", "192.168.1.4", "%L1". */
class Words : public QTranslator
{
public:
    using QTranslator::QTranslator;
    QString translate(const char *context, const char *source, const char *disambiguation, int n) const override
    {
        QString s = QTranslator::translate(context, source, disambiguation, n);
        if (s.isEmpty() || !easternDigits()) return s;
        const auto plain = [](QChar c) { return c.isNull() || !(c.unicode() < 0x80 && (c.isLetter() || QStringLiteral("%+-_/\\=#\"'@&").contains(c))); };
        for (qsizetype i = 0; i < s.size();) {
            if (s[i] < u'0' || s[i] > u'9') { ++i; continue; }
            qsizetype end = i, dots = 0;
            while (end < s.size() && ((s[end] >= u'0' && s[end] <= u'9') || ((s[end] == u'.' || s[end] == u':' || s[end] == u',') && end + 1 < s.size() && s[end + 1].isDigit()))) dots += s[end++] == u'.';
            if (dots < 2 && plain(i ? s[i - 1] : QChar()) && plain(end < s.size() ? s[end] == u'%' ? QChar() : s[end] : QChar()))
                for (qsizetype j = i; j < end; ++j)
                    if (s[j].isDigit()) s[j] = QChar(char16_t(s[j].unicode() - u'0' + zero()));
            i = end;
        }
        return s;
    }
};

QString said(QString s, const QLocale &l = names())
{
    if (l.language() == QLocale::Pashto) s = pashtoWords(s);
    return digits(s);
}

/** The person's clock and formats, as Control Panel › Language & Region keeps
 *  them in shell.json (read again when it changes): they apply at once, the
 *  session's LC_TIME only at the next sign-in. */
struct Clock
{
    QString hours = QStringLiteral("auto");    // "24", "12", or "auto": the formats' (clockrule.h)
    QString formats;    // "de_DE.UTF-8"; "" is LC_TIME's
};
Clock personsClock()
{
    static QMutex lock;
    static QDateTime seen;
    static Clock clock;
    const QMutexLocker held(&lock);
    const QString path = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/zirah/shell.json");
    const QDateTime changed = QFileInfo(path).lastModified();
    if (changed != seen) {
        seen = changed;
        QFile f(path);
        const QJsonObject prefs = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("prefs")).toObject() : QJsonObject();
        clock.hours = clockrule::choice(prefs.value(QLatin1String("clock.hours")).toVariant(), prefs.value(QLatin1String("clock.24h")).toVariant());
        clock.formats = prefs.value(QLatin1String("region.formats")).toString();
    }
    return clock;
}
QLocale formatsLocale(const QString &formats) { return formats.isEmpty() ? names() : QLocale(formats.section(u'.', 0, 0)); }

/** A long date format in parts: the day (d, dd), the month (M…MMMM), the year,
 *  the weekday (ddd, dddd), and what's written between them (signs, 'words'). */
struct Part
{
    QString text;
    char kind;          // 'd', 'M', 'y', 'w', or ' ' for what's between
};
QList<Part> partsOf(const QString &format)
{
    QList<Part> out;
    const auto between = [&out](const QString &s) {
        if (!out.isEmpty() && out.last().kind == ' ') out.last().text += s;
        else out.append({s, ' '});
    };
    for (qsizetype i = 0; i < format.size();) {
        const QChar c = format[i];
        if (c == u'\'') {    // a 'word', '' inside it being a quote
            qsizetype j = i + 1;
            while (j < format.size() && !(format[j] == u'\'' && (j + 1 >= format.size() || format[j + 1] != u'\''))) j += format[j] == u'\'' ? 2 : 1;
            j = qMin(j + 1, format.size());
            between(format.mid(i, j - i));
            i = j;
            continue;
        }
        if (c == u'd' || c == u'M' || c == u'y') {
            qsizetype j = i;
            while (j < format.size() && format[j] == c) ++j;
            out.append({format.mid(i, j - i), c == u'd' ? (j - i >= 3 ? 'w' : 'd') : char(c.unicode())});
            i = j;
            continue;
        }
        between(QString(c));
        ++i;
    }
    return out;
}
/** What's written right after a part and belongs to it: "." of Hungarian "12.",
 *  "日" of Chinese "12日", up to a space or a comma. */
QString attached(const QString &between)
{
    QString out;
    for (qsizetype i = 0; i < between.size(); ++i) {
        const QChar c = between[i];
        if (c.isSpace() || QStringView(u",\u060C\u3001\uFF0C").contains(c)) break;
        if (c == u'\'') {
            qsizetype j = between.indexOf(u'\'', i + 1);
            if (j < 0) j = between.size() - 1;
            if (i + 1 < between.size() && between[i + 1].isSpace()) break;
            out += between.mid(i, j - i + 1);
            i = j;
            continue;
        }
        out += c;
    }
    return out;
}
QString shortDayFormat(const QLocale &l, bool withYear)
{
    const QList<Part> parts = partsOf(l.dateFormat(QLocale::LongFormat));
    QString out;
    int last = -1;
    bool day = false, month = false;
    for (int i = 0; i < parts.size(); ++i) {
        const Part &p = parts[i];
        if (!(p.kind == 'd' || p.kind == 'M' || (withYear && p.kind == 'y'))) continue;
        if (last >= 0) out += parts[i - 1].kind == ' ' ? parts[i - 1].text : QStringLiteral(" ");
        // short: "Dec" for "December", "2" for "02"
        out += p.kind == 'M' && p.text.size() == 4 ? QStringLiteral("MMM") : p.kind == 'd' ? QStringLiteral("d") : p.text;
        day = day || p.kind == 'd';
        month = month || p.kind == 'M';
        last = i;
    }
    if (!day || !month) return withYear ? QStringLiteral("d MMM yyyy") : QStringLiteral("d MMM");
    if (last + 1 < parts.size() && parts[last + 1].kind == ' ') out += attached(parts[last + 1].text);
    return out;
}
}

QString current() { return s_current; }

bool desktopRightToLeft()
{
    static const bool yes = [] {
        QString first = qEnvironmentVariable("LANGUAGE").section(u':', 0, 0);
        if (first.isEmpty()) first = qEnvironmentVariable("LC_ALL", qEnvironmentVariable("LANG"));
        const QString code = first.section(u'.', 0, 0).section(u'_', 0, 0);
        return !code.isEmpty() && code != u"C" && QLocale(code).textDirection() == Qt::RightToLeft;
    }();
    return yes;
}
bool rightToLeft() { return s_rightToLeft; }

QString digits(QString text)
{
    // Any of the four kinds of digit becomes the person's
    const char16_t z = zero();
    for (QChar &c : text) {
        const char16_t u = c.unicode();
        for (const char16_t from : {char16_t(u'0'), char16_t(0x0660), char16_t(0x06F0), char16_t(0x0966)})
            if (from != z && u >= from && u <= from + 9) { c = QChar(char16_t(u - from + z)); break; }
    }
    return text;
}

QString number(qint64 n) { return digits(QString::number(n)); }
QString date(const QDateTime &when, const QString &format, const QString &formats)
{
    if (formats.isEmpty()) return said(names().toString(when, format));
    const QLocale l(formats.section(u'.', 0, 0));
    return said(l.toString(when, format), l);
}
QString date(QDate day, const QString &format) { return said(names().toString(day, format)); }
QString date(QTime time, const QString &format) { return said(names().toString(time, format)); }

QString dayFormat(bool withYear) { return shortDayFormat(formatsLocale(personsClock().formats), withYear); }

QString day(const QDateTime &when, bool withYear)
{
    const QString formats = personsClock().formats;
    return date(when, shortDayFormat(formatsLocale(formats), withYear), formats);
}

QString dayStart(const QDateTime &when)
{
    const QString formats = personsClock().formats;
    const QLocale l = formatsLocale(formats);
    const QList<Part> parts = partsOf(shortDayFormat(l, false));
    if (parts.isEmpty() || parts.first().kind != 'd') return day(when);
    const QString format = parts.first().text + (parts.size() > 1 && parts[1].kind == ' ' ? attached(parts[1].text) : QString());
    return date(when, format, formats);
}

QString clockFormat(const QString &hours, const QString &formats, bool leadingZero, bool seconds)
{
    const QLocale l = formatsLocale(formats);
    return clockrule::format(clockrule::twentyFour(hours, l), l, leadingZero, seconds);
}
QString clockFormat(bool seconds)
{
    const Clock c = personsClock();
    return clockFormat(c.hours, c.formats, true, seconds);
}
bool twentyFourHours()
{
    const Clock c = personsClock();
    return clockrule::twentyFour(c.hours, formatsLocale(c.formats));
}

QString clock(const QDateTime &when)
{
    const Clock c = personsClock();
    return date(when, clockFormat(c.hours, c.formats), c.formats);
}

QString islamicDate(QDate day, int shift)
{
    const QCalendar calendar(QCalendar::System::IslamicCivil);
    if (!calendar.isValid()) return {};
    const QCalendar::YearMonthDay d = calendar.partsFromDate(day.addDays(shift));
    if (!d.isValid()) return {};
    static const char *const english[] = {"Muharram", "Safar", "Rabi I", "Rabi II", "Jumada I", "Jumada II",
                                          "Rajab", "Shaban", "Ramadan", "Shawwal", "Dhu al-Qadah", "Dhu al-Hijjah"};
    static const char16_t *const urdu[] = {u"محرم", u"صفر", u"ربیع الاول", u"ربیع الثانی", u"جمادی الاول", u"جمادی الثانی",
                                           u"رجب", u"شعبان", u"رمضان", u"شوال", u"ذوالقعدہ", u"ذوالحجہ"};
    static const char16_t *const pashto[] = {u"محرم", u"صفر", u"ربيع الاول", u"ربيع الثاني", u"جمادي الاول", u"جمادي الثاني",
                                             u"رجب", u"شعبان", u"رمضان", u"شوال", u"ذوالقعده", u"ذوالحجه"};
    const int m = d.month - 1;
    const QString month = s_current == u"ur" ? QString::fromUtf16(urdu[m]) : s_current == u"ps" ? QString::fromUtf16(pashto[m]) : QString::fromLatin1(english[m]);
    return number(d.day) + u' ' + month + u' ' + number(d.year);
}

void start()
{
    static bool done = false;
    if (done) return;
    done = true;
    QString wanted = qEnvironmentVariable("LC_ALL", qEnvironmentVariable("LANG"));
    // (LANGUAGE means nothing in the C locale, as in gettext)
    if (wanted.isEmpty() || wanted.startsWith(u"C.") || wanted == u"C" || wanted == u"POSIX") wanted.clear();
    else if (const QString list = qEnvironmentVariable("LANGUAGE"); !list.isEmpty()) wanted = list;
    QString folder = QStringLiteral("/usr/share/zirah/translations");
    // For trying translations out; never for a program with more rights than the person
    if (getuid() == geteuid() && getgid() == getegid() && qEnvironmentVariableIsSet("ZIRAH_TRANSLATIONS"))
        folder = qEnvironmentVariable("ZIRAH_TRANSLATIONS");
    const QString program = QFileInfo(QCoreApplication::applicationFilePath()).fileName();
    const QStringList languages = wanted.split(u':', Qt::SkipEmptyParts);
    const QStringList spoken = spokenBy(program, folder);
    for (const QString &name : languages) {
        // "pt_BR" before "pt" (Portugal's), "zh_CN" only for China's
        const QString full = name.section(u'.', 0, 0).section(u'@', 0, 0);
        const QString code = full.section(u'_', 0, 0);
        if (code == u"en") break;
        for (const QString &c : {full, code}) {
            if (!spoken.contains(c)) continue;
            auto *translator = new Words(QCoreApplication::instance());
            if (!translator->load(folder + QStringLiteral("/zirah_") + c + QStringLiteral(".qm"))) { delete translator; continue; }
            s_current = c;
            s_rightToLeft = QLocale(code).textDirection() == Qt::RightToLeft;
            QCoreApplication::installTranslator(translator);
            return;
        }
    }
    // English, or a language this program doesn't speak yet: English's counting texts
    QCoreApplication::installTranslator(new EnglishCounts(QCoreApplication::instance()));
}
}
