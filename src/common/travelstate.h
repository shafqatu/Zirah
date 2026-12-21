#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Travel mode, as the rest of Zirah sees it (src/travel/CONTRACT.md): what
// the top bar's suitcase, Control Panel, Zirah Passwords and Zirah Backup
// read to say what's at home. Written by zirah-travel-engine only, in one go:
//
//   ~/.local/state/zirah/travel/state.json   {"phase": "away", …}
//
// It never names a file or a folder: while away, names would tell too.
#include <QByteArray>
#include <QDate>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace zirah::travel
{
struct State
{
    // "" (no trip), "packing" (copying and comparing: nothing has left yet), "leaving" (all compared, being
    // taken off), "away", "arriving" (unpacking), "home" (unpacked; the drive still keeps its copy)
    QString phase;
    QString id;                 // the trip's, as on the drive
    QDate left, back;           // when it was sealed; the day you said you'd be back
    qint64 leftAt = 0;          // the moment it was sealed (seconds since 1970), while away
    QString placeKind;          // drive, ssh, cloud
    QString place;              // "Blue drive", a computer's name, a cloud drive's name
    QString driveUuid;          // for a drive
    QString secondUuid;         // a second drive with the same, or ""
    int folders = 0;
    qint64 bytes = 0, files = 0;
    int passwordsHome = 0, passwordsHere = 0;
    QStringList accounts;       // "Work mail", "Cloud drives"
    bool hidden = false;        // the suitcase in the top bar is hidden
    QDate keepUntil;            // "home": until when the drive keeps its copy

    bool away() const { return phase == QLatin1String("away"); }
    /** Something has left this computer, or is leaving it. */
    bool gone() const { return away() || phase == QLatin1String("leaving") || phase == QLatin1String("arriving"); }
    bool busy() const { return phase == QLatin1String("packing") || phase == QLatin1String("leaving") || phase == QLatin1String("arriving"); }

    QJsonObject toJson() const
    {
        return {{"phase", phase}, {"id", id}, {"left", left.toString(Qt::ISODate)}, {"leftAt", leftAt}, {"back", back.toString(Qt::ISODate)}, {"placeKind", placeKind},
                {"place", place}, {"driveUuid", driveUuid}, {"secondUuid", secondUuid}, {"folders", folders}, {"bytes", bytes}, {"files", files}, {"passwordsHome", passwordsHome},
                {"passwordsHere", passwordsHere}, {"accounts", QJsonArray::fromStringList(accounts)}, {"hidden", hidden},
                {"keepUntil", keepUntil.toString(Qt::ISODate)}};
    }
    static State fromJson(const QJsonObject &o)
    {
        State s;
        s.phase = o.value(QLatin1String("phase")).toString();
        s.id = o.value(QLatin1String("id")).toString();
        s.left = QDate::fromString(o.value(QLatin1String("left")).toString(), Qt::ISODate);
        s.leftAt = o.value(QLatin1String("leftAt")).toInteger();
        s.back = QDate::fromString(o.value(QLatin1String("back")).toString(), Qt::ISODate);
        s.placeKind = o.value(QLatin1String("placeKind")).toString();
        s.place = o.value(QLatin1String("place")).toString();
        s.driveUuid = o.value(QLatin1String("driveUuid")).toString();
        s.secondUuid = o.value(QLatin1String("secondUuid")).toString();
        s.folders = o.value(QLatin1String("folders")).toInt();
        s.bytes = o.value(QLatin1String("bytes")).toInteger();
        s.files = o.value(QLatin1String("files")).toInteger();
        s.passwordsHome = o.value(QLatin1String("passwordsHome")).toInt();
        s.passwordsHere = o.value(QLatin1String("passwordsHere")).toInt();
        for (const QJsonValue &v : o.value(QLatin1String("accounts")).toArray()) s.accounts << v.toString();
        s.hidden = o.value(QLatin1String("hidden")).toBool();
        s.keepUntil = QDate::fromString(o.value(QLatin1String("keepUntil")).toString(), Qt::ISODate);
        return s;
    }
};

inline QString stateDir()
{
    QString s = qEnvironmentVariable("XDG_STATE_HOME");
    if (s.isEmpty()) s = qEnvironmentVariable("HOME") + QStringLiteral("/.local/state");
    return s + QStringLiteral("/zirah/travel");
}
/** ZIRAH_TRAVEL_STATE points elsewhere, for tests and pictures of the windows. */
inline QString statePath()
{
    const QString env = qEnvironmentVariable("ZIRAH_TRAVEL_STATE");
    return env.isEmpty() ? stateDir() + QStringLiteral("/state.json") : env;
}
inline State readState()
{
    QFile f(statePath());
    if (!f.open(QIODevice::ReadOnly)) return {};
    return State::fromJson(QJsonDocument::fromJson(f.read(64 * 1024)).object());
}

inline constexpr char kService[] = "org.zirah.Travel";
inline constexpr char kPath[] = "/org/zirah/Travel";
inline constexpr char kInterface[] = "org.zirah.Travel1";
}
