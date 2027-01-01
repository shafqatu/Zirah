// zirah-box-doors: the doors in the Linux boxes' walls (Lockers, 0.9.7; the
// board "Doors for Linux boxes", 23 Dec 2026). A box is walled off from the
// rest of the computer; apps people put in boxes (an AI app, an editor, a
// command line) still need three things from outside, and each is a door
// with its own switch on the box's page in Lockers, open unless shut there:
//
//   Web links go out      The box's xdg-open (boxopen.c) hands http and https
//                         links to this service through the box's own socket,
//                         which only that box has. It checks the link again
//                         (doorsrules.h: never a page of this computer, never
//                         another kind of link) and opens it with zirah-open,
//                         in the person's browser.
//   Sign-ins come back    A link that names a return address on localhost
//                         (an OAuth sign-in's redirect_uri) opens that one port
//                         here, on this computer's localhost, for that one
//                         sign-in: each connection from the person's own
//                         programs (doorsnet.h) is passed into the box's own
//                         network, to the app waiting there. It closes once
//                         the sign-in is back, when the app stops listening,
//                         or after five minutes at most (the top bar's light
//                         counts down; its card can close it at once). Links
//                         of the box apps' own kinds (quillmate://) come
//                         through "Apps in your Linux boxes" (doorsrules.h, the
//                         router entry) and go to the box that asked.
//   Its own keyring       Each box gets a session bus of its own (dbus-daemon,
//                         box-bus.conf: nothing on it can start a program of
//                         this computer's), and Zirah's keyring answers on it
//                         for that box only (src/keyring, boxbuses.h).
//   The Calculator        (0.9.8, "Calculator for AI tools") AI apps in the box
//                         start zirah-calculator-mcp (boxcalc.c), which passes
//                         their MCP messages through the box's socket
//                         "calculator"; each connection gets a Calculator of its
//                         own here, zirah-calculator --mcp on that connection,
//                         walled in by itself (no network, no sockets, no
//                         programs, nothing written, only the system and the
//                         fonts read: src/calculator/mcpwalls.cpp). A few at
//                         once for each box; they end with the connection, the
//                         box, or the door shut.
//
// The box's doors are a folder here, $XDG_RUNTIME_DIR/zirah-box-doors/BOX.PID
// (its socket for links and its bus), put into the box at
// /run/user/UID/zirah-doors at each start (nsbind.h), with its xdg-open and a
// desktop entry that makes that its browser; so boxes made before 0.9.7 have
// them too. No box sees another's folder.
//
//   zirah-box-doors                 the service (org.zirah.BoxDoors on the session bus,
//                                   started when first asked; ends when no box runs)
//   zirah-box-doors ready BOX       (zirah-box, at each start and each app) the running
//                                   box's doors, set up; prints podman exec's --env words
//   zirah-box-doors link URL        ("Apps in your Linux boxes") a link of a box app's kind
//   zirah-box-doors router          the router entry written again (after apps are exported)
#include "boxanswers.h"
#include "../common/buscaller.h"
#include "doorsnet.h"
#include "doorsrules.h"
#include "launch.h"
#include "nsbind.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusReply>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QPointer>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <csignal>
#include <map>
#include <memory>
#include <vector>

using namespace lockers;
using namespace lockers::doors;

namespace
{
const QString kService = QStringLiteral("org.zirah.BoxDoors");
const QString kPath = QStringLiteral("/org/zirah/BoxDoors");
const QString kProgram = QStringLiteral("/usr/libexec/zirah/zirah-box-doors");
const QString kBusConfig = QStringLiteral("/usr/share/zirah/lockers/box-bus.conf");
constexpr qint64 kPortMs = 5 * 60 * 1000;      // a return port: five minutes at most
constexpr qint64 kAfterBackMs = 15 * 1000;     // …and this long after the sign-in came back
constexpr qint64 kNotListeningMs = 20 * 1000;  // …or after the app stopped waiting for it
constexpr int kPortsPerBox = 3;
constexpr int kVisitsPerPort = 8;          // a sign-in's page, and a few more: not a server
constexpr int kOpensPerBox = 6;            // return ports a box opens in half an hour
constexpr int kLinksPerMinute = 10;        // web links a box opens in a minute

qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

// This computer's own addresses and names on the network: its pages there are
// pages of this computer too (a box's link to 192.168.1.20:8384 doesn't open)
QStringList ownAddresses()
{
    static QStringList cached;
    static qint64 at = 0;
    if (nowMs() - at < 30000 && !cached.isEmpty()) return cached;
    QStringList own;
    for (const QHostAddress &a : QNetworkInterface::allAddresses()) {
        QHostAddress plain(a);
        plain.setScopeId({});
        own << plain.toString();
    }
    const QString name = QHostInfo::localHostName().toLower();
    if (!name.isEmpty()) own << name << name + QStringLiteral(".local");
    const QString domain = QHostInfo::localDomainName().toLower();
    if (!name.isEmpty() && !domain.isEmpty()) own << name + u'.' + domain;
    own.removeDuplicates();
    cached = own;
    at = nowMs();
    return cached;
}
QString runtimeDir() { return QStringLiteral("/run/user/%1").arg(::getuid()); }
QString baseDir() { return runtimeDir() + QStringLiteral("/zirah-box-doors"); }
QString appsDir() { return QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation); }
QStringList hostAppDirs()
{
    return {QStringLiteral("/usr/share/applications"), QStringLiteral("/usr/local/share/applications"),
            QStringLiteral("/var/lib/flatpak/exports/share/applications"),
            QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/applications")};
}
QString configFile() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/lockers/doors.json"); }
QString historyFile() { return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/lockers-doors.json"); }

bool plainBoxName(const QString &n)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_.-]{0,100}$"));
    return re.match(n).hasMatch();
}
bool plainToken(const QString &t)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_.:+/=-]{1,255}$"));
    return re.match(t).hasMatch();
}

QByteArray readSmall(const QString &path, qint64 most = 1024 * 1024)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.read(most) : QByteArray();
}

bool mountedInBox(pid_t pid, const QString &where)
{
    for (const QByteArray &l : readSmall(QStringLiteral("/proc/%1/mountinfo").arg(pid), 4 * 1024 * 1024).split('\n'))
        if (QString::fromUtf8(l.split(' ').value(4)) == where) return true;
    return false;
}

// What's in a folder the box could write to, removed without following anything it left there
void emptyFolder(const QString &dir)
{
    const int d = ::open(dir.toLocal8Bit().constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (d < 0) return;
    for (const QString &name : QDir(dir).entryList(QDir::AllEntries | QDir::System | QDir::Hidden | QDir::NoDotAndDotDot))
        if (::unlinkat(d, name.toLocal8Bit().constData(), 0) != 0 && errno == EISDIR) ::unlinkat(d, name.toLocal8Bit().constData(), AT_REMOVEDIR);
    ::close(d);
}

void writeFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(data);
        f.commit();
    }
}

struct Inspect
{
    bool ok = false, box = false;
    QString id, system;
    pid_t pid = 0, conmon = 0;
};

Inspect inspect(const QString &name)
{
    Inspect r;
    QProcess p;
    p.start(QStringLiteral("/usr/bin/podman"), {QStringLiteral("container"), QStringLiteral("inspect"), QStringLiteral("--format"),
                                                QStringLiteral("{{.Name}}|{{.Id}}|{{.State.Pid}}|{{.State.ConmonPid}}|{{index .Config.Labels \"org.zirah.box\"}}|"
                                                               "{{index .Config.Labels \"org.zirah.box.system\"}}"),
                                                QStringLiteral("--"), name});
    if (!p.waitForFinished(20000) || p.exitCode() != 0) return r;
    const QStringList f = QString::fromUtf8(p.readAllStandardOutput()).trimmed().split(u'|');
    // (by its name only: podman takes an id's first letters too)
    if (f.size() < 6 || f[0].section(u'/', -1) != name) return r;
    r.id = f[1];
    r.pid = pid_t(f[2].toInt());
    r.conmon = pid_t(f[3].toInt());
    r.box = f[4] == QLatin1String("1");
    r.system = f.mid(5).join(u'|').left(64);
    r.ok = r.pid > 1 && r.conmon > 1;
    return r;
}

// One request on a box's socket for links: a line of JSON, read without
// waiting on the box (at most 300 KB, five seconds)
struct OpenRequest
{
    QString box;
    int fd = -1;
    pid_t pid = 0;
    QByteArray data;
    std::unique_ptr<QSocketNotifier> note;
    std::unique_ptr<QTimer> timer;
};

