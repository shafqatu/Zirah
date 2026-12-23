// SPDX-License-Identifier: GPL-3.0-or-later
#include "internet.h"
#include "audiocontrol.h"
#include "doctorapp.h"
#include "netcheck.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QThread>
#include <QtConcurrent>

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

using namespace doctor::net;

static NetCheck *g_net = nullptr;

namespace
{
constexpr int kRouterMs = 1500;
constexpr int kInternetMs = 3000;
constexpr int kNamesMs = 6000;
constexpr qint64 kFreshMs = 10 * 60 * 1000;   // the home page's tile keeps a walk this long
const char *const kName = "zirah.org";          // Zirah's own: asking for it tells nobody else anything

QString words(const char *s) { return QCoreApplication::translate("NetCheck", s); }

QByteArray readFile(const QString &path, qint64 most = 64 * 1024)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.read(most) : QByteArray();
}

bool stopped(const std::shared_ptr<std::atomic_bool> &stop) { return stop && stop->load(); }

// A knock: a TCP connection begun and dropped, nothing sent. An answer either way (accepted, or
// refused) shows the other end is there; silence for `ms` shows it isn't
Probe knock(const QString &host, quint16 port, int ms, const QString &iface, const std::shared_ptr<std::atomic_bool> &stop)
{
    Probe p;
    p.where = (host.contains(u':') ? u'[' + host + u']' : host) + u':' + QString::number(port);
    sockaddr_storage ss{};
    socklen_t len = 0;
    const QByteArray h = host.toLatin1();
    auto *v4 = reinterpret_cast<sockaddr_in *>(&ss);
    auto *v6 = reinterpret_cast<sockaddr_in6 *>(&ss);
    if (inet_pton(AF_INET, h.constData(), &v4->sin_addr) == 1) {
        v4->sin_family = AF_INET;
        v4->sin_port = htons(port);
        len = sizeof(sockaddr_in);
    } else if (inet_pton(AF_INET6, h.constData(), &v6->sin6_addr) == 1) {
        v6->sin6_family = AF_INET6;
        v6->sin6_port = htons(port);
        // A router's link-local address is only reachable through its own card
        if (host.startsWith(QLatin1String("fe80"), Qt::CaseInsensitive) && !iface.isEmpty()) v6->sin6_scope_id = if_nametoindex(iface.toLocal8Bit().constData());
        len = sizeof(sockaddr_in6);
    } else {
        p.state = 0;
        p.why = words("not an address");
        return p;
    }
    const int fd = ::socket(ss.ss_family, SOCK_STREAM, 0);
    if (fd < 0) {
        p.state = 0;
        p.why = QString::fromLocal8Bit(std::strerror(errno));
        return p;
    }
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
    QElapsedTimer t;
    t.start();
    int err = 0;
    if (::connect(fd, reinterpret_cast<sockaddr *>(&ss), len) != 0) {
        err = errno;
        if (err == EINPROGRESS) {
            err = ETIMEDOUT;
            while (t.elapsed() < ms && !stopped(stop)) {
                pollfd pfd{fd, POLLOUT, 0};
                const int n = ::poll(&pfd, 1, 100);
                if (n < 0 && errno != EINTR) { err = errno; break; }
                if (n > 0) {
                    socklen_t sl = sizeof(err);
                    if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &sl) != 0) err = errno;
                    break;
                }
            }
        }
    }
    ::close(fd);
    if (err == 0 || err == ECONNREFUSED) {
        p.state = 1;
        p.ms = int(t.elapsed());
    } else {
        p.state = 0;
        p.why = err == ETIMEDOUT ? words("no answer in %1 s").arg(ms / 1000.0) : QString::fromLocal8Bit(std::strerror(err));
    }
    return p;
}

QString addressText(int family, const QByteArray &a)
{
    char buf[INET6_ADDRSTRLEN] = {};
    if (family == AF_INET && a.size() == 4) inet_ntop(AF_INET, a.constData(), buf, sizeof(buf));
    else if (family == AF_INET6 && a.size() == 16) inet_ntop(AF_INET6, a.constData(), buf, sizeof(buf));
    return QString::fromLatin1(buf);
}

