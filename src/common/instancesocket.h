#pragma once
// One window per session, without D-Bus: the running copy of an app listens
// on /run/user/<uid>/<name>.instance, and a new start hands it its arguments
// (a JSON list of strings, one line) and quits once it answers "ok". Zirah
// PDF and Mail use it: they're kept off the session bus (their AppArmor
// profiles), because on Zirah's kernel AppArmor can't limit what an app
// says there. The folder is the user's alone (0700), so only the user's own
// programs reach the socket, as with the bus before. Header only.
//
// The hand-over carries the token the new start was given (activation.h),
// so the running window comes forward when the person asked for it:
// {"args": [...], "activation-token": "..."} (a bare JSON list is read too).
#include "activation.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QObject>
#include <QStandardPaths>
#include <QStringList>

#include <functional>

namespace zirah
{
class InstanceSocket : public QObject
{
  public:
    /** `name` is the socket's file name before ".instance" ("zirah-reader"). */
    explicit InstanceSocket(const QString &name, QObject *parent = nullptr) : QObject(parent)
    {
        const QString run = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        if (!run.isEmpty()) m_path = run + u'/' + name + QStringLiteral(".instance");
    }

    /**
     * True when a copy is already running and took `args` (quit then).
     * Otherwise this copy listens from now on: each later start's arguments
     * come to `onRequest`, in the event loop. The check and the listening
     * happen under one lock, so two quick starts can't both become the window.
     */
    bool handOverOrListen(const QStringList &args, std::function<void(const QStringList &)> onRequest)
    {
        if (m_path.isEmpty()) return false;
        QLockFile starting(m_path + QStringLiteral(".lock"));
        starting.tryLock(3000);
        if (handOver(args)) return true;
        m_onRequest = std::move(onRequest);
        // No socket options: the folder is the user's alone already (and with
        // options Qt would make a folder of its own beside the socket). A
        // socket left by a copy that crashed is in the way; no one answers on it.
        if (!m_server.listen(m_path)) {
            QLocalServer::removeServer(m_path);
            if (!m_server.listen(m_path)) return false;
        }
        connect(&m_server, &QLocalServer::newConnection, this, [this] {
            while (QLocalSocket *s = m_server.nextPendingConnection()) {
                connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
                connect(s, &QLocalSocket::readyRead, s, [this, s] {
                    if (s->bytesAvailable() > kMaxRequest) {
                        s->abort();
                        return;
                    }
                    if (!s->canReadLine()) return;
                    const QJsonDocument request = QJsonDocument::fromJson(s->readLine(kMaxRequest));
                    const QJsonArray list = request.isArray() ? request.array() : request.object().value(QLatin1String("args")).toArray();
                    const QString token = request.object().value(QLatin1String("activation-token")).toString();
                    QStringList args;
                    for (const QJsonValue &v : list)
                        if (v.isString()) args << v.toString();
                    s->write("ok\n");
                    s->disconnectFromServer();
                    // The app's own raise (or the window it opens) passes the token on
                    zirah::offerActivationToken(token);
                    if (m_onRequest) m_onRequest(args);
                    zirah::finishActivation(token);
                });
            }
        });
        return false;   // listening: this copy goes on
    }

  private:
    static constexpr qint64 kMaxRequest = 1 << 20;

    bool handOver(const QStringList &args) const
    {
        QLocalSocket s;
        s.connectToServer(m_path);
        if (!s.waitForConnected(1000)) return false;
        QJsonObject request{{QStringLiteral("args"), QJsonArray::fromStringList(args)}};
        // Read, not taken: if no copy answers, this one shows the window with it
        if (const QString token = qEnvironmentVariable("XDG_ACTIVATION_TOKEN"); zirah::plausibleActivationToken(token))
            request.insert(QStringLiteral("activation-token"), token);
        s.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
        if (!s.waitForBytesWritten(2000)) return false;
        QByteArray answer;
        while (!answer.contains('\n') && s.waitForReadyRead(3000)) answer += s.readAll();
        return answer.startsWith("ok");
    }

    QString m_path;
    QLocalServer m_server;
    std::function<void(const QStringList &)> m_onRequest;
};
}