// The Calculator's door says no: one MCP error the AI app can show, then closed
// (each may use 2 GB at most, and works with less of the processor than the person's own apps:
// the box's own limits don't reach outside it)
constexpr int kCalcsPerBox = 4;
constexpr int kCalcsMost = 8;
constexpr rlim_t kCalcMemory = rlim_t(2) << 30;
const QString kCalculator = QStringLiteral("/usr/bin/zirah-calculator");
void refuseCalc(int fd, const QString &why)
{
    const QJsonObject o{{"jsonrpc", "2.0"}, {"id", QJsonValue::Null}, {"error", QJsonObject{{"code", -32001}, {"message", why}}}};
    const QByteArray line = QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
    (void)!::write(fd, line.constData(), size_t(line.size()));
    // What it had already sent, read (a little at most), so the no isn't lost to a reset
    char drop[4096];
    for (int i = 0; i < 16 && ::recv(fd, drop, sizeof drop, MSG_DONTWAIT) > 0; ++i) {}
    ::shutdown(fd, SHUT_WR);
    ::close(fd);
}

// A socket of the box's doors (folder/leaf), only the person's to open
int listenAt(const QString &path)
{
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    sockaddr_un sa{};
    sa.sun_family = AF_UNIX;
    const QByteArray p = path.toLocal8Bit();
    if (fd < 0 || size_t(p.size()) >= sizeof sa.sun_path) {
        if (fd >= 0) ::close(fd);
        return -1;
    }
    memcpy(sa.sun_path, p.constData(), size_t(p.size()) + 1);
    if (::bind(fd, reinterpret_cast<sockaddr *>(&sa), sizeof sa) != 0 || ::listen(fd, 8) != 0) {
        ::close(fd);
        return -1;
    }
    ::chmod(p.constData(), 0600);
    return fd;
}

void replyAndClose(int fd, int code, const QString &error = {})
{
    QJsonObject o{{"code", code}};
    if (!error.isEmpty()) o.insert("error", error);
    const QByteArray line = QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
    (void)!::write(fd, line.constData(), size_t(line.size()));
    ::close(fd);
}
}

// One visit at a return port: the browser's request read here, a fresh one
// made for the box (gateRequest), and the box's answer read whole and passed
// back through the gate (gateReply). Nothing goes straight through.
class Visit : public QObject
{
    Q_OBJECT

  public:
    QTcpSocket *outside = nullptr, *inside = nullptr;
    QByteArray head, answer;
    QList<QHostAddress> there;
    Dial dial;
    std::unique_ptr<QSocketNotifier> dialNote;
    QTimer timer;
    bool finished = false, reported = false;

    ~Visit() override
    {
        if (dial.fd >= 0) abortDial(dial);
    }
    void report(bool answered)
    {
        if (reported) return;
        reported = true;
        emit done(answered);
    }

  signals:
    void done(bool answered);
};

// One return port: this computer's localhost:PORT, at the box's app's own port inside it, for one sign-in
class ReturnDoor : public QObject
{
    Q_OBJECT

  public:
    QString id, box, host, app;
    QStringList own;
    int port = 0, boxPidFd = -1;
    qint64 opened = 0, until = 0;
    pid_t pid = 0, conmon = 0;
    qint64 firstEnded = 0, notListeningSince = 0;
    int visits = 0, connections = 0, live = 0, tries = 0;
    QList<QTcpServer *> servers;
    QTimer every;

    // Waits (up to 3 s) for the app in the box to listen on its port: only then is it opened here
    void begin()
    {
        every.setInterval(250);
        connect(&every, &QTimer::timeout, this, &ReturnDoor::waitForApp);
        every.start();
        QTimer::singleShot(0, this, &ReturnDoor::waitForApp);
    }
    void waitForApp()
    {
        if (opened || !every.isActive()) return;
        bool known = false;
        if (listensInBox(pid, quint16(port), &known)) {
            every.stop();
            QString why;
            if (!start(&why)) return emit failed(why);
            return emit ready();
        }
        if (++tries >= 12) {
            every.stop();
            emit failed(known ? QStringLiteral("nothing in the box listens on it") : QStringLiteral("the box's network couldn't be read"));
        }
    }

    bool start(QString *why)
    {
        // Not a port anything of this computer's already has, at any address
        if (listensHere(quint16(port))) {
            *why = QStringLiteral("it is in use on this computer");
            return false;
        }
        // Both of this computer's own addresses, whichever the link named: a
        // browser tries ::1 first for "localhost", so a box that held only one
        // could be sent what a program here waits for on the other
        const QList<QHostAddress> here{QHostAddress(QHostAddress::LocalHost), QHostAddress(QHostAddress::LocalHostIPv6)};
        for (const QHostAddress &a : here) {
            auto *s = new QTcpServer(this);
            if (!s->listen(a, quint16(port))) {
                // (only a computer without IPv6 is let off the second: never one where another program has it)
                const bool noSuchAddress = s->serverError() == QAbstractSocket::SocketAddressNotAvailableError
                                           && a.protocol() == QAbstractSocket::IPv6Protocol && servers.size() == 1;
                *why = s->errorString();
                delete s;
                if (noSuchAddress) continue;
                for (QTcpServer *t : std::as_const(servers)) t->close();
                qDeleteAll(servers);
                servers.clear();
                return false;
            }
            s->setMaxPendingConnections(8);
            connect(s, &QTcpServer::newConnection, this, [this, s] { incoming(s); });
            servers << s;
        }
        if (servers.isEmpty()) return false;
        opened = nowMs();
        until = opened + kPortMs;
        disconnect(&every, &QTimer::timeout, this, &ReturnDoor::waitForApp);
        every.setInterval(2000);
        connect(&every, &QTimer::timeout, this, &ReturnDoor::look);
        every.start();
        return true;
    }

    void look()
    {
        const qint64 now = nowMs();
        if (now >= until) return emit done(QStringLiteral("time"));
        if (firstEnded && live == 0 && now - firstEnded >= kAfterBackMs) return emit done(QStringLiteral("back"));
        bool known = false;
        const bool listening = listensInBox(pid, quint16(port), &known);
        if (known && !listening) {
            if (!notListeningSince) notListeningSince = now;
            else if (now - notListeningSince >= kNotListeningMs && live == 0) return emit done(QStringLiteral("stopped"));
        } else {
            notListeningSince = 0;
        }
    }

    void incoming(QTcpServer *s)
    {
        while (QTcpSocket *outside = s->nextPendingConnection()) {
            QString why;
            if (connections >= 64 || visits >= kVisitsPerPort || live >= 4
                || !ownPeer(outside->peerAddress(), outside->peerPort(), outside->localAddress(), outside->localPort(), &why)) {
                fprintf(stderr, "zirah-box-doors: a connection to %s's return port %d was turned away: %s\n", qPrintable(box), port,
                        qPrintable(why.isEmpty() ? QStringLiteral("too many") : why));
                outside->abort();
                outside->deleteLater();
                continue;
            }
            ++connections;
            ++live;
            auto *v = new Visit;
            v->setParent(this);
            v->outside = outside;
            outside->setParent(v);
            outside->setReadBufferSize(kGateRequestMost + 1);
            // Into the box at the address the link named ("localhost": the one it came to here first, then the other)
            const bool came6 = outside->localAddress().protocol() == QAbstractSocket::IPv6Protocol;
            if (host == QLatin1String("localhost"))
                v->there = came6 ? QList<QHostAddress>{QHostAddress(QHostAddress::LocalHostIPv6), QHostAddress(QHostAddress::LocalHost)}
                                 : QList<QHostAddress>{QHostAddress(QHostAddress::LocalHost), QHostAddress(QHostAddress::LocalHostIPv6)};
            else if (host == QLatin1String("::1"))
                v->there = {QHostAddress(QHostAddress::LocalHostIPv6)};
            else
                v->there = {QHostAddress(QHostAddress::LocalHost)};
            connect(v, &Visit::done, this, [this, v](bool answered) {
                --live;
                if (answered && !firstEnded) firstEnded = nowMs();
                v->deleteLater();
                emit changed();
            });
            v->timer.setSingleShot(true);
            connect(&v->timer, &QTimer::timeout, v, [this, v] { answer(v, gatePage(504, tr("The app in the box didn’t answer in time."))); });
            v->timer.start(20000);
            connect(outside, &QTcpSocket::readyRead, v, [this, v] { readVisit(v); });
            connect(outside, &QTcpSocket::disconnected, v, [v] {
                v->finished = true;
                v->report(false);
            });
            readVisit(v);
            emit changed();
        }
    }

