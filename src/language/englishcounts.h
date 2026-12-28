// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// English has no translation file, so Qt fills in a counting text's number
// and nothing else: "1 notification(s)". EnglishCounts picks the ending
// instead: none for one, the "s" or "es" for any other number ("%n match(es)":
// 1 match, 2 matches). Every other text stays the source's own. language.cpp
// installs it when no language's translator is (English, or a language the
// program doesn't speak yet).
#include <QRegularExpression>
#include <QString>
#include <QTranslator>
#include <cstring>

namespace zirah::language
{
class EnglishCounts : public QTranslator
{
public:
    using QTranslator::QTranslator;
    bool isEmpty() const override { return false; }
    QString translate(const char *, const char *source, const char *, int n) const override
    {
        if (n < 0 || !source || !std::strchr(source, '(')) return {};
        static const QRegularExpression ending(QStringLiteral("(?<=[A-Za-z])\\((e?s)\\)"));
        QString s = QString::fromUtf8(source);
        if (!s.contains(ending)) return {};
        // (Qt puts the number in for %n afterwards, as it does for a translation)
        return s.replace(ending, n == 1 ? QString() : QStringLiteral("\\1"));
    }
};
}
