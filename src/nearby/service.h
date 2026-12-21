#pragma once
// org.zirah.Nearby on the session bus: the background service's face.
//
//   Status()                 everything the window, Quick settings and Control Panel show (JSON)
//   Code()                   the code senders must type          (Zirah's own parts only)
//   SetMode(mode) UseHere(s) SetLooking(b) LookHarder() AddAddress(host)
//   Send(peer, paths, text) Cancel(job) GiveCode(job, code)
//   Answer(ask, accept, always, keep)                            (the shell only: its card)
//   StopReceiving(id) Keep(fp) Forget(fp) SetAutoAccept(fp, b) RenameDevice(fp, name)
//   SetName(name) SetSaveDir(dir) ClearHistory() Watch()
//   signals Changed() Asking(json) AskDone(id) Message(json) Received(json)
//
// Only Zirah's own programs may change anything or send: Nearby Share's
// window, the shell (Quick settings and its cards), Control Panel and Files,
// recognised by the file they run (the same inode) and not steered (see
// src/capture/trust.hpp). Another app could otherwise open this computer to
// everyone, or accept files for the person. Anyone may read Status(), which
// never holds the code.
#include <QDBusContext>
#include <QObject>
#include <QSet>
#include <QTimer>

class Engine;
class QDBusServiceWatcher;

class NearbyService : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Nearby1")

public:
    explicit NearbyService(Engine *engine, QObject *parent = nullptr);
    /** Registers on the session bus. "" or why not. */
    QString registerOnBus();

public slots:
    Q_SCRIPTABLE QString Status();
    Q_SCRIPTABLE QString Code();
    Q_SCRIPTABLE void SetMode(const QString &mode);
    Q_SCRIPTABLE void UseHere(int seconds);
    Q_SCRIPTABLE void SetLooking(bool on);
    Q_SCRIPTABLE void LookHarder();
    Q_SCRIPTABLE QString AddAddress(const QString &host);
    Q_SCRIPTABLE QString Send(const QString &peer, const QStringList &paths, const QString &text);
    Q_SCRIPTABLE void Cancel(const QString &job);
    Q_SCRIPTABLE void GiveCode(const QString &job, const QString &code);
    Q_SCRIPTABLE void Answer(const QString &ask, bool accept, bool always, bool keep);
    Q_SCRIPTABLE void StopReceiving(const QString &id);
    Q_SCRIPTABLE void Keep(const QString &fingerprint);
    Q_SCRIPTABLE void Forget(const QString &fingerprint);
    Q_SCRIPTABLE void SetAutoAccept(const QString &fingerprint, bool on);
    Q_SCRIPTABLE void RenameDevice(const QString &fingerprint, const QString &name);
    Q_SCRIPTABLE void SetName(const QString &name);
    Q_SCRIPTABLE void SetSaveDir(const QString &dir);
    Q_SCRIPTABLE void ClearHistory();
    Q_SCRIPTABLE void Watch();
    Q_SCRIPTABLE QString ShareLink(const QStringList &paths);
    Q_SCRIPTABLE void StopLink();
    Q_SCRIPTABLE QString Link();

signals:
    Q_SCRIPTABLE void Changed();
    Q_SCRIPTABLE void Asking(const QString &json);
    Q_SCRIPTABLE void AskDone(const QString &id);
    Q_SCRIPTABLE void Message(const QString &json);
    Q_SCRIPTABLE void Received(const QString &json);

private:
    bool trusted();       // the caller is one of Zirah's own programs
    bool fromShell();     // the caller is the desktop's shell
    void idleCheck();

    Engine *m_engine;
    QTimer m_changed, m_idle;
    QDBusServiceWatcher *m_watcher = nullptr;
};