    void readVisit(Visit *v)
    {
        if (v->finished || v->dial.fd >= 0 || v->inside) return;
        v->head += v->outside->read(kGateRequestMost + 1 - v->head.size());
        if (!v->head.contains("\r\n\r\n") && v->head.size() <= kGateRequestMost) return;
        const GateVisit g = gateVisit(v->head);
        if (g.refuse) {
            const QString text = g.refuse == 405   ? tr("A sign-in page only goes to this address, it sends nothing to it.")
                                 : g.refuse == 403 ? tr("Only a sign-in page you go to opens here, not one that another page loads.")
                                                   : tr("That isn’t a visit to a page.");
            fprintf(stderr, "zirah-box-doors: a visit to %s's return port %d was turned away (%d)\n", qPrintable(box), port, g.refuse);
            return answer(v, gatePage(g.refuse, text));
        }
        // (only a visit the gate lets in counts: pages that try to load it don't use the sign-in's visits up)
        if (++visits > kVisitsPerPort) return answer(v, gatePage(429, tr("This sign-in’s address has been visited enough.")));
        dialIn(v, gateRequest(g, host, port));
    }

    void dialIn(Visit *v, const QByteArray &request)
    {
        if (v->there.isEmpty()) return answer(v, gatePage(502, tr("Nothing in %1 takes the sign-in on port %2.").arg(box).arg(port)));
        const QHostAddress to = v->there.takeFirst();
        bool v4 = false;
        const quint32 n = to.toIPv4Address(&v4);
        if (!startDial(conmon, pid, boxPidFd, v4 ? QHostAddress(n) : to, quint16(port), &v->dial))
            return answer(v, gatePage(502, tr("The box’s network couldn’t be reached.")));
        v->dialNote = std::make_unique<QSocketNotifier>(v->dial.fd, QSocketNotifier::Read);
        connect(v->dialNote.get(), &QSocketNotifier::activated, v, [this, v, request] {
            // (this is its signal: it goes once this is over)
            v->dialNote->setEnabled(false);
            v->dialNote.release()->deleteLater();
            int err = 0;
            const int fd = finishDial(v->dial, &err);
            if (fd < 0) {
                if (err == ECONNREFUSED && !v->there.isEmpty()) return dialIn(v, request);
                fprintf(stderr, "zirah-box-doors: nothing in %s took the visit on port %d (%s)\n", qPrintable(box), port,
                        err > 0 ? strerror(err) : "its network couldn't be reached");
                return answer(v, gatePage(502, tr("Nothing in %1 takes the sign-in on port %2.").arg(box).arg(port)));
            }
            auto *inside = new QTcpSocket(v);
            if (!inside->setSocketDescriptor(fd)) {
                ::close(fd);
                delete inside;
                return answer(v, gatePage(502, tr("The box’s network couldn’t be reached.")));
            }
            v->inside = inside;
            inside->setReadBufferSize(256 * 1024);
            auto take = [this, v] {
                constexpr qint64 most = kGateReplyHeadMost + kGateBodyMost;
                v->answer += v->inside->read(most - v->answer.size());
                if (v->answer.size() >= most) passBack(v);
            };
            connect(inside, &QTcpSocket::readyRead, v, take);
            connect(inside, &QTcpSocket::disconnected, v, [v, take, this] {
                take();
                passBack(v);
            });
            connect(inside, &QTcpSocket::errorOccurred, v, [this, v](QAbstractSocket::SocketError e) {
                if (e != QAbstractSocket::RemoteHostClosedError) passBack(v);
            });
            inside->write(request);
        });
    }

    void passBack(Visit *v)
    {
        if (v->finished) return;
        QByteArray out = gateReply(v->answer, host, port, own);
        if (out.isEmpty()) out = gatePage(502, tr("The app in %1 didn’t answer with a page.").arg(box));
        // Only a page the app took (2xx, or on to its next page: 3xx) is the sign-in back: the
        // app's own "not this one" (an old tab reloaded, a wrong state) leaves the door as it was
        const int status = out.startsWith("HTTP/1.") ? out.mid(9, 3).toInt() : 0;
        answer(v, out, status >= 200 && status < 400);
    }

    void answer(Visit *v, const QByteArray &reply, bool fromBox = false)
    {
        if (v->finished) return;
        v->finished = true;
        v->timer.stop();
        if (v->dial.fd >= 0) abortDial(v->dial);
        v->dialNote.reset();
        if (v->inside) {
            v->inside->disconnect(v);
            v->inside->abort();
        }
        QTcpSocket *o = v->outside;
        o->disconnect(v);
        if (o->state() != QAbstractSocket::ConnectedState) return v->report(fromBox);
        o->write(reply);
        connect(o, &QTcpSocket::disconnected, v, [v, fromBox] { v->report(fromBox); });
        o->disconnectFromHost();
        // (a browser that doesn't read it: given up after five seconds)
        QTimer::singleShot(5000, v, [v, o, fromBox] {
            o->abort();
            v->report(fromBox);
        });
    }

  signals:
    void ready();
    void failed(const QString &why);
    void done(const QString &why);
    void changed();
};

// One running box's doors
struct BoxDoor
{
    QString name, id, system, letter, hue, folder;
    pid_t pid = 0, conmon = 0;
    int openFd = -1, pidFd = -1;
    std::unique_ptr<QSocketNotifier> openNote, goneNote;
    // The Calculator for AI tools: its socket, and the Calculators answering now
    int calcFd = -1;
    std::unique_ptr<QSocketNotifier> calcNote;
    QList<QPointer<QProcess>> calcs;
    bool calc = false;     // its bridge is in the box
    std::unique_ptr<QProcess> bus;
    bool hasBus = false, keyring = false, opener = false;
};

