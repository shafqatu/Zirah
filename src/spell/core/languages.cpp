#include "languages.h"

#include <QLocale>

namespace zirah::spell
{

const QList<Language> &languages()
{
    // Debian 13's lists, as scripts/language-addons.py copies them (only the
    // .aff and .dic, never the .bdic copies for Chromium)
    static const QList<Language> all{
        {"en", "en_GB en_US", "", Kind::Hunspell, QChar::Script_Latin},
        {"sv", "sv_SE", "lang-sv", Kind::Hunspell, QChar::Script_Latin},
        {"da", "da_DK", "lang-da", Kind::Hunspell, QChar::Script_Latin},
        {"nb", "nb_NO", "lang-nb", Kind::Hunspell, QChar::Script_Latin},
        {"fi", "", "lang-fi", Kind::Voikko, QChar::Script_Latin},
        {"de", "de_DE", "lang-de", Kind::Hunspell, QChar::Script_Latin},
        {"nl", "nl nl_NL", "lang-nl", Kind::Hunspell, QChar::Script_Latin},
        {"fr", "fr fr_FR", "lang-fr", Kind::Hunspell, QChar::Script_Latin},
        {"es", "es_ES", "lang-es", Kind::Hunspell, QChar::Script_Latin},
        {"ca", "ca ca_ES", "lang-ca", Kind::Hunspell, QChar::Script_Latin},
        {"it", "it_IT", "lang-it", Kind::Hunspell, QChar::Script_Latin},
        {"pt", "pt_PT", "lang-pt", Kind::Hunspell, QChar::Script_Latin},
        {"pt_BR", "pt_BR", "lang-pt-br", Kind::Hunspell, QChar::Script_Latin},
        {"pl", "pl_PL", "lang-pl", Kind::Hunspell, QChar::Script_Latin},
        {"cs", "cs_CZ", "lang-cs", Kind::Hunspell, QChar::Script_Latin},
        {"sk", "sk_SK", "lang-sk", Kind::Hunspell, QChar::Script_Latin},
        {"hu", "hu_HU", "lang-hu", Kind::Hunspell, QChar::Script_Latin},
        {"ro", "ro_RO", "lang-ro", Kind::Hunspell, QChar::Script_Latin},
        {"hr", "hr_HR", "lang-hr", Kind::Hunspell, QChar::Script_Latin},
        {"sl", "sl_SI", "lang-sl", Kind::Hunspell, QChar::Script_Latin},
        {"et", "et_EE", "lang-et", Kind::Hunspell, QChar::Script_Latin},
        {"lv", "lv_LV", "lang-lv", Kind::Hunspell, QChar::Script_Latin},
        {"lt", "lt_LT", "lang-lt", Kind::Hunspell, QChar::Script_Latin},
        {"tr", "tr_TR", "lang-tr", Kind::Hunspell, QChar::Script_Latin},
        {"id", "id_ID", "lang-id", Kind::Hunspell, QChar::Script_Latin},
        {"vi", "vi_VN", "lang-vi", Kind::Hunspell, QChar::Script_Latin},
        {"af", "af_ZA", "lang-af", Kind::Hunspell, QChar::Script_Latin},
        {"sw", "sw_TZ", "lang-sw", Kind::Hunspell, QChar::Script_Latin},
        {"ar", "ar", "lang-ar", Kind::Hunspell, QChar::Script_Arabic},
        {"hi", "hi_IN", "lang-hi", Kind::Hunspell, QChar::Script_Devanagari},
        // Spelling only (0.9.7, OK'd 23 Dec 2026): Zirah doesn't speak these yet,
        // their packs bring the list alone. Each is checked only against words
        // in its own letters, so Cyrillic words go to Russian and Ukrainian
        {"ru", "ru_RU", "lang-ru", Kind::Hunspell, QChar::Script_Cyrillic},
        {"uk", "uk_UA", "lang-uk", Kind::Hunspell, QChar::Script_Cyrillic},
        {"el", "el_GR", "lang-el", Kind::Hunspell, QChar::Script_Greek},
        {"he", "he_IL he", "lang-he", Kind::Hunspell, QChar::Script_Hebrew},
        {"eu", "eu eu_ES", "lang-eu", Kind::Hunspell, QChar::Script_Latin},
        {"gl", "gl_ES gl", "lang-gl", Kind::Hunspell, QChar::Script_Latin},
        // No good free list (21 Dec 2026): leave them out rather than make one
        {"ur", "", "", Kind::None, QChar::Script_Arabic},
        {"ps", "", "", Kind::None, QChar::Script_Arabic},
        {"ms", "", "", Kind::None, QChar::Script_Latin},
        {"fil", "", "", Kind::None, QChar::Script_Latin},
        {"zh_CN", "", "", Kind::Unneeded, QChar::Script_Han},
        {"zh", "", "", Kind::Unneeded, QChar::Script_Han},
    };
    return all;
}

const Language *languageFor(const QString &code)
{
    const QString full = code.section(u'.', 0, 0).section(u'@', 0, 0);
    const QString base = full.section(u'_', 0, 0);
    for (const QString &want : {full, base}) {
        for (const Language &l : languages())
            if (want == QLatin1String(l.code)) return &l;
    }
    // Filipino's locale is fil_PH or tl_PH
    if (base == QLatin1String("tl")) return languageFor(QStringLiteral("fil"));
    return nullptr;
}

QString englishList(const QString &code, const QString &choice)
{
    if (choice == QLatin1String("en_GB") || choice == QLatin1String("en_US")) return choice;
    // American spelling where it's the country's: the United States, Canada's
    // (mostly American) and the Philippines'; British everywhere else
    const QString country = code.section(u'.', 0, 0).section(u'_', 1, 1);
    if (country == QLatin1String("US") || country == QLatin1String("CA") || country == QLatin1String("PH")) return QStringLiteral("en_US");
    if (country.isEmpty()) return QStringLiteral("en_US");
    return QStringLiteral("en_GB");
}

QString nativeName(const QString &code, const QString &englishChoice)
{
    const QString full = code.section(u'.', 0, 0).section(u'@', 0, 0);
    const QString base = full.section(u'_', 0, 0);
    if (base == QLatin1String("en"))
        return englishList(full, englishChoice) == QLatin1String("en_GB") ? QStringLiteral("English (UK)") : QStringLiteral("English (US)");
    if (full == QLatin1String("pt_BR")) return QStringLiteral("Português (Brasil)");
    if (base == QLatin1String("pt")) return QStringLiteral("Português (Portugal)");
    if (base == QLatin1String("fil") || base == QLatin1String("tl")) return QStringLiteral("Filipino");
    // (CLDR names Spain's "español de España", even asked for "es")
    if (base == QLatin1String("es")) return QStringLiteral("Español");
    // The language's own name, not its country's variant ("Español", not
    // "Español de España"): Control Panel names the country with the formats
    QString name = QLocale(base).nativeLanguageName();
    if (name.isEmpty() || QLocale(base).language() == QLocale::C) name = full;
    // CLDR writes some in small letters ("español", "français"): a name on its own starts big
    if (!name.isEmpty() && name.at(0).isLower()) name[0] = name.at(0).toUpper();
    return name;
}

QChar::Script scriptOf(const QString &word)
{
    for (int i = 0; i < word.size(); ++i) {
        char32_t c = word.at(i).unicode();
        if (QChar::isHighSurrogate(c) && i + 1 < word.size()) c = QChar::surrogateToUcs4(word.at(i), word.at(i + 1));
        if (QChar::isLetter(c)) return QChar::script(c);
    }
    return QChar::Script_Unknown;
}

bool alphabetHas(const QString &code, const QString &word)
{
    static const QString russian = QStringLiteral("абвгдеёжзийклмнопрстуфхцчшщъыьэюя");
    // (with Ukrainian's apostrophe ʼ, U+02BC, which counts as a letter: "мʼясо")
    static const QString ukrainian = QStringLiteral("абвгґдеєжзиіїйклмнопрстуфхцчшщьюяʼ");
    const QString lang = code.section(u'_', 0, 0);
    const QString *letters = lang == QLatin1String("ru") ? &russian : lang == QLatin1String("uk") ? &ukrainian : nullptr;
    if (!letters) return true;
    for (const QChar c : word)
        if (c.isLetter() && !letters->contains(c.toLower())) return false;
    return true;
}

QString guessLanguage(const QString &word)
{
    switch (scriptOf(word)) {
    case QChar::Script_Greek:
        return QStringLiteral("el");
    case QChar::Script_Hebrew:
        return QStringLiteral("he");
    case QChar::Script_Cyrillic: {
        // Letters of Cyrillic's other languages (Serbian, Macedonian, Belarusian,
        // Kazakh, Tatar…): not Russian or Ukrainian, so no guess
        static const QString others = QStringLiteral("ђћџљњјўѓќѕәғқңөұүһҗҙҫӣӯҷҳӑӗӳӹ");
        static const QString ukrainian = QStringLiteral("іїєґ");
        bool uk = false;
        for (const QChar c : word) {
            const QChar l = c.toLower();
            if (others.contains(l)) return {};
            uk = uk || ukrainian.contains(l);
        }
        return uk ? QStringLiteral("uk") : QStringLiteral("ru");
    }
    default:
        return {};
    }
}

}   // namespace zirah::spell