// The name, as every app's lookups go: systemd-resolved, else the C library's own way
Probe lookUp(const QString &name, QStringList *addresses)
{
    Probe p;
    p.where = name;
    QElapsedTimer t;
    t.start();
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.resolve1"), QStringLiteral("/org/freedesktop/resolve1"),
                                                    QStringLiteral("org.freedesktop.resolve1.Manager"), QStringLiteral("ResolveHostname"));
    m << qint32(0) << name << qint32(AF_UNSPEC) << quint64(0);
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, kNamesMs);
    if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
        const QDBusArgument arg = r.arguments().first().value<QDBusArgument>();
        arg.beginArray();
        while (!arg.atEnd()) {
            qint32 ifindex = 0, family = 0;
            QByteArray bytes;
            arg.beginStructure();
            arg >> ifindex >> family >> bytes;
            arg.endStructure();
            const QString a = addressText(family, bytes);
            if (!a.isEmpty()) *addresses << a;
        }
        arg.endArray();
        p.state = addresses->isEmpty() ? 0 : 1;
        p.ms = int(t.elapsed());
        if (addresses->isEmpty()) p.why = words("no addresses");
        return p;
    }
    const QString error = r.errorName();
    if (!error.contains(QLatin1String("ServiceUnknown")) && !error.contains(QLatin1String("NameHasNoOwner"))) {
        p.state = 0;
        p.why = error.contains(QLatin1String("NoReply")) || error.contains(QLatin1String("Timeout")) ? words("no answer in %1 s").arg(kNamesMs / 1000)
                                                                                                    : r.errorMessage().left(160);
        return p;
    }
    addrinfo hints{};
    hints.ai_socktype = SOCK_STREAM;
    addrinfo *res = nullptr;
    const int rc = ::getaddrinfo(name.toLatin1().constData(), nullptr, &hints, &res);
    if (rc != 0) {
        p.state = 0;
        p.why = QString::fromLocal8Bit(gai_strerror(rc));
        return p;
    }
    for (addrinfo *i = res; i; i = i->ai_next) {
        char buf[INET6_ADDRSTRLEN] = {};
        if (i->ai_family == AF_INET) inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in *>(i->ai_addr)->sin_addr, buf, sizeof(buf));
        else if (i->ai_family == AF_INET6) inet_ntop(AF_INET6, &reinterpret_cast<sockaddr_in6 *>(i->ai_addr)->sin6_addr, buf, sizeof(buf));
        const QString a = QString::fromLatin1(buf);
        if (!a.isEmpty() && !addresses->contains(a)) *addresses << a;
    }
    ::freeaddrinfo(res);
    p.state = addresses->isEmpty() ? 0 : 1;
    p.ms = int(t.elapsed());
    return p;
}

// lpstat in plain English (its words are read, not shown)
QByteArray lpstat(const QStringList &args, bool *ok)
{
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    p.setProcessEnvironment(env);
    p.start(QStringLiteral("lpstat"), args);
    *ok = false;
    if (!p.waitForStarted(2000)) return {};
    if (!p.waitForFinished(4000)) {
        p.kill();
        p.waitForFinished(500);
        return {};
    }
    const QByteArray out = p.readAllStandardOutput(), err = p.readAllStandardError();
    // "No destinations added" is an answer: there's no printer
    *ok = p.exitCode() == 0 || err.contains("No destinations");
    return out.left(256 * 1024);
}

struct Walked
{
    Facts facts;
    bool knocked = false;
    QList<Printer> printers;
    bool printersRead = false;
};

