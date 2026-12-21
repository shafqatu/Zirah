// zirah-nearby-bridge: the Nearby Share add-on's native-messaging host.
// Firefox starts it (/usr/lib/mozilla/native-messaging-hosts/
// org.zirah.nearby.json) when the add-on connects, at Firefox's start, and
// closes its stdin when the add-on goes away. It tells the add-on the
// desktop's look (for the toolbar button, as the Passwords and Downloads
// add-ons have it), and hands a page's or a link's address and title to
// Nearby Share's window (org.zirah.NearbyWindow on the session bus,
// Compose), starting the window first if it isn't open. The window shows the
// link in its text sheet (or, when it was open already, in a small window of
// its own, which comes to the front); nothing is sent until the person picks a
// device there. The bridge never talks to the Nearby Share service
// (org.zirah.Nearby), whose caller check takes only Zirah's own programs. It
// has no network code and logs nothing.
//
// Messages (Firefox's framing, src/downloads-firefox/bridge/framing.h), each
// request with an "id" that its answer carries back:
//   {"type": "hello"}                                   →  {"ok": true, "look": {...}}
//   {"type": "send", "url": "https://…", "title": "…"}  →  {"ok": true} or {"ok": false, "error": "…"}
//   (from the bridge)                                       {"event": "theme", "look": {...}}
//
// The test build (zirah-nearby-bridge-test, never installed) also reads
// ZIRAH_NEARBY_TEST_PARENT, the program to accept as its parent.
#include "framing.h"
#include "look.h"
#include "opener.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QTimer>
#include <QUrl>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <utility>

#ifndef ZIRAH_FIREFOX_EXE
#define ZIRAH_FIREFOX_EXE "/usr/lib/firefox-esr/firefox-esr"
#endif

