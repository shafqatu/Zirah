#include "remotesound.h"
#include "typing.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSocketNotifier>
#include <QTimer>

#include <csignal>
#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{
const QString kHelper = QStringLiteral("/usr/libexec/zirah/zirah-remote-sound");
}

RemoteSound *RemoteSound::instance()
{
    static RemoteSound *s = new RemoteSound(QCoreApplication::instance());
    return s;
}

void RemoteSound::start(const QString &id, int fd, const QString &computer, const RemoteDesk::Answer &screen)
{
    if (fd < 0) return;
    if (m_helpers.contains(id)) {
        ::close(fd);
        return;
    }
    int ctl[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, ctl) != 0) {
        ::close(fd);
        return;
    }
    // Above 4, so moving them to 3 and 4 in the helper can't overwrite one with the other
    const int theirPcm = fcntl(fd, F_DUPFD_CLOEXEC, 10), theirLine = fcntl(ctl[1], F_DUPFD_CLOEXEC, 10);
    ::close(fd);
    ::close(ctl[1]);
    if (theirPcm < 0 || theirLine < 0) {
        if (theirPcm >= 0) ::close(theirPcm);
        if (theirLine >= 0) ::close(theirLine);
        ::close(ctl[0]);
        return;
    }
    Helper h;
    h.control = ctl[0];
    h.screen = screen;
    h.computer = computer;
    h.process = new QProcess(this);
    h.process->setProcessChannelMode(QProcess::ForwardedChannels);   // (its messages go to the journal with the shell's)
    h.process->setStandardInputFile(QProcess::nullDevice());
    h.process->setChildProcessModifier([us = ::getpid(), theirPcm, theirLine] {
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (::getppid() != us) ::_exit(127);
        if (::dup2(theirPcm, 3) != 3 || ::dup2(theirLine, 4) != 4) ::_exit(126);
    });
    // Nothing else of the shell's (Qt closes the rest after the modifier ran)
    QProcess::UnixProcessParameters params;
    params.flags = QProcess::UnixProcessFlag::CloseFileDescriptors | QProcess::UnixProcessFlag::ResetSignalHandlers;
    params.lowestFileDescriptorToClose = 5;
    h.process->setUnixProcessParameters(params);
    connect(h.process, &QProcess::finished, this, [this, id] { gone(id, QStringLiteral("ended")); });
    connect(h.process, &QProcess::errorOccurred, this, [this, id](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        qWarning("zirah-shell: remote desktop: %s isn't there: no sound", qPrintable(kHelper));
        QTimer::singleShot(0, this, [this, id] { gone(id, QStringLiteral("missing")); });
    });
    h.notifier = new QSocketNotifier(qintptr(h.control), QSocketNotifier::Read, this);
    connect(h.notifier, &QSocketNotifier::activated, this, [this, id] { fromHelper(id); });
    QProcess *p = h.process;
    m_helpers.insert(id, h);
    // (the computer's name in its environment, never in its arguments: every
    // account here may read a program's arguments, only this one its environment)
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("ZIRAH_REMOTE_NAME"), tr("Sound on %1").arg(computer));
    p->setProcessEnvironment(env);
    p->start(kHelper, {QStringLiteral("--id"), id});
    ::close(theirPcm);
    ::close(theirLine);
}

void RemoteSound::send(Helper &h, const char *kind, const QJsonObject &body)
{
    if (h.control < 0) return;
    const QByteArray m = QByteArray(kind) + ' ' + QJsonDocument(body).toJson(QJsonDocument::Compact);
    ::send(h.control, m.constData(), size_t(m.size()), MSG_NOSIGNAL | MSG_DONTWAIT);
}

// The helper told to have the microphone or not, when that isn't so already
void RemoteSound::tell(Helper &h, bool on)
{
    h.wanted = on;
    send(h, "mic", on ? QJsonObject{{QStringLiteral("on"), true}, {QStringLiteral("name"), tr("Microphone on %1").arg(h.computer)}}
                      : QJsonObject{{QStringLiteral("on"), false}});
}

void RemoteSound::ask(const QString &id, bool on, bool using_)
{
    auto it = m_helpers.find(id);
    if (it == m_helpers.end()) return;
    Helper &h = *it;
    if (!on) {
        // Off: always, and at once (a pending on is turned off too)
        if (h.wanted || h.mic) {
            h.asking = QStringLiteral("asked");
            tell(h, false);
        } else {
            h.screen("mic", QJsonObject{{QStringLiteral("on"), false}, {QStringLiteral("why"), QStringLiteral("asked")}});
        }
        return;
    }
    // On: only in see and use, never while this Zirah is locked, not after
    // it was turned off here, and only with a helper that's there
    const QString no = !using_ ? QStringLiteral("see") : h.heldOff ? QStringLiteral("here") : !h.ready ? QStringLiteral("error")
                     : Typing::locked() ? QStringLiteral("locked") : QString();
    if (!no.isEmpty()) {
        h.screen("mic", QJsonObject{{QStringLiteral("on"), false}, {QStringLiteral("why"), no}});
        return;
    }
    if (h.wanted) {
        if (h.mic) h.screen("mic", QJsonObject{{QStringLiteral("on"), true}, {QStringLiteral("why"), QStringLiteral("asked")}});
        return;   // (or it's on its way)
    }
    h.asking = QStringLiteral("asked");
    tell(h, true);
}

