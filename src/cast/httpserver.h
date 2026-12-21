#pragma once
// The TV fetches what it plays from this computer: a small HTTP server on a
// random port, on the one address that faces the TV, answering only the TV
// (by its address) and only on paths made for this cast (a random token per
// item, gone when the cast ends). The firewall's door lets that TV alone in,
// while the server listens (door.h, securityd CastDoor).
//
// Items: a file as it is (byte ranges, so the TV can seek), a few bytes
// (subtitles), a program's output made afresh for each request (ffmpeg
// repackaging or converting, from a given start), or a live picture.
#include <QHash>
#include <QHostAddress>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTcpServer>
#include <QUrl>

#include <functional>

class LiveStream;
class QTcpSocket;

class MediaServer : public QObject
{
    Q_OBJECT

  public:
    explicit MediaServer(QObject *parent = nullptr);
    ~MediaServer() override;

    /** Listens on this address (the one the TV link uses), on a port the system picks. */
    bool listen(const QHostAddress &local);
    void close();
    bool listening() const { return m_server.isListening(); }
    quint16 port() const { return m_server.serverPort(); }
    QHostAddress address() const { return m_server.serverAddress(); }

    /** Only these addresses may fetch anything. */
    void allow(const QHostAddress &peer);
    void clearAllowed();

    QString publishFile(const QString &path, const QString &mime);
    QString publishBytes(const QByteArray &data, const QString &mime, const QString &name);
    /** Each GET runs program args afresh; its standard output is the answer. */
    QString publishProcess(const QString &program, const QStringList &args, const QString &mime, const QString &name);
    QString publishLive(LiveStream *stream, const QString &mime, const QString &name);
    void unpublish(const QString &path);
    void unpublishAll();
    QUrl url(const QString &path) const;

    /**
     * Tests only (zirah-cast's command line, never the service): the TV
     * fetches through a forwarder on another machine (a build VM behind NAT),
     * so URLs name that machine, the server listens on a fixed port and the
     * forwarder's address is let in too.
     */
    struct TestRoute
    {
        QString host;
        quint16 port = 0;          // in the URLs
        quint16 listenPort = 0;    // here
        QHostAddress forwarder;
    };
    static TestRoute testRoute;

    /** Bytes sent so far (for the Under-the-hood numbers). */
    qint64 bytesSent() const { return m_sent; }

  signals:
    /** The TV asked for something (first time per item). */
    void fetched(const QString &path);
    /** A program behind an item failed before sending anything. */
    void itemFailed(const QString &path, const QString &why);
    /** Someone else knocked (not the TV, or a path that isn't ours). */
    void refused(const QHostAddress &peer, const QString &what);

  private:
    struct Item
    {
        enum Kind { File, Bytes, Process, Live } kind = File;
        QString mime, file, program;
        QStringList args;
        QByteArray bytes;
        QPointer<LiveStream> live;
        bool fetched = false;
    };
    void onConnection();
    void onRequest(QTcpSocket *socket, const QByteArray &head);
    void serveFile(QTcpSocket *socket, const Item &item, const QByteArray &range, bool head);
    void serveProcess(QTcpSocket *socket, const QString &path, const Item &item, bool head);
    QString makePath(const QString &name);
    static QByteArray headers(int code, const QString &mime, const QList<QPair<QByteArray, QByteArray>> &extra);

    QTcpServer m_server;
    QSet<quint32> m_allowed;
    QHash<QString, Item> m_items;
    qint64 m_sent = 0;
};