namespace
{
constexpr const char *kAddonId = "nearby@zirah";
const QString kWindow = QStringLiteral("org.zirah.NearbyWindow");
constexpr int kMaxUrl = 8192;
constexpr int kMaxTitle = 300;
constexpr int kStartMs = 20000;   // the window's first start (QML, the service) on a slow machine
constexpr int kMaxWaiting = 16;

void quiet(QtMsgType type, const QMessageLogContext &, const QString &)
{
    // Firefox copies a host's stderr into its Browser Console: say nothing.
    if (type == QtFatalMsg) std::abort();
}

QByteArray exeOf(pid_t pid)
{
    char path[64];
    std::snprintf(path, sizeof path, "/proc/%d/exe", int(pid));
    char target[4096];
    const ssize_t n = ::readlink(path, target, sizeof target - 1);
    return n > 0 ? QByteArray(target, qsizetype(n)) : QByteArray();
}

/** Our parent is Firefox's own program (or, after Firefox was updated while running, its replaced file). */
bool parentIsFirefox()
{
    QByteArray firefox = ZIRAH_FIREFOX_EXE;
#ifdef ZIRAH_NEARBY_BRIDGE_TEST
    if (const char *test = std::getenv("ZIRAH_NEARBY_TEST_PARENT"); test && *test) firefox = test;
#endif
    const QByteArray parent = exeOf(::getppid());
    return !parent.isEmpty() && (parent == firefox || parent == firefox + " (deleted)");
}

QString tr(const char *s) { return QCoreApplication::translate("NearbyBridge", s); }

/** A web address to send, or "" (only http and https, no user name or password in it). */
QString checkedUrl(const QString &text)
{
    if (text.isEmpty() || text.size() > kMaxUrl) return {};
    const QUrl url(text, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty()) return {};
    if (url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http")) return {};
    return url.toString(QUrl::FullyEncoded);
}

/** The page's title on one line, without control characters. */
QString checkedTitle(const QString &text)
{
    QString out;
    for (const QChar c : text.left(kMaxTitle * 2))
        out += c.isPrint() ? c : QChar(u' ');
    return out.simplified().left(kMaxTitle);
}

class Bridge : public QObject
{
  public:
    Bridge(zirah::downloads::Framing &io, zirah::passwords::LookWatcher &look) : m_io(io), m_look(look) {}

    void handle(const QByteArray &json)
    {
        const QJsonObject m = QJsonDocument::fromJson(json).object();
        const QJsonValue id = m.value(QLatin1String("id"));
        const QString type = m.value(QLatin1String("type")).toString();
        if (type == QLatin1String("hello")) return reply(id, true, {}, {{QStringLiteral("look"), m_look.look().toJson()}});
        if (type != QLatin1String("send")) return reply(id, false, tr("Unknown request."));
        Send s{id, checkedUrl(m.value(QLatin1String("url")).toString()), checkedTitle(m.value(QLatin1String("title")).toString())};
        if (s.url.isEmpty()) return reply(id, false, tr("Only web addresses (http or https) can be sent."));
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected()) return reply(id, false, tr("Nearby Share can't be reached."));
        if (m_waiting.size() >= kMaxWaiting) return reply(id, false, tr("Nearby Share is still opening."));
        m_waiting << s;
        if (m_starting) return;   // handed over once the window is on the bus
        if (bus.interface()->isServiceRegistered(kWindow)) return composeAll();
        // Not open: start it as the launcher does, its sheet ready for this link, then hand over
        m_starting = true;
        m_watcher = new QDBusServiceWatcher(kWindow, bus, QDBusServiceWatcher::WatchForRegistration, this);
        connect(m_watcher, &QDBusServiceWatcher::serviceRegistered, this, [this] { composeAll(); });
        QTimer::singleShot(kStartMs, this, [this] {
            if (m_starting) failAll(tr("Nearby Share didn't open."));
        });
        const QStringList args{QStringLiteral("--page"), QStringLiteral("send"), QStringLiteral("--compose-next")};
        if (!zirah::launchApp(QStringLiteral("org.zirah.Nearby"), args)
            && !zirah::launchDetached(QStringList{QStringLiteral("/usr/bin/zirah-nearby")} + args, QStringLiteral("org.zirah.Nearby")))
            failAll(tr("Nearby Share didn't start."));
    }

    void oversized() { reply(QJsonValue(0), false, tr("Too long.")); }

    void lookChanged() { write({{QStringLiteral("event"), QStringLiteral("theme")}, {QStringLiteral("look"), m_look.look().toJson()}}); }

    /** Firefox closed our stdin: quit, but finish a hand-over first (the window may be starting). */
    void closed()
    {
        m_closed = true;
        if (!m_starting) QCoreApplication::quit();
    }

  private:
    struct Send
    {
        QJsonValue id;
        QString url, title;
    };

    void composeAll()
    {
        stopWaiting();
        const QList<Send> all = std::exchange(m_waiting, {});
        for (const Send &s : all) {
            QDBusMessage call = QDBusMessage::createMethodCall(kWindow, QStringLiteral("/"), kWindow, QStringLiteral("Compose"));
            call << s.url << s.title;
            const QDBusMessage answer = QDBusConnection::sessionBus().call(call, QDBus::Block, 5000);
            reply(s.id, answer.type() == QDBusMessage::ReplyMessage, tr("Nearby Share didn't answer."));
        }
        if (m_closed) QCoreApplication::quit();
    }

    void failAll(const QString &why)
    {
        stopWaiting();
        for (const Send &s : std::exchange(m_waiting, {})) reply(s.id, false, why);
        if (m_closed) QCoreApplication::quit();
    }

    void stopWaiting()
    {
        m_starting = false;
        if (m_watcher) {
            m_watcher->deleteLater();
            m_watcher = nullptr;
        }
    }

    void reply(const QJsonValue &id, bool ok, const QString &error, const QJsonObject &more = {})
    {
        QJsonObject r = more;
        r.insert(QStringLiteral("id"), id.isDouble() ? id : QJsonValue(0));
        r.insert(QStringLiteral("ok"), ok);
        if (!ok) r.insert(QStringLiteral("error"), error);
        write(r);
    }

    void write(const QJsonObject &o) { m_io.send(QJsonDocument(o).toJson(QJsonDocument::Compact)); }

    zirah::downloads::Framing &m_io;
    zirah::passwords::LookWatcher &m_look;
    QDBusServiceWatcher *m_watcher = nullptr;
    QList<Send> m_waiting;
    bool m_starting = false, m_closed = false;
};
}

int main(int argc, char *argv[])
{
    qInstallMessageHandler(quiet);
    if (::isatty(0) || ::isatty(1)) {
        std::fputs("zirah-nearby-bridge: Firefox starts this for the Nearby Share add-on; it isn't run by hand.\n", stderr);
        return 2;
    }
    // Firefox passes the host manifest's path and the id of the add-on that
    // connected. The manifest already allows only ours; check anyway.
    if (argc < 3 || std::strcmp(argv[2], kAddonId) != 0) return 2;
    if (!parentIsFirefox()) {
        std::fputs("zirah-nearby-bridge: only Firefox (" ZIRAH_FIREFOX_EXE ") may start this.\n", stderr);
        return 2;
    }
    std::signal(SIGPIPE, SIG_IGN);
    const int flags = ::fcntl(0, F_GETFL);
    if (flags < 0 || ::fcntl(0, F_SETFL, flags | O_NONBLOCK) < 0) return 1;

    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-nearby-bridge"));
    zirah::downloads::Framing io(0, 1);
    zirah::passwords::LookWatcher look;
    Bridge bridge(io, look);
    io.onMessage = [&bridge](QByteArray &json) { bridge.handle(json); };
    io.onOversized = [&bridge](quint32) { bridge.oversized(); };
    io.onClosed = [&bridge] { bridge.closed(); };
    look.onChanged = [&bridge] { bridge.lookChanged(); };
    return app.exec();
}
