#include "media.h"

#include <cerrno>
#include <sys/socket.h>
#include <unistd.h>

namespace zrd::media
{
void Link::send(uint8_t kind, const std::vector<uint8_t> &body)
{
    if (m_closed || body.size() + 1 > kMost) return;
    std::vector<uint8_t> m;
    m.reserve(5 + body.size());
    put32(m, uint32_t(body.size() + 1));
    m.push_back(kind);
    m.insert(m.end(), body.begin(), body.end());
    m_queued += m.size();
    m_out.push_back(std::move(m));
    flush();
}

bool Link::flush()
{
    while (!m_out.empty() && !m_closed) {
        const std::vector<uint8_t> &m = m_out.front();
        const ssize_t n = ::send(m_fd, m.data() + m_sent, m.size() - m_sent, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR) return true;
            m_closed = true;
            return false;
        }
        m_sent += size_t(n);
        m_queued -= size_t(n);
        if (m_sent == m.size()) {
            m_out.pop_front();
            m_sent = 0;
        }
    }
    return !m_closed;
}

bool Link::read(std::vector<Message> &out)
{
    uint8_t buf[65536];
    for (;;) {
        const ssize_t n = ::recv(m_fd, buf, sizeof buf, MSG_DONTWAIT);
        if (n == 0) {
            m_closed = true;
            break;
        }
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR) break;
            m_closed = true;
            break;
        }
        m_in.insert(m_in.end(), buf, buf + n);
        // (one that sends faster than this reads waits for the next time round)
        if (m_in.size() > kMost + sizeof buf) break;
    }
    size_t at = 0;
    while (m_in.size() - at >= 4) {
        const uint32_t len = get32(m_in.data() + at);
        if (len == 0 || len > kMost) {
            m_closed = true;
            return false;
        }
        if (m_in.size() - at - 4 < len) break;
        Message msg;
        msg.kind = m_in[at + 4];
        msg.body.assign(m_in.begin() + long(at + 5), m_in.begin() + long(at + 4 + len));
        out.push_back(std::move(msg));
        at += 4 + len;
    }
    m_in.erase(m_in.begin(), m_in.begin() + long(at));
    return !m_closed;
}
}
