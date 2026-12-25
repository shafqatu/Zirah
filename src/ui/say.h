#pragma once
// Say: words, dates and numbers as the person reads them (src/language), in QML.
//
//   Say.date(new Date(), "dddd d MMMM")   in place of Qt.formatDate(…), which
//                                          writes English whatever the language
//   Say.day(when), Say.day(when, true)    "12 Dec", "Dec 12", "12月12日" (and
//                                          its year), never a fixed "d MMM"
//   Say.dayStart(when)                    "12" of "12–20 Dec", in a span
//   Say.clock(when)                       "14:05" or "2:05 PM", as the
//                                          person's clock is set (their
//                                          choice, else their language's)
//   Say.clockFormat(), (true)             its format ("HH:mm", "h:mm AP"),
//                                          with seconds
//   Say.number(8), Say.digits("12:30")    in the digits the person reads
//   Say.rightToLeft                       this program's windows are turned round
//   Say.desktopRightToLeft                the desktop's are (Urdu, Pashto)
//   Say.language                          "en", "ur", "ps"
//   Say.fold("كتاب") === Say.fold("کتاب")  text as search compares it
//                                          (src/common/textfold.h)
//   Say.foldFind(text, words)             where the words are in the text, as
//                                          search compares them: [from, to, …]
#include "language.h"
#include "../common/textfold.h"
#include <QDateTime>
#include <QObject>
#include <QVariantList>
#include <algorithm>
#include <QtQml/qqmlregistration.h>

class Say : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString language READ language CONSTANT)
    Q_PROPERTY(bool rightToLeft READ rightToLeft CONSTANT)
    // The desktop's language is read from the right (Urdu, Pashto), whether or
    // not this app speaks it yet: its window buttons stand where the others' do
    Q_PROPERTY(bool desktopRightToLeft READ desktopRightToLeft CONSTANT)

public:
    using QObject::QObject;
    QString language() const { return zirah::language::current(); }
    bool rightToLeft() const { return zirah::language::rightToLeft(); }
    bool desktopRightToLeft() const { return zirah::language::desktopRightToLeft(); }
    Q_INVOKABLE QString date(const QDateTime &when, const QString &format) const { return zirah::language::date(when, format); }
    Q_INVOKABLE QString day(const QDateTime &when, bool withYear = false) const { return zirah::language::day(when, withYear); }
    Q_INVOKABLE QString dayStart(const QDateTime &when) const { return zirah::language::dayStart(when); }
    Q_INVOKABLE QString clock(const QDateTime &when) const { return zirah::language::clock(when); }
    Q_INVOKABLE QString clockFormat(bool seconds = false) const { return zirah::language::clockFormat(seconds); }
    Q_INVOKABLE QString number(double n) const { return zirah::language::number(qint64(n)); }
    Q_INVOKABLE QString digits(const QString &text) const { return zirah::language::digits(text); }
    Q_INVOKABLE QString fold(const QString &text) const { return zirah::fold(text); }
    Q_INVOKABLE QVariantList foldFind(const QString &text, const QStringList &words) const
    {
        QList<int> from;
        const QString hay = zirah::fold(text, &from);
        QList<QPair<int, int>> spans;
        for (const QString &w : words) {
            const QString needle = zirah::fold(w);
            if (needle.isEmpty()) continue;
            for (qsizetype at = hay.indexOf(needle); at >= 0; at = hay.indexOf(needle, at + needle.size()))
                spans.append({from.at(at), from.at(at + needle.size())});
        }
        std::sort(spans.begin(), spans.end());
        QVariantList out;
        int end = -1;
        for (const auto &sp : spans) {
            if (!out.isEmpty() && sp.first <= end) {   // overlapping: one span
                end = qMax(end, sp.second);
                out.last() = end;
                continue;
            }
            out << sp.first << sp.second;
            end = sp.second;
        }
        return out;
    }
    Q_INVOKABLE QString islamicDate(const QDateTime &day, int shift = 0) const { return zirah::language::islamicDate(day.date(), shift); }
};
