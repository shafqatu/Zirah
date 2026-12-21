// SPDX-License-Identifier: GPL-3.0-or-later
#include "tongue.h"

#include <QCoreApplication>
#include <QHash>
#include <QSet>

namespace zirah::meaning
{
QString tongue(const QString &text)
{
    int latin = 0, arabic = 0, deva = 0, han = 0, kana = 0, hangul = 0, other = 0, urdu = 0, pashto = 0, persian = 0;
    const QString t = text.left(4000);
    for (const QChar c : t) {
        const char16_t u = c.unicode();
        if (!c.isLetter()) continue;
        switch (c.script()) {
        case QChar::Script_Latin: ++latin; break;
        case QChar::Script_Arabic:
            ++arabic;
            switch (u) {
            case 0x0679: case 0x0688: case 0x0691: case 0x06ba: case 0x06d2: case 0x06be: case 0x06c1: ++urdu; break;       // ٹ ڈ ڑ ں ے ھ ہ
            case 0x067c: case 0x0689: case 0x0693: case 0x0696: case 0x069a: case 0x06ab: case 0x06bc: case 0x06d0: case 0x06cd: case 0x0681: case 0x0685:
                ++pashto; break;                                                                                            // ټ ډ ړ ږ ښ ګ ڼ ې ۍ ځ څ
            case 0x067e: case 0x0686: case 0x0698: case 0x06af: case 0x06cc: case 0x06a9: ++persian; break;                 // پ چ ژ گ ی ک
            default: break;
            }
            break;
        case QChar::Script_Devanagari: ++deva; break;
        case QChar::Script_Han: ++han; break;
        case QChar::Script_Hiragana:
        case QChar::Script_Katakana: ++kana; break;
        case QChar::Script_Hangul: ++hangul; break;
        default: ++other; break;
        }
    }
    const int all = latin + arabic + deva + han + kana + hangul + other;
    if (all < 2) return {};
    if (arabic * 2 > all) {
        if (pashto > 0 && pashto >= urdu) return QStringLiteral("ps");
        if (urdu > 0) return QStringLiteral("ur");
        // Words without any of the telling letters could be several languages
        return arabic < 12 ? QString() : persian > 0 ? QStringLiteral("fa") : QStringLiteral("ar");
    }
    if (deva * 2 > all) return QStringLiteral("hi");
    if (kana > 0 && (kana + han) * 2 > all) return QStringLiteral("ja");
    if (han * 2 > all) return QStringLiteral("zh");
    if (hangul * 2 > all) return QStringLiteral("ko");
    if (latin * 2 <= all) return {};
    // The small words every text in a language is full of; those two share count for both
    static const QHash<QString, QSet<QString>> small{
        {"en", {"the", "and", "of", "to", "is", "with", "for", "you", "that", "are", "this", "from", "was", "on", "my", "our", "what", "when", "our", "your"}},
        {"de", {"der", "die", "und", "das", "ist", "mit", "für", "nicht", "ein", "eine", "den", "von", "im", "auf", "wir", "sie", "ich", "wann", "unsere", "zum", "ab"}},
        {"fr", {"le", "la", "les", "et", "des", "est", "une", "pour", "dans", "que", "du", "sur", "avec", "nous", "vous", "au", "notre", "mon", "ma"}},
        {"es", {"el", "los", "las", "y", "del", "una", "por", "para", "con", "que", "está", "nuestro", "mi", "al", "se", "cuándo"}},
        {"it", {"il", "gli", "di", "che", "è", "per", "una", "della", "con", "sono", "nel", "nostro", "mio", "alla", "e"}},
        {"pt", {"o", "os", "as", "do", "da", "não", "uma", "para", "com", "em", "são", "nosso", "meu", "ao"}},
        {"nl", {"het", "een", "van", "en", "niet", "voor", "met", "zijn", "dat", "ons", "mijn", "wij", "naar"}},
        {"sv", {"och", "att", "det", "är", "som", "för", "med", "inte", "ett", "vår", "min", "på", "av"}},
        {"pl", {"i", "w", "na", "jest", "nie", "się", "z", "do", "że", "nasz", "dla", "jak", "po"}},
        {"tr", {"ve", "bir", "bu", "için", "ile", "da", "de", "ne", "çok", "var", "olan", "bizim"}}};
    QHash<QString, int> hits;
    int words = 0;
    QString w;
    for (qsizetype i = 0; i <= t.size(); ++i) {
        if (i < t.size() && t[i].isLetter()) { w += t[i].toLower(); continue; }
        if (!w.isEmpty()) {
            ++words;
            for (auto it = small.cbegin(); it != small.cend(); ++it)
                if (it->contains(w)) ++hits[it.key()];
            w.clear();
        }
    }
    QString best;
    int most = 0, second = 0;
    for (auto it = hits.cbegin(); it != hits.cend(); ++it) {
        if (it.value() > most) { second = most; most = it.value(); best = it.key(); }
        else if (it.value() > second) second = it.value();
    }
    // A question has few words: one small word that only one language has is enough there
    if (most == 0 || most == second) return {};
    if (words > 12 && (most * 12 < words || most < second * 3 / 2)) return {};
    return best;
}

QString tongueName(const QString &code)
{
    static const QHash<QString, const char *> names{
        {"en", QT_TRANSLATE_NOOP("QObject", "English")}, {"de", QT_TRANSLATE_NOOP("QObject", "German")}, {"fr", QT_TRANSLATE_NOOP("QObject", "French")},
        {"es", QT_TRANSLATE_NOOP("QObject", "Spanish")}, {"it", QT_TRANSLATE_NOOP("QObject", "Italian")}, {"pt", QT_TRANSLATE_NOOP("QObject", "Portuguese")},
        {"nl", QT_TRANSLATE_NOOP("QObject", "Dutch")}, {"sv", QT_TRANSLATE_NOOP("QObject", "Swedish")}, {"pl", QT_TRANSLATE_NOOP("QObject", "Polish")},
        {"tr", QT_TRANSLATE_NOOP("QObject", "Turkish")}, {"ur", QT_TRANSLATE_NOOP("QObject", "Urdu")}, {"ps", QT_TRANSLATE_NOOP("QObject", "Pashto")},
        {"fa", QT_TRANSLATE_NOOP("QObject", "Persian")}, {"ar", QT_TRANSLATE_NOOP("QObject", "Arabic")}, {"hi", QT_TRANSLATE_NOOP("QObject", "Hindi")},
        {"zh", QT_TRANSLATE_NOOP("QObject", "Chinese")}, {"ja", QT_TRANSLATE_NOOP("QObject", "Japanese")}, {"ko", QT_TRANSLATE_NOOP("QObject", "Korean")}};
    return names.contains(code) ? QCoreApplication::translate("QObject", names.value(code)) : QString();
}

int knows(const QString &code)
{
    if (code == QLatin1String("ps")) return 0;
    if (code == QLatin1String("ur")) return 1;
    return 2;
}
}
