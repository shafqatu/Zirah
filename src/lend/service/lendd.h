#pragma once
// zirah-lendd: lend this computer safely (../CONTRACT.md). Root; system bus
// org.zirah.Lend, /org/zirah/Lend, org.zirah.Lend1. One lending at a time;
// each step is written down (/var/lib/zirah/lend/current.json) before it's
// acted on, so a start after a power cut finishes or undoes it.
#include "pamcheck.h"
#include "plan.h"
#include "record.h"

#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusUnixFileDescriptor>
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <QVariantMap>

#include <functional>

namespace lend
{
class Service : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Lend1")

public:
    explicit Service(QObject *parent = nullptr);
    // At start-up, before the bus name: what a cut left half done
    void recover();

public slots:
    Q_SCRIPTABLE QString Start(const QVariantMap &plan, const QDBusUnixFileDescriptor &password, const QDBusUnixFileDescriptor &keptKey,
                               QDBusUnixFileDescriptor &newKey);
    Q_SCRIPTABLE void Switch();
    Q_SCRIPTABLE void Cancel();
    // The borrower's shell or lock: "back" or "time"; the owner's own lock comes up
    Q_SCRIPTABLE void GiveBack(const QString &want);
    // The owner's lock, while it's handed back: back to the borrower's desktop, no password
    Q_SCRIPTABLE void Resume();
    // The sign-in screen after a cut: the borrower carries on (their PIN, or an empty pipe)
    Q_SCRIPTABLE void Continue(const QDBusUnixFileDescriptor &pin);
    Q_SCRIPTABLE void TakeBack(const QDBusUnixFileDescriptor &password);
    Q_SCRIPTABLE void MoreTime(const QDBusUnixFileDescriptor &password, qlonglong until);
    Q_SCRIPTABLE void SetPin(const QDBusUnixFileDescriptor &pin);
    Q_SCRIPTABLE QString Note(const QString &id);
    Q_SCRIPTABLE void Decide(const QString &id, const QVariantMap &choices);
    Q_SCRIPTABLE QString History();
    Q_SCRIPTABLE QString Kept();
    Q_SCRIPTABLE void RemoveKept(const QString &id);
    Q_SCRIPTABLE void InstallAddon(const QString &name);

signals:
    Q_SCRIPTABLE void Changed();
    Q_SCRIPTABLE void Progress(const QString &step);
    Q_SCRIPTABLE void Warn(int minutes);

private slots:
    void onSessionNew(const QString &id, const QDBusObjectPath &path);
    void onSessionRemoved(const QString &id, const QDBusObjectPath &path);

private:
    struct Who
    {
        uint uid = uint(-1), pid = 0;
        bool shell = false, lock = false;   // the kernel-protected shell or lock of that uid
        bool seat = false;                  // in a session on seat0 (not from elsewhere)
        bool greeter = false;               // the sign-in screen's own account
    };
    Who who() const;
    bool refuse(const char *error, const QString &why);
    // The owner's password from the pipe, checked; @keep gets it when it's right
    bool checkOwnerPassword(const QDBusUnixFileDescriptor &fd, QByteArray *keep = nullptr, bool greeter = false);
    void stopAll(uint uid, bool stop);
    void setSwitching(bool on);   // published: the owner's lock shows the switch

    QString state() const;
    void setState(const QString &s);
    void save();
    void publish();   // the status file, then Changed()
    void armTimers();
    void stopTimers();
    void startRecording();
    void timeUp();
    void switchNow(const QDBusMessage &call);   // Switch, once the owner's lock is up
    // Their walled desktop started on its terminal and brought to the front; @call answered
    void startDesktop(const QDBusMessage &call, std::function<void()> failed);
    // Long steps off the main thread; @done runs back on it
    void inWorker(std::function<QJsonObject()> work, std::function<void(const QJsonObject &)> done);
    void beginEnd(const QString &by);
    void endDone(const QJsonObject &facts);
    QJsonObject buildNote(const QJsonObject &facts) const;

    QJsonObject m_cur;    // current.json
    Recorder m_rec;
    PasswordCheck m_pw;
    PasswordCheck m_pwGreeter;   // the sign-in screen's tries, apart from the lock's
    QTimer m_end, m_warn10, m_warn1, m_networks;
    PasswordCheck m_pinCheck;     // the borrower's PIN at the sign-in screen, tries of its own
    bool m_busy = false;           // a worker is running
    bool m_cancelAsked = false;
    bool m_switching = false;      // Switch is waiting for their session
    int m_restarts = 0;            // their desktop came back after it stopped by itself
};
}