Walked walkChain(bool knockOn, const std::shared_ptr<std::atomic_bool> &stop, const std::function<void(const QString &, double)> &say)
{
    Walked w;
    Facts &f = w.facts;
    const Route r4 = defaultRoute(QString::fromLatin1(readFile(QStringLiteral("/proc/net/route"))));
    const Route r6 = defaultRoute6(QString::fromLatin1(readFile(QStringLiteral("/proc/net/ipv6_route"))));
    f.link = readLink(QString(), r4.found ? r4.iface : r6.iface, readFile(QStringLiteral("/run/zirah-net/network.json")));
    f.gateway = r4.found ? r4.gateway : r6.gateway;
    if (r4.found && !f.gateway.isEmpty()) f.gatewayMac = macFor(QString::fromLatin1(readFile(QStringLiteral("/proc/net/arp"))), f.gateway);

    // The VPN as Zirah's security service has it
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security"),
                                                    QStringLiteral("org.zirah.Security1"), QStringLiteral("Net"));
    const QDBusMessage reply = QDBusConnection::systemBus().call(m, QDBus::Block, knockOn ? 3000 : 1000);
    if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
        const QJsonObject vpn = QJsonDocument::fromJson(reply.arguments().first().toString().toUtf8()).object().value(QLatin1String("vpn")).toObject();
        f.serviceAnswered = true;
        f.vpnState = vpn.value(QLatin1String("state")).toString(QStringLiteral("off"));
        f.vpnBlocked = vpn.value(QLatin1String("blocked")).toBool();
        f.vpnError = vpn.value(QLatin1String("error")).toString().left(200);
        const QString active = vpn.value(QLatin1String("active")).toString();
        for (const QJsonValue &v : vpn.value(QLatin1String("list")).toArray())
            if (v.toObject().value(QLatin1String("id")).toString() == active) f.vpnName = v.toObject().value(QLatin1String("name")).toString().left(64);
    }
    if (!knockOn) return w;
    w.knocked = true;
    // The app firewall's level: at Strict it asks even about Doctor's own knocks
    QDBusMessage st = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security"),
                                                     QStringLiteral("org.zirah.Security1"), QStringLiteral("Status"));
    const QDBusMessage sr = QDBusConnection::systemBus().call(st, QDBus::Block, 3000);
    if (sr.type() == QDBusMessage::ReplyMessage && !sr.arguments().isEmpty())
        f.strict = QJsonDocument::fromJson(sr.arguments().first().toString().toUtf8()).object().value(QLatin1String("level")).toString() == QLatin1String("strict");

    const bool linkUp = f.link.up && (f.link.kind == QLatin1String("wifi") || f.link.carrier);
    if (linkUp && !f.gateway.isEmpty() && !stopped(stop)) {
        say(words("Knocking on the router"), 0.2);
        f.router = knock(f.gateway, 53, kRouterMs, f.link.iface, stop);
        if (f.router.state == 0 && !stopped(stop)) {
            const Probe web = knock(f.gateway, 80, kRouterMs, f.link.iface, stop);
            if (web.state == 1) f.router = web;
        }
    }
    const bool routerThere = f.router.state == 1 || !f.gatewayMac.isEmpty();
    if (routerThere && !stopped(stop)) {
        say(words("Knocking on the internet, by number"), 0.45);
        // Quad9, then Cloudflare; IPv6 when that's the only way out
        const QStringList hosts = r4.found ? QStringList{QStringLiteral("9.9.9.9"), QStringLiteral("1.1.1.1")}
                                           : QStringList{QStringLiteral("2620:fe::fe"), QStringLiteral("2606:4700:4700::1111")};
        for (const QString &h : hosts) {
            f.internet = knock(h, 443, kInternetMs, QString(), stop);
            if (f.internet.state == 1 || stopped(stop)) break;
        }
    }
    if (f.internet.state == 1 && !stopped(stop)) {
        say(words("Asking for a name"), 0.7);
        f.names = lookUp(QString::fromLatin1(kName), &f.addresses);
    }
    if (!stopped(stop)) {
        say(words("Asking the printers"), 0.9);
        bool ok = false;
        const QByteArray p = lpstat({QStringLiteral("-p"), QStringLiteral("-d")}, &ok);
        if (ok) {
            bool okJobs = false;
            const QByteArray jobs = lpstat({QStringLiteral("-o")}, &okJobs);
            w.printers = readPrinters(QString::fromUtf8(p), QString::fromUtf8(jobs));
            w.printersRead = true;
        }
    }
    return w;
}

QVariantMap verdictMap(const Verdict &v)
{
    return {{QStringLiteral("tone"), v.tone}, {QStringLiteral("title"), v.title}, {QStringLiteral("text"), v.text}, {QStringLiteral("stuck"), v.stuck},
            {QStringLiteral("lines"), v.lines}, {QStringLiteral("action"), v.action}, {QStringLiteral("button"), v.button}};
}
}

NetCheck::NetCheck(QObject *parent) : DoctorArea(QStringLiteral("net"), parent)
{
    m_micStop.setSingleShot(true);
    m_micStop.setInterval(8000);
    connect(&m_micStop, &QTimer::timeout, this, &NetCheck::stopMic);
    m_micTick.setInterval(120);
    connect(&m_micTick, &QTimer::timeout, this, [this] {
        if (!m_audio) return;
        m_micLevels << m_audio->level();
        while (m_micLevels.size() > 24) m_micLevels.removeFirst();
        emit micChanged();
    });
}

bool NetCheck::soundHere() const { return m_audio != nullptr; }

NetCheck *NetCheck::instance()
{
    if (!g_net) g_net = new NetCheck(qApp);
    QJSEngine::setObjectOwnership(g_net, QJSEngine::CppOwnership);
    return g_net;
}

