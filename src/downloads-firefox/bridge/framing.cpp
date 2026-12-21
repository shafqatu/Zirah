#include "framing.h"

#include <QSocketNotifier>

#include <cerrno>
#include <cstring>
#include <poll.h>
#include <string.h>   // explicit_bzero
#include <unistd.h>

namespace zirah::downloads
{
namespace
{
constexpr qsizetype kChunk = 16 * 1024;
}

void Framing::wipe(void *data, size_t size)
{
    if (data && size) ::explicit_bzero(data, size);
}

Framing::Framing(int in, int out, QObject *parent) : QObject(parent), m_in(in), m_out(out)
{
    // Room for the largest message plus one read, so appending never reallocates.
    m_buffer.reserve(qsizetype(kMaxIn) + 4 + kChunk);
    m_notifier = new QSocketNotifier(qintptr(m_in), QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &Framing::readable);
}

void Framing::readable()
{
    char chunk[kChunk];
    while (!m_closed) {
        // Never read past what the buffer was reserved for.
        const qsizetype room = qMin<qsizetype>(kChunk, m_buffer.capacity() - m_buffer.size());
        if (room <= 0) {
            process();
            if (m_buffer.capacity() - m_buffer.size() <= 0) {
                close();   // can't happen: a whole message always fits
                return;
            }
            continue;
        }
        const ssize_t n = ::read(m_in, chunk, size_t(room));
        if (n > 0) {
            m_buffer.append(chunk, qsizetype(n));
            wipe(chunk, size_t(n));
            process();
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
        close();   // end of input, or the pipe broke
        return;
    }
}

void Framing::process()
{
    while (!m_closed) {
        if (m_skip > 0) {
            const qsizetype drop = qsizetype(qMin<quint64>(m_skip, quint64(m_buffer.size())));
            consume(drop);
            m_skip -= quint64(drop);
            if (m_skip > 0) return;
        }
        if (m_buffer.size() < 4) return;
        quint32 length;
        std::memcpy(&length, m_buffer.constData(), 4);   // native byte order, as Firefox writes it
        if (length > kMaxIn) {
            consume(4);
            m_skip = length;
            if (onOversized) onOversized(length);
            continue;
        }
        if (m_buffer.size() < 4 + qsizetype(length)) return;
        QByteArray message(m_buffer.constData() + 4, qsizetype(length));
        consume(4 + qsizetype(length));
        if (onMessage) onMessage(message);
        if (!message.isEmpty()) wipe(message.data(), size_t(message.size()));
    }
}

void Framing::consume(qsizetype n)
{
    if (n <= 0) return;
    char *d = m_buffer.data();
    const qsizetype rest = m_buffer.size() - n;
    std::memmove(d, d + n, size_t(rest));
    wipe(d + rest, size_t(n));
    m_buffer.truncate(rest);
}

void Framing::close()
{
    if (m_closed) return;
    m_closed = true;
    m_notifier->setEnabled(false);
    if (!m_buffer.isEmpty()) wipe(m_buffer.data(), size_t(m_buffer.size()));
    m_buffer.clear();
    if (onClosed) onClosed();
}

bool Framing::send(const QByteArray &json)
{
    if (m_closed || json.size() > qsizetype(kMaxOut)) return false;
    QByteArray frame(4 + json.size(), Qt::Uninitialized);
    const quint32 length = quint32(json.size());
    std::memcpy(frame.data(), &length, 4);
    std::memcpy(frame.data() + 4, json.constData(), size_t(json.size()));
    const char *p = frame.constData();
    size_t left = size_t(frame.size());
    bool ok = true;
    while (left > 0) {
        const ssize_t n = ::write(m_out, p, left);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            // A Chrome-type browser's socket is stdin and stdout at once, so
            // it's non-blocking both ways: wait until it takes more
            pollfd w{m_out, POLLOUT, 0};
            if (::poll(&w, 1, 30000) > 0) continue;
        }
        if (n <= 0) {
            ok = false;   // Firefox is gone (EPIPE; SIGPIPE is ignored)
            break;
        }
        p += n;
        left -= size_t(n);
    }
    wipe(frame.data(), size_t(frame.size()));
    if (!ok) close();
    return ok;
}
}
