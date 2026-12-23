#pragma once
// The add-ons' names and variants in the person's language. The catalog
// (/usr/share/zirah/addons/*.conf, mkosi/mkosi.profiles/sealed/mkosi.extra)
// keeps its Title= and Variant= in English, and zirah-updated hands them on as
// they are; Control Panel (Drivers, Software, Updates) and Dictionary turn them
// here. A name in brackets at the end of a title stays as it is: "Virtual
// machines (QEMU)" is "Virtual machines (%1)" below, so a new version
// ("LibreOffice 26.8") needs no new words. An add-on whose text isn't below
// shows the catalog's English: a new or changed Title=/Variant= needs its line
// here, and its words in every language (scripts/translations.py check).
// Description= isn't shown anywhere, so it isn't here.

#include <QCoreApplication>
#include <QRegularExpression>
#include <QSet>
#include <QString>

namespace zirah::addontexts
{
inline const char *const kTexts[] = {
    QT_TRANSLATE_NOOP("AddonTexts", "AAC sound for earbuds"),
    QT_TRANSLATE_NOOP("AddonTexts", "Afrikaans dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Afrikaans for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Arabic dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Arabic for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Basque for spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Bulgarian dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Catalan dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Catalan for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Check for viruses (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Chinese (Simplified) for Firefox and Zirah Office"),
    QT_TRANSLATE_NOOP("AddonTexts", "Chinese dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Croatian dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Croatian for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Czech dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Czech for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Danish dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Danish for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Dutch dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Dutch for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Esperanto dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Estonian for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Filipino for Firefox"),
    QT_TRANSLATE_NOOP("AddonTexts", "Finnish dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Finnish for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Fonts for Chinese, Japanese and Korean"),
    QT_TRANSLATE_NOOP("AddonTexts", "French dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "French for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "German dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "German for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Greek dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Greek for spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Hindi dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Hindi for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Hungarian dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Hungarian for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Icelandic dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Indonesian dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Indonesian for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Irish dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Italian dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Italian for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Japanese dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Japanese typing (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Khasi dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Kurdish dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Latin dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Latvian for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Lithuanian dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Lithuanian for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Malay for Firefox"),
    QT_TRANSLATE_NOOP("AddonTexts", "Norwegian dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Norwegian for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "NVIDIA driver"),
    QT_TRANSLATE_NOOP("AddonTexts", "NVIDIA's closed kernel modules, for cards before Turing and for Turing laptops (GTX 16, RTX 20), where they save battery"),
    QT_TRANSLATE_NOOP("AddonTexts", "NVIDIA's open kernel modules, for Turing and newer"),
    QT_TRANSLATE_NOOP("AddonTexts", "Office editor (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Polish dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Polish for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Portuguese (Brazil) for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Portuguese (Portugal) for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Portuguese dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Professor's pictures (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Romani dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Romanian for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Russian dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Russian for spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Screen reader (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Serbian dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Slovak dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Slovak for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Slovenian dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Slovenian for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Spanish dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Spanish for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Speech (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Swahili dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Swahili for spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Swedish dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Swedish for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Turkish dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Turkish for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Ukrainian for spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Vietnamese for Firefox, Zirah Office and spelling"),
    QT_TRANSLATE_NOOP("AddonTexts", "Virtual machines (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Welsh dictionary (%1)"),
    QT_TRANSLATE_NOOP("AddonTexts", "Zirah test add-on"),
};

/** An add-on's Title= or Variant= in the person's language, or as it is. */
inline QString inLanguage(const QString &english)
{
    static const QSet<QString> known = [] {
        QSet<QString> s;
        for (const char *t : kTexts) s.insert(QString::fromUtf8(t));
        return s;
    }();
    const auto turn = [](const QString &key) { return QCoreApplication::translate("AddonTexts", key.toUtf8().constData()); };
    if (known.contains(english)) return turn(english);
    static const QRegularExpression named(QStringLiteral("^(.*) \\(([^()]*)\\)$"));
    if (const QRegularExpressionMatch m = named.match(english); m.hasMatch()) {
        const QString key = m.captured(1) + QStringLiteral(" (%1)");
        if (known.contains(key)) return turn(key).arg(m.captured(2));
    }
    return english;
}

/** Its title for a line that adds "add-on" itself ("NVIDIA add-on: here"):
 *  without the closing "driver" or "add-on" of the English */
inline QString shortTitle(const QString &english)
{
    QString s = english;
    for (const QLatin1String end : {QLatin1String(" driver"), QLatin1String(" add-on")})
        if (s.endsWith(end)) return inLanguage(s.chopped(end.size()));
    return inLanguage(s);
}
}   // namespace zirah::addontexts
