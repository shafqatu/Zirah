#include "sources.h"
#include "appinfo.h"

#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QScreen>
#include <QtEndian>

#include <unistd.h>

namespace portal
{
namespace
{
// Wayfire's IPC socket. If D-Bus started us before the session told the
// service manager about it, it is where Zirah's compositor always puts it
// (src/capture/ipc-server.hpp), as long as it is ours. It answers this portal
// only for window-rules/list-views.
QString wayfireSocket()
{
    const QString path = qEnvironmentVariable("WAYFIRE_SOCKET");
    if (!path.isEmpty()) return path;
    const QString display = qEnvironmentVariable("WAYLAND_DISPLAY");
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (display.isEmpty() || display.contains('/') || runtime.isEmpty()) return {};
    const QFileInfo fallback(QStringLiteral("%1/wayfire-%2.socket").arg(runtime, display));
    return fallback.exists() && fallback.ownerId() == ::getuid() ? fallback.filePath() : QString();
}

// One request on Wayfire's IPC socket (32-bit little-endian length + JSON,
// both ways), waited for: the list is needed before the card can show. On
// the connection made at start if there is one (installed, only that one is
// recognised: src/capture/program.cpp), else on a new one.
QJsonDocument wayfireCall(const QString &method, QLocalSocket *kept)
{
    QLocalSocket fresh;
    QLocalSocket *chosen = kept && kept->state() == QLocalSocket::ConnectedState ? kept : &fresh;
    if (chosen == &fresh) {
        const QString path = wayfireSocket();
        if (path.isEmpty()) return {};
        fresh.connectToServer(path);
        if (!fresh.waitForConnected(1000)) return {};
    }
    QLocalSocket &socket = *chosen;
    socket.readAll();   // nothing should be waiting; never take it for this answer
    const QByteArray body = QJsonDocument(QJsonObject{{"method", method}, {"data", QJsonObject{}}}).toJson(QJsonDocument::Compact);
    QByteArray frame(4, 0);
    qToLittleEndian<quint32>(quint32(body.size()), frame.data());
    socket.write(frame + body);
    socket.flush();
    QByteArray buffer;
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < 2000) {
        if (buffer.size() >= 4) {
            const quint32 len = qFromLittleEndian<quint32>(buffer.constData());
            if (quint64(buffer.size()) >= 4 + quint64(len)) return QJsonDocument::fromJson(buffer.mid(4, int(len)));
        }
        if (!socket.waitForReadyRead(int(2000 - clock.elapsed()))) break;
        buffer += socket.readAll();
    }
    return {};
}
}

bool isProtectedAppId(const QString &waylandAppId)
{
    // The same list the capture plugin draws black (it can't be changed at run time)
    static const QStringList ids{QStringLiteral("org.zirah.Passwords"), QStringLiteral("zirah-keyring"),
                                 QStringLiteral("zirah-keyring-prompt"), QStringLiteral("org.zirah.KeyringPrompt")};
    return ids.contains(waylandAppId);
}

QList<Source> offered(const QList<Source> &windows)
{
    QList<Source> out;
    for (const Source &s : windows)
        if (!isProtectedAppId(s.appId)) out << s;
    return out;
}

DesktopSources::DesktopSources(int ipcSocket)
{
    if (ipcSocket < 0) return;
    m_ipc = std::make_unique<QLocalSocket>();
    if (!m_ipc->setSocketDescriptor(ipcSocket)) {
        ::close(ipcSocket);
        m_ipc.reset();
    }
}

DesktopSources::~DesktopSources() = default;

QList<Source> DesktopSources::windows()
{
    QList<Source> list;
    const QJsonDocument doc = wayfireCall(QStringLiteral("window-rules/list-views"), m_ipc.get());
    for (const QJsonValue &v : doc.array()) {
        const QJsonObject o = v.toObject();
        if (o.value("role").toString() != QLatin1String("toplevel") || !o.value("mapped").toBool()) continue;
        const QJsonObject g = o.value("geometry").toObject();
        Source s;
        s.target.kind = Target::View;
        s.target.viewId = quint32(o.value("id").toInteger());
        s.key = QStringLiteral("window:%1").arg(s.target.viewId);
        s.appId = o.value("app-id").toString();
        s.title = o.value("title").toString();
        s.pid = o.value("pid").toInt();
        s.focused = o.value("activated").toBool();
        s.logical = QRect(g.value("x").toInt(), g.value("y").toInt(), g.value("width").toInt(), g.value("height").toInt());
        const DesktopEntry e = DesktopEntries::forWindow(s.appId);
        s.app = e.id;
        s.appName = e.valid() ? e.name : s.appId;
        s.icon = e.valid() ? e.icon : s.appId;
        if (s.title.isEmpty()) s.title = s.appName;
        list << s;
    }
    return list;
}

QList<Source> DesktopSources::screens()
{
    QList<Source> list;
    const QList<QScreen *> screens = QGuiApplication::screens();
    int n = 0;
    for (QScreen *screen : screens) {
        ++n;
        Source s;
        s.target.kind = Target::Output;
        s.target.output = screen->name();
        s.key = QStringLiteral("screen:") + screen->name();
        s.logical = screen->geometry();
        s.pixels = (QSizeF(screen->geometry().size()) * screen->devicePixelRatio()).toSize();
        // "Screen" alone with one; the model or the connector's name tells several apart
        QString name = screen->model().trimmed();
        if (name.isEmpty() || screens.size() == 1) name = screens.size() == 1 ? QObject::tr("Screen") : QObject::tr("Screen %1").arg(n);
        s.title = name;
        s.appName = name;
        list << s;
    }
    return list;
}
}