class DoorKeeper : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.BoxDoors")

  public:
    DoorKeeper()
    {
        load();
        m_idle.setInterval(60000);
        connect(&m_idle, &QTimer::timeout, this, [this] {
            const bool idle = m_boxes.empty() && m_ports.isEmpty() && m_cards.isEmpty() && m_requests.empty();
            if (idle && ++m_idleTicks >= 2) QCoreApplication::quit();
            if (!idle) m_idleTicks = 0;
        });
        m_idle.start();
        m_cardTimer.setInterval(1000);
        connect(&m_cardTimer, &QTimer::timeout, this, &DoorKeeper::expireCards);
        m_cardTimer.start();
        m_save.setSingleShot(true);
        m_save.setInterval(2000);
        connect(&m_save, &QTimer::timeout, this, &DoorKeeper::save);
    }
    ~DoorKeeper() override
    {
        save();
        while (!m_boxes.empty()) tearDown(m_boxes.begin()->first);
    }

  public slots:
    // ---- zirah-box
    Q_SCRIPTABLE QStringList Ready(const QString &name)
    {
        if (!plainBoxName(name)) return {};
        const Inspect in = inspect(name);
        if (!in.ok || !in.box) return {};
        if (auto it = m_boxes.find(name); it != m_boxes.end()) {
            if (it->second->pid == in.pid && it->second->id == in.id) return envFor(*it->second);
            tearDown(name);
        }
        auto b = std::make_unique<BoxDoor>();
        b->name = name;
        b->id = in.id;
        b->pid = in.pid;
        b->conmon = in.conmon;
        b->system = in.system;
        const answers::Tile tile = answers::tileFor(in.system.isEmpty() ? name : in.system.toLower());
        b->letter = tile.letter;
        b->hue = tile.hue;
        if (!setUp(*b)) {
            closeBox(*b);
            return {};
        }
        BoxDoor &ref = *b;
        m_boxes[name] = std::move(b);
        updateRouterEntry();
        emit Changed();
        return envFor(ref);
    }

    // ---- "Apps in your Linux boxes": a link of a box app's own kind, coming back
    Q_SCRIPTABLE int Link(const QString &url, const QString &token, QString &message)
    {
        message.clear();
        if (url.size() > kMaxUrl) { message = tr("That link is too long."); return 1; }
        const QString scheme = QUrl(url).scheme().toLower();
        if (!boxScheme(scheme)) {
            message = tr("Zirah doesn’t give links of this kind to Linux boxes.");
            return 1;
        }
        // Not a kind that an app of this computer's own takes now (one put in since the router entry was written)
        if (hostSchemes(QStringList(hostAppDirs()) << appsDir()).contains(scheme)) {
            updateRouterEntry();
            message = tr("An app of this computer’s own takes %1 links now, so they don’t go to a Linux box.").arg(scheme);
            return 1;
        }
        const QList<SchemeApp> apps = schemeApps(appsDir());
        QSet<QString> open;
        for (const SchemeApp &a : apps)
            if (doorOn(a.box, QStringLiteral("signins"))) open.insert(a.box);
        pruneRecent();
        // The sign-in's own mark (state), as the link that went out had it: it says which box asked
        const QUrl u(url);
        QString state = QUrlQuery(u.query()).queryItemValue(QStringLiteral("state"), QUrl::FullyDecoded);
        if (state.isEmpty()) state = QUrlQuery(u.fragment()).queryItemValue(QStringLiteral("state"), QUrl::FullyDecoded);
        QStringList ask;
        const QString box = chooseBox(scheme, state.left(256), apps, m_recent, open, nowMs(), &ask);
        if (!box.isEmpty()) return startIn(box, scheme, url, plainToken(token) ? token : QString(), &message);
        if (ask.isEmpty()) {
            message = tr("None of your Linux boxes has an app for %1 links, or its door for sign-ins is shut.").arg(scheme);
            return 3;
        }
        // The person chooses, in the shell's card
        bool named = false;
        for (const Recent &r : std::as_const(m_recent))
            if (ask.contains(r.box) && r.schemes.contains(scheme)) named = true;
        QJsonArray boxes;
        QString appName;
        for (const QString &b : ask) {
            QString name;
            for (const SchemeApp &a : apps)
                if (a.box == b && a.scheme == scheme) { name = a.name; break; }
            if (appName.isEmpty()) appName = name;
            boxes.append(QJsonObject{{"box", b}, {"app", name}, {"letter", tileOf(b).letter}, {"hue", tileOf(b).hue}, {"system", systemOf(b)}});
        }
        Card c;
        c.id = QStringLiteral("c%1").arg(QRandomGenerator::global()->bounded(100000, 999999));
        c.kind = QStringLiteral("which");
        c.url = url;
        c.token = plainToken(token) ? token : QString();
        c.until = nowMs() + 2 * 60 * 1000;
        c.data = QJsonObject{{"id", c.id}, {"kind", c.kind}, {"shown", shownLink(url)}, {"scheme", scheme}, {"app", appName},
                             {"reason", named ? "both" : "none"}, {"boxes", boxes}};
        m_cards.append(c);
        emit Changed();
        return 0;
    }

    // ---- the shell: the top bar's light, its card, and the cards that ask
    Q_SCRIPTABLE QString State()
    {
        QJsonArray ports, cards;
        for (ReturnDoor *d : std::as_const(m_ports)) {
            if (!d->opened) continue;
            ports.append(QJsonObject{{"id", d->id}, {"box", d->box}, {"letter", tileOf(d->box).letter}, {"hue", tileOf(d->box).hue},
                                     {"port", d->port}, {"host", d->host}, {"app", d->app}, {"opened", d->opened}, {"until", d->until},
                                     {"back", d->firstEnded > 0}});
        }
        for (const Card &c : std::as_const(m_cards)) cards.append(c.data);
        return QString::fromUtf8(QJsonDocument(QJsonObject{{"ports", ports}, {"cards", cards}}).toJson(QJsonDocument::Compact));
    }
    Q_SCRIPTABLE void ClosePort(const QString &id)
    {
        for (ReturnDoor *d : std::as_const(m_ports))
            if (d->id == id) return closePort(d, QStringLiteral("closed"));
    }
    Q_SCRIPTABLE void Answer(const QString &cardId, const QString &box)
    {
        for (int i = 0; i < m_cards.size(); ++i) {
            if (m_cards[i].id != cardId) continue;
            const Card c = m_cards.takeAt(i);
            emit Changed();
            if (box.isEmpty() || c.kind != QLatin1String("which")) return;
            bool listed = false;
            for (const QJsonValue &v : c.data.value("boxes").toArray()) listed = listed || v.toObject().value("box").toString() == box;
            QString message;
            if (listed) startIn(box, c.data.value("scheme").toString(), c.url, c.token, &message);
            return;
        }
    }

    // ---- Lockers: a box's page
    Q_SCRIPTABLE QString Doors(const QString &box)
    {
        const QJsonObject h = m_history.value(box).toObject();
        QJsonArray links = h.value("links").toArray();
        while (links.size() > 5) links.removeLast();
        QStringList schemes;
        for (const SchemeApp &a : schemeApps(appsDir()))
            if (a.box == box && !schemes.contains(a.scheme)) schemes << a.scheme;
        QJsonArray open;
        for (ReturnDoor *d : std::as_const(m_ports))
            if (d->box == box && d->opened) open.append(QJsonObject{{"port", d->port}, {"until", d->until}, {"app", d->app}});
        // Today's return ports (from midnight)
        const qint64 midnight = QDateTime(QDate::currentDate(), QTime(0, 0)).toMSecsSinceEpoch();
        QJsonArray today;
        for (const QJsonValue &v : h.value("ports").toArray())
            if (v.toObject().value("to").toInteger() >= midnight) today.append(v);
        const auto it = m_boxes.find(box);
        const bool running = it != m_boxes.end();
        return QString::fromUtf8(
            QJsonDocument(
                QJsonObject{{"running", running},
                            {"links", QJsonObject{{"on", doorOn(box, "links")}, {"recent", links}, {"live", running && it->second->opener}}},
                            {"signins", QJsonObject{{"on", doorOn(box, "signins")}, {"schemes", QJsonArray::fromStringList(schemes)},
                                                    {"today", today}, {"open", open}, {"back", h.value("back").toArray()}}},
                            {"keyring", QJsonObject{{"on", doorOn(box, "keyring")}, {"live", running && it->second->keyring}}},
                            {"calculator", QJsonObject{{"on", doorOn(box, "calculator")}, {"live", running && it->second->calc},
                                                       {"now", running ? int(std::count_if(it->second->calcs.begin(), it->second->calcs.end(),
                                                                                           [](const QPointer<QProcess> &p) { return !p.isNull(); }))
                                                                       : 0}}}})
                .toJson(QJsonDocument::Compact));
    }
    Q_SCRIPTABLE void SetDoor(const QString &box, const QString &door, bool on)
    {
        if (!fromLockers() || !plainBoxName(box) || !QStringList{"links", "signins", "keyring", "calculator"}.contains(door)) return;
        QJsonObject off = m_config.value("off").toObject();
        QJsonArray list = off.value(box).toArray();
        QJsonArray kept;
        for (const QJsonValue &v : list)
            if (v.toString() != door) kept.append(v);
        if (!on) kept.append(door);
        if (kept.isEmpty()) off.remove(box);
        else off.insert(box, kept);
        m_config.insert("off", off);
        writeFile(configFile(), QJsonDocument(m_config).toJson());
        // At once, for a box that runs
        if (door == QLatin1String("signins") && !on)
            for (ReturnDoor *d : QList<ReturnDoor *>(m_ports))
                if (d->box == box) closePort(d, QStringLiteral("shut"));
        // Shut: the Calculators answering its apps stop now
        if (door == QLatin1String("calculator") && !on)
            if (auto it = m_boxes.find(box); it != m_boxes.end()) stopCalcs(*it->second);
        if (door == QLatin1String("keyring"))
            if (auto it = m_boxes.find(box); it != m_boxes.end()) {
                BoxDoor &b = *it->second;
                if (!on && b.keyring) {
                    keyringCall(QStringLiteral("CloseBoxBus"), {b.name});
                    b.keyring = false;
                } else if (on && !b.keyring && b.hasBus) {
                    b.keyring = openKeyring(b);
                }
                writeEnv(b);
            }
        emit Changed();
    }
    Q_SCRIPTABLE void Forget(const QString &box)
    {
        if (!fromLockers() || !plainBoxName(box)) return;
        if (m_boxes.count(box)) tearDown(box);
        m_history.remove(box);
        QJsonObject off = m_config.value("off").toObject();
        off.remove(box);
        m_config.insert("off", off);
        writeFile(configFile(), QJsonDocument(m_config).toJson());
        m_save.start();
        updateRouterEntry();
        emit Changed();
    }
    Q_SCRIPTABLE QStringList Router() { return updateRouterEntry(); }

  signals:
    Q_SCRIPTABLE void Changed();

  private:
    struct Card
    {
        QString id, kind, url, token;
        qint64 until = 0;
        QJsonObject data;
    };

    // A box's doors are opened and shut by Lockers only (its page's switches),
    // not by any program that can reach the session bus
    bool fromLockers() const
    {
        if (!calledFromDBus()) return true;
        // (nobody when the bus can't say: not Lockers)
        const zirah::BusCaller who = zirah::busCaller(connection(), message());
        if (!who.known()) return false;
        const QString exe = QFileInfo(QStringLiteral("/proc/%1/exe").arg(who.pid)).symLinkTarget();
        if (exe == QLatin1String("/usr/bin/zirah-lockers") || exe == QLatin1String("/usr/libexec/zirah/zirah-apps-box")) return true;
        // (a build tree: no Lockers installed)
        if (!QFileInfo::exists(QStringLiteral("/usr/bin/zirah-lockers")) && QFileInfo(exe).fileName() == QLatin1String("zirah-lockers")) return true;
        fprintf(stderr, "zirah-box-doors: %s asked to change a box's doors; only Lockers does\n", qPrintable(exe));
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only Lockers changes a box's doors."));
        return false;
    }

    bool doorOn(const QString &box, const QString &door) const
    {
        for (const QJsonValue &v : m_config.value("off").toObject().value(box).toArray())
            if (v.toString() == door) return false;
        return true;
    }
    answers::Tile tileOf(const QString &box) const
    {
        if (auto it = m_boxes.find(box); it != m_boxes.end()) return {it->second->letter, it->second->hue};
        const QString s = systemOf(box);
        return answers::tileFor(s.isEmpty() ? box : s.toLower());
    }
    QString systemOf(const QString &box) const
    {
        if (auto it = m_boxes.find(box); it != m_boxes.end()) return it->second->system;
        return m_history.value(box).toObject().value("system").toString();
    }

    QStringList envFor(const BoxDoor &b) const
    {
        QStringList w;
        if (b.hasBus) w << QStringLiteral("--env") << QStringLiteral("DBUS_SESSION_BUS_ADDRESS=unix:path=%1/bus").arg(QString::fromStdString(nsbind::doorsInBox()));
        if (b.opener) w << QStringLiteral("--env") << QStringLiteral("BROWSER=%1").arg(QLatin1String(nsbind::kOpenInBox));
        // Electron's and Chromium's apps keep their sign-ins in a keyring only on
        // desktops they know (GNOME's among them); without this, in a file of their own
        if (b.keyring) w << QStringLiteral("--env") << QStringLiteral("XDG_CURRENT_DESKTOP=Zirah:GNOME");
        return w;
    }
    void writeEnv(const BoxDoor &b) const { writeFile(baseDir() + u'/' + b.name + QStringLiteral(".env"), (envFor(b).join(u' ') + u'\n').toUtf8()); }

    bool setUp(BoxDoor &b)
    {
        QDir().mkpath(baseDir());
        ::chmod(baseDir().toLocal8Bit().constData(), 0700);
        const std::string folder = nsbind::doorsFolder((b.name + u'.' + QString::number(b.pid)).toStdString());
        if (folder.empty()) return false;
        b.folder = QString::fromStdString(folder);
        emptyFolder(b.folder);
        if (::mkdir(folder.c_str(), 0700) != 0 && errno != EEXIST) return false;
        struct stat st;
        if (::lstat(folder.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::getuid()) return false;

        // Its socket for links
        b.openFd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        sockaddr_un sa{};
        sa.sun_family = AF_UNIX;
        const QByteArray openPath = (b.folder + QStringLiteral("/open")).toLocal8Bit();
        if (b.openFd < 0 || size_t(openPath.size()) >= sizeof sa.sun_path) return false;
        memcpy(sa.sun_path, openPath.constData(), size_t(openPath.size()) + 1);
        if (::bind(b.openFd, reinterpret_cast<sockaddr *>(&sa), sizeof sa) != 0 || ::listen(b.openFd, 16) != 0) return false;
        ::chmod(openPath.constData(), 0600);
        const QString name = b.name;
        b.openNote = std::make_unique<QSocketNotifier>(b.openFd, QSocketNotifier::Read);
        connect(b.openNote.get(), &QSocketNotifier::activated, this, [this, name] { acceptOpen(name); });

        // Its socket for the Calculator (always there: the switch is looked at for each connection)
        b.calcFd = listenAt(b.folder + QStringLiteral("/calculator"));
        if (b.calcFd >= 0) {
            b.calcNote = std::make_unique<QSocketNotifier>(b.calcFd, QSocketNotifier::Read);
            connect(b.calcNote.get(), &QSocketNotifier::activated, this, [this, name] { acceptCalc(name); });
        }

        // Its own session bus, on which the keyring answers for this box only
        b.bus = std::make_unique<QProcess>();
        b.bus->setProcessChannelMode(QProcess::SeparateChannels);
        b.bus->setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGTERM); });
        b.bus->start(QStringLiteral("/usr/bin/dbus-daemon"), {QStringLiteral("--nofork"), QStringLiteral("--nopidfile"), QStringLiteral("--nosyslog"),
                                                       QStringLiteral("--config-file=") + kBusConfig,
                                                       QStringLiteral("--address=unix:path=") + b.folder + QStringLiteral("/bus"),
                                                       QStringLiteral("--print-address=1")});
        if (b.bus->waitForStarted(5000) && b.bus->waitForReadyRead(5000) && b.bus->canReadLine()) {
            b.bus->readLine();
            b.hasBus = true;
        } else {
            fprintf(stderr, "zirah-box-doors: no bus for %s: %s\n", qPrintable(b.name), qPrintable(b.bus->errorString()));
            b.bus->kill();
            b.bus->waitForFinished(2000);
        }
        // The keyring takes its name on the bus before the box can see the bus
        if (b.hasBus && doorOn(b.name, QStringLiteral("keyring"))) b.keyring = openKeyring(b);

        // Into the box
        std::vector<nsbind::Op> ops;
        const std::string inBox = nsbind::doorsInBox();
        if (mountedInBox(b.pid, QString::fromStdString(inBox))) ops.push_back({nsbind::Op::Unbind, inBox, inBox, 0});
        ops.push_back({nsbind::Op::BindDir, inBox, folder, 0});
        const size_t linkAt = ops.size();
        if (b.hasBus) ops.push_back({nsbind::Op::Link, nsbind::busLinkInBox(), "zirah-doors/bus", 0});
        const bool openerThere = mountedInBox(b.pid, QLatin1String(nsbind::kOpenInBox));
        size_t openAt = 0;
        if (!openerThere && QFileInfo(QLatin1String(nsbind::kOpenProgram)).isFile()) {
            openAt = ops.size();
            ops.push_back({nsbind::Op::BindFile, nsbind::kOpenInBox, nsbind::kOpenProgram, 0});
        }
        if (!mountedInBox(b.pid, QLatin1String(nsbind::kBrowserEntryInBox)) && QFileInfo(QLatin1String(nsbind::kBrowserEntry)).isFile())
            ops.push_back({nsbind::Op::BindFile, nsbind::kBrowserEntryInBox, nsbind::kBrowserEntry, 0});
        // The Calculator's bridge (as the MCP server and as a command line) and its skill
        const bool calcThere = mountedInBox(b.pid, QLatin1String(nsbind::kCalcMcpInBox));
        size_t calcAt = 0;
        if (!calcThere && b.calcFd >= 0 && QFileInfo(QLatin1String(nsbind::kCalcProgram)).isFile()) {
            calcAt = ops.size();
            ops.push_back({nsbind::Op::BindFile, nsbind::kCalcMcpInBox, nsbind::kCalcProgram, 0});
            if (!mountedInBox(b.pid, QLatin1String(nsbind::kCalcInBox))) ops.push_back({nsbind::Op::BindFile, nsbind::kCalcInBox, nsbind::kCalcProgram, 0});
            if (!mountedInBox(b.pid, QLatin1String(nsbind::kCalcSkillInBox)) && QFileInfo(QLatin1String(nsbind::kCalcSkill)).isFile())
                ops.push_back({nsbind::Op::BindFile, nsbind::kCalcSkillInBox, nsbind::kCalcSkill, 0});
        }
        std::string err;
        const std::vector<int> r = nsbind::run(b.conmon, b.pid, ops, &err);
        const size_t dirAt = linkAt - 1;
        if (!err.empty() || r.size() != ops.size() || r[dirAt] != 0) {
            fprintf(stderr, "zirah-box-doors: couldn't put the doors into %s: %s\n", qPrintable(b.name),
                    err.empty() ? strerror(r.size() > dirAt && r[dirAt] > 0 ? r[dirAt] : EIO) : err.c_str());
            return false;
        }
        // (a box's own file at /run/user/UID/bus stays: then apps find the bus by DBUS_SESSION_BUS_ADDRESS only)
        if (b.hasBus && r[linkAt] != 0) fprintf(stderr, "zirah-box-doors: %s keeps its own %s\n", qPrintable(b.name), nsbind::busLinkInBox().c_str());
        b.opener = openerThere || (openAt > 0 && r[openAt] == 0);
        b.calc = b.calcFd >= 0 && (calcThere || (calcAt > 0 && r[calcAt] == 0));
        if (calcAt > 0 && r[calcAt] != 0)
            fprintf(stderr, "zirah-box-doors: the Calculator's bridge didn't go into %s: %s\n", qPrintable(b.name), strerror(r[calcAt] > 0 ? r[calcAt] : EIO));

        // When it stops, its doors go
        b.pidFd = int(::syscall(SYS_pidfd_open, b.pid, 0));
        if (b.pidFd >= 0) {
            b.goneNote = std::make_unique<QSocketNotifier>(b.pidFd, QSocketNotifier::Read);
            QSocketNotifier *note = b.goneNote.get();
            const pid_t pid = b.pid;
            connect(note, &QSocketNotifier::activated, this, [this, name, note, pid] {
                note->setEnabled(false);   // (it stays readable: once is enough)
                QTimer::singleShot(0, this, [this, name, pid] { gone(name, pid); });
            });
        }
        QJsonObject h = m_history.value(b.name).toObject();
        h.insert("system", b.system);
        m_history.insert(b.name, h);
        writeEnv(b);
        return true;
    }

    bool openKeyring(const BoxDoor &b)
    {
        const QDBusMessage reply = keyringCall(QStringLiteral("OpenBoxBus"), {b.name, QStringLiteral("unix:path=") + b.folder + QStringLiteral("/bus")}, true);
        if (reply.type() != QDBusMessage::ReplyMessage || !reply.arguments().value(0).toBool()) {
            fprintf(stderr, "zirah-box-doors: the keyring didn't open %s's compartment: %s\n", qPrintable(b.name), qPrintable(reply.errorMessage()));
            return false;
        }
        return true;
    }
    QDBusMessage keyringCall(const QString &method, const QVariantList &args, bool wait = false)
    {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Keyring"), QStringLiteral("/org/zirah/Keyring"),
                                                        QStringLiteral("org.zirah.Keyring"), method);
        m.setArguments(args);
        if (!wait) {
            m.setAutoStartService(false);
            QDBusConnection::sessionBus().asyncCall(m, 10000);
            return {};
        }
        return QDBusConnection::sessionBus().call(m, QDBus::Block, 15000);
    }

    void closeBox(BoxDoor &b)
    {
        stopCalcs(b);
        b.calcNote.reset();
        if (b.calcFd >= 0) ::close(b.calcFd);
        b.calcFd = -1;
        b.openNote.reset();
        b.goneNote.reset();
        if (b.openFd >= 0) ::close(b.openFd);
        if (b.pidFd >= 0) ::close(b.pidFd);
        b.openFd = b.pidFd = -1;
        if (b.keyring) keyringCall(QStringLiteral("CloseBoxBus"), {b.name});
        b.keyring = false;
        if (b.bus) {
            b.bus->terminate();
            if (!b.bus->waitForFinished(2000)) b.bus->kill();
            b.bus->waitForFinished(1000);
        }
        if (!b.folder.isEmpty()) {
            emptyFolder(b.folder);
            QDir().rmdir(b.folder);
        }
    }
    void tearDown(const QString &name)
    {
        auto it = m_boxes.find(name);
        if (it == m_boxes.end()) return;
        for (ReturnDoor *d : QList<ReturnDoor *>(m_ports))
            if (d->box == name) closePort(d, QStringLiteral("box"));
        closeBox(*it->second);
        QFile::remove(baseDir() + u'/' + name + QStringLiteral(".env"));
        m_boxes.erase(it);
    }
    void gone(const QString &name, pid_t pid)
    {
        auto it = m_boxes.find(name);
        // (not a box of that name started again since)
        if (it == m_boxes.end() || it->second->pid != pid) return;
        tearDown(name);
        emit Changed();
    }

    // ---- the Calculator for AI tools -------------------------------------------------------------------
    // Each connection from the box's own programs: a Calculator of its own on it
    void acceptCalc(const QString &name)
    {
        auto it = m_boxes.find(name);
        if (it == m_boxes.end()) return;
        BoxDoor &b = *it->second;
        for (;;) {
            // (blocking: it becomes the Calculator's standard input and output)
            const int fd = ::accept4(b.calcFd, nullptr, nullptr, SOCK_CLOEXEC);
            if (fd < 0) return;
            const pid_t pid = peerPid(fd);
            if (!sameBox(pid, b.pid)) {
                refuseCalc(fd, tr("Only the box’s own programs use its door."));
                continue;
            }
            if (!doorOn(name, QStringLiteral("calculator"))) {
                refuseCalc(fd, tr("This box’s door for the Calculator is shut. It opens again on the box’s page in Lockers."));
                continue;
            }
            const auto gone = [](const QPointer<QProcess> &p) { return p.isNull() || p->state() == QProcess::NotRunning; };
            b.calcs.removeIf(gone);
            qsizetype all = 0;
            for (const auto &[n, other] : m_boxes) all += other->calcs.size() - std::count_if(other->calcs.begin(), other->calcs.end(), gone);
            if (b.calcs.size() >= kCalcsPerBox || all >= kCalcsMost) {
                refuseCalc(fd, tr("Too many Calculators are answering this box’s apps at once. Close one of them and try again."));
                continue;
            }
            startCalc(b, fd);
        }
    }

    void startCalc(BoxDoor &b, int fd)
    {
        auto *p = new QProcess(this);
        // Only what it needs: its fonts and the currency rates saved here are under the home folder;
        // never the session's bus, screen or keyring
        QProcessEnvironment env;
        env.insert(QStringLiteral("HOME"), QDir::homePath());
        env.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin:/bin"));
        env.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
        for (const char *v : {"XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME"})
            if (qEnvironmentVariableIsSet(v)) env.insert(QString::fromLatin1(v), qEnvironmentVariable(v));
        p->setProcessEnvironment(env);
        p->setProgram(kCalculator);
        p->setArguments({QStringLiteral("--mcp")});
        p->setStandardInputFile(QProcess::nullDevice());
        p->setStandardOutputFile(QProcess::nullDevice());
        p->setProcessChannelMode(QProcess::ForwardedErrorChannel);
        // The connection is its standard input and output (everything else of
        // ours closes as it starts: close-on-exec, and it closes the rest itself)
        p->setChildProcessModifier([fd] {
            if (::dup2(fd, 0) != 0 || ::dup2(fd, 1) != 1) ::_exit(127);
            ::prctl(PR_SET_PDEATHSIG, SIGKILL);
            const rlimit memory{kCalcMemory, kCalcMemory};
            ::setrlimit(RLIMIT_AS, &memory);
            ::setpriority(PRIO_PROCESS, 0, 10);
        });
        const QString name = b.name;
        connect(p, &QProcess::finished, this, [this, p, name](int code, QProcess::ExitStatus status) {
            if (status != QProcess::NormalExit || (code != 0 && code != 3))
                fprintf(stderr, "zirah-box-doors: a Calculator for %s ended (%s %d)\n", qPrintable(name), status == QProcess::NormalExit ? "code" : "signal", code);
            p->deleteLater();
            emit Changed();
        });
        connect(p, &QProcess::errorOccurred, this, [this, p, name](QProcess::ProcessError e) {
            if (e != QProcess::FailedToStart) return;
            fprintf(stderr, "zirah-box-doors: no Calculator for %s: %s\n", qPrintable(name), qPrintable(p->errorString()));
            p->deleteLater();
            emit Changed();
        });
        b.calcs.append(p);
        p->start();
        ::close(fd);
        emit Changed();
    }

    void stopCalcs(BoxDoor &b)
    {
        for (const QPointer<QProcess> &p : std::as_const(b.calcs))
            if (p && p->state() != QProcess::NotRunning) p->kill();
        b.calcs.clear();
    }

    // ---- web links out ---------------------------------------------------------------------------------
    void acceptOpen(const QString &name)
    {
        auto it = m_boxes.find(name);
        if (it == m_boxes.end()) return;
        BoxDoor &b = *it->second;
        for (;;) {
            const int fd = ::accept4(b.openFd, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
            if (fd < 0) return;
            const pid_t pid = peerPid(fd);
            // The box's folder is the box's alone; still, only its programs are answered
            if (!sameBox(pid, b.pid)) {
                replyAndClose(fd, 1, tr("Only the box’s own programs use its door."));
                continue;
            }
            const auto mine = std::count_if(m_requests.begin(), m_requests.end(), [&name](const auto &r) { return r->box == name; });
            if (mine >= 4 || m_requests.size() >= 16) {
                replyAndClose(fd, 4, tr("Too many links at once."));
                continue;
            }
            auto req = std::make_shared<OpenRequest>();
            req->box = name;
            req->fd = fd;
            req->pid = pid;
            req->note = std::make_unique<QSocketNotifier>(fd, QSocketNotifier::Read);
            req->timer = std::make_unique<QTimer>();
            req->timer->setSingleShot(true);
            m_requests.push_back(req);
            std::weak_ptr<OpenRequest> weak = req;
            auto finished = [this, weak, name](bool timedOut) {
                auto r = weak.lock();
                if (!r) return;
                r->note->setEnabled(false);
                r->timer->stop();
                // (they may be what called this: gone once it's over)
                r->note.release()->deleteLater();
                r->timer.release()->deleteLater();
                std::erase(m_requests, r);
                if (timedOut) {
                    replyAndClose(r->fd, 4, tr("The link didn’t come."));
                    return;
                }
                handleOpen(name, r->pid, r->fd, r->data);
            };
            connect(req->note.get(), &QSocketNotifier::activated, this, [weak, finished] {
                auto r = weak.lock();
                if (!r || !r->note) return;
                char buf[16384];
                const ssize_t n = ::read(r->fd, buf, sizeof buf);
                if (n > 0) r->data.append(buf, int(n));
                if (n == 0 || r->data.contains('\n') || r->data.size() > 300 * 1024) finished(false);
                else if (n < 0 && errno != EAGAIN && errno != EINTR) finished(false);
            });
            connect(req->timer.get(), &QTimer::timeout, this, [finished] { finished(true); });
            req->timer->start(5000);
        }
    }

    void handleOpen(const QString &name, pid_t pid, int fd, const QByteArray &data)
    {
        const QJsonObject o = QJsonDocument::fromJson(data.left(data.indexOf('\n') < 0 ? data.size() : data.indexOf('\n'))).object();
        const QString url = o.value("url").toString(), token = o.value("token").toString();
        if (!doorOn(name, QStringLiteral("links"))) {
            replyAndClose(fd, 4, tr("This box’s door for web links is shut. It opens again on the box’s page in Lockers."));
            return;
        }
        const QStringList own = ownAddresses();
        const LinkOut r = checkLinkOut(url, own);
        if (!r.ok) {
            replyAndClose(fd, 1, r.why);
            return;
        }
        // A box that opens page after page: held back (ten a minute)
        QList<qint64> &times = m_linkTimes[name];
        const qint64 now = nowMs();
        times.erase(std::remove_if(times.begin(), times.end(), [now](qint64 t) { return now - t > 60000; }), times.end());
        if (times.size() >= kLinksPerMinute) {
            replyAndClose(fd, 4, tr("This box opened too many pages just now. Try again in a minute."));
            return;
        }
        times.append(now);
        const auto it = m_boxes.find(name);
        const QString app = appName(pid, it != m_boxes.end() ? it->second->pid : 0);
        // A name that is this computer (127.0.0.1.example.org) is a page of this computer too
        QHostAddress literal;
        if (literal.setAddress(r.host)) return openOut(name, app, r, url, token, fd);
        QPointer<DoorKeeper> self(this);
        QHostInfo::lookupHost(r.host, this, [self, name, app, r, url, token, fd, own](const QHostInfo &info) {
            if (!self) { ::close(fd); return; }
            for (const QHostAddress &a : info.addresses())
                if (isThisComputer(a.toString(), own)) {
                    replyAndClose(fd, 1, tr("Pages of this computer don’t open from a box."));
                    return;
                }
            self->openOut(name, app, r, url, token, fd);
        });
    }

    void openOut(const QString &name, const QString &app, const LinkOut &r, const QString &url, const QString &token, int fd)
    {
        if (!m_boxes.count(name)) {
            replyAndClose(fd, 4, tr("The box stopped."));
            return;
        }
        m_recent.append({name, nowMs(), r.schemes, r.state.isEmpty() ? QStringList() : QStringList{r.state}, r.signIn});
        pruneRecent();
        QJsonObject h = m_history.value(name).toObject();
        QJsonArray links = h.value("links").toArray();
        links.prepend(QJsonObject{{"host", r.host}, {"at", nowMs()}, {"app", app}, {"signIn", r.signIn}});
        while (links.size() > 20) links.removeLast();
        h.insert("links", links);
        m_history.insert(name, h);
        m_save.start();
        if (r.port.port && doorOn(name, QStringLiteral("signins"))) openPort(name, r.port, app);

        auto *p = new QProcess(this);
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.remove(QStringLiteral("XDG_ACTIVATION_TOKEN"));
        if (plainToken(token)) env.insert(QStringLiteral("XDG_ACTIVATION_TOKEN"), token);
        p->setProcessEnvironment(env);
        connect(p, &QProcess::finished, this, [p, fd](int code, QProcess::ExitStatus status) {
            const QString err = QString::fromUtf8(p->readAllStandardError()).trimmed().section(u'\n', -1);
            replyAndClose(fd, status == QProcess::NormalExit ? code : 4, code == 0 ? QString() : err);
            p->deleteLater();
        });
        connect(p, &QProcess::errorOccurred, this, [p, fd](QProcess::ProcessError e) {
            if (e != QProcess::FailedToStart) return;
            replyAndClose(fd, 3, tr("Zirah couldn’t open links here."));
            p->deleteLater();
        });
        p->start(QStringLiteral("/usr/libexec/zirah-open"), {QStringLiteral("url"), url});
        emit Changed();
    }

    // ---- return ports -----------------------------------------------------------------------------------
    void openPort(const QString &name, const ReturnPort &rp, const QString &app)
    {
        auto it = m_boxes.find(name);
        if (it == m_boxes.end()) return;
        const qint64 now = nowMs();
        // A port that two boxes asked for: neither gets it for a while, so no box
        // can wait at another's return address for its sign-in
        // A port this box had open for nothing (no sign-in came back) rests ten minutes
        if (m_portRest.value(name + u':' + QString::number(rp.port)) > now) {
            fprintf(stderr, "zirah-box-doors: %s's port %d rests: it was open and nothing came back\n", qPrintable(name), rp.port);
            return;
        }
        if (m_portHeld.value(rp.port) > now) {
            fprintf(stderr, "zirah-box-doors: port %d is held back, as two boxes asked for it\n", rp.port);
            return;
        }
        int mine = 0;
        for (ReturnDoor *d : QList<ReturnDoor *>(m_ports)) {
            if (d->port == rp.port && d->box == name) return;   // (open already for this box: not again, nor longer)
            if (d->port == rp.port) {
                fprintf(stderr, "zirah-box-doors: %s asked for port %d, which %s has: closed for both\n", qPrintable(name), rp.port, qPrintable(d->box));
                closePort(d, QStringLiteral("taken"));
                m_portHeld.insert(rp.port, now + kPortMs);
                return;
            }
            if (d->box == name) ++mine;
        }
        QList<qint64> &opens = m_portOpens[name];
        opens.erase(std::remove_if(opens.begin(), opens.end(), [now](qint64 t) { return now - t > 30 * 60 * 1000; }), opens.end());
        if (mine >= kPortsPerBox || opens.size() >= kOpensPerBox) {
            fprintf(stderr, "zirah-box-doors: %s has opened enough return ports for now\n", qPrintable(name));
            return;
        }
        opens.append(now);
        auto *d = new ReturnDoor;
        d->setParent(this);
        d->id = QStringLiteral("p%1").arg(QRandomGenerator::global()->bounded(100000, 999999));
        d->box = name;
        d->host = rp.host;
        d->port = rp.port;
        d->app = app;
        d->own = ownAddresses();
        d->pid = it->second->pid;
        d->conmon = it->second->conmon;
        d->boxPidFd = it->second->pidFd;
        connect(d, &ReturnDoor::ready, this, &DoorKeeper::Changed);
        connect(d, &ReturnDoor::failed, this, [this, d, name](const QString &why) {
            fprintf(stderr, "zirah-box-doors: %s's sign-in can't come back at port %d: %s\n", qPrintable(name), d->port, qPrintable(why));
            closePort(d, QStringLiteral("failed"));
        });
        connect(d, &ReturnDoor::done, this, [this, d](const QString &why) { closePort(d, why); });
        connect(d, &ReturnDoor::changed, this, &DoorKeeper::Changed);
        // (held while the app in the box starts listening, up to three seconds, so no other box takes it)
        m_ports.append(d);
        d->begin();
    }
    void closePort(ReturnDoor *d, const QString &why)
    {
        if (!m_ports.removeOne(d)) return;
        d->every.stop();
        if (d->opened && !d->firstEnded && (why == QLatin1String("time") || why == QLatin1String("stopped")))
            m_portRest.insert(d->box + u':' + QString::number(d->port), nowMs() + 10 * 60 * 1000);
        if (!d->opened) {
            d->deleteLater();
            return;
        }
        QJsonObject h = m_history.value(d->box).toObject();
        QJsonArray ports = h.value("ports").toArray();
        ports.prepend(QJsonObject{{"from", d->opened}, {"to", nowMs()}, {"port", d->port}, {"app", d->app}, {"why", why}});
        // A week of them
        QJsonArray kept;
        for (const QJsonValue &v : ports)
            if (v.toObject().value("to").toInteger() > nowMs() - 7LL * 24 * 3600 * 1000 && kept.size() < 60) kept.append(v);
        h.insert("ports", kept);
        m_history.insert(d->box, h);
        m_save.start();
        d->every.stop();
        for (QTcpServer *s : std::as_const(d->servers)) s->close();
        d->deleteLater();
        emit Changed();
    }

    // ---- links of a box app's own kind ------------------------------------------------------------------
    int startIn(const QString &box, const QString &scheme, const QString &url, const QString &token, QString *message)
    {
        SchemeApp app;
        for (const SchemeApp &a : schemeApps(appsDir()))
            if (a.box == box && a.scheme == scheme) { app = a; break; }
        const QStringList argv = execWithUrl(app.exec, box, url);
        if (app.box.isEmpty() || argv.isEmpty()) {
            *message = tr("The app in %1 for %2 links can’t be started.").arg(box, scheme);
            return 3;
        }
        const QString why = zirahopen::startApp(argv, app.desktopId, app.name, QDir::homePath(), token);
        if (!why.isEmpty()) {
            *message = why;
            return 3;
        }
        // It came back: whoever asked has it now
        for (Recent &r : m_recent)
            if (r.box == box) r.schemes.removeAll(scheme);
        QJsonObject h = m_history.value(box).toObject();
        QJsonArray back = h.value("back").toArray();
        back.prepend(QJsonObject{{"scheme", scheme}, {"at", nowMs()}, {"app", app.name}});
        while (back.size() > 20) back.removeLast();
        h.insert("back", back);
        m_history.insert(box, h);
        m_save.start();
        Card c;
        c.id = QStringLiteral("s%1").arg(QRandomGenerator::global()->bounded(100000, 999999));
        c.kind = QStringLiteral("sent");
        c.until = nowMs() + 7000;
        c.data = QJsonObject{{"id", c.id}, {"kind", c.kind}, {"app", app.name}, {"box", box}, {"letter", tileOf(box).letter},
                             {"hue", tileOf(box).hue}, {"system", systemOf(box)}, {"scheme", scheme}};
        for (int i = m_cards.size() - 1; i >= 0; --i)
            if (m_cards[i].kind == QLatin1String("sent")) m_cards.removeAt(i);
        m_cards.append(c);
        emit Changed();
        return 0;
    }

    void expireCards()
    {
        bool changed = false;
        for (int i = m_cards.size() - 1; i >= 0; --i)
            if (m_cards[i].until < nowMs()) {
                m_cards.removeAt(i);
                changed = true;
            }
        if (changed) emit Changed();
    }
    void pruneRecent()
    {
        const qint64 now = nowMs();
        m_recent.erase(std::remove_if(m_recent.begin(), m_recent.end(), [now](const Recent &r) { return now - r.at > kRecentMs; }), m_recent.end());
    }
    QStringList updateRouterEntry() { return updateRouter(appsDir(), hostAppDirs(), kProgram); }

    void load()
    {
        m_config = QJsonDocument::fromJson(readSmall(configFile())).object();
        m_history = QJsonDocument::fromJson(readSmall(historyFile(), 4 * 1024 * 1024)).object();
    }
    void save() { writeFile(historyFile(), QJsonDocument(m_history).toJson(QJsonDocument::Compact)); }

    std::map<QString, std::unique_ptr<BoxDoor>> m_boxes;
    QList<ReturnDoor *> m_ports;
    QList<Card> m_cards;
    QList<Recent> m_recent;
    QHash<QString, QList<qint64>> m_linkTimes, m_portOpens;
    QHash<int, qint64> m_portHeld;
    QHash<QString, qint64> m_portRest;
    std::vector<std::shared_ptr<OpenRequest>> m_requests;
    QJsonObject m_config, m_history;
    QTimer m_idle, m_cardTimer, m_save;
    int m_idleTicks = 0;
};

