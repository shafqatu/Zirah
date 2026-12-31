#include "wfd.h"

#include "pipereader.h"
#include "../../common/dropconnections.h"

#include <QDateTime>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QtEndian>

namespace wfd
{
namespace
{
constexpr int kTsPacket = 188;
constexpr int kPerRtp = 7;                 // 7 × 188 = 1316 bytes: one RTP packet in an Ethernet frame
constexpr int kKeepAliveMs = 25000;        // the display drops a session silent for 60 s
constexpr int kAnswerMs = 10000;

struct Cea
{
    quint32 bit;
    int w, h, fps;
};
// WFD's CEA resolution table, in the order we'd rather have them
const Cea kModes[] = {{1u << 7, 1920, 1080, 30}, {1u << 12, 1920, 1080, 25}, {1u << 5, 1280, 720, 30}, {1u << 10, 1280, 720, 25},
                      {1u << 6, 1280, 720, 60}, {1u << 0, 640, 480, 60}};

QByteArray headerValue(const QByteArray &head, const QByteArray &name)
{
    for (const QByteArray &line : head.split('\n')) {
        const qsizetype colon = line.indexOf(':');
        if (colon > 0 && line.left(colon).trimmed().toLower() == name.toLower()) return line.mid(colon + 1).trimmed();
    }
    return {};
}
}

Formats parseCapabilities(const QByteArray &body)
{
    Formats f;
    for (const QByteArray &raw : body.split('\n')) {
        const QByteArray line = raw.trimmed();
        const qsizetype colon = line.indexOf(':');
        if (colon <= 0) continue;
        const QByteArray key = line.left(colon).trimmed();
        const QByteArray value = line.mid(colon + 1).trimmed();
        if (key == "wfd_video_formats" && value != "none") {
            // native preferred codec[, codec...]; codec: profile level cea vesa hh latency slice enc fps hres vres
            const QList<QByteArray> parts = value.split(' ');
            if (parts.size() < 3) continue;
            const QList<QByteArray> codecs = value.mid(value.indexOf(' ', value.indexOf(' ') + 1) + 1).split(',');
            for (const QByteArray &c : codecs) {
                const QList<QByteArray> x = c.simplified().split(' ');
                if (x.size() < 3) continue;
                bool ok = false;
                f.h264Profiles |= x.at(0).toInt(&ok, 16);
                f.h264Level |= x.at(1).toInt(&ok, 16);
                f.cea |= x.at(2).toUInt(&ok, 16);
            }
        } else if (key == "wfd_audio_codecs" && value != "none") {
            for (const QByteArray &c : value.split(',')) {
                const QByteArray name = c.simplified().split(' ').value(0);
                if (name == "AAC") f.aac = true;
                else if (name == "LPCM") f.lpcm = true;
                else if (name == "AC3") f.ac3 = true;
            }
        } else if (key == "wfd_client_rtp_ports") {
            // RTP/AVP/UDP;unicast 1028 0 mode=play
            f.rtpPort = value.split(' ').value(1).toInt();
        }
    }
    return f;
}

Choice choose(const Formats &f)
{
    Choice c;
    // Level 4 or more for 1080p; 3.1 is enough for 720p30 and 480p
    const bool level4 = (f.h264Level & (0x04 | 0x08 | 0x10)) != 0;
    for (const Cea &m : kModes) {
        if (!(f.cea & m.bit)) continue;
        if (m.h > 720 && !level4) continue;
        c.ceaBit = m.bit;
        c.width = m.w;
        c.height = m.h;
        c.fps = m.fps;
        break;
    }
    if (!c.ceaBit) {   // 640×480p60 every display must take
        c.ceaBit = 1;
        c.width = 640;
        c.height = 480;
        c.fps = 60;
    }
    c.level = c.height > 720 ? ((f.h264Level & 0x08) ? QStringLiteral("4.1") : (f.h264Level & 0x10) ? QStringLiteral("4.2") : QStringLiteral("4"))
            : c.fps > 30 ? QStringLiteral("3.2") : QStringLiteral("3.1");
    c.audio = f.aac ? QStringLiteral("aac") : f.lpcm ? QStringLiteral("lpcm") : QStringLiteral("none");
    return c;
}

QByteArray m4Body(const Choice &c, const Formats &f, const QHostAddress &self)
{
    const int levelBit = c.level == QLatin1String("4.2") ? 0x10 : c.level == QLatin1String("4.1") ? 0x08 : c.level == QLatin1String("4") ? 0x04
                       : c.level == QLatin1String("3.2") ? 0x02 : 0x01;
    QByteArray b;
    b += "wfd_video_formats: 00 00 01 " + QByteArray::number(levelBit, 16).rightJustified(2, '0') + ' '
         + QByteArray::number(c.ceaBit, 16).rightJustified(8, '0') + " 00000000 00000000 00 0000 0000 00 none none\r\n";
    if (c.audio == QLatin1String("aac")) b += "wfd_audio_codecs: AAC 00000001 00\r\n";
    else if (c.audio == QLatin1String("lpcm")) b += "wfd_audio_codecs: LPCM 00000002 00\r\n";
    b += "wfd_presentation_URL: rtsp://" + self.toString().toLatin1() + "/wfd1.0/streamid=0 none\r\n";
    b += "wfd_client_rtp_ports: RTP/AVP/UDP;unicast " + QByteArray::number(f.rtpPort) + " 0 mode=play\r\n";
    return b;
}

Source::Source(QObject *parent)
    : QObject(parent)
{
    connect(&m_server, &QTcpServer::newConnection, this, &Source::onConnection);
    m_keepAlive.setInterval(kKeepAliveMs);
    connect(&m_keepAlive, &QTimer::timeout, this, [this] {
        m_step = 16;
        send("GET_PARAMETER", "rtsp://localhost/wfd1.0");
        m_timeout.start();
    });
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(kAnswerMs);
    connect(&m_timeout, &QTimer::timeout, this, [this] { fail(QStringLiteral("the display stopped answering")); });
    m_ssrc = QRandomGenerator::system()->generate();
}

Source::~Source()
{
    // The display's connection first: it's m_server's, which C++ takes apart
    // after the timers, and one still open (logging out mid-cast, the
    // display not done with its TEARDOWN yet) then said "disconnected" and
    // fail() stopped freed timers (the finger broker's fault, 31 Dec 2026)
    zirah::dropConnections({&m_server});
    m_socket = nullptr;
}

bool Source::listen(const QHostAddress &local, const QHostAddress &peer, quint16 port)
{
    m_local = local;
    m_peer = peer;
    return m_server.listen(local, port);
}

void Source::onConnection()
{
    while (QTcpSocket *s = m_server.nextPendingConnection()) {
        // One display, from the address we expect
        if (m_socket || (!m_peer.isNull() && !s->peerAddress().isEqual(m_peer, QHostAddress::ConvertV4MappedToIPv4))) {
            qInfo("cast: refused an RTSP connection from %s", qPrintable(s->peerAddress().toString()));
            s->abort();
            s->deleteLater();
            continue;
        }
        m_socket = s;
        m_peer = s->peerAddress();
        m_server.pauseAccepting();
        connect(s, &QTcpSocket::readyRead, this, &Source::onReadyRead);
        connect(s, &QTcpSocket::disconnected, this, [this] { fail(QStringLiteral("the display hung up")); });
        m_state = Exchanging;
        // M1: our OPTIONS
        m_step = 1;
        send("OPTIONS", "*");
        m_timeout.start();
    }
}

void Source::send(const QByteArray &method, const QByteArray &url, const QByteArray &body, const QByteArray &type)
{
    if (!m_socket) return;
    m_pending.insert(m_cseq, m_step);
    QByteArray m = method + ' ' + url + " RTSP/1.0\r\nCSeq: " + QByteArray::number(m_cseq++) + "\r\n";
    if (method == "OPTIONS") m += "Require: org.wfa.wfd1.0\r\n";
    if (!m_session.isEmpty() && method == "GET_PARAMETER" && body.isEmpty()) m += "Session: " + m_session + "\r\n";
    if (!body.isEmpty()) m += "Content-Type: " + type + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n";
    m += "\r\n" + body;
    m_socket->write(m);
}

void Source::reply(int cseq, const QList<QByteArray> &headers)
{
    if (!m_socket) return;
    QByteArray m = "RTSP/1.0 200 OK\r\nCSeq: " + QByteArray::number(cseq) + "\r\n";
    for (const QByteArray &h : headers) m += h + "\r\n";
    m_socket->write(m + "\r\n");
}

void Source::onReadyRead()
{
    m_buffer += m_socket->readAll();
    while (true) {
        // Some displays put a blank line between messages
        while (m_buffer.startsWith("\r\n")) m_buffer.remove(0, 2);
        const qsizetype end = m_buffer.indexOf("\r\n\r\n");
        if (end < 0) {
            if (m_buffer.size() > 65536) fail(QStringLiteral("the display sent something too long"));
            return;
        }
        const QByteArray head = m_buffer.left(end);
        const int length = headerValue(head, "Content-Length").toInt();
        if (length < 0 || length > 65536) {
            fail(QStringLiteral("the display sent something too long"));
            return;
        }
        if (m_buffer.size() < end + 4 + length) return;
        const QByteArray body = m_buffer.mid(end + 4, length);
        m_buffer.remove(0, end + 4 + length);
        onMessage(head, body);
        if (m_state == Ended) return;
    }
}

void Source::onMessage(const QByteArray &head, const QByteArray &body)
{
    const QByteArray first = head.left(head.indexOf('\r'));
    const int cseq = headerValue(head, "CSeq").toInt();

    if (first.startsWith("RTSP/1.0")) {   // an answer to one of ours
        m_timeout.stop();
        const int code = first.split(' ').value(1).toInt();
        const int step = m_pending.take(cseq);
        if (code != 200) {
            fail(QStringLiteral("the display refused (%1)").arg(code));
            return;
        }
        switch (step) {
        case 1:   // M1 answered; the display's own OPTIONS (M2) may come before or after
            m_m1Done = true;
            if (m_m2Done && !m_m3Sent) {
                m_m3Sent = true;
                m_step = 3;
                send("GET_PARAMETER", "rtsp://localhost/wfd1.0",
                     "wfd_video_formats\r\nwfd_audio_codecs\r\nwfd_client_rtp_ports\r\nwfd_content_protection\r\n");
                m_timeout.start();
            }
            break;
        case 3: { // M3: what it takes
            m_formats = parseCapabilities(body);
            if (!m_formats.rtpPort) {
                fail(QStringLiteral("the display didn't say where the picture should go"));
                return;
            }
            m_choice = choose(m_formats);
            qInfo("cast: Miracast display takes cea=%08x level=%02x %s%s; sending %dx%d@%d, sound %s", m_formats.cea, m_formats.h264Level,
                  m_formats.aac ? "AAC " : "", m_formats.lpcm ? "LPCM" : "", m_choice.width, m_choice.height, m_choice.fps, qPrintable(m_choice.audio));
            m_step = 4;
            send("SET_PARAMETER", "rtsp://localhost/wfd1.0", m4Body(m_choice, m_formats, m_socket->localAddress()));
            m_timeout.start();
            break;
        }
        case 4:   // M4 agreed: ask for SETUP (M5) and have the picture made
            m_state = Ready;
            emit wants(m_choice);
            m_step = 5;
            send("SET_PARAMETER", "rtsp://localhost/wfd1.0", "wfd_trigger_method: SETUP\r\n");
            m_timeout.start();
            break;
        default:  // M5 trigger, keep-alive
            break;
        }
        return;
    }

    const QByteArray method = first.split(' ').value(0);
    if (method == "OPTIONS") {   // M2
        reply(cseq, {"Public: org.wfa.wfd1.0, SETUP, TEARDOWN, PLAY, PAUSE, GET_PARAMETER, SET_PARAMETER"});
        m_m2Done = true;
        if (m_m1Done && !m_m3Sent) {
            // M3: what can it show?
            m_m3Sent = true;
            m_step = 3;
            send("GET_PARAMETER", "rtsp://localhost/wfd1.0",
                 "wfd_video_formats\r\nwfd_audio_codecs\r\nwfd_client_rtp_ports\r\nwfd_content_protection\r\n");
            m_timeout.start();
        }
    } else if (method == "SETUP") {   // M6
        const QByteArray transport = headerValue(head, "Transport");
        const QRegularExpression port(QStringLiteral("client_port=(\\d+)"));
        const auto m = port.match(QString::fromLatin1(transport));
        if (m.hasMatch()) m_formats.rtpPort = m.captured(1).toInt();
        if (!m_udp.bind(m_local, 0)) m_udp.bind();
        m_session = QByteArray::number(QRandomGenerator::system()->bounded(10000000, 99999999));
        reply(cseq, {"Session: " + m_session + ";timeout=60",
                     "Transport: RTP/AVP/UDP;unicast;client_port=" + QByteArray::number(m_formats.rtpPort) + ";server_port=" + QByteArray::number(m_udp.localPort())});
    } else if (method == "PLAY") {   // M7
        reply(cseq, {"Session: " + m_session});
        m_state = Playing;
        m_started = QDateTime::currentMSecsSinceEpoch();
        m_keepAlive.start();
        if (m_ts) m_ts->resume();
        emit playing();
    } else if (method == "PAUSE") {
        reply(cseq, {"Session: " + m_session});
        m_state = Ready;
    } else if (method == "TEARDOWN") {   // M8
        reply(cseq, {"Session: " + m_session});
        fail(QString());
    } else if (method == "GET_PARAMETER" || method == "SET_PARAMETER") {
        // The display's keep-alive, or wfd_idr_request: our keyframes come twice a second anyway
        reply(cseq);
    } else {
        if (m_socket) m_socket->write("RTSP/1.0 501 Not Implemented\r\nCSeq: " + QByteArray::number(cseq) + "\r\n\r\n");
    }
}

void Source::feed(int fd)
{
    feed(new PipeReader(fd, this));
}

void Source::feed(PipeReader *reader)
{
    if (m_ts && m_ts != reader && m_ts->parent() == this) delete m_ts;
    m_tsBuffer.clear();
    m_ts = reader;
    m_ts->onData = [this](const QByteArray &d) { sendTs(d); };
    connect(m_ts, &PipeReader::finished, this, [this] {
        if (m_state != Ended) stop();
    });
}

void Source::sendTs(const QByteArray &data)
{
    if (m_state != Playing) return;   // nothing goes out before PLAY
    m_tsBuffer += data;
    // Stay on packet boundaries (0x47 every 188 bytes)
    qsizetype start = 0;
    while (start < m_tsBuffer.size() && m_tsBuffer.at(start) != 0x47) ++start;
    if (start) m_tsBuffer.remove(0, start);
    const QHostAddress to = m_peer;
    const quint16 port = quint16(m_formats.rtpPort);
    while (m_tsBuffer.size() >= kTsPacket * kPerRtp) {
        QByteArray pkt(12, Qt::Uninitialized);
        pkt[0] = char(0x80);   // RTP version 2
        pkt[1] = char(33);     // MP2T
        qToBigEndian(m_seq++, pkt.data() + 2);
        const quint32 ts = quint32((QDateTime::currentMSecsSinceEpoch() - m_started) * 90);
        qToBigEndian(ts, pkt.data() + 4);
        qToBigEndian(m_ssrc, pkt.data() + 8);
        pkt += m_tsBuffer.left(kTsPacket * kPerRtp);
        m_tsBuffer.remove(0, kTsPacket * kPerRtp);
        m_udp.writeDatagram(pkt, to, port);
        ++m_packets;
    }
}

void Source::stop()
{
    if (m_state == Ended) return;
    if (m_socket && m_socket->state() == QAbstractSocket::ConnectedState) {
        // M5 TEARDOWN: the display answers with its own TEARDOWN (M8)
        m_step = 5;
        send("SET_PARAMETER", "rtsp://localhost/wfd1.0", "wfd_trigger_method: TEARDOWN\r\n");
        m_socket->flush();
        QTimer::singleShot(2000, this, [this] { fail(QString()); });
        return;
    }
    fail(QString());
}

void Source::fail(const QString &why)
{
    if (m_state == Ended) return;
    m_state = Ended;
    m_keepAlive.stop();
    m_timeout.stop();
    if (m_ts) m_ts->pause();
    if (m_socket) {
        m_socket->disconnect(this);
        m_socket->disconnectFromHost();
        m_socket->deleteLater();
        m_socket = nullptr;
    }
    m_server.close();
    if (!why.isEmpty()) qWarning("cast: Miracast: %s", qPrintable(why));
    emit ended(why);
}
}
