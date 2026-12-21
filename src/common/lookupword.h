#pragma once
// Right-click › Look Up “word” (Notes, Terminal): the shell's Look up card,
// Zirah Dictionary's (src/shell/lookup.h), for a selection of a word or a
// few. It runs "zirah-shell --look-up WORD", as Super+Shift+D does without
// the word; the card reads the dictionaries on this computer only.
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QString>

namespace zirah
{
/** The selection when it's a word or a few (up to three, 40 letters), else "" */
inline QString lookUpWord(const QString &selection)
{
    if (selection.size() > 200) return QString();
    QString t = selection.simplified();
    static const QRegularExpression edge(QStringLiteral("^[^\\p{L}\\p{N}]+|[^\\p{L}\\p{N}]+$"));
    t.remove(edge);
    if (t.isEmpty() || t.size() > 40 || t.count(u' ') > 2) return QString();
    static const QRegularExpression letter(QStringLiteral("\\p{L}"));
    return t.contains(letter) ? t : QString();
}

inline void lookUp(const QString &selection)
{
    const QString w = lookUpWord(selection);
    const QString shell = QStandardPaths::findExecutable(QStringLiteral("zirah-shell"));
    if (!w.isEmpty() && !shell.isEmpty()) QProcess::startDetached(shell, {QStringLiteral("--look-up"), w});
}
}   // namespace zirah
