#include "language.h"

#include <QRegularExpression>

#include <QCalendar>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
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
}
}
