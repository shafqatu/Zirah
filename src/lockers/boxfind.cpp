#include "boxfind.h"

#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace lockers
{
QStringList findWords(const QString &text)
{
    static const QRegularExpression word(QStringLiteral("[a-z0-9][a-z0-9_.+-]*"));
    QStringList words;
    for (auto it = word.globalMatch(text.toLower()); it.hasNext();) {
        const QString w = it.next().captured(0);
        if (!words.contains(w)) words << w;
    }
    return words;
}

static bool allIn(const QString &lower, const QStringList &words)
{
    return std::all_of(words.begin(), words.end(), [&lower](const QString &w) { return lower.contains(w); });
}

bool hasWords(const FoundPackage &p, const QStringList &words)
{
    const QString name = p.name.toLower(), summary = p.summary.toLower();
    return std::all_of(words.begin(), words.end(), [&](const QString &w) { return name.contains(w) || summary.contains(w); });
}

bool findFailed(const QString &pm, int code)
{
    if (code == 0) return false;
    // "Nothing found", in their words
    return !(pm == QLatin1String("pacman") && code == 1) && !(pm == QLatin1String("zypper") && code == 104);
}

QList<FoundPackage> foundPackages(const QString &pm, const QString &answer, const QStringList &words)
{
    struct Ranked { int rank; QString lower; FoundPackage p; };
    QList<Ranked> all;
    QSet<QString> seen;
    const QString dashed = words.join(u'-'), joined = words.join(QString());
    const QStringList lines = answer.split(u'\n');
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const QString &l = lines.at(i);
        QString name, summary;
        if (pm == QLatin1String("apt-get")) {
            name = l.section(QLatin1String(" - "), 0, 0).trimmed();
            summary = l.section(QLatin1String(" - "), 1).trimmed();
        } else if (pm == QLatin1String("dnf")) {
            // dnf 5: " name.arch<TAB>summary" under "Matched fields: …"; dnf 4: "name.arch : summary"
            const QString t = l.trimmed();
            if (t.isEmpty() || t.startsWith(QLatin1String("Matched")) || t.startsWith(QLatin1String("Updating")) || t.startsWith(QLatin1String("Repositories"))
                || t.startsWith(QLatin1String("Last metadata")) || t.startsWith(u'=')) continue;
            const bool tab = t.contains(u'\t');
            if (!tab && !t.contains(QLatin1String(" : "))) continue;
            name = (tab ? t.section(u'\t', 0, 0) : t.section(QLatin1String(" : "), 0, 0)).trimmed();
            summary = (tab ? t.section(u'\t', 1) : t.section(QLatin1String(" : "), 1)).trimmed();
            if (name.contains(u'.')) name = name.section(u'.', 0, -2);
        } else if (pm == QLatin1String("pacman")) {
            // "extra/git 2.52.0-1 (group) [installed]", its description on the next line
            if (l.startsWith(u' ')) continue;
            name = l.section(u' ', 0, 0).section(u'/', 1);
            summary = lines.value(i + 1).trimmed();
        } else if (pm == QLatin1String("zypper")) {
            // "S | Name | Summary | Type": only packages are installed by their name
            const QStringList cols = l.split(u'|');
            if (cols.size() < 3 || cols.at(1).trimmed() == QLatin1String("Name") || l.startsWith(QLatin1String("--"))) continue;
            if (cols.size() > 3 && cols.at(3).trimmed() != QLatin1String("package")) continue;
            name = cols.at(1).trimmed();
            summary = cols.at(2).trimmed();
        } else if (pm == QLatin1String("apk")) {
            static const QRegularExpression version(QStringLiteral("-[0-9][^-]*-r[0-9]+$"));
            name = l.section(u' ', 0, 0).remove(version);
            summary = l.section(QLatin1String(" - "), 1).trimmed();
        }
        if (name.isEmpty() || name.contains(u' ') || seen.contains(name)) continue;
        FoundPackage p{name, summary, false};
        // apk takes any one of the words
        if (pm == QLatin1String("apk") && !hasWords(p, words)) continue;
        seen.insert(name);
        const QString lower = name.toLower();
        const bool whole = allIn(lower, words), said = hasWords(p, words);
        p.named = whole || std::any_of(words.begin(), words.end(), [&lower](const QString &w) { return lower.contains(w); });
        const int rank = lower == dashed || lower == joined ? 0 : whole && !words.isEmpty() && lower.startsWith(words.first()) ? 1 : whole ? 2
                         : p.named ? (said ? 3 : 4) : said ? 5 : 6;
        all.append({rank, lower, p});
    }
    std::stable_sort(all.begin(), all.end(), [](const Ranked &a, const Ranked &b) { return a.rank != b.rank ? a.rank < b.rank : a.lower < b.lower; });
    QList<FoundPackage> out;
    out.reserve(all.size());
    for (const Ranked &r : std::as_const(all)) out << r.p;
    return out;
}
}
