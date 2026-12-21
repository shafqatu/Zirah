// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// "Check for viruses" (src/viruscheck/CONTRACT.md), the part more than one
// program builds in: the person's settings, what a virus's name on ClamAV's
// list says, the checker itself (Checker: it walks the folders and hands the
// open files to the sealed engine) and the service that fetches the list and
// keeps what's locked away (Service). Used by zirah-viruscheck, the Installer
// and Control Panel.
//
// It never says "safe" or "clean": a file has no known virus, or a name.
#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

#include <atomic>
#include <functional>
#include <memory>

class QThread;

namespace zirah::viruses
{
inline constexpr const char *kProgram = "/usr/bin/zirah-viruscheck";
inline constexpr const char *kEngine = "/usr/libexec/zirah/zirah-virus-engine";
inline constexpr const char *kAddon = "viruscheck";
/** What the first time fetches: the checker and the whole list (measured 18 Dec 2026). */
inline constexpr qint64 kFirstBytes = 118'000'000;
/** What a check needs while it's on. */
inline constexpr qint64 kMemory = 1'050'000'000;

/** The checker is on this computer (its add-on). */
bool engineHere();

// ---- settings (~/.config/zirah/viruscheck.json) ----------------------------------------

struct Settings
{
    bool programs = true;    // a program from the internet, when you open it
    bool sticks = false;     // offer it when a stick is plugged in
    static QString path();
    static Settings load();
    bool save() const;
};

// ---- what a name on the list says --------------------------------------------------------

struct Threat
{
    QString system;     // "For Windows", "" when the name doesn't say
    QString does;       // "Pretends to be something else", ""
    bool test = false;  // a test file, harmless
};
/** "Win.Trojan.Agent-123" in words. The name is ClamAV's; nothing is added to it. */
Threat threat(const QString &name);

// ---- the last checks (~/.local/share/zirah/viruscheck/checks.json) ------------------------

struct Check
{
    QString what;       // "file", "folder", "drive", "program"
    QString name, path;
    qint64 when = 0, files = 0, bytes = 0, seconds = 0;
    int known = 0, away = 0, skipped = 0;
    int through = 0;    // on the list, but put back by this person before
    bool stopped = false;
};
QList<Check> lastChecks();
/** Adds one, or changes the one with the same time and name (its files were locked away since). */
void remember(const Check &check);
void forgetChecks();

// ---- one check -----------------------------------------------------------------------------

/** A file with something to say about it. */
struct Item
{
    QString path;
    QString virus;      // its name on the list, when it's a known one
    QString why;        // "locked", "cant", "password", "big", "damaged", "unread", "broke"
    qint64 bytes = 0;
    quint64 device = 0;
    qint64 changed = 0;  // when it last changed (ns), to tell whether it's still the same file
    QString sha256;     // known ones
    QString name() const { return path.section(u'/', -1); }
    QString folder() const { return path.section(u'/', 0, -2); }
};

/** How a check is going; a copy, taken when it changed. */
struct Progress
{
    QString phase = QStringLiteral("idle");   // counting, starting, checking, done, stopped, failed
    QString error;                            // failed: "engine", "list", "memory", "busy"
    double loading = 0;                       // starting: 0…1
    qint64 files = 0, filesDone = 0, bytes = 0, bytesDone = 0;
    QString now;                              // the file it's at
    qint64 inside = 0;                        // files seen inside it
    qint64 signatures = 0, listed = 0;        // known viruses; the list's time
    QList<Item> known, skipped;
    qint64 skippedCount = 0;                  // (the list above stops at 500)
    qint64 letThrough = 0;                    // known, and put back by this person before
    qint64 seconds = 0;
    qint64 left = -1;                         // seconds still to go, when that can be told
};

class Checker : public QObject
{
    Q_OBJECT
public:
    explicit Checker(QObject *parent = nullptr);
    ~Checker() override;

    /** One check of all of these, on a thread of its own. mind: not when there's too little memory. */
    void start(const QStringList &paths, bool mindMemory = true);
    void stop();
    /** A file it couldn't look into, again with a password. It goes to the engine only. */
    void unlock(const QString &path, const QString &password);
    bool running() const { return m_thread != nullptr; }
    Progress progress() const;

signals:
    void changed();                           // a few times a second at most
    void finished();                          // done, stopped or failed
    void unlocked(const QString &path, const QString &word);

private:
    struct Work;
    void poll();
    std::shared_ptr<Work> m_work;
    QThread *m_thread = nullptr;
    QTimer m_poll;
    quint64 m_seen = 0;
};

// ---- the service, and the add-on ----------------------------------------------------------------

class Service : public QObject
{
    Q_OBJECT
public:
    explicit Service(QObject *parent = nullptr);

    bool known() const { return m_known; }                       // it has answered
    QVariantMap info() const { return m_info; }                  // Info(), as the contract says
    QVariantMap addon() const { return m_addon; }                // {system, offered, state, progress, error}
    QVariantList away() const { return m_away; }

    void refresh();                                              // both, and what's locked away
    /** The add-on, which asks for an administrator's password once. */
    void getAddon();
    void removeAddon(const std::function<void(const QString &why)> &then);
    /** "" when it's started or not needed; the fetch is in info(). */
    void fetch(bool force, const std::function<void(const QString &answer)> &then = {});
    void stopFetch();

    // These take a moment (a copy of the file): on a thread, then back here
    void lockAway(const QList<Item> &items, const std::function<void(int done, const QString &why)> &then);
    void deleteFiles(const QList<Item> &items, const std::function<void(int done, const QString &why)> &then);
    /** Back where it was, or in Downloads when that's gone. where: its path now. */
    void putBack(const QString &id, const std::function<void(const QString &where, const QString &why)> &then);
    void deleteNow(const QString &id, const std::function<void(const QString &why)> &then);

signals:
    void changed();

private slots:
    void serviceChanged();

private:
    void askAddon();
    void askInfo();
    QVariantMap m_info, m_addon;
    QVariantList m_away;
    QTimer m_soon, m_addonPoll;
    bool m_known = false, m_getting = false;
    qint64 m_gettingSince = 0;
};

/** Minutes and seconds as people say them: "3 min", "40 s". */
QString lasted(qint64 seconds);
}   // namespace zirah::viruses
