#pragma once
// How Zirah Clocks' agent (zirah-clocks-agent, one per person) and its
// clients talk: over a Unix socket in the person's runtime folder, never the
// session bus (the agent is sealed: src/seal, spec "clocks").
//
//   $XDG_RUNTIME_DIR/zirah-clocks/socket    Zirah Clocks, the shell (the
//                                            card, the bar's timer, the clock
//                                            panel), the lock screen
//
// A frame is a 4-byte big-endian length and that many bytes of compact JSON
// (1 MB at most). Requests: {"op": "...", "id": n, ...}; replies carry the
// same "id" and the answer's fields or {"error": "words for the person"}.
// Connections that asked {"op": "watch"} get {"push": "state", ...} whenever
// anything changes. ZIRAH_CLOCKS_SOCKET points elsewhere for tests.
//
// The root helper behind waking (zirah-wake-helper) has its own socket,
// /run/zirah-wake.socket, with one JSON object per line (wakewire below).
#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QString>

namespace clocks
{
constexpr qsizetype kMaxFrame = 1024 * 1024;

inline QString runtimeDir()
{
    QString run = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (run.isEmpty()) run = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    return run;
}

inline QString socketPath()
{
    const QString env = qEnvironmentVariable("ZIRAH_CLOCKS_SOCKET");
    return env.isEmpty() ? runtimeDir() + QStringLiteral("/zirah-clocks/socket") : env;
}

inline QString wakeSocketPath()
{
    const QString env = qEnvironmentVariable("ZIRAH_WAKE_SOCKET");
    return env.isEmpty() ? QStringLiteral("/run/zirah-wake.socket") : env;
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

/** Take whole frames off the front of `buffer`; false when the other side sent garbage (close then). */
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
}   // namespace clocks
