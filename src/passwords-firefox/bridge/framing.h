#pragma once
// Firefox's native-messaging framing on stdin and stdout: every message,
// both ways, is a 32-bit length in this machine's byte order followed by
// that many bytes of UTF-8 JSON. Firefox writes to our stdin and reads our
// stdout, so nothing else may ever be written to stdout.
//
// Requests are small (a site, a user name, a password), so anything above
// kMaxIn is skipped without being kept. Bytes that held a message are wiped
// once it has been handled: it may have carried a password.
#include <QByteArray>
#include <QObject>

#include <functional>

class QSocketNotifier;

namespace zirah::passwords
{
class Framing : public QObject
{
    Q_OBJECT

  public:
    static constexpr quint32 kMaxIn = 64 * 1024;
    /** Firefox refuses messages from a host above 1 MiB. */
    static constexpr quint32 kMaxOut = 1024 * 1024;

    /** in must be non-blocking; out stays blocking. */
    Framing(int in, int out, QObject *parent = nullptr);

    /** Write one message. The frame is wiped after writing; the caller wipes json. False when too large or Firefox is gone. */
    bool send(const QByteArray &json);

    /** One whole message; the bytes are wiped when the handler returns, so it must not keep them. */
    std::function<void(QByteArray &json)> onMessage;
    /** A message above kMaxIn arrived: its bytes are being skipped. */
    std::function<void(quint32 length)> onOversized;
    /** Firefox closed our stdin: the add-on disconnected or Firefox quit. */
    std::function<void()> onClosed;

  private:
    void readable();
    void process();
    void consume(qsizetype n);
    void close();

    int m_in, m_out;
    QSocketNotifier *m_notifier = nullptr;
    QByteArray m_buffer;   // reserved once, so it never moves (and leaves copies behind)
    quint64 m_skip = 0;    // bytes of an oversized message still to throw away
    bool m_closed = false;
};
}
