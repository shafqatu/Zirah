#pragma once
// The door other devices send through: HTTPS on port 53317, reading HTTP/1.1
// itself rather than with QtHttpServer, for the same reason as Zirah Reader's
// phone door (src/reader/scanhelper/phonedoor.h): this can be reached by
// anything on the network, so every request has limits before anything is
// read: the size of its headers and of a JSON body, how many connections at
// once and from one address, and how long it may take. A file's bytes are
// written to its file as they arrive, never held in memory.
//
// Both kinds of request body are read: with Content-Length, and chunked
// (some LocalSend apps stream a file that way).
#include <QByteArray>
#include <QHash>
#include <QHostAddress>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QSslConfiguration>
#include <QTimer>
#include <QUrlQuery>

#include <functional>

class QIODevice;
class QSslServer;
class QSslSocket;

class HttpConnection;

/** One request, as the engine sees it. */
class HttpRequest : public QObject
{
    Q_OBJECT
public:
    QByteArray method;
    QString path;              // without the query
    QUrlQuery query;
    QHash<QByteArray, QByteArray> headers;   // names in lower case
    QHostAddress peer;
    QString peerFingerprint;   // the client certificate's, "" when it showed none
    qint64 contentLength = -1; // -1: chunked or none
    bool chunked = false;

    /** The whole body, if it is at most max bytes (else 413, and done(…) is never called). */
    void readBody(qint64 max, const std::function<void(const QByteArray &)> &done);
    /** The body written to sink as it comes; done(true) when all of it is in, done(false) on a cut or a limit. */
    void streamBody(QIODevice *sink, qint64 max, const std::function<void(qint64 written)> &progress,
                    const std::function<void(bool ok)> &done);
    /** The answer: a JSON body (or none, with an empty object and 204/4xx). */
    void respond(int status, const QByteArray &body = {}, const QByteArray &type = "application/json");
    /** Still connected (a request held while the person decides can lose its sender). */
    bool alive() const;
    /** While held: the connection isn't closed for being quiet. */
    void hold(bool on);

signals:
    void gone();

private:
    friend class HttpConnection;
    QPointer<HttpConnection> m_conn;
};

class HttpServer : public QObject
{
    Q_OBJECT
public:
    struct Limits {
        int headerBytes = 16 * 1024;
        int connections = 32;
        int perAddress = 8;
        int handshakeMs = 10000;
        int idleMs = 30000;
    };

    explicit HttpServer(QObject *parent = nullptr);
    ~HttpServer() override;

    /** Listens on port (every IPv4 address; the firewall decides which networks reach it). "" or why not. */
    QString listen(const QSslConfiguration &config, quint16 port);
    void close();
    bool isListening() const;

    /** Called for every request once its headers are in; it must respond (now or later). */
    std::function<void(HttpRequest *)> onRequest;

private:
    friend class HttpConnection;
    void accept();
    void forget(HttpConnection *c);

    QSslServer *m_server = nullptr;
    Limits m_limits;
    QList<HttpConnection *> m_conns;
};
