// SPDX-License-Identifier: GPL-3.0-or-later
#include "finder.h"
#include "wire.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QUdpSocket>

namespace ludo
{
namespace
{
constexpr int kDatagram = 1200;
constexpr int kKeepMs = 10000;   // a game not heard of this long is gone
qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

bool fingerprintText(const QString &s)
{
    if (s.size() != 64) return false;
    for (const QChar c : s)
        if (!((c >= u'0' && c <= u'9') || (c >= u'A' && c <= u'F'))) return false;
    return true;
}
} // namespace

QHostAddress Finder::group() { return QHostAddress(QStringLiteral("239.255.81.50")); }

Finder::Finder(QObject *parent)
    : QObject(parent)
    , m_port(kPort)
{
    connect(&m_tick, &QTimer::timeout, this, [this] {
        if (m_game) announce();
        else expire();
    });
}

Finder::~Finder() { stop(); }

bool Finder::open()
{
    if (m_socket) return true;
    m_socket = new QUdpSocket(this);
    if (!m_socket->bind(QHostAddress::AnyIPv4, m_port, QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
        qWarning("ludo: can't listen on UDP %u: %s", m_port, qPrintable(m_socket->errorString()));
        delete m_socket;
        m_socket = nullptr;
        return false;
    }
    m_socket->setSocketOption(QAbstractSocket::MulticastTtlOption, 1);
    m_socket->setSocketOption(QAbstractSocket::MulticastLoopbackOption, 1);
    bool joined = false;
    for (const QNetworkInterface &i : QNetworkInterface::allInterfaces()) {
        const auto f = i.flags();
        if (!(f & QNetworkInterface::IsUp) || !(f & QNetworkInterface::CanMulticast) || (f & QNetworkInterface::IsPointToPoint)) continue;
        joined = m_socket->joinMulticastGroup(group(), i) || joined;
    }
    if (!joined) joined = m_socket->joinMulticastGroup(group());
    if (!joined) qWarning("ludo: couldn't join the group for finding games");
    useInterface();
    connect(m_socket, &QUdpSocket::readyRead, this, &Finder::read);
    return true;
}

bool Finder::host(std::function<QJsonObject()> game)
{
    m_game = std::move(game);
    m_games.clear();
    if (!open()) return false;
    announce();
    m_tick.start(3000);
    return true;
}

// Only listening: hosts say what they have every few seconds, so a joiner
// sends nothing at all (nothing leaves this computer until it hosts a game
// that lets people nearby join)
bool Finder::look()
{
    m_game = nullptr;
    if (!open()) return false;
    m_tick.start(2000);
    return true;
}

void Finder::stop()
{
    m_tick.stop();
    if (m_socket && m_game) {
        QJsonObject gone = m_game();
        send({{"ludo", kVersion}, {"t", "gone"}, {"id", gone.value(QLatin1String("id"))}}, group(), m_port);
    }
    m_game = nullptr;
    if (m_socket) {
        m_socket->close();
        m_socket->deleteLater();
        m_socket = nullptr;
    }
    if (!m_games.isEmpty()) {
        m_games.clear();
        emit gamesChanged();
    }
}

void Finder::setInterface(const QString &name)
{
    if (name == m_interface) return;
    m_interface = name;
    useInterface();
}

void Finder::useInterface()
{
    if (!m_socket || m_interface.isEmpty()) return;
    const QNetworkInterface i = QNetworkInterface::interfaceFromName(m_interface);
    const auto f = i.flags();
    if (i.isValid() && (f & QNetworkInterface::IsUp) && (f & QNetworkInterface::CanMulticast) && !(f & QNetworkInterface::IsPointToPoint))
        m_socket->setMulticastInterface(i);
}

void Finder::announce()
{
    if (!m_socket || !m_game) return;
    QJsonObject g = m_game();
    g.insert(QStringLiteral("ludo"), kVersion);
    g.insert(QStringLiteral("t"), QStringLiteral("game"));
    send(g, group(), m_port);
}

void Finder::send(const QJsonObject &o, const QHostAddress &to, quint16 port)
{
    if (!m_socket) return;
    const QByteArray bytes = QJsonDocument(o).toJson(QJsonDocument::Compact);
    if (bytes.size() > kDatagram) return;
    m_socket->writeDatagram(bytes, to, port);
}

void Finder::read()
{
    while (m_socket && m_socket->hasPendingDatagrams()) {
        const QNetworkDatagram d = m_socket->receiveDatagram(kDatagram + 1);
        if (!d.isValid() || d.data().size() > kDatagram) continue;
        const QJsonObject o = QJsonDocument::fromJson(d.data()).object();
        if (o.value(QLatin1String("ludo")).toInt() != kVersion) continue;
        const QString t = o.value(QLatin1String("t")).toString();
        if (m_game) continue;   // a host only says what it has
        const QString id = o.value(QLatin1String("id")).toString().left(32);
        if (id.isEmpty()) continue;
        if (t == QLatin1String("gone")) {
            if (m_games.remove(id)) emit gamesChanged();
            continue;
        }
        if (t != QLatin1String("game")) continue;
        FoundGame g;
        g.id = id;
        g.name = cleanName(o.value(QLatin1String("name")).toString());
        g.device = cleanName(o.value(QLatin1String("device")).toString());
        g.kind = o.value(QLatin1String("kind")).toString();
        if (g.kind != QLatin1String("quick") && g.kind != QLatin1String("teams")) g.kind = QStringLiteral("classic");
        g.fingerprint = o.value(QLatin1String("fp")).toString();
        g.open = qBound(0, o.value(QLatin1String("open")).toInt(), 4);
        g.started = o.value(QLatin1String("started")).toBool();
        g.port = quint16(o.value(QLatin1String("port")).toInt());
        QHostAddress from = d.senderAddress();
        if (from.protocol() == QAbstractSocket::IPv6Protocol) {
            bool ok = false;
            const QHostAddress v4(from.toIPv4Address(&ok));
            if (ok) from = v4;
        }
        g.address = from;
        g.seen = nowMs();
        if (!fingerprintText(g.fingerprint) || g.port < 1024 || g.address.isNull()) continue;
        const bool fresh = !m_games.contains(id);
        const FoundGame old = m_games.value(id);
        m_games.insert(id, g);
        if (fresh || old.open != g.open || old.started != g.started || old.name != g.name || old.address != g.address) emit gamesChanged();
    }
}

void Finder::expire()
{
    const qint64 now = nowMs();
    bool changed = false;
    for (auto it = m_games.begin(); it != m_games.end();) {
        if (now - it->seen > kKeepMs) {
            it = m_games.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }
    if (changed) emit gamesChanged();
}
} // namespace ludo
