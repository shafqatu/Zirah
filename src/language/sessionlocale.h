#pragma once
// The locale a session's LANG names for the person's languages (Control Panel
// › Language & Region: "ur_PK:en", in order) and formats ("de_DE.UTF-8"): one
// this computer has. A language without its country ("en", "ur") isn't a
// locale: LANG=en.UTF-8 left every program in plain ASCII (the C locale, "Detected
// locale C" in every Qt program, ANSI_X3.4-1968 in Terminal), found in the
// combined check of 0.9.10 Beta.
//
//   - A language with its country is itself ("ur_PK" → ur_PK.UTF-8).
//   - English alone is the computer's own plain English, C.UTF-8: it's what
//     Control Panel lists before anything is chosen, so putting the list back
//     to it gives the same formats as never choosing (a 24-hour clock, not
//     American English's 12-hour one), unless formats are chosen.
//   - Another language alone takes its country from the formats when they're
//     its own or have that country ("ur" with "ur_IN" or "hi_IN" formats →
//     ur_IN), else its usual one: Zirah's for the languages it speaks
//     (src/language/words.py's LANGS: "ps" → ps_PK, "pt" → pt_PT), Qt's for
//     the others ("de" → de_DE).
//   - Whatever isn't on this computer is passed over; C.UTF-8 at the end,
//     which every Debian has.
//
// Header only, Qt Core only: the shell reads it, and its tests check every
// language Zirah speaks against the list of locales Zirah makes.
#include <QHash>
#include <QLocale>
#include <QString>
#include <QStringList>
#include <functional>

namespace zirah::sessionlocale
{
/** "xx_YY" (or "xx_YY@mod") → its full locale name, "xx_YY.UTF-8@mod". */
inline QString full(const QString &code)
{
    const QString base = code.section(u'@', 0, 0).section(u'.', 0, 0), mod = code.section(u'@', 1);
    return base + QStringLiteral(".UTF-8") + (mod.isEmpty() ? QString() : u'@' + mod);
}

/** A language's usual country ("ps" → "ps_PK"), or "" for none known. */
inline QString usual(const QString &language)
{
    // The languages Zirah speaks, with the country words.py makes their words for
    static const QHash<QString, QString> zirahs{
        {"ur", "ur_PK"}, {"ps", "ps_PK"}, {"sv", "sv_SE"}, {"da", "da_DK"}, {"nb", "nb_NO"}, {"fi", "fi_FI"},
        {"de", "de_DE"}, {"nl", "nl_NL"}, {"fr", "fr_FR"}, {"es", "es_ES"}, {"ca", "ca_ES"}, {"it", "it_IT"},
        {"pt", "pt_PT"}, {"pl", "pl_PL"}, {"cs", "cs_CZ"}, {"sk", "sk_SK"}, {"hu", "hu_HU"}, {"ro", "ro_RO"},
        {"hr", "hr_HR"}, {"sl", "sl_SI"}, {"et", "et_EE"}, {"lv", "lv_LV"}, {"lt", "lt_LT"}, {"tr", "tr_TR"},
        {"id", "id_ID"}, {"ms", "ms_MY"}, {"vi", "vi_VN"}, {"fil", "fil_PH"}, {"sw", "sw_KE"}, {"af", "af_ZA"},
        {"zh", "zh_CN"}, {"ar", "ar_EG"}, {"hi", "hi_IN"}, {"en", "en_US"}};
    if (const auto it = zirahs.constFind(language); it != zirahs.cend()) return it.value();
    const QLocale l(language);
    return l.language() == QLocale::C ? QString() : l.name();
}

/** The locales to try for LANG, best first, each a full name ("ur_PK.UTF-8");
 *  empty when no language is chosen (the computer's own LANG stays). */
inline QStringList candidates(const QString &languages, const QString &formats)
{
    const QString first = languages.section(u':', 0, 0).trimmed();
    if (first.isEmpty()) return {};
    const QString mod = first.section(u'@', 1);
    const QString code = first.section(u'@', 0, 0);
    const QString language = code.section(u'_', 0, 0);
    const QString f = formats.section(u'.', 0, 0).section(u'@', 0, 0);
    QStringList out;
    auto add = [&](const QString &c) {
        if (c.isEmpty()) return;
        const QString name = full(mod.isEmpty() ? c : c + u'@' + mod);
        if (!out.contains(name)) out << name;
    };
    if (code.contains(u'_')) add(code);
    if (!code.contains(u'_') && language == QLatin1String("en") && f.isEmpty()) out << QStringLiteral("C.UTF-8");
    if (!f.isEmpty() && f.section(u'_', 0, 0) == language) add(f);
    if (f.contains(u'_')) add(language + u'_' + f.section(u'_', 1));
    add(usual(language));
    if (!out.contains(QStringLiteral("C.UTF-8"))) out << QStringLiteral("C.UTF-8");
    return out;
}

/** LANG for these languages and formats: the first candidate this computer
 *  has (EXISTS asks, with the full name); "" when no language is chosen. */
inline QString lang(const QString &languages, const QString &formats, const std::function<bool(const QString &)> &exists)
{
    const QStringList all = candidates(languages, formats);
    for (const QString &c : all)
        if (c == QLatin1String("C.UTF-8") || exists(c)) return c;
    return all.isEmpty() ? QString() : QStringLiteral("C.UTF-8");
}
}
