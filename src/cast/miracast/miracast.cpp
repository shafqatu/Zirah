#include "miracast.h"

#include "door.h"
#include "p2p.h"

#include <QDateTime>
#include <QJsonArray>
#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QSysInfo>
#include <QtEndian>

#include <unistd.h>

namespace
{
constexpr quint16 kRtsp = 7236;
// MS-MICE commands and TLVs
enum : quint8 { SourceReady = 0x01, StopProjection = 0x02 };
enum : quint8 { FriendlyName = 0x00, RtspPort = 0x02, SourceId = 0x03 };

QByteArray tlv(quint8 type, const QByteArray &value)
{
    QByteArray t(3, Qt::Uninitialized);
    t[0] = char(type);
    qToBigEndian(quint16(value.size()), t.data() + 1);
    return t + value;
}

QByteArray utf16le(const QString &s)
{
    QByteArray out;
    for (QChar c : s) {
        out.append(char(c.unicode() & 0xFF));
        out.append(char(c.unicode() >> 8));
    }
    return out;
}

QString computerName()
{
    const QString host = QSysInfo::machineHostName();
    return host.isEmpty() ? QStringLiteral("Zirah") : host;
}
}

MiracastSession::MiracastSession(const Screen &screen, const QString &id, P2P *p2p, const QString &what, const QString &title, QObject *parent)
    : QObject(parent)
    , m_id(id)
    , m_screen(screen)
    , m_p2p(p2p)
    , m_what(what)
    , m_title(title)
    , m_since(QDateTime::currentSecsSinceEpoch())
{
    m_sourceId = QByteArray(16, Qt::Uninitialized);
    QRandomGenerator::system()->generate(reinterpret_cast<quint32 *>(m_sourceId.data()), reinterpret_cast<quint32 *>(m_sourceId.data() + 16));
    m_linkWait.setSingleShot(true);
    m_linkWait.setInterval(20000);
    connect(&m_linkWait, &QTimer::timeout, this, [this] { fail(QStringLiteral("%1 linked but didn't call back.").arg(m_screen.name)); });
}

MiracastSession::~MiracastSession()
{
    if (m_phase != QLatin1String("ended")) stop();
}

void MiracastSession::setPhase(const QString &phase)
{
    m_phase = phase;
    emit changed();
}

void MiracastSession::start(const QString &pin)
{
    setPhase(QStringLiteral("connecting"));
    if (m_screen.kind == QLatin1String("mice")) {
        // Network Miracast: our RTSP server on the address that faces the display, then knock
        connect(&m_mice, &QTcpSocket::connected, this, [this] {
            linkUp(m_mice.localAddress(), m_screen.address, QString());
            sendMice(SourceReady);
        });
        connect(&m_mice, &QTcpSocket::errorOccurred, this, [this] {
            if (m_phase == QLatin1String("connecting")) fail(QStringLiteral("Couldn't reach %1: %2").arg(m_screen.name, m_mice.errorString()));
        });
        m_mice.connectToHost(m_screen.address, m_screen.port ? m_screen.port : 7250);
        return;
    }
    // Wi-Fi Direct: iwd links us; the display then calls our RTSP server
    const QString peerPath = m_screen.id.section(QLatin1Char(':'), 1);
    m_p2p->connectPeer(peerPath, pin, [this, peerPath, pin](const QString &error) {
        if (m_phase == QLatin1String("ended")) return;
        if (!error.isEmpty()) {
            // Displays that show a number refuse the button: ask for the number
            if (pin.isEmpty() && !m_pinTried) {
                m_pinTried = true;
                qInfo("cast: %s refused the button (%s); asking for its number", qPrintable(m_screen.name), qPrintable(error));
                setPhase(QStringLiteral("pin"));
                return;
            }
            fail(QStringLiteral("Couldn't link to %1 (%2).").arg(m_screen.name, error));
            return;
        }
        const P2P::Peer *p = m_p2p->peer(peerPath);
        if (!p || p->interface.isEmpty()) {
            fail(QStringLiteral("%1 linked, but the link has no address.").arg(m_screen.name));
            return;
        }
        // Our address on the direct link (iwd's own DHCP gave it)
        QHostAddress local;
        for (const QNetworkAddressEntry &e : QNetworkInterface::interfaceFromName(p->interface).addressEntries())
            if (e.ip().protocol() == QAbstractSocket::IPv4Protocol) local = e.ip();
        linkUp(local.isNull() ? QHostAddress(QHostAddress::AnyIPv4) : local, QHostAddress(p->ip), p->interface);
    });
}

void MiracastSession::setPin(const QString &pin)
{
    if (m_phase != QLatin1String("pin")) return;
    QString digits = pin;
    digits.remove(QLatin1Char(' '));
    start(digits);
}