namespace
{
int client(const QStringList &args)
{
    const QString what = args.value(1);
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kService,
                                                    what == QLatin1String("ready") ? QStringLiteral("Ready")
                                                    : what == QLatin1String("link") ? QStringLiteral("Link")
                                                                                    : QStringLiteral("Router"));
    if (what == QLatin1String("ready")) m << args.value(2);
    else if (what == QLatin1String("link")) m << args.value(2) << qEnvironmentVariable("XDG_ACTIVATION_TOKEN");
    const QDBusMessage r = QDBusConnection::sessionBus().call(m, QDBus::Block, 30000);
    if (r.type() != QDBusMessage::ReplyMessage) {
        if (what != QLatin1String("ready")) fprintf(stderr, "zirah-box-doors: %s\n", qPrintable(r.errorMessage()));
        return what == QLatin1String("ready") ? 0 : 4;
    }
    if (what == QLatin1String("ready")) {
        const QStringList words = r.arguments().value(0).toStringList();
        if (!words.isEmpty()) printf("%s\n", qPrintable(words.join(u' ')));
        return 0;
    }
    if (what == QLatin1String("link")) {
        const int code = r.arguments().value(0).toInt();
        const QString message = r.arguments().value(1).toString();
        if (!message.isEmpty()) fprintf(stderr, "zirah-box-doors: %s\n", qPrintable(message));
        return code;
    }
    return 0;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-box-doors"));
    const QStringList args = app.arguments();
    const QString what = args.value(1);
    if ((what == QLatin1String("ready") || what == QLatin1String("link")) && args.size() == 3) return client(args);
    if (what == QLatin1String("router") && args.size() == 2) {
        // Without the service, when it isn't running (Lockers and the apps box call this)
        if (!QDBusConnection::sessionBus().interface()->isServiceRegistered(kService)) {
            updateRouter(appsDir(), hostAppDirs(), kProgram);
            return 0;
        }
        return client(args);
    }
    if (args.size() != 1) {
        fprintf(stderr, "usage: zirah-box-doors [ready BOX | link URL | router]\n");
        return 2;
    }
    ::signal(SIGPIPE, SIG_IGN);
    QDBusConnection bus = QDBusConnection::sessionBus();
    DoorKeeper keeper;
    if (!bus.registerObject(kPath, &keeper, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals)
        || !bus.registerService(kService)) {
        fprintf(stderr, "zirah-box-doors: already running, or no session bus\n");
        return 1;
    }
    // (Ended by the service manager, logging out: the boxes' buses end with it,
    // PR_SET_PDEATHSIG, and the keyring lets their compartments go when their
    // buses do; the boxes themselves end with the session)
    return app.exec();
}

#include "boxdoors.moc"
