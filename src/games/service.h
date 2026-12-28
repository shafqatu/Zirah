#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-games: the person's game service (user unit zirah-games.service,
// D-Bus org.zirah.Games; the Gaming board of 28 Dec 2026). It sees a game
// start (detect.h), knows the game controllers and their batteries
// (pads.h), counts a controller's buttons as the person being there, keeps
// the week's playing time and answers "Will it play?" (anticheat.h). It
// changes nothing itself: the shell, which checks it is this program
// (src/shell/gamemode.cpp), turns game mode on and off from its word, and
// Control Panel › Games shows and sets it. Games that ask for game mode
// themselves (Feral's GameMode, which Flatpak's portal passes on) count too.
//
// org.zirah.Games1 at /org/zirah/Games (CONTRACT.md):
//   State() → s            everything below as JSON
//   Pads() → s             the controllers (JSON list)
//   Search(s) → s          "Will it play?" (JSON list, at most 30)
//   Week() → s             minutes played, the last 7 days (JSON)
//   Set(s key, v) → b      a setting (auto, quiet, nvidia, lockMinutes, waitUpdates, warn)
//   Rumble(s pad) → b      a short buzz
//   Watch(b)               PadEvent signals for the caller's button test, while it holds on
//   Changed(s state)       signal: the state moved
//   PadEvent(s pad, s kind, i code, i value)   signal while someone watches
#include "anticheat.h"
#include "detect.h"
#include "pads.h"

#include <QDBusContext>
#include <QDBusUnixFileDescriptor>
#include <QDBusVariant>
#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QSocketNotifier>
#include <QTimer>

class QDBusServiceWatcher;

namespace zirah::games
{
class Service : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Games1")

  public:
    explicit Service(QObject *parent = nullptr);
    ~Service() override;
    bool start();

    // GameMode's side (gamemode.h): a game asked; its pidfd ends it
    int registerGame(int pid, int pidfd);
    int unregisterGame(int pid);
    int queryGame(int pid) const;
    int clientCount() const { return int(m_asked.size()); }

  public slots:
    Q_SCRIPTABLE QString State();
    Q_SCRIPTABLE QString Pads();
    Q_SCRIPTABLE QString Search(const QString &query);
    Q_SCRIPTABLE QString Week();
    Q_SCRIPTABLE bool Set(const QString &key, const QDBusVariant &value);
    Q_SCRIPTABLE bool Rumble(const QString &pad);
    Q_SCRIPTABLE void Watch(bool on);

  signals:
    Q_SCRIPTABLE void Changed(const QString &state);
    Q_SCRIPTABLE void PadEvent(const QString &pad, const QString &kind, int code, int value);

  private:
    struct Open
    {
        int fd = -1;
        QSocketNotifier *notifier = nullptr;
        QHash<int, QPair<int, int>> ranges;   // ABS code → min, max
        QHash<int, qint64> lastAbsSent;       // for the button test, at most 30 a second
    };
    struct Asked
    {
        int pidfd = -1;
        QSocketNotifier *notifier = nullptr;
        QString name;
    };

    QJsonObject settings() const;
    QJsonObject stateObject() const;
    void changed();
    void scanApps();
    void scanLaunchers();
    void decide();
    void setPlaying(const Playing &p);
    void addMinutes(const QString &name, qint64 secs);
    void readPads();
    void openPads();
    void closePads();
    void readPad(const QString &id);
    QString steamName(const QString &appId) const;
    QString storeName(const QString &appId, QStringList *categories) const;
    bool uevents();

    AntiCheatList m_list;
    QString m_appSlice;
    QFileSystemWatcher m_watch;
    QTimer m_scanSoon, m_launcherPoll, m_padSoon, m_padPoll, m_watchEnd;
    QSet<QString> m_launchers;              // running: their cgroup dirs
    QMap<QString, QString> m_launcherDirs;  // app id → cgroup path
    Playing m_store, m_launcher, m_playing;
    qint64 m_since = 0;                     // when m_playing began (seconds)
    QHash<int, Asked> m_asked;              // GameMode's, by pid
    QList<Pad> m_pads;
    QHash<QString, Open> m_open;
    QElapsedTimer m_lastPad;
    bool m_padTouched = false;
    QSet<QString> m_watchers;
    QDBusServiceWatcher *m_watcherGone = nullptr;
    int m_uevents = -1;
    QSet<QString> m_lowSaid;
};
} // namespace zirah::games
