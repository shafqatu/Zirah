// SPDX-License-Identifier: GPL-3.0-or-later
#include "typingflags.h"

#include <QHash>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>

namespace zirah::typingflags {

QString hereCountry() { return QLocale::territoryToCode(QLocale().territory()).toLower(); }

// The flag of a way to type, as two letters of a country (the top bar,
// the typing menu, the Ctrl+Space strip; the canvas board "KeyboardFlag",
// 21 Dec 2026): a keyboard's own country (keyboard-pk-…: Pakistan), the
// country of an input method's language (Pinyin: China), or none: letters
// then. Arabic is the person's own country's when Arabic is spoken there,
// letters elsewhere. Traditional Chinese keeps its letters.
QString flagFor(const QString &id, const QString &lang, const QString &here)
{
    static const QStringList arabicLands{"sa", "ae", "eg", "ma", "dz", "tn", "iq", "jo", "lb", "sy", "kw", "qa", "bh", "om", "ye", "ly", "sd", "ps", "mr", "so", "dj", "km"};
    const auto arabic = [&here] { return arabicLands.contains(here) ? here : QString(); };
    static const QRegularExpression country(QStringLiteral("^[a-z]{2}$"));
    if (id.startsWith(QLatin1String("keyboard-"))) {
        const QString layout = id.mid(9).section(QLatin1Char('-'), 0, 0);
        if (layout == QLatin1String("ara")) return arabic();
        return country.match(layout).hasMatch() ? layout : QString();
    }
    if (id.endsWith(QLatin1String("-pk"))) return QStringLiteral("pk");
    const QString l = lang.toLower();
    if (l.startsWith(QLatin1String("ar"))) return arabic();
    if (l.startsWith(QLatin1String("zh"))) {
        if (l.startsWith(QLatin1String("zh_hk"))) return QStringLiteral("hk");
        if (l.startsWith(QLatin1String("zh_tw")) || id == QLatin1String("cangjie") || id == QLatin1String("chewing")) return {};
        return QStringLiteral("cn");
    }
    if (l.startsWith(QLatin1String("ja"))) return QStringLiteral("jp");
    if (l.startsWith(QLatin1String("ko"))) return QStringLiteral("kr");
    const QString region = l.section(QLatin1Char('_'), 1, 1).left(2);
    return country.match(region).hasMatch() ? region : QString();
}

// Each way's flag, and a small tag where two share one: the language when
// they differ (Urdu UR, Pashto PS), else the kind of keyboard (US, US
// Dvorak DV)
void addFlags(QVariantList &list, const QString &here)
{
    QHash<QString, QList<int>> byFlag;
    for (int i = 0; i < list.size(); ++i) {
        QVariantMap m = list.at(i).toMap();
        const QString flag = flagFor(m.value("id").toString(), m.value("lang").toString(), here);
        m.insert("flag", flag);
        m.insert("tag", QString());
        list[i] = m;
        if (!flag.isEmpty()) byFlag[flag] << i;
    }
    const auto language = [](const QVariantMap &m) { return m.value("lang").toString().left(2).toLower(); };
    for (auto it = byFlag.cbegin(); it != byFlag.cend(); ++it) {
        if (it->size() < 2) continue;
        QSet<QString> languages;
        for (int i : *it) languages.insert(language(list.at(i).toMap()));
        const bool differ = languages.size() == it->size();
        for (int i : *it) {
            QVariantMap m = list.at(i).toMap();
            const QString id = m.value("id").toString();
            QString tag;
            if (differ && !language(m).isEmpty()) tag = language(m).toUpper();
            else if (id.startsWith(QLatin1String("keyboard-"))) tag = id.mid(9).section(QLatin1Char('-'), 1).left(2).toUpper();
            else tag = m.value("short").toString().left(2);
            m.insert("tag", tag);
            list[i] = m;
        }
    }
}

}   // namespace zirah::typingflags
