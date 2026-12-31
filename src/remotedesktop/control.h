#pragma once
// The line to the shell (fd 4, a SOCK_SEQPACKET socket: one message a packet).
// A message is its kind, a space and JSON.
//
//   to the shell    live {"encoder": "vaapi|x264", "fps", "can": "use"|"see"}
//                   stats {"fps", "kbps", "aimKbps", "encodeMs", "frames"}
//                   view {"screen": twin, "width", "height", "scale"}   (covered: the twin
//                        at the app window's size, view.h; the shell sets it)
//                   bye {"why": "app|line|screen|stopped|no-screen|no-encoder|error"}
//   from the shell  stop {"why": "stopped|time|off"}
#include <QByteArray>
#include <QJsonObject>
#include <string>

namespace zrd
{
class Control
{
public:
    explicit Control(int fd) : m_fd(fd) {}
    int fd() const { return m_fd; }
    bool send(const char *kind, const QJsonObject &body = {});
    // The next message, if one has come; closed() once the shell has gone
    bool receive(QByteArray &kind, QJsonObject &body);
    bool closed() const { return m_closed; }

private:
    int m_fd;
    bool m_closed = false;
};
}
