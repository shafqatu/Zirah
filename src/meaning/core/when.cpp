// SPDX-License-Identifier: GPL-3.0-or-later
#include "when.h"
#include "textfold.h"

#include <QCoreApplication>
#include <QHash>
#include <QList>
#include <QSet>

namespace zirah::meaning
{
namespace
{
struct Word
{
    QString folded;
    qsizetype at, length;
    bool capital;
};

QList<Word> wordsOf(const QString &text)
{
    QList<Word> out;
    qsizetype from = -1;
    for (qsizetype i = 0; i <= text.size(); ++i) {
        const bool in = i < text.size() && (text[i].isLetterOrNumber() || text[i].isMark() || text[i] == QChar(0x200c));
        if (in && from < 0) from = i;
        if (!in && from >= 0) {
            const QString w = text.mid(from, i - from);
            out.append({zirah::fold(w), from, i - from, w[0].isUpper()});
            from = -1;
        }
    }
    return out;
}

// Words that say "a time comes next", in the languages typed most
bool leadsIn(const QString &w)
{
    static const QSet<QString> set{"from", "in", "of", "during", "since", "last", "this", "von", "vom", "im", "aus", "seit", "letzten",
                                   "de", "du", "en", "del", "di", "da", "van", "uit", "fra", "fran", "i", "z", "od"};
    return set.contains(w);
}

// After it, where the little words follow: "مارچ کی …", "मार्च की …"
bool leadsOut(const QString &w)
{
    static const QSet<QString> set = [] {
        QSet<QString> s;
        for (const char *x : {"کی", "کے", "کا", "میں", "سے", "والی", "والا", "والے", "की", "के", "का", "में", "से", "वाली", "वाला"}) s.insert(zirah::fold(QString::fromUtf8(x)));
        return s;
    }();
    return set.contains(w);
}

// Months that are ordinary words too: only where a time is clearly meant
bool ambiguous(const QString &w)
{
    static const QSet<QString> set{"may", "march", "mars", "mai", "mart", "mar", "dec", "jan", "sep", "ocak", "ekim", "maj", "maja"};
    return set.contains(w);
}

QHash<QString, int> months(const QLocale &language)
{
    QHash<QString, int> m;
    for (const QLocale &l : {QLocale(QLocale::English), language})
        for (int i = 1; i <= 12; ++i)
            for (const QString &n : {l.standaloneMonthName(i), l.monthName(i), l.standaloneMonthName(i, QLocale::ShortFormat)}) {
                QString f = zirah::fold(n);
                while (f.endsWith(u'.')) f.chop(1);
                // Names of more than one word or of numbers ("3月") are found as a whole below
                if (f.size() >= 3 && !f.contains(u' ') && f[0].isLetter()) m.insert(f, i);
            }
    return m;
}

int yearOf(const QString &w, int thisYear)
{
    if (w.size() != 4) return 0;
    bool ok = false;
    const int y = w.toInt(&ok);
    return ok && y >= 1970 && y <= thisYear ? y : 0;
}

QString tr(const char *s, const char *note) { return QCoreApplication::translate("QObject", s, note); }
}

When when(const QString &text, const QDate &today, const QLocale &language)
{
    When out;
    const QList<Word> words = wordsOf(text);
    auto take = [&](qsizetype first, qsizetype last) {
        // "… from March": the little word before goes too
        if (first > 0 && leadsIn(words[first - 1].folded)) --first;
        if (last + 1 < words.size() && leadsOut(words[last + 1].folded)) {
            const qsizetype a = words[first].at, b = words[last + 1].at + words[last + 1].length;
            out.said = text.mid(a, words[last].at + words[last].length - a);
            out.rest = (text.left(a).trimmed() + QLatin1Char(' ') + text.mid(b).trimmed()).trimmed();
            return;
        }
        const qsizetype a = words[first].at, b = words[last].at + words[last].length;
        out.said = text.mid(words[first].at, b - a);
        out.rest = (text.left(a).trimmed() + QLatin1Char(' ') + text.mid(b).trimmed()).trimmed();
    };
    // ---- a month, with or without its year; or a year by itself after "from" or "in"
    const QHash<QString, int> names = months(language);
    for (qsizetype i = 0; i < words.size(); ++i) {
        const int month = names.value(words[i].folded);
        const int after = i + 1 < words.size() ? yearOf(words[i + 1].folded, today.year()) : 0;
        const bool led = i > 0 && leadsIn(words[i - 1].folded);
        if (month) {
            // "may" and "march" are words, short forms ("Mar") too: a year or a "from" must be beside them
            if ((ambiguous(words[i].folded) || words[i].length <= 3) && !after && !led) continue;
            int year = after ? after : today.year();
            if (!after && month > today.month()) --year;   // the last one there was
            out.from = QDate(year, month, 1);
            out.to = out.from.addMonths(1);
            out.month = true;
            take(i, after ? i + 1 : i);
            return out;
        }
        if (led && words[i - 1].folded != QLatin1String("last") && words[i - 1].folded != QLatin1String("this")) {
            if (const int year = yearOf(words[i].folded, today.year())) {
                out.from = QDate(year, 1, 1);
                out.to = QDate(year + 1, 1, 1);
                out.year = true;
                take(i, i);
                return out;
            }
        }
    }
    // ---- the other ways to say it
    struct Phrase
    {
        QString said;
        QDate from, to;
    };
    const QDate week = today.addDays(1 - today.dayOfWeek()), monthStart(today.year(), today.month(), 1);
    // The last summer (June to August) and winter (December to February) that have begun
    const int summer = today >= QDate(today.year(), 6, 1) ? today.year() : today.year() - 1;
    const int winter = today >= QDate(today.year(), 12, 1) ? today.year() : today.year() - 1;
    const char *note = QT_TRANSLATE_NOOP("QObject", "Ways to say it in a search, as people type them, with | between them");
    const QList<Phrase> phrases{
        {tr("yesterday", note), today.addDays(-1), today},
        {tr("today", note), today, today.addDays(1)},
        {tr("last week|past week", note), week.addDays(-7), week},
        {tr("this week", note), week, today.addDays(1)},
        {tr("last month|past month", note), monthStart.addMonths(-1), monthStart},
        {tr("this month", note), monthStart, today.addDays(1)},
        {tr("last year", note), QDate(today.year() - 1, 1, 1), QDate(today.year(), 1, 1)},
        {tr("this year", note), QDate(today.year(), 1, 1), today.addDays(1)},
        {tr("last summer|this summer", note), QDate(summer, 6, 1), QDate(summer, 9, 1)},
        {tr("last winter|this winter", note), QDate(winter, 12, 1), QDate(winter + 1, 3, 1)}};
    static const char *english[] = {"yesterday", "today", "last week|past week", "this week", "last month|past month", "this month",
                                    "last year", "this year", "last summer|this summer", "last winter|this winter"};
    for (qsizetype p = 0; p < phrases.size(); ++p) {
        QStringList ways = phrases[p].said.split(u'|', Qt::SkipEmptyParts);
        ways += QString::fromLatin1(english[p]).split(u'|');
        for (const QString &way : std::as_const(ways)) {
            const QList<Word> w = wordsOf(way);
            if (w.isEmpty() || w.size() > words.size()) continue;
            for (qsizetype i = 0; i + w.size() <= words.size(); ++i) {
                qsizetype n = 0;
                while (n < w.size() && words[i + n].folded == w[n].folded) ++n;
                if (n < w.size()) continue;
                out.from = phrases[p].from;
                out.to = phrases[p].to;
                take(i, i + w.size() - 1);
                return out;
            }
        }
    }
    return out;
}
}
