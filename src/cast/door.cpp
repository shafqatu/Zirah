#include "door.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

namespace
{
QDBusMessage call(quint16 port, const QHostAddress &peer, bool open)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security"),
                                                    QStringLiteral("org.zirah.Security1"), QStringLiteral("CastDoor"));
    m << uint(port) << peer.toString() << open;
    return m;
}
}

Door::Door(QObject *parent)
    : QObject(parent)
{
}

Door::~Door()
{
    close();
}

void Door::open(quint16 port, const QHostAddress &peer)
{
    close();
    m_port = port;
    m_peer = peer;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call(port, peer, true), 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [w, port, peer] {
        w->deleteLater();
        const QDBusPendingReply<> r = *w;
        if (r.isError())
            qWarning("cast: the firewall didn't open port %u for %s: %s", port, qPrintable(peer.toString()), qPrintable(r.error().message()));
        else
            qInfo("cast: the firewall lets %s reach port %u", qPrintable(peer.toString()), port);
    });
}

void Door::close()
{
    if (!m_port) return;
    // securityd also closes it once nothing listens on the port
    QDBusConnection::systemBus().call(call(m_port, m_peer, false), QDBus::NoBlock);
    m_port = 0;
}
