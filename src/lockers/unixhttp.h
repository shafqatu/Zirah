#pragma once
// One HTTP/1.1 request to Podman's API on its Unix socket
// ($XDG_RUNTIME_DIR/podman/podman.sock, the podman.socket user unit), with
// the answer read as it arrives: streamed answers (stats every second, events,
// an image's download progress) come out line by line, each a JSON document.
// Chunked answers are put back together. One object per request; it deletes
// itself after finished() or failed() when autoDelete is set.
#include <QByteArray>
#include <QLocalSocket>
#include <QObject>

namespace lockers
{
class UnixHttp : public QObject
{
    Q_OBJECT
  public:
    explicit UnixHttp(const QString &socketPath, QObject *parent = nullptr);
    ~UnixHttp() override;
    void get(const QString &path) { send("GET", path, {}); }
    void post(const QString &path, const QByteArray &body = {}) { send("POST", path, body); }
    /** Stop reading (a stream that is no longer wanted); emits nothing more. */
    void abort();
    bool autoDelete = true;

  signals:
    /** A whole line of the body (streams send one JSON document per line). */
    void line(const QByteArray &line);
    /** The answer is complete: its status and the whole body. */
    void finished(int status, const QByteArray &body);
    /** No answer: the socket isn't there, or it closed early. */
    void failed(const QString &why);

  private:
    void send(const QByteArray &method, const QString &path, const QByteArray &body);
    void readMore();
    void feedBody(const QByteArray &bytes);
    void done();

    QLocalSocket m_socket;
    QByteArray m_request;
    QByteArray m_buffer;       // bytes not taken yet
    QByteArray m_body;         // the body so far (for finished)
    QByteArray m_lineBuf;      // a body line not complete yet
    int m_status = 0;
    bool m_headersDone = false;
    bool m_chunked = false;
    qint64 m_length = -1;      // Content-Length, -1 when not given
    enum { SizeLine, Data, DataEnd } m_chunkState = SizeLine;
    qint64 m_chunkLeft = 0;    // bytes left in the current chunk
    bool m_finished = false;
};
}
