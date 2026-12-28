// SPDX-License-Identifier: GPL-3.0-or-later
#include "anticheat.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSysInfo>
#include <algorithm>

namespace zirah::games
{
QString AntiCheatList::defaultPath()
{
    const QByteArray env = qgetenv("ZIRAH_ANTICHEAT_LIST");   // the tests' own
    return env.isEmpty() ? QStringLiteral("/usr/share/zirah/games/anticheat.json") : QString::fromLocal8Bit(env);
}

QString AntiCheatList::fold(const QString &name)
{
    QString out;
    out.reserve(name.size());
    bool space = false;
    // (marks such as ™ and ® go first: KD would make them letters, "TM")
    QString plain;
    plain.reserve(name.size());
    for (const QChar c : name)
        if (c.category() != QChar::Symbol_Other) plain += c;
    for (const QChar c : plain.normalized(QString::NormalizationForm_KD)) {
        if (c.isLetterOrNumber()) {
            if (space && !out.isEmpty()) out += u' ';
            out += c.toCaseFolded();
            space = false;
        } else if (c.isSpace() || c == u'-' || c == u'_' || c == u':' || c == u'/' || c == u'.') {
            space = true;
        }   // ™ ® ' and combining marks drop out
    }
    return out;
}

AntiCheatList::AntiCheatList(const QString &path)
{
    QFile f(path.isEmpty() ? defaultPath() : path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 8 * 1024 * 1024) return;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    m_date = root.value(QStringLiteral("date")).toString();
    const QJsonArray games = root.value(QStringLiteral("games")).toArray();
    m_games.reserve(games.size());
    for (const QJsonValue &v : games) {
        const QJsonObject o = v.toObject();
        AntiCheatGame g;
        g.name = o.value(QStringLiteral("name")).toString();
        if (g.name.isEmpty()) continue;
        g.slug = o.value(QStringLiteral("slug")).toString();
        g.status = o.value(QStringLiteral("status")).toString();
        g.note = o.value(QStringLiteral("note")).toString();
        g.changed = o.value(QStringLiteral("changed")).toString();
        g.steam = o.value(QStringLiteral("steam")).toString();
        g.epic = o.value(QStringLiteral("epic")).toString();
        g.native = o.value(QStringLiteral("native")).toBool();
        for (const QJsonValue &a : o.value(QStringLiteral("anticheats")).toArray()) g.anticheats << a.toString();
        const int i = int(m_games.size());
        m_games << g;
        if (!g.steam.isEmpty()) m_steam.insert(g.steam, i);
        if (!g.epic.isEmpty()) m_epic.insert(g.epic.toLower(), i);
        m_names.insert(fold(g.name), i);
    }
}

const AntiCheatGame *AntiCheatList::bySteam(const QString &appId) const
{
    const auto it = m_steam.constFind(appId.trimmed());
    return it == m_steam.cend() ? nullptr : &m_games.at(*it);
}

const AntiCheatGame *AntiCheatList::byEpic(const QString &id) const
{
    const auto it = m_epic.constFind(id.trimmed().toLower());
    return it == m_epic.cend() ? nullptr : &m_games.at(*it);
}

const AntiCheatGame *AntiCheatList::byName(const QString &name) const
{
    const QString key = fold(name);
    if (key.isEmpty()) return nullptr;
    const auto it = m_names.constFind(key);
    return it == m_names.cend() ? nullptr : &m_games.at(*it);
}

QList<const AntiCheatGame *> AntiCheatList::search(const QString &query, int limit) const
{
    const QStringList words = fold(query).split(u' ', Qt::SkipEmptyParts);
    QList<QPair<int, const AntiCheatGame *>> hits;
    if (words.isEmpty()) return {};
    const QString whole = words.join(u' ');
    for (const AntiCheatGame &g : m_games) {
        const QString name = fold(g.name);
        bool all = true;
        for (const QString &w : words)
            if (!name.contains(w)) { all = false; break; }
        if (!all) continue;
        // The name itself first, then names that start so, then the rest
        const int rank = name == whole ? 0 : name.startsWith(whole) ? 1 : name.contains(whole) ? 2 : 3;
        hits.append({rank * 1000 + int(name.size()), &g});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    QList<const AntiCheatGame *> out;
    for (const auto &h : hits) {
        if (out.size() >= limit) break;
        out << h.second;
    }
    return out;
}

// The list's notes are English, from its volunteers: these are the ones that
// say a game plays only with something more, or not for sure (the list of
// 18 Dec 2026: 38 of the 477 games that play, Fortnite with them; "Needed
// workarounds prior to 3.5" and "Required EAC files exist" aren't)
bool AntiCheatList::dependsOn(const QString &note)
{
    static const QRegularExpression re(
        QStringLiteral("^(requires|may require|needs?)\\b|required custom|workaround (required|for)|requires workaround|tweaks"
                       "|\\bunreleased\\b|speculative|may be broken|may not work|lacks the patches|not currently implemented"
                       "|known to break|breaks? often|often breaks?|geforce now|closed (beta|playtest|play test|pre-alpha)"
                       "|\\bplaytest\\b|\\bcbt\\b|own risk"),
        QRegularExpression::CaseInsensitiveOption);
    return re.match(note.trimmed()).hasMatch();
}

int AntiCheatList::kernelNumber(const QString &version)
{
    static const QRegularExpression re(QStringLiteral("^(\\d{1,3})\\.(\\d{1,3})"));
    const QRegularExpressionMatch m = re.match(version.trimmed());
    return m.hasMatch() ? m.captured(1).toInt() * 1000 + m.captured(2).toInt() : 0;
}

int AntiCheatList::kernelNeeded(const QString &note)
{
    static const QRegularExpression re(QStringLiteral("\\bLinux (\\d{1,3})\\.(\\d{1,3})\\+"));
    const QRegularExpressionMatch m = re.match(note);
    return m.hasMatch() ? m.captured(1).toInt() * 1000 + m.captured(2).toInt() : 0;
}

Verdict AntiCheatList::verdict(const AntiCheatGame *g, const QString &kernel)
{
    if (!g) return Verdict::Unknown;
    const bool supported = g->status == QLatin1String("Supported");
    if (supported || g->status == QLatin1String("Running")) {
        // A Linux newer than this one: it won't play online here, whatever else
        const int needed = kernelNeeded(g->note);
        const int here = kernelNumber(kernel.isEmpty() ? QSysInfo::kernelVersion() : kernel);
        if (needed > 0 && here > 0 && here < needed) return Verdict::Blocked;
        if (needed > 0 || dependsOn(g->note)) return Verdict::Depends;
        return supported ? Verdict::Plays : Verdict::PlaysThroughProton;
    }
    if (g->status == QLatin1String("Planned")) return Verdict::NotYet;
    if (g->status == QLatin1String("Broken")) return Verdict::Blocked;
    if (g->status == QLatin1String("Denied")) return Verdict::Refused;
    return Verdict::Unknown;
}

bool AntiCheatList::warnAtStart(const AntiCheatGame *g, const QString &kernel)
{
    const Verdict v = verdict(g, kernel);
    return v == Verdict::Blocked || v == Verdict::Refused || v == Verdict::NotYet;
}

QVariantMap AntiCheatList::toMap(const AntiCheatGame *g, const QString &kernel)
{
    if (!g) return {};
    static const char *const words[] = {"unknown", "plays", "proton", "notyet", "blocked", "refused", "depends"};
    return {
        {QStringLiteral("name"), g->name},
        {QStringLiteral("slug"), g->slug},
        {QStringLiteral("status"), g->status},
        {QStringLiteral("verdict"), QString::fromLatin1(words[int(verdict(g, kernel))])},
        {QStringLiteral("anticheats"), g->anticheats},
        {QStringLiteral("note"), g->note},
        {QStringLiteral("changed"), g->changed},
        {QStringLiteral("steam"), g->steam},
        {QStringLiteral("native"), g->native},
        {QStringLiteral("warn"), warnAtStart(g, kernel)},
    };
}
} // namespace zirah::games
