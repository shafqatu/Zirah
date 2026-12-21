#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// org.zirah.Travel on the session bus (../CONTRACT.md): the trip, whether a
// window shows it or not. Only Zirah's own windows may start, stop or unpack
// one; the trip's password comes through a pipe, never over the bus.
#include "helpers.h"
#include "travelstate.h"
#include "trip.h"

#include <QDBusContext>
#include <QDBusUnixFileDescriptor>
#include <QElapsedTimer>
#include <QObject>
#include <QThread>
#include <QTimer>

#include <functional>
#include <memory>

class Engine : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Travel1")

  public:
    explicit Engine(QObject *parent = nullptr);
    ~Engine() override;
    bool working() const { return m_worker != nullptr; }

  public slots:
    /** {state, step, done, total, filesDone, files, secondsLeft, working, error: {kind, words, names}, report, ssd, disk, needsPassword} */
    Q_SCRIPTABLE QString State();
    /** What can be packed and where: {folders, accounts, drives, ssh, clouds, backup, chip, encrypted}. */
    Q_SCRIPTABLE QString Look();
    /** The drives plugged in now: [{uuid, label, free, size, usb, backup}]. */
    Q_SCRIPTABLE QString Drives();
    /** [asks for the login password] The saved passwords without what's secret: {passwords: [{id, title, username, site, kind, why, suggested}], error}. */
    Q_SCRIPTABLE QString Passwords();
    /** plan: {name, back, folders, accounts, come, place, second}; come: ["*"] when every password travels. "" or why not, in words. */
    Q_SCRIPTABLE QString Pack(const QString &plan, const QDBusUnixFileDescriptor &password);
    Q_SCRIPTABLE void Stop();
    /** A trip that was stopped before anything left: its half-made copy goes from the drive. */
    Q_SCRIPTABLE QString GiveUp();
    Q_SCRIPTABLE QString GoOn();
    /** place: "" for this trip's own, or {kind, driveUuid, folder} for a copy from another computer. */
    Q_SCRIPTABLE QString Unpack(const QString &place, const QDBusUnixFileDescriptor &password);
    Q_SCRIPTABLE void SetHidden(bool hidden);
    /** At sign-in: a trip that was on its way off this computer goes on; the traces are looked at once more. */
    Q_SCRIPTABLE void SignIn();
    /** What's in the store, and one file of it into Downloads. Answers come as Fetched(). */
    Q_SCRIPTABLE QString List(const QDBusUnixFileDescriptor &password);
    Q_SCRIPTABLE QString Fetch(const QString &path, const QDBusUnixFileDescriptor &password);
    /** Home for a while: the drive's copy goes. */
    Q_SCRIPTABLE QString Empty();
    /** The drive may be unplugged: written out and unmounted. */
    Q_SCRIPTABLE QString Eject();
    /** Copies of trips on the drives plugged in now: [{id, sealed, drive, driveUuid, mine}]. */
    Q_SCRIPTABLE QString Found();

  signals:
    Q_SCRIPTABLE void Changed(const QString &state);
    /** Sizes as they're counted: {path: {bytes, files}}. */
    Q_SCRIPTABLE void Sizes(const QString &sizes);
    Q_SCRIPTABLE void Fetched(const QString &answer);

  private:
    bool ours();
    void work(const std::function<travel::Outcome()> &what, const std::function<void(const travel::Outcome &)> &then = {});
    void publish(bool now = false);
    void writeState();
    QString blocked() const;
    travel::Store storeOf(const travel::Place &place, QString *why) const;
    // The trip's own: the first drive, or the second when only that one is here
    travel::Store tripStore(QString *why);
    QJsonArray drives() const;
    void say(const QString &title, const QString &body, const QStringList &actions = {}) const;
    QByteArray readPassword(const QDBusUnixFileDescriptor &fd) const;
    void finished(const travel::Outcome &o);
    void locks(bool on);
    void remind();

    QByteArray m_home, m_base;
    travel::RealHelpers m_helpers;
    travel::Trip m_trip;
    QThread *m_worker = nullptr;
    QThread *m_sizer = nullptr;
    travel::Progress m_progress;
    travel::Outcome m_outcome = travel::Outcome::good();
    QElapsedTimer m_stepTime;
    qint64 m_stepFrom = 0;
    QTimer m_publish, m_quit;
    // What was packed, in memory only, until this program ends: programs that were open write
    // their lists of recent files once more when they close
    QStringList m_packed;
    QTimer m_again;
    void remember();
    QString m_lastState;
};
