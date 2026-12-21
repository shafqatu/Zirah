#include "fingerlink.h"

#include <QLocalSocket>
#include <QTimer>

namespace keyring
{
namespace
{
const QString kSocket = QStringLiteral("/run/zirah-finger/pam.sock");
}

FingerLink::FingerLink(QObject *parent) : QObject(parent) {}
FingerLink::~FingerLink() { stop(); }

void FingerLink::wants(QObject *context, std::function<void(bool, bool)> done)
{
    auto *s = new QLocalSocket(context);
    auto buffer = std::make_shared<QByteArray>();
    auto finished = std::make_shared<bool>(false);
    auto finish = [s, done, finished](bool login, bool passwords) {
        if (*finished) return;
        *finished = true;
        s->disconnect();
        s->abort();
        s->deleteLater();
        done(login, passwords);
    };
    QObject::connect(s, &QLocalSocket::connected, s, [s] { s->write("WANTS\n"); s->flush(); });
    QObject::connect(s, &QLocalSocket::readyRead, s, [s, buffer, finish] {
        *buffer += s->readAll();
        const int nl = buffer->indexOf('\n');
        if (nl < 0) return;
        const QList<QByteArray> w = buffer->left(nl).split(' ');
        finish(w.size() == 3 && w.at(0) == "WANTS" && w.at(1) == "1", w.size() == 3 && w.at(0) == "WANTS" && w.at(2) == "1");
    });
    QObject::connect(s, &QLocalSocket::errorOccurred, s, [finish] { finish(false, false); });
    QTimer::singleShot(3000, s, [finish] { finish(false, false); });
    s->connectToServer(kSocket);
}

void FingerLink::keep(SecureBytes keys)
{
    auto *s = new QLocalSocket;
    auto payload = std::make_shared<SecureBytes>(std::move(keys));
    QObject::connect(s, &QLocalSocket::connected, s, [s, payload] {
        QByteArray data = "KEEP " + QByteArray::number(qulonglong(payload->size())) + '\n';
        data.append(payload->chars(), qsizetype(payload->size()));
        s->write(data);
        s->flush();
        wipe(data);
        payload->clear();
    });
    // The broker answers OK or NO; either way this link is done
    QObject::connect(s, &QLocalSocket::readyRead, s, [s] { s->readAll(); s->disconnectFromServer(); });
    QObject::connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
    QObject::connect(s, &QLocalSocket::errorOccurred, s, [s, payload] { payload->clear(); s->deleteLater(); });
    QTimer::singleShot(5000, s, [s] { s->abort(); s->deleteLater(); });
    s->connectToServer(kSocket);
}

void FingerLink::offer(const QString &user)
{
    stop();
    m_socket = new QLocalSocket(this);
    m_waitOffer = true;
    connect(m_socket, &QLocalSocket::connected, this, [this, user] {
        m_socket->write("OFFER " + user.toUtf8() + '\n');
        m_socket->flush();
    });
    connect(m_socket, &QLocalSocket::readyRead, this, &FingerLink::readable);
    connect(m_socket, &QLocalSocket::errorOccurred, this, [this] {
        const bool waited = m_waitOffer;
        stop();
        if (waited) emit offered(false, QStringLiteral("broker"));
        else emit state(QStringLiteral("password"), 0, QStringLiteral("broker"));
    });
    m_socket->connectToServer(kSocket);
}

void FingerLink::readable()
{
    if (!m_socket) return;
    m_buffer += m_socket->readAll();
    while (m_socket) {
        const int nl = m_buffer.indexOf('\n');
        if (nl < 0) return;
        const QByteArray line = m_buffer.left(nl);
        m_buffer.remove(0, nl + 1);
        const QList<QByteArray> w = line.split(' ');
        if (w.first() == "STATE" && w.size() >= 3) {
            emit state(QString::fromLatin1(w.at(1)), w.at(2).toInt(), w.size() > 3 ? QString::fromLatin1(w.at(3)) : QString());
        } else if (m_waitOffer && (w.first() == "TOKEN" || w.first() == "NO")) {
            m_waitOffer = false;
            const bool ok = w.first() == "TOKEN";
            const QString reason = !ok && w.size() > 1 ? QString::fromLatin1(w.at(1)) : QString();
            if (!ok) stop();
            emit offered(ok, reason);
        } else if (m_result && (w.first() == "MATCH" || w.first() == "NOMATCH")) {
            auto done = std::move(m_result);
            m_result = nullptr;
            const bool match = w.first() == "MATCH";
            stop();
            done(match);
        }
    }
}

void FingerLink::result(std::function<void(bool)> done)
{
    if (!m_socket) { done(false); return; }
    m_result = std::move(done);
    m_socket->write("RESULT\n");
    m_socket->flush();
}

void FingerLink::stop()
{
    if (!m_socket) return;
    QLocalSocket *s = m_socket;
    m_socket = nullptr;
    m_buffer.clear();
    m_waitOffer = false;
    s->disconnect(this);
    if (s->state() == QLocalSocket::ConnectedState) {
        s->write("STOP\n");
        s->flush();
        s->disconnectFromServer();
    }
    s->deleteLater();
    if (m_result) {
        auto done = std::move(m_result);
        m_result = nullptr;
        done(false);
    }
}
}
