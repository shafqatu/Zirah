#pragma once
// zirah-mac: Zirah's side of Zirah for Mac (mac/ in this repository, the
// Mac app that runs Zirah in Apple's virtual machines). Runs as root, only
// in such a machine (zirah-mac.service: ConditionVirtualization=apple).
//
// It calls the Mac app over the machine's private channel (vsock), port
// 700, from a port below 1024: only root may use one, so the app knows it
// talks to this service, not to some program a person started inside Zirah.
// The app never calls in (that corrupted Zirah's memory, see dialHost). Each
// message is one line of JSON with its kind in "t" (mac/README.md lists them).
//
// What it does with them:
//  - keeps /run/zirah-mac/host.json (0644) with what the Mac said: its
//    sharpness for the window, time zone, language, keyboard, light or dark,
//    FileVault, the shared folders. The screen code (src/common/screens.h),
//    Welcome, Files and Security Center read it;
//  - mounts the Mac's shared folders (virtiofs tag "mac") on
//    /run/zirah-mac/folders and files dropped from Finder ("zirah-drops",
//    read only) on /run/zirah-mac/drops;
//  - follows the Mac's time zone (when asked), sets the clock right after
//    the Mac slept or the machine was paused, shuts down or restarts;
//  - passes the clipboard, dropped files, the window's state and the
//    power menu's requests between the app and the desktop: the shell
//    connects to /run/zirah-mac/session.sock and is the only program let
//    in (the protected-shell check, src/capture/trust.hpp).
#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QObject>

class QLocalServer;
class QLocalSocket;
class QTimer;
class QSocketNotifier;

namespace zirahmac
{
// One end of a line-of-JSON link over a raw file descriptor (vsock)
class Line : public QObject
{
    Q_OBJECT
public:
    Line(int fd, QObject *parent);
    ~Line() override;
    void send(const QJsonObject &o);
    /** Waits (at most `ms`) until what was sent is written: before the service ends */
    void flush(int ms);
    bool open() const { return m_fd >= 0; }
signals:
    void message(const QJsonObject &o);
    void closed();
private:
    void readSome();
    void writeSome();
    void close();
    int m_fd = -1;
    QSocketNotifier *m_read = nullptr, *m_write = nullptr;
    QByteArray m_in, m_out;
};

class Service : public QObject
{
    Q_OBJECT
public:
    explicit Service(QObject *parent = nullptr);
    /** "" when started; else why not */
    QString start();

private:
    void dialHost();
    void hostConnected(int fd);
    void fromHost(const QJsonObject &o);
    void fromSession(QLocalSocket *s, const QJsonObject &o);
    void toSessions(const QJsonObject &o);
    void toHost(const QJsonObject &o);
    void hostSettings(const QJsonObject &o);
    void writeHostFile();
    void mountShares();
    void setClock(qint64 msecs);
    void stopping();

    int m_signals = -1;                // SIGTERM, when Zirah shuts down or restarts

    int m_dialing = -1;                // a call to the Mac app that hasn't been answered yet
    QSocketNotifier *m_dial = nullptr;
    QTimer *m_redial = nullptr;
    Line *m_host = nullptr;
    QLocalServer *m_sessions = nullptr;
    QList<QLocalSocket *> m_trusted;   // shell connections that passed the check
    QJsonObject m_state;               // what host.json says
    QJsonObject m_window;              // the Mac window's state (full screen…)
};
}
