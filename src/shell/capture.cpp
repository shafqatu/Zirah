#include "capture.h"
#include "wayfire.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QQmlEngine>

namespace {
CaptureMonitor *s_instance = nullptr;
// What the plugin lets capture, by program (its allowlist is compiled in)
const QString kScreenshot = QStringLiteral("zirah-screenshot");
const QString kPortal = QStringLiteral("xdg-desktop-portal-zirah");
// Cast's mirror (src/cast/mirror): its own rose light in the top bar (CastLight.qml)
const QString kCastMirror = QStringLiteral("zirah-cast-mirror");
// … or a friend who helps (src/friend), which the same program shows the screen to
const QString kFriend = QStringLiteral("Friend · ");

QJsonArray sessionsIn(const QJsonObject &reply)
{
    return reply.value(QLatin1String("result")).toObject().value(QLatin1String("sessions")).toArray();
}

// A Stop with no answer wanted, and never starting the program just to stop nothing
void send(QDBusMessage m)
{
    m.setAutoStartService(false);
    QDBusConnection::sessionBus().send(m);
}
}   // namespace

CaptureMonitor::CaptureMonitor(QObject *parent) : QObject(parent), m_ipc(new WayfireIpc(this))
{
    s_instance = this;
    m_poll.setInterval(1000);
    connect(&m_poll, &QTimer::timeout, this, &CaptureMonitor::poll);
    m_poll.start();
    m_unprotect.setSingleShot(true);
    // Long enough for the frame without the card to reach the screen first
    m_unprotect.setInterval(300);
    connect(&m_unprotect, &QTimer::timeout, this, &CaptureMonitor::sendProtect);
    connect(m_ipc, &WayfireIpc::connectedChanged, this, [this] {
        if (!m_ipc->connected()) return;
        // A new connection (the shell or the compositor started again): say
        // where the overlay stands, so a shell that crashed during a password
        // card doesn't leave the whole screen black in captures.
        m_pluginMissing = m_told = false;
        m_poll.setInterval(1000);
        m_poll.start();
        sendProtect();
        m_ipc->call(QStringLiteral("zirah-capture/watch"), {}, [this](const QJsonObject &r) {
            m_told = !r.contains(QLatin1String("error"));   // an older plugin: asked every second, as before
        });
        poll();
    });
    connect(m_ipc, &WayfireIpc::event, this, [this](const QString &name) {
        if (name != QLatin1String("zirah-capture")) return;
        m_poll.start();
        m_asking = false;                                   // (an answer on its way may be from before)
        poll();
    });
}

CaptureMonitor *CaptureMonitor::instance() { return s_instance; }

CaptureMonitor *CaptureMonitor::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) new CaptureMonitor;
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

QString CaptureMonitor::duration(qint64 s)
{
    if (s < 0) s = 0;
    const qint64 h = s / 3600, m = (s / 60) % 60, sec = s % 60;
    if (h > 0) return QStringLiteral("%1:%2:%3").arg(h).arg(m, 2, 10, QLatin1Char('0')).arg(sec, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(m, 2, 10, QLatin1Char('0')).arg(sec, 2, 10, QLatin1Char('0'));
}

QString CaptureMonitor::recordingTime() const { return recording() ? duration(m_recordingSeconds) : QString(); }

void CaptureMonitor::poll()
{
    if (m_asking || !m_ipc->connected()) return;
    m_asking = true;
    m_ipc->call(QStringLiteral("zirah-capture/sessions"), {}, [this](const QJsonObject &r) { m_asking = false; read(r); });
}

void CaptureMonitor::read(const QJsonObject &reply)
{
    if (reply.contains(QLatin1String("error"))) {
        // No capture plugin: stay dark and ask less often (it may be loaded
        // later, when wayfire.ini changes)
        if (!m_pluginMissing) { m_pluginMissing = true; m_poll.setInterval(10000); }
        if (m_sessions.isEmpty()) return;
        m_sessions.clear(); m_sharingWith.clear(); m_recordingSeconds = -1;
        emit changed();
        return;
    }
    if (m_pluginMissing) { m_pluginMissing = false; m_poll.setInterval(1000); }
    // Nothing captures: nothing to ask until the plugin says so
    if (m_told && sessionsIn(reply).isEmpty()) m_poll.stop();

    const qint64 now = QDateTime::currentSecsSinceEpoch();
    QVariantList sessions;
    QStringList sharing;
    int recording = -1;
    const QJsonArray list = sessionsIn(reply);
    for (const QJsonValue &v : list) {
        const QJsonObject s = v.toObject();
        const QString exe = s.value(QLatin1String("exe")).toString();
        const QString program = QFileInfo(exe).fileName();
        const QString kind = program == kScreenshot ? QStringLiteral("recording")
                           : program == kPortal ? QStringLiteral("sharing")
                           : program == kCastMirror ? (s.value(QLatin1String("label")).toString().startsWith(kFriend) ? QStringLiteral("friend") : QStringLiteral("casting"))
                           : QStringLiteral("other");
        QString label = s.value(QLatin1String("label")).toString().trimmed();
        if (kind == QLatin1String("friend")) label = label.mid(kFriend.size());
        if (label.isEmpty()) label = kind == QLatin1String("sharing") ? tr("an app") : program;
        const qint64 since = qint64(s.value(QLatin1String("since")).toDouble());
        const qint64 secs = since > 0 ? qMax<qint64>(0, now - since) : 0;
        if (kind == QLatin1String("recording")) recording = qMax(recording, int(secs));
        if (kind == QLatin1String("sharing") && !sharing.contains(label)) sharing << label;
        sessions.append(QVariantMap{{QStringLiteral("kind"), kind}, {QStringLiteral("label"), label},
                                    {QStringLiteral("exe"), exe}, {QStringLiteral("pid"), s.value(QLatin1String("pid")).toInt()},
                                    {QStringLiteral("since"), since}, {QStringLiteral("time"), duration(secs)}});
    }
    if (sessions == m_sessions) return;
    m_sessions = sessions;
    m_sharingWith = sharing;
    m_recordingSeconds = recording;
    emit changed();
}

// ---- stop ------------------------------------------------------------------

void CaptureMonitor::stopRecording()
{
    // zirah-screenshot (src/screenshot): it saves what it has and opens the trim window
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Screenshot"), QStringLiteral("/org/zirah/Screenshot"),
                                                          QStringLiteral("org.zirah.Screenshot"), QStringLiteral("StopRecording"));
    send(m);
    QTimer::singleShot(300, this, &CaptureMonitor::poll);
}

void CaptureMonitor::stopSharing()
{
    // The portal's backend (src/portal) answers on its own bus name
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.impl.portal.desktop.zirah"),
                                                          QStringLiteral("/org/freedesktop/portal/desktop"),
                                                          QStringLiteral("org.zirah.ScreenShare"), QStringLiteral("Stop"));
    send(m);
    QTimer::singleShot(300, this, &CaptureMonitor::poll);
}

// ---- the overlay's secrets ---------------------------------------------------

void CaptureMonitor::protectOverlay(bool on)
{
    if (on == m_protect) return;
    m_protect = on;
    if (on) {
        // At once: the card's first frame must already be black in captures
        m_unprotect.stop();
        sendProtect();
    } else {
        m_unprotect.start();
    }
}

void CaptureMonitor::sendProtect()
{
    if (!m_ipc->connected()) return;   // (sent again on connecting)
    m_ipc->call(QStringLiteral("zirah-capture/protect"),
                QJsonObject{{QStringLiteral("app-id"), QStringLiteral("zirah-overlay")}, {QStringLiteral("on"), m_protect}});
}
