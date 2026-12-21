#pragma once
// How Zirah's calendar and contacts service (zirah-pim) and the apps talk:
// over Unix sockets in the person's runtime folder, never the session bus.
//
//   $XDG_RUNTIME_DIR/zirah-pim/socket        everything: Calendar, Contacts,
//                                             Control Panel › Accounts, the
//                                             shell (today, reminders), Nearby
//   $XDG_RUNTIME_DIR/zirah-pim-mail/socket   Mail's narrow door: who matches
//                                             what was typed (8 at most),
//                                             "I wrote to these", and
//                                             invitations handed over
//
// Mail is sealed (src/seal): its walls show only the second folder, so a
// taken-over Mail can ask those few questions and nothing else. Both sockets
// are held by systemd (zirah-pim.socket), so connecting starts the service.
// ZIRAH_PIM_SOCKET / ZIRAH_PIM_MAIL_SOCKET point elsewhere for tests.
//
// A frame is a 4-byte big-endian length and that many bytes of compact JSON
// (8 MB at most). Requests: {"op": "...", "id": n, ...}; replies carry the
// same "id" and either the answer's fields or {"error": "words for the
// person"}. The service may also send {"push": "changed"|"reminder"|...}
// frames to connections that asked with {"op": "watch"}. Header only.
#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QString>

namespace pim
{
constexpr qsizetype kMaxFrame = 8 * 1024 * 1024;

inline QString runtimeDir()
{
    QString run = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (run.isEmpty()) run = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    return run;
}

inline QString socketPath()
{
    const QString env = qEnvironmentVariable("ZIRAH_PIM_SOCKET");
    return env.isEmpty() ? runtimeDir() + QStringLiteral("/zirah-pim/socket") : env;
}

inline QString mailSocketPath()
{
    const QString env = qEnvironmentVariable("ZIRAH_PIM_MAIL_SOCKET");
    return env.isEmpty() ? runtimeDir() + QStringLiteral("/zirah-pim-mail/socket") : env;
}

inline QByteArray frame(const QJsonObject &o)
{
    const QByteArray body = QJsonDocument(o).toJson(QJsonDocument::Compact);
    QByteArray out;
    out.reserve(body.size() + 4);
    const quint32 n = quint32(body.size());
    out.append(char(n >> 24)).append(char(n >> 16)).append(char(n >> 8)).append(char(n));
    out.append(body);
    return out;
}

/**
 * Take whole frames off the front of `buffer`. Returns false when the other
 * side sent something that isn't a frame (too big, not a JSON object): close then.
 */
template <typename Fn> bool takeFrames(QByteArray &buffer, Fn onFrame)
{
    while (buffer.size() >= 4) {
        const auto *p = reinterpret_cast<const uchar *>(buffer.constData());
        const quint32 n = (quint32(p[0]) << 24) | (quint32(p[1]) << 16) | (quint32(p[2]) << 8) | quint32(p[3]);
        if (n > quint32(kMaxFrame)) return false;
        if (buffer.size() < qsizetype(4 + n)) return true;
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(buffer.mid(4, n), &err);
        buffer.remove(0, 4 + n);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) return false;
        onFrame(doc.object());
    }
    return true;
}
}
