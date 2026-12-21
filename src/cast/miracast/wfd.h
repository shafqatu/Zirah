#pragma once
// A Wi-Fi Display (Miracast) source: the RTSP server the display connects to
// on port 7236 (WFD 1.0 / 2.0 capability exchange M1–M7, keep-alive M16,
// teardown), then the picture as MPEG-TS over RTP/UDP to the port the display
// asked for. Used by Wi-Fi Direct Miracast (on the direct link) and by
// network Miracast (MS-MICE, on the local network).
//
// The picture itself (H.264 Constrained Baseline, AAC or LPCM sound, in
// MPEG-TS) is made by zirah-cast-mirror once the size is agreed: wants()
// says what to make, feed() takes it, and it is cut into RTP packets here.
#include <QByteArray>
#include <QHash>
#include <QHostAddress>
#include <QObject>
#include <QTcpServer>
#include <QTimer>
#include <QUdpSocket>

class PipeReader;
class QTcpSocket;

namespace wfd
{
/** What the display said it takes (M3), and what we picked from it (M4). */
struct Formats
{
    // CEA resolutions the display takes (bit 0 640x480p60 … bit 7 1920x1080p30, bit 8 1920x1080p60)
    quint32 cea = 0;
    int h264Profiles = 0;   // 1 = Constrained Baseline, 2 = Constrained High
    int h264Level = 0;      // bit: 1 = 3.1, 2 = 3.2, 4 = 4, 8 = 4.1, 16 = 4.2
    bool aac = false, lpcm = false, ac3 = false;
    int rtpPort = 0;        // where the display wants the picture
    bool contentProtectionRequired = false;
};

struct Choice
{
    int width = 0, height = 0, fps = 0;
    quint32 ceaBit = 0;
    QString level;          // "3.1", "4.1"
    QString audio;          // "aac", "lpcm", "none"
};

/** Reads "wfd_video_formats", "wfd_audio_codecs" and "wfd_client_rtp_ports" from an M3 answer. */
Formats parseCapabilities(const QByteArray &body);
/** The best picture both sides take: 1080p30 if the display can, else 720p, else 480p60. */
Choice choose(const Formats &f);
/** The M4 body that tells the display what it gets. */
QByteArray m4Body(const Choice &c, const Formats &f, const QHostAddress &self);

class Source : public QObject
{
    Q_OBJECT

  public:
    enum State { Waiting, Exchanging, Ready, Playing, Ended };
    explicit Source(QObject *parent = nullptr);
    ~Source() override;

    /** Listens on @local:7236 for @peer only (null peer: anyone on @local's link, Wi-Fi Direct). */
    bool listen(const QHostAddress &local, const QHostAddress &peer, quint16 port = 7236);
    State state() const { return m_state; }
    const Choice &choice() const { return m_choice; }
    QHostAddress peerAddress() const { return m_peer; }
    /** The picture: MPEG-TS on this descriptor (taken), sent once the display says PLAY. */
    void feed(int fd);
    /** Or from a reader made elsewhere. */
    void feed(PipeReader *reader);
    /** Asks the display to end it (M5 TEARDOWN), then closes. */
    void stop();
    qint64 packetsSent() const { return m_packets; }

  signals:
    /** Agreed: make the picture this way and feed() it. */
    void wants(const wfd::Choice &choice);
    void playing();
    void ended(const QString &why);

  private:
    void onConnection();
    void onReadyRead();
    void onMessage(const QByteArray &head, const QByteArray &body);
    void send(const QByteArray &method, const QByteArray &url, const QByteArray &body = {}, const QByteArray &type = "text/parameters");
    void reply(int cseq, const QList<QByteArray> &headers = {});
    void fail(const QString &why);
    void sendTs(const QByteArray &data);

    QTcpServer m_server;
    QTcpSocket *m_socket = nullptr;
    QHostAddress m_peer, m_local;
    State m_state = Waiting;
    QByteArray m_buffer;
    int m_cseq = 1;
    int m_step = 0;              // the request being sent: 1 = M1, 3 = M3, 4 = M4, 5 = M5 trigger, 16 = keep-alive
    QHash<int, int> m_pending;   // CSeq of each request of ours not answered yet → its step
    bool m_m1Done = false, m_m2Done = false, m_m3Sent = false;
    QByteArray m_session;
    Formats m_formats;
    Choice m_choice;
    QTimer m_keepAlive, m_timeout;

    // RTP
    QUdpSocket m_udp;
    PipeReader *m_ts = nullptr;
    QByteArray m_tsBuffer;
    quint16 m_seq = 0;
    quint32 m_ssrc = 0;
    qint64 m_packets = 0;
    qint64 m_started = 0;
};
}

Q_DECLARE_METATYPE(wfd::Choice)
