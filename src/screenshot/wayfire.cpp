#include "wayfire.h"
#ifdef ZIRAH_HAVE_CAPTURE
#include "capture.h"
#endif
#include <QJsonArray>
#include <QJsonDocument>
#include <QTimer>
#include <QtEndian>
#include <QDebug>

#include <unistd.h>

// Before the members go: a socket that is still open closes as it is destroyed,
// and its "disconnected" would run our handler on members already freed (Notes
// stopped with SIGSEGV on quit through SpellClient, 24 Dec 2026). So the socket
// is let go first, while everything is still here.
WayfireIpc::~WayfireIpc()
{
    m_socket.disconnect();
    m_socket.abort();
}

WayfireIpc::WayfireIpc(QObject *parent) : QObject(parent)
{
    connect(&m_socket, &QLocalSocket::readyRead, this, &WayfireIpc::readIncoming);
    connect(&m_socket, &QLocalSocket::connected, this, [this] { m_retries = 0; emit connectedChanged(); });
    connect(&m_socket, &QLocalSocket::disconnected, this, [this] {
        emit connectedChanged();
        QTimer::singleShot(1000, this, &WayfireIpc::connectToCompositor);
    });
    connect(&m_socket, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
        if (m_socket.state() != QLocalSocket::ConnectedState && ++m_retries < 30)
            QTimer::singleShot(500, this, &WayfireIpc::connectToCompositor);
    });
#ifdef ZIRAH_HAVE_CAPTURE
    // Installed, only the connection made at start, while this program held
    // its group, is recognised by the compositor (src/capture/capture.h)
    const int fd = ZirahCapture::takeIpcSocket();
    if (fd >= 0) {
        if (m_socket.setSocketDescriptor(fd)) {
            QTimer::singleShot(0, this, &WayfireIpc::connectedChanged);
            return;
        }
        ::close(fd);
    }
#endif
    connectToCompositor();
}

void WayfireIpc::connectToCompositor()
{
    if (m_socket.state() != QLocalSocket::UnconnectedState) return;
    const QString path = qEnvironmentVariable("WAYFIRE_SOCKET");
    if (path.isEmpty()) { qWarning("zirah-screenshot: WAYFIRE_SOCKET is not set; window picking is off"); return; }
    m_socket.connectToServer(path);
}

bool WayfireIpc::waitConnected(int ms)
{
    if (connected()) return true;
    connectToCompositor();
    return m_socket.waitForConnected(ms);
}

void WayfireIpc::call(const QString &method, const QJsonObject &data, Reply reply)
{
    if (!connected()) { if (reply) reply(QJsonObject{{"error", "not connected"}}); return; }
    QJsonObject msg{{"method", method}, {"data", data}};
    const QByteArray body = QJsonDocument(msg).toJson(QJsonDocument::Compact);
    QByteArray frame(4, 0);
    qToLittleEndian<quint32>(quint32(body.size()), frame.data());
    frame += body;
    m_pending.push(std::move(reply));
    m_socket.write(frame);
}

void WayfireIpc::watch(const QStringList &events)
{
    QJsonObject data;
    if (!events.isEmpty()) data["events"] = QJsonArray::fromStringList(events);
    call("window-rules/events/watch", data);
}

void WayfireIpc::readIncoming()
{
    m_buffer += m_socket.readAll();
    while (m_buffer.size() >= 4) {
        const quint32 len = qFromLittleEndian<quint32>(m_buffer.constData());
        if (quint64(m_buffer.size()) < 4 + quint64(len)) return;
        const QJsonDocument doc = QJsonDocument::fromJson(m_buffer.mid(4, int(len)));
        m_buffer.remove(0, 4 + int(len));
        // Replies are handed to callers as {"result": <whatever the compositor
        // sent>}, since data methods answer with a bare array or object while
        // actions answer {"result": "ok"} or {"error": ...}.
        QJsonObject reply;
        if (doc.isArray()) {
            reply["result"] = doc.array();
        } else {
            const QJsonObject obj = doc.object();
            if (obj.contains("event")) { emit event(obj.value("event").toString(), obj); continue; }
            reply["result"] = obj;
            if (obj.contains("error")) reply["error"] = obj.value("error");
        }
        if (!m_pending.empty()) {
            Reply r = std::move(m_pending.front());
            m_pending.pop();
            if (r) r(reply);
        }
    }
}