void RemoteSound::micOff(const QString &id)
{
    auto it = m_helpers.find(id);
    if (it == m_helpers.end()) return;
    // Turned off here: it stays off for this connection
    it->heldOff = true;
    if (!it->mic && !it->wanted) return;
    it->asking = QStringLiteral("here");
    tell(*it, false);
}

// While another computer's microphone is on here: off the moment this Zirah locks
void RemoteSound::watchLock()
{
    bool any = false;
    for (const Helper &h : std::as_const(m_helpers)) any = any || h.mic || h.wanted;
    if (!any) {
        if (m_lockWatch) m_lockWatch->stop();
        return;
    }
    if (!m_lockWatch) {
        m_lockWatch = new QTimer(this);
        m_lockWatch->setInterval(1000);
        connect(m_lockWatch, &QTimer::timeout, this, [this] {
            if (!Typing::locked()) return;
            for (auto it = m_helpers.begin(); it != m_helpers.end(); ++it) {
                if (!it->mic && !it->wanted) continue;
                it->asking = QStringLiteral("locked");
                tell(*it, false);
            }
        });
    }
    if (!m_lockWatch->isActive()) m_lockWatch->start();
}

bool RemoteSound::micOn(const QString &id) const
{
    auto it = m_helpers.constFind(id);
    return it != m_helpers.constEnd() && it->mic;
}

void RemoteSound::fromHelper(const QString &id)
{
    for (;;) {
        auto it = m_helpers.find(id);
        if (it == m_helpers.end() || it->control < 0) return;
        char buf[1024];
        const ssize_t n = ::recv(it->control, buf, sizeof buf, MSG_DONTWAIT);
        if (n == 0) {
            it->notifier->setEnabled(false);
            return;
        }
        if (n < 0) return;
        const QByteArray packet(buf, int(n));
        const int sp = packet.indexOf(' ');
        const QByteArray kind = sp < 0 ? packet : packet.left(sp);
        const QJsonObject body = QJsonDocument::fromJson(sp < 0 ? QByteArray() : packet.mid(sp + 1)).object();
        Helper &h = *it;
        if (kind == "ready") {
            h.ready = true;
            qInfo("zirah-shell: remote desktop: its sound plays on the other computer (this one's speakers are quiet)");
        } else if (kind == "mic") {
            const bool on = body.value(QLatin1String("on")).toBool();
            const QString why = body.value(QLatin1String("why")).toString();
            const bool was = h.mic;
            h.mic = on;
            if (was != on) {
                qInfo("zirah-shell: remote desktop: the other computer's microphone is %s here", on ? "on" : "off");
                emit changed();
            }
            if (on && (!h.wanted || Typing::locked())) {
                // On, but not wanted any more (an off came meanwhile, or the
                // Zirah locked): off again; the app hears when it is
                if (h.wanted) h.asking = QStringLiteral("locked");
                tell(h, false);
            } else if (!on && h.wanted) {
                // The helper couldn't, or its microphone went
                h.wanted = false;
                h.screen("mic", QJsonObject{{QStringLiteral("on"), false}, {QStringLiteral("why"), QStringLiteral("error")}});
                h.asking.clear();
            } else {
                h.screen("mic", QJsonObject{{QStringLiteral("on"), on}, {QStringLiteral("why"), why == QLatin1String("error") ? why : (h.asking.isEmpty() ? QStringLiteral("asked") : h.asking)}});
                h.asking.clear();
            }
            watchLock();
        } else if (kind == "bye") {
            qInfo("zirah-shell: remote desktop: its sound ended (%s)", qPrintable(body.value(QLatin1String("why")).toString()));
        }
    }
}

void RemoteSound::gone(const QString &id, const QString &why)
{
    auto it = m_helpers.find(id);
    if (it == m_helpers.end()) return;
    Helper h = *it;
    m_helpers.erase(it);
    if (h.mic || h.wanted) h.screen("mic", QJsonObject{{QStringLiteral("on"), false}, {QStringLiteral("why"), QStringLiteral("error")}});
    if (h.notifier) h.notifier->deleteLater();
    if (h.control >= 0) ::close(h.control);
    if (h.process) {
        h.process->disconnect(this);
        if (h.process->state() != QProcess::NotRunning) {
            // (its line closed: it ends by itself; else in two seconds)
            QProcess *p = h.process;
            QTimer::singleShot(2000, p, [p] { p->kill(); });
            connect(p, &QProcess::finished, p, &QObject::deleteLater);
        } else {
            h.process->deleteLater();
        }
    }
    if (why != QLatin1String("stop")) qInfo("zirah-shell: remote desktop: no sound for this connection (%s)", qPrintable(why));
    if (h.mic) emit changed();
    watchLock();
}

void RemoteSound::ended(const QString &id)
{
    auto it = m_helpers.find(id);
    if (it == m_helpers.end()) return;
    send(*it, "stop", {});
    gone(id, QStringLiteral("stop"));
}
