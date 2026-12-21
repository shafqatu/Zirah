#pragma once
// The add-on's requests, checked strictly and passed on to Zirah Downloads
// (org.zirah.Downloads on the session bus). See ../README.md for the message
// set and the reasons behind each rule.
//
//  - The bridge only ever talks to the add-on (Firefox starts it for
//    allowed_extensions and passes the add-on's id; main.cpp checks that and
//    that our parent is Firefox).
//  - It makes the D-Bus calls itself, with no helper in between: Downloads
//    trusts a hand-over only from this program, started by Firefox.
//  - Every message is checked (types, sizes, http(s) addresses, a plain file
//    name, well-formed cookies). Nothing is logged: Firefox shows a host's
//    stderr in its console, and a hand-over carries the site's cookies.
//  - A download the browser kept is marked with where it came from (the file's
//    own attributes, src/once/CONTRACT.md): only a file of the person's that
//    was just written in their home folder. Downloads isn't asked for that.
#include "framing.h"
#include "look.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#include <QJsonObject>
#include <QObject>
#include <QSet>

#include <functional>
#include <memory>

namespace zirah::downloads
{
class Bridge : public QObject
{
  public:
    static constexpr int kProtocol = 1;
    static constexpr int kMaxPending = 16;
    /** One call to Downloads waits this long (D-Bus activation's own limit is about the same). */
    static constexpr int kCallTimeoutMs = 25 * 1000;
    /** Downloads still starting (a slow computer): it's waited for this long in all, then asked again. */
    static constexpr int kStartWaitMs = 100 * 1000;

    Bridge(Framing &io, zirah::passwords::LookWatcher &look, int timeoutMs = kCallTimeoutMs, int startWaitMs = kStartWaitMs,
           QObject *parent = nullptr);

    void handle(QByteArray &json);
    void oversized(quint32 length);
    /** shell.json changed: tell the add-on. */
    void lookChanged();
    /**
     * A Chrome-type browser's extension (zirah-browser-host started this
     * bridge): `socketFd` is the connection to the browser's sandbox. Each
     * call to Downloads is preceded by SpeakFor with it, so Downloads reads
     * the browser itself (it takes hand-overs only from this program, and
     * only for Firefox or one of those browsers). The descriptor is copied.
     */
    void speakFor(int socketFd);
    /** Whose downloads these are, as Files says it: "Firefox" (the default), "Microsoft Edge"… */
    void setBrowser(const QString &name) { m_browser = name; }

  private:
    void ok(qint64 id, const QJsonObject &result = {});
    void fail(qint64 id, const QString &code);
    /** An error before the request was accepted (it was never counted as open). */
    void reject(qint64 id, const QString &code);
    void write(const QJsonObject &message);

    /** One call to Downloads; `then` gets the reply, errors are answered here. `args` is asked for
     *  each attempt (with the time it must be answered by); a call that isn't answered because
     *  Downloads is still starting is made again once it's on the bus, within kStartWaitMs. */
    void call(qint64 id, const QString &method, std::function<QVariantList(qint64 deadline)> args,
              std::function<void(const QDBusMessage &)> then);
    void attempt(qint64 id, const QString &method, const std::shared_ptr<std::function<QVariantList(qint64)>> &args,
                 const std::shared_ptr<std::function<void(const QDBusMessage &)>> &then, qint64 until);
    void waitForDownloads(qint64 id, const QString &method, const std::shared_ptr<std::function<QVariantList(qint64)>> &args,
                          const std::shared_ptr<std::function<void(const QDBusMessage &)>> &then, qint64 until);

    void settings(qint64 id);
    void handOver(qint64 id, const QJsonObject &request);
    void takeBack(qint64 id, const QString &download);
    void show(qint64 id);
    void mark(qint64 id, const QJsonObject &request);

    Framing &m_io;
    zirah::passwords::LookWatcher &m_look;
    int m_timeoutMs;
    int m_startWaitMs;
    QDBusConnection m_bus;
    QDBusUnixFileDescriptor m_speaker;   // speakFor's connection
    QString m_browser = QStringLiteral("Firefox");
    QSet<qint64> m_open;   // requests not answered yet
};
}