void MiracastSession::linkUp(const QHostAddress &local, const QHostAddress &peer, const QString &interface)
{
    m_source = new wfd::Source(this);
    if (!m_source->listen(local, peer, kRtsp)) {
        fail(QStringLiteral("Port %1 is taken; is another Miracast cast running?").arg(kRtsp));
        return;
    }
    // The firewall's door: 7236 for this display only (securityd CastDoor);
    // the source takes only this display too
    Q_UNUSED(interface)
    m_door = new Door(this);
    m_door->open(kRtsp, peer);
    setPhase(QStringLiteral("negotiating"));
    m_linkWait.start();
    connect(m_source, &wfd::Source::wants, this, [this](const wfd::Choice &) {
        m_linkWait.stop();
        setPhase(QStringLiteral("wants-picture"));
    });
    connect(m_source, &wfd::Source::playing, this, [this] { setPhase(QStringLiteral("playing")); });
    connect(m_source, &wfd::Source::ended, this, [this](const QString &why) {
        if (m_phase != QLatin1String("ended")) stop(why.isEmpty() ? QStringLiteral("%1 ended the cast.").arg(m_screen.name) : why);
    });
}

void MiracastSession::givePicture(int fd)
{
    if (!m_source) {
        ::close(fd);
        return;
    }
    m_source->feed(fd);
}

void MiracastSession::givePicture(PipeReader *reader)
{
    if (m_source) m_source->feed(reader);
}

void MiracastSession::sendMice(quint8 command)
{
    if (m_mice.state() != QAbstractSocket::ConnectedState) return;
    QByteArray body = tlv(FriendlyName, utf16le(computerName()));
    if (command == SourceReady) {
        QByteArray port(2, Qt::Uninitialized);
        qToBigEndian(kRtsp, port.data());
        body += tlv(RtspPort, port);
    }
    body += tlv(SourceId, m_sourceId);
    QByteArray msg(4, Qt::Uninitialized);
    qToBigEndian(quint16(4 + body.size()), msg.data());
    msg[2] = char(0x01);   // MS-MICE version 1
    msg[3] = char(command);
    m_mice.write(msg + body);
    m_mice.flush();
}

void MiracastSession::stop(const QString &why)
{
    if (m_phase == QLatin1String("ended")) return;
    m_linkWait.stop();
    if (m_source) m_source->stop();
    if (m_screen.kind == QLatin1String("mice")) {
        sendMice(StopProjection);
        m_mice.disconnectFromHost();
    } else if (m_p2p) {
        const QString peerPath = m_screen.id.section(QLatin1Char(':'), 1);
        if (m_phase == QLatin1String("connecting")) m_p2p->cancel(peerPath);
        // Drop the direct link once the display had its TEARDOWN
        QTimer::singleShot(2500, m_p2p, [p2p = QPointer<P2P>(m_p2p), peerPath] {
            if (p2p) p2p->disconnectPeer(peerPath);
        });
    }
    if (m_door) m_door->close();
    if (!why.isEmpty()) m_why = why;
    m_phase = QStringLiteral("ended");
    emit changed();
    emit ended(why);
}

void MiracastSession::fail(const QString &why)
{
    qWarning("cast: %s", qPrintable(why));
    stop(why);
}

QJsonObject MiracastSession::status() const
{
    QJsonObject o{{"id", m_id},
                  {"screen", m_screen.id},
                  {"screenName", m_screen.name},
                  {"model", m_screen.kind == QLatin1String("mice") ? QStringLiteral("Miracast over the network") : QStringLiteral("Miracast")},
                  {"kind", m_screen.kind},
                  {"what", m_what},
                  {"title", m_title},
                  {"phase", m_phase},
                  {"state", m_phase == QLatin1String("playing") ? QStringLiteral("PLAYING") : QStringLiteral("IDLE")},
                  {"since", m_since},
                  {"genuine", QStringLiteral("n/a")},
                  {"why", m_why},
                  {"position", 0},
                  {"duration", 0}};
    if (m_source && (m_phase == QLatin1String("wants-picture") || m_phase == QLatin1String("playing"))) {
        const wfd::Choice &c = m_source->choice();
        o.insert(QStringLiteral("wants"), QJsonObject{{"format", "ts"}, {"width", c.width}, {"height", c.height}, {"fps", c.fps},
                                                      {"level", c.level}, {"audio", c.audio}});
        o.insert(QStringLiteral("steps"), QJsonArray{m_what == QLatin1String("window") ? m_title : QStringLiteral("Your screen"),
                                                     QStringLiteral("%1 × %2 · H.264").arg(c.width).arg(c.height),
                                                     c.audio == QLatin1String("none") ? QStringLiteral("No sound") : c.audio.toUpper(),
                                                     QStringLiteral("Display shows it")});
    }
    return o;
}
