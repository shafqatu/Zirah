// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The keeper of one once-locker (`zirah-once run ID`, its systemd service):
// makes its scratch home, puts up its walls (zirah-once-wall, or a fresh
// Podman container for Linux apps), watches what happens inside, keeps the
// state file the shell and the windows read, and throws it all away at the end.
#include "once.h"
#include "store.h"

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QLocalServer>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QTimer>

#include <functional>
#include <memory>

namespace zirah::once
{
class Keeper : public QObject
{
    Q_OBJECT

public:
    explicit Keeper(const QString &id, QObject *parent = nullptr);
    ~Keeper() override;
    void begin();

private:
    struct Ran { int code = -1; QByteArray out, err; };
    enum class End { None, Closed, Thrown, SignedOut };

    // ---- the person's words and the state file
    void set(const QString &key, const QJsonValue &value);
    void step(const QString &text, double progress = -1);
    void write();
    void fail(const QString &why);

    // ---- running things while staying answerable (throw, sign-out)
    Ran run(const QString &program, const QStringList &args, int seconds, const std::function<void(const QByteArray &)> &onLine = {});
    bool going() const { return m_end == End::None; }

    // ---- starting
    bool makeHome();
    bool copyIn();
    void copyLook();
    void start();
    void startWindows();
    void startDocument();
    void startArchive();
    void startLink();
    void startLinux();
    void startWall(const QStringList &program, const QStringList &show = {}, bool sound = true, bool linger = false, bool online = false);
    bool startNet(qint64 pid);
    bool goOnline(bool say = true);
    bool goOffline();
    bool stopPasta();
    void opened();

    // Linux apps
    QString container() const { return QStringLiteral("zirah-once-") + m_id; }
    Ran inside(const QString &script, bool root, int seconds, const std::function<void(const QByteArray &)> &onLine = {});
    bool installPackage(const QString &kind, QStringList *program, bool *terminal);
    bool unpackAppImage(QStringList *program);
    void runInside(const QStringList &program, bool terminal);

    // ---- watching
    void look();
    void netSaid();
    void countWritten();
    QString programName(qint64 pid) const;

    // ---- the end
    void appEnded();
    void over();
    void finish(End how);
    void end();
    void cleanUp(bool keepMade);
    void answer(const QByteArray &what);
    void tell(const QString &title, const QString &text, bool good);

    QString m_id, m_file, m_url, m_original;   // m_file: the copy; m_original: the person's own
    Kind m_kind = Kind::None;
    Settings m_settings;
    QJsonObject m_state;
    std::unique_ptr<Hold> m_hold;
    QLocalServer *m_door = nullptr;
    QTimer m_writeSoon, m_look, m_count;
    QProcess *m_app = nullptr;
    QProcess *m_net = nullptr;
    QByteArray m_netLine;
    qint64 m_insidePid = 0;     // the locker's first process, as this computer numbers it
    qint64 m_pasta = 0;
    bool m_container = false, m_quietNet = false, m_started = false;
    End m_end = End::None;
    QString m_home;             // the throwaway home
    QString m_givenStamp;
    QStringList m_folders;      // the visible folders' names
    QString m_upper;            // a container's own layer
    bool m_archive = false;        // what was in it isn't something it made
    int m_filesBefore = 0;
    qint64 m_bytesBefore = 0;
    int m_filesMost = 0;
    qint64 m_bytesMost = 0;
    QSet<QString> m_programs;
    QString m_appProgram;       // the app's own process name, for documents and links
    QString m_pageSeen;
    int m_emptyLooks = 0;
    QElapsedTimer m_since;         // since its program started
    bool m_broke = false;          // and it ended at once, with an error
    int m_running = 0;          // run()s under way
    bool m_endAfter = false, m_wasOnline = false;
};
}
