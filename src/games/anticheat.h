#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Which games keep Linux out of online play (G9 on the Gaming board). Zirah
// ships AreWeAntiCheatYet's list (MIT), trimmed by scripts/anticheat-list.py
// into /usr/share/zirah/games/anticheat.json and moved on with each release.
// Nothing is looked up online: a game is found by its Steam number, its Epic
// id or its name, on this computer.
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace zirah::games
{
struct AntiCheatGame
{
    QString name, slug, status, note, changed, steam, epic;
    QStringList anticheats;
    bool native = false;
};

// What a person is told, by the list's status. Supported: the makers let
// Linux play online; Running: it plays online through Proton, nobody stops
// it; Planned: the makers said Linux will come; Broken: the anti-cheat
// throws Linux out; Denied: the makers keep Linux out on purpose. Supported
// and Running games whose note sets conditions (another Proton, a
// workaround, not out yet, known to break: dependsOn) are Depends, and one
// whose note asks for a newer Linux than this computer's ("Linux 7.3+",
// Fortnite's) is Blocked.
enum class Verdict { Unknown, Plays, PlaysThroughProton, NotYet, Blocked, Refused, Depends };

class AntiCheatList
{
public:
    // path empty: the shipped list
    explicit AntiCheatList(const QString &path = {});

    bool loaded() const { return !m_games.isEmpty(); }
    QString date() const { return m_date; }
    int size() const { return int(m_games.size()); }

    const AntiCheatGame *bySteam(const QString &appId) const;
    const AntiCheatGame *byEpic(const QString &id) const;
    const AntiCheatGame *byName(const QString &name) const;
    // Up to `limit` games whose name has every word of `query`, closest first
    QList<const AntiCheatGame *> search(const QString &query, int limit = 30) const;

    // kernel: the Linux it's for ("6.12.57+deb13-arm64"), empty for this computer's
    static Verdict verdict(const AntiCheatGame *g, const QString &kernel = {});
    // True when the person should be told before the game starts (G9 A)
    static bool warnAtStart(const AntiCheatGame *g, const QString &kernel = {});
    static QVariantMap toMap(const AntiCheatGame *g, const QString &kernel = {});
    // Whether a note of the list's sets conditions on playing ("Requires GE-Proton",
    // "Unreleased, Speculative", "known to break often")
    static bool dependsOn(const QString &note);
    // "6.12.57+deb13-arm64" → 6012, "Linux 7.3+" in a note → 7003; 0 when there's none
    static int kernelNumber(const QString &version);
    static int kernelNeeded(const QString &note);
    // Lower case, letters and digits only, words one space apart:
    // "Halo: The Master Chief Collection™" → "halo the master chief collection"
    static QString fold(const QString &name);
    static QString defaultPath();

private:
    QList<AntiCheatGame> m_games;
    QHash<QString, int> m_steam, m_epic, m_names;
    QString m_date;
};
} // namespace zirah::games