void NetCheck::walk(bool knockOn, bool forCheckUp)
{
    m_forCheckUp = m_forCheckUp || forCheckUp;
    if (m_busy) {
        m_knockAgain = m_knockAgain || knockOn;
        return;
    }
    m_busy = true;
    m_stop = std::make_shared<std::atomic_bool>(false);
    m_progress = knockOn ? tr("Looking at the network card") : QString();
    emit changed();
    auto stop = m_stop;
    QPointer<NetCheck> self(this);
    auto say = [self, knockOn](const QString &words, double fraction) {
        if (!knockOn) return;
        QMetaObject::invokeMethod(qApp, [self, words, fraction] {
            if (!self) return;
            self->m_progress = words;
            emit self->changed();
            if (self->m_forCheckUp) emit self->checkUpProgress(words, fraction);
        }, Qt::QueuedConnection);
    };
    auto *w = new QFutureWatcher<Walked>(this);
    connect(w, &QFutureWatcher<Walked>::finished, this, [this, w, knockOn] {
        w->deleteLater();
        const Walked r = w->result();
        const Verdict v = judge(r.facts);
        m_busy = false;
        m_progress.clear();
        if (r.knocked) {
            m_verdict = verdictMap(v);
            m_nodes = doctor::net::nodes(v);
            m_checkedAt = QDateTime::currentMSecsSinceEpoch();
            m_fullGlance = doctor::net::glance(v);
            m_findings = findings(v) + printerFindings(r.printers);
            m_fine = fine(v);
            if (r.printersRead) {
                m_printers = printerWords(r.printers);
                m_printersRead = true;
            }
            setGlance(m_fullGlance);
            // What was stuck before answers now
            if (!m_lastStuck.isEmpty() && m_lastStuck != v.stuck) emit fixed(QStringLiteral("net.") + m_lastStuck);
            m_lastStuck = v.tone == QLatin1String("ok") ? QString() : v.stuck;
        } else if (m_checkedAt > 0 && QDateTime::currentMSecsSinceEpoch() - m_checkedAt < kFreshMs) {
            setGlance(m_fullGlance);
        } else {
            // Only what the files say: the link and the router's address; no knocking
            setGlance(doctor::net::glance(v));
            if (m_checkedAt == 0) {
                m_verdict = verdictMap(v);
                m_nodes = doctor::net::nodes(v);
            }
        }
        emit changed();
        if (m_forCheckUp && knockOn) {
            m_forCheckUp = false;
            finishCheckUp(m_findings, m_fine);
        }
        if (m_knockAgain) {
            m_knockAgain = false;
            walk(true, false);
        }
    });
    w->setFuture(QtConcurrent::run([knockOn, stop, say] { return walkChain(knockOn, stop, say); }));
}

void NetCheck::check() { walk(true, false); }

void NetCheck::checkUp()
{
    setChecking(true);
    emit checkUpProgress(tr("Looking at the network card"), 0.05);
    if (m_busy) m_knockAgain = true;
    walk(true, true);
}

void NetCheck::stopCheckUp()
{
    if (m_stop) m_stop->store(true);
    if (!m_forCheckUp) return;
    // The knocks end within a tenth of a second; what's known so far is said then
}

void NetCheck::act(const QString &name)
{
    if (name == QLatin1String("check")) check();
}

void NetCheck::refreshGlance() { walk(false, false); }

// ---- sound --------------------------------------------------------------------------------

void NetCheck::watch(bool on)
{
    if (on && !m_audio) {
        // PipeWire's own lists, followed while the page shows them
        m_audio = new AudioControl(this);
        connect(m_audio, &AudioControl::changed, this, &NetCheck::readSound);
        m_audio->setWatching(true);
        readSound();
        emit soundChanged();
    } else if (!on && m_audio) {
        stopMic();
        m_audio->setWatching(false);
        m_audio->deleteLater();
        m_audio = nullptr;
        emit soundChanged();
    }
}

void NetCheck::readSound()
{
    if (!m_audio) return;
    m_sound = soundWords(m_audio->outputs(), m_audio->inputs());
    emit soundChanged();
}

void NetCheck::testSound()
{
    if (!m_audio) watch(true);
    m_audio->testSound();
}

void NetCheck::testMic()
{
    if (!m_audio) watch(true);
    if (m_micTesting) return;
    m_micTesting = true;
    m_micLevels.clear();
    m_audio->startMeter();
    m_micTick.start();
    m_micStop.start();
    emit soundChanged();
    emit micChanged();
}

void NetCheck::stopMic()
{
    m_micStop.stop();
    m_micTick.stop();
    if (m_audio) m_audio->stopMeter();
    if (!m_micTesting) return;
    m_micTesting = false;
    emit soundChanged();
}
