#include "record.h"
#include <sys/stat.h>
#include <sys/syscall.h>
#include <linux/openat2.h>

#include "plan.h"
#include "system.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSocketNotifier>

#include <algorithm>
#include <fcntl.h>
#include <sys/fanotify.h>
#include <systemd/sd-journal.h>
#include <unistd.h>

namespace lend
{
namespace
{
qint64 now() { return QDateTime::currentSecsSinceEpoch(); }
const QString kUsb = QStringLiteral("org.usbguard1");
const QString kUsbDevices = QStringLiteral("/org/usbguard1/Devices");
const QString kUsbIface = QStringLiteral("org.usbguard.Devices1");

// "app-zirah-org.zirah.Office-123456.service", "app-flatpak-org.mozilla.firefox-4242.scope" → the app's id
QString appOfUnit(QString unit)
{
    if (!unit.startsWith(QLatin1String("app-"))) return {};
    unit = unit.mid(4);
    for (const char *suffix : {".service", ".scope"})
        if (unit.endsWith(QLatin1String(suffix))) unit.chop(int(qstrlen(suffix)));
    for (const char *launcher : {"zirah-", "flatpak-", "gnome-", "dbus-"})
        if (unit.startsWith(QLatin1String(launcher))) { unit = unit.mid(int(qstrlen(launcher))); break; }
    // The desktop's own helpers that start with it ("app-autostart-…",
    // systemd's "app-…@autostart"): nobody opened those
    if (unit.startsWith(QLatin1String("autostart-")) || unit.section(u'@', 1).startsWith(QLatin1String("autostart")))
        return {};
    unit = unit.section(u'@', 0, 0);
    static const QRegularExpression tail(QStringLiteral("-[0-9]+$"));
    unit.remove(tail);
    // (systemd's \x2d for a dash in a unit name's part)
    unit.replace(QLatin1String("\\x2d"), QLatin1String("-"));
    return unit;
}

// A .desktop file's text: a plain file, reached without a link on the way
// (one in the borrower's home could point anywhere, or be a pipe that never
// answers: openat2 with no links, O_NONBLOCK, then only a regular file)
QByteArray readPlain(const QString &path, bool theirs)
{
    // (Flatpak's own exports are links into its root-owned folders: those are fine)
    struct open_how how{};
    how.flags = O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY;
    how.resolve = theirs ? (RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS) : RESOLVE_NO_MAGICLINKS;
    const int fd = int(::syscall(SYS_openat2, AT_FDCWD, QFile::encodeName(path).constData(), &how, sizeof how));
    if (fd < 0) return {};
    QByteArray out;
    struct stat st{};
    if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size < (1 << 16)) {
        out.resize(st.st_size);
        const ssize_t n = ::read(fd, out.data(), size_t(out.size()));
        out.resize(n > 0 ? int(n) : 0);
    }
    ::close(fd);
    return out;
}

QString appName(const QString &id, const QString &home)
{
    static const QRegularExpression ok(QStringLiteral("^[A-Za-z0-9_][A-Za-z0-9_.-]{0,200}$"));
    if (!ok.match(id).hasMatch()) return id.left(60);
    for (const QString &dir : {QStringLiteral("/usr/share/applications"), QStringLiteral("/var/lib/flatpak/exports/share/applications"),
                               home + QStringLiteral("/.local/share/flatpak/exports/share/applications")}) {
        const QByteArray text = readPlain(dir + u'/' + id + QStringLiteral(".desktop"), dir.startsWith(home));
        if (text.isEmpty()) continue;
        bool entry = false;
        for (const QByteArray &line : text.split('\n')) {
            if (line.startsWith('[')) entry = line.trimmed() == "[Desktop Entry]";
            else if (entry && line.startsWith("Name=")) return QString::fromUtf8(line.mid(5)).trimmed().left(60);
        }
    }
    return id.section(u'.', -1).left(60);
}

QString usbIdOf(const QString &rule)
{
    static const QRegularExpression id(QStringLiteral("\\bid ([0-9a-f]{4}:[0-9a-f]{4})\\b"));
    return id.match(rule).captured(1);
}

QString usbKind(const QString &rule)
{
    static const QRegularExpression iface(QStringLiteral("with-interface (?:one-of )?\\{?\\s*([0-9a-f]{2}):"));
    const QString c = iface.match(rule).captured(1);
    if (c == QLatin1String("08")) return QStringLiteral("storage");
    if (c == QLatin1String("03")) return QStringLiteral("input");
    if (c == QLatin1String("0e")) return QStringLiteral("camera");
    if (c == QLatin1String("01")) return QStringLiteral("audio");
    if (c == QLatin1String("e0")) return QStringLiteral("bluetooth");
    if (c == QLatin1String("02") || c == QLatin1String("0a")) return QStringLiteral("network");
    if (c == QLatin1String("07")) return QStringLiteral("printer");
    if (c == QLatin1String("06")) return QStringLiteral("phone");
    return QStringLiteral("other");
}
QString usbName(const QString &rule, const QMap<QString, QString> &attributes)
{
    QString n = attributes.value(QStringLiteral("name"));
    if (n.isEmpty()) {
        static const QRegularExpression name(QStringLiteral("name \"([^\"]*)\""));
        n = name.match(rule).captured(1);
    }
    n = n.simplified().left(60);
    return n.isEmpty() ? QStringLiteral("USB device") : n;
}
}

Recorder::Recorder(QObject *parent) : QObject(parent)
{
    m_apps.setInterval(30 * 1000);
    connect(&m_apps, &QTimer::timeout, this, &Recorder::scanApps);
    m_counters.setInterval(60 * 1000);
    connect(&m_counters, &QTimer::timeout, this, &Recorder::readCounters);
    m_save.setInterval(60 * 1000);
    connect(&m_save, &QTimer::timeout, this, &Recorder::save);
    m_journalPoll.setInterval(15 * 1000);
    connect(&m_journalPoll, &QTimer::timeout, this, &Recorder::readJournal);
    m_pidForget.setInterval(10 * 1000);
    connect(&m_pidForget, &QTimer::timeout, this, [this] { m_pidUid.clear(); });
}

Recorder::~Recorder()
{
    stop();
}

QList<uint> Recorder::devicesPresent(const QString &target)
{
    QList<uint> out;
    QDBusMessage m = QDBusMessage::createMethodCall(kUsb, kUsbDevices, kUsbIface, QStringLiteral("listDevices"));
    m << target;
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 10000);
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return out;
    const QDBusArgument arg = r.arguments().constFirst().value<QDBusArgument>();
    arg.beginArray();
    while (!arg.atEnd()) {
        uint id = 0;
        QString rule;
        arg.beginStructure();
        arg >> id >> rule;
        arg.endStructure();
        out.append(id);
    }
    arg.endArray();
    return out;
}

void Recorder::start(uint uid, const QString &home, const QString &share, const QString &file)
{
    stop();
    m_uid = uid;
    m_used = true;
    m_home = home;
    m_share = share;
    m_file = file;
    load();
    m_homes.clear();
    for (const Person &p : people())
        if (!p.home.isEmpty() && p.home != QLatin1String("/")) m_homes.append(QDir::cleanPath(p.home) + u'/');

    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(kUsb, kUsbDevices, kUsbIface, QStringLiteral("DevicePresenceChanged"), this,
                SLOT(onUsbPresence(uint,uint,uint,QString,QMap<QString,QString>)));
    bus.connect(kUsb, kUsbDevices, kUsbIface, QStringLiteral("DevicePolicyChanged"), this,
                SLOT(onUsbPolicy(uint,uint,uint,QString,uint,QMap<QString,QString>)));

    // Every file another person's home holds that a lent account opens: a
    // mark on each file system with a home on it (the Partner's shared
    // folder too: the same file system, another mount)
    // (O_NONBLOCK: the descriptor of an opened pipe must not wait for a writer)
    m_fan = fanotify_init(FAN_CLASS_NOTIF | FAN_CLOEXEC | FAN_NONBLOCK, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_LARGEFILE | O_NOATIME);
    if (m_fan >= 0) {
        bool any = false;
        for (const QString &h : m_homes)
            any = fanotify_mark(m_fan, FAN_MARK_ADD | FAN_MARK_FILESYSTEM, FAN_OPEN, AT_FDCWD, QFile::encodeName(h).constData()) == 0 || any;
        if (any) {
            m_fanNote = new QSocketNotifier(m_fan, QSocketNotifier::Read, this);
            connect(m_fanNote, &QSocketNotifier::activated, this, &Recorder::readOpens);
        } else {
            ::close(m_fan);
            m_fan = -1;
        }
    }

    // The walls' lines: the kernel's (the firewall) and polkitd's (the rule)
    if (sd_journal_open(&m_journal, SD_JOURNAL_LOCAL_ONLY | SD_JOURNAL_SYSTEM) >= 0) {
        sd_journal_add_match(m_journal, "_TRANSPORT=kernel", 0);
        sd_journal_add_disjunction(m_journal);
        sd_journal_add_match(m_journal, "SYSLOG_IDENTIFIER=polkitd", 0);
        sd_journal_add_disjunction(m_journal);
        sd_journal_add_match(m_journal, "_COMM=polkitd", 0);
        sd_journal_seek_tail(m_journal);
        sd_journal_previous(m_journal);
        const int fd = sd_journal_get_fd(m_journal);
        if (fd >= 0) {
            m_journalNote = new QSocketNotifier(fd, QSocketNotifier::Read, this);
            connect(m_journalNote, &QSocketNotifier::activated, this, &Recorder::readJournal);
        }
        m_journalPoll.start();
    }
    m_apps.start();
    m_counters.start();
    m_save.start();
    m_pidForget.start();
    scanApps();
    readCounters();
}

void Recorder::stop()
{
    if (!m_uid) return;
    scanApps();
    readCounters();
    readJournal();
    readOpens();
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.disconnect(kUsb, kUsbDevices, kUsbIface, QStringLiteral("DevicePresenceChanged"), this,
                   SLOT(onUsbPresence(uint,uint,uint,QString,QMap<QString,QString>)));
    bus.disconnect(kUsb, kUsbDevices, kUsbIface, QStringLiteral("DevicePolicyChanged"), this,
                   SLOT(onUsbPolicy(uint,uint,uint,QString,uint,QMap<QString,QString>)));
    // Still plugged in at the end
    const QList<uint> present = devicesPresent();
    for (auto it = m_devices.begin(); it != m_devices.end(); ++it) {
        const bool in = present.contains(it.key());
        it->insert(QStringLiteral("stillIn"), in);
        if (in) it->insert(QStringLiteral("to"), now());
    }
    delete m_fanNote;
    m_fanNote = nullptr;
    if (m_fan >= 0) ::close(m_fan);
    m_fan = -1;
    delete m_journalNote;
    m_journalNote = nullptr;
    if (m_journal) sd_journal_close(m_journal);
    m_journal = nullptr;
    m_apps.stop();
    m_counters.stop();
    m_save.stop();
    m_journalPoll.stop();
    m_pidForget.stop();
    save();
    m_uid = 0;
}

void Recorder::load()
{
    const QJsonObject o = loadJson(m_file);
    m_appSeen.clear();
    m_devices.clear();
    for (const QJsonValue &v : o.value(QLatin1String("apps")).toArray()) {
        const QJsonObject a = v.toObject();
        m_appSeen.insert(a.value(QLatin1String("app")).toString(), a);
    }
    for (const QJsonValue &v : o.value(QLatin1String("devices")).toArray()) {
        const QJsonObject d = v.toObject();
        // (after a restart USBGuard counts again: these keep their old ids, out of the way)
        m_devices.insert(uint(d.value(QLatin1String("id")).toInt()) | 0x80000000u, d);
    }
    const QJsonObject net = o.value(QLatin1String("internet")).toObject();
    m_bytes = qint64(net.value(QLatin1String("bytes")).toDouble());
    m_spans = net.value(QLatin1String("spans")).toArray();
    m_lastBytes = -1;
    m_walls = o.value(QLatin1String("walls")).toArray();
    m_opened = o.value(QLatin1String("filesOpened")).toInt();
    m_looked = o.value(QLatin1String("looked")).toInt();
    m_openedPaths.clear();
    for (const QJsonValue &v : o.value(QLatin1String("opened")).toArray()) m_openedPaths.append(v.toString());
}

void Recorder::save() const
{
    if (!m_file.isEmpty()) saveJson(m_file, result(), 0600);
}

QJsonObject Recorder::result() const
{
    QJsonArray apps, devices;
    QList<QJsonObject> a = m_appSeen.values();
    std::sort(a.begin(), a.end(), [](const QJsonObject &x, const QJsonObject &y) { return x.value(QLatin1String("from")).toDouble() < y.value(QLatin1String("from")).toDouble(); });
    for (const QJsonObject &o : a) apps.append(o);
    for (auto it = m_devices.cbegin(); it != m_devices.cend(); ++it) {
        QJsonObject d = it.value();
        d.insert(QStringLiteral("id"), int(it.key() & 0x7fffffffu));
        devices.append(d);
    }
    return QJsonObject{{"apps", apps}, {"devices", devices},
                       {"internet", QJsonObject{{"bytes", double(m_bytes)}, {"spans", m_spans}}},
                       {"walls", m_walls}, {"filesOpened", m_opened}, {"looked", m_looked},
                       {"opened", QJsonArray::fromStringList(m_openedPaths)}};
}

void Recorder::scanApps()
{
    if (!m_uid) return;
    const QString slice = QStringLiteral("/sys/fs/cgroup/user.slice/user-%1.slice/user@%1.service/app.slice").arg(m_uid);
    const qint64 t = now();
    for (const QString &unit : QDir(slice).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString id = appOfUnit(unit);
        if (id.isEmpty() || id.size() > 120) continue;
        // (a unit that's only there, empty, isn't an app running)
        QFile procs(slice + u'/' + unit + QStringLiteral("/cgroup.procs"));
        if (!procs.open(QIODevice::ReadOnly) || procs.readAll().trimmed().isEmpty()) {
            // its children's units (an app's own scopes) count too
            bool any = false;
            for (const QString &sub : QDir(slice + u'/' + unit).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                QFile p(slice + u'/' + unit + u'/' + sub + QStringLiteral("/cgroup.procs"));
                if (p.open(QIODevice::ReadOnly) && !p.readAll().trimmed().isEmpty()) { any = true; break; }
            }
            if (!any) continue;
        }
        auto it = m_appSeen.find(id);
        if (it == m_appSeen.end()) {
            if (m_appSeen.size() >= 200) continue;
            m_appSeen.insert(id, QJsonObject{{"app", id}, {"name", appName(id, m_home)}, {"from", double(t)}, {"to", double(t)}});
        } else {
            it->insert(QStringLiteral("to"), double(t));
        }
    }
}

void Recorder::readCounters()
{
    if (!m_uid) return;
    const Ran r = run({QStringLiteral("/usr/sbin/nft"), QStringLiteral("-j"), QStringLiteral("list"), QStringLiteral("counters"),
                       QStringLiteral("table"), QStringLiteral("inet"), QString::fromLatin1(kTable)}, {}, 10000);
    if (r.code != 0) return;
    qint64 bytes = 0;
    for (const QJsonValue &v : QJsonDocument::fromJson(r.out).object().value(QLatin1String("nftables")).toArray()) {
        const QJsonObject c = v.toObject().value(QLatin1String("counter")).toObject();
        const QString name = c.value(QLatin1String("name")).toString();
        if (name == QLatin1String("lend_out") || name == QLatin1String("lend_in")) bytes += qint64(c.value(QLatin1String("bytes")).toDouble());
    }
    const qint64 t = now();
    if (m_lastBytes >= 0 && bytes > m_lastBytes) {
        m_bytes += bytes - m_lastBytes;
        // A span of use: the last one goes on, or a new one starts
        QJsonArray last = m_spans.isEmpty() ? QJsonArray() : m_spans.last().toArray();
        if (!last.isEmpty() && qint64(last.at(1).toDouble()) >= t - 150) {
            last[1] = double(t);
            m_spans[m_spans.size() - 1] = last;
        } else if (m_spans.size() < 300) {
            m_spans.append(QJsonArray{double(t - 60), double(t)});
        }
    }
    m_lastBytes = bytes;
}

void Recorder::readJournal()
{
    if (!m_journal) return;
    sd_journal_process(m_journal);
    while (sd_journal_next(m_journal) > 0) {
        const void *data = nullptr;
        size_t len = 0;
        if (sd_journal_get_data(m_journal, "MESSAGE", &data, &len) < 0) continue;
        const QString msg = QString::fromUtf8(static_cast<const char *>(data) + 8, qsizetype(len) - 8);   // ("MESSAGE=")
        uint64_t usec = 0;
        sd_journal_get_realtime_usec(m_journal, &usec);
        const qint64 at = qint64(usec / 1000000);
        if (m_walls.size() >= 500) continue;
        if (const int i = msg.indexOf(QLatin1String("zirah-lend-lan: ")); i >= 0) {
            static const QRegularExpression dst(QStringLiteral("\\bDST=([0-9a-fA-F:.]+)"));
            const QString to = dst.match(msg).captured(1);
            if (to.isEmpty()) continue;
            if (m_lastWall.value(to) > at - 60) continue;   // (a connection's retries: one line)
            m_lastWall.insert(to, at);
            m_walls.append(QJsonObject{{"at", double(at)}, {"what", "lan"}, {"to", to}});
        } else if (const int j = msg.indexOf(QLatin1String("zirah-lend: refused ")); j >= 0) {
            const QString action = msg.mid(j + 20).section(u' ', 0, 0).trimmed().left(120);
            if (action.isEmpty() || m_lastWall.value(action) > at - 60) continue;
            m_lastWall.insert(action, at);
            m_walls.append(QJsonObject{{"at", double(at)}, {"what", "admin"}, {"action", action}});
        }
    }
}

uint Recorder::uidOfPid(int pid)
{
    if (const auto it = m_pidUid.constFind(pid); it != m_pidUid.constEnd()) return *it;
    uint uid = uint(-1);
    QFile f(QStringLiteral("/proc/%1/status").arg(pid));
    if (f.open(QIODevice::ReadOnly))
        for (const QByteArray &line : f.readAll().split('\n'))
            if (line.startsWith("Uid:")) { uid = line.simplified().split(' ').value(1).toUInt(); break; }
    m_pidUid.insert(pid, uid);
    return uid;
}

void Recorder::readOpens()
{
    if (m_fan < 0) return;
    alignas(fanotify_event_metadata) char buf[64 * 1024];
    for (;;) {
        const ssize_t n = ::read(m_fan, buf, sizeof buf);
        if (n <= 0) return;
        ssize_t len = n;
        for (auto *ev = reinterpret_cast<fanotify_event_metadata *>(buf); FAN_EVENT_OK(ev, len); ev = FAN_EVENT_NEXT(ev, len)) {
            if (ev->vers != FANOTIFY_METADATA_VERSION) return;
            if (ev->fd < 0) continue;
            if (isLentUid(uidOfPid(ev->pid))) {
                char path[4096];
                const ssize_t p = ::readlink(QByteArray("/proc/self/fd/" + QByteArray::number(ev->fd)).constData(), path, sizeof path - 1);
                if (p > 0) {
                    const QString file = QString::fromLocal8Bit(path, qsizetype(p));
                    if (!m_share.isEmpty() && file.startsWith(m_share + u'/')) {
                        ++m_looked;
                    } else if (!file.startsWith(m_home + u'/')) {
                        for (const QString &h : m_homes)
                            if (file.startsWith(h)) {
                                ++m_opened;
                                if (m_openedPaths.size() < 50 && !m_openedPaths.contains(file)) m_openedPaths.append(file);
                                break;
                            }
                    }
                }
            }
            ::close(ev->fd);
        }
    }
}

void Recorder::onUsbPresence(uint id, uint event, uint target, const QString &rule, const QMap<QString, QString> &attributes)
{
    if (!m_uid) return;
    const qint64 t = now();
    // USBGuard's events: 1 inserted, 3 removed
    if (event == 1) {
        if (m_devices.size() >= 100) return;
        m_devices.insert(id, QJsonObject{{"name", usbName(rule, attributes)}, {"kind", usbKind(rule)}, {"usbId", usbIdOf(rule)}, {"from", double(t)}, {"to", 0},
                                         {"allowed", target == 0}, {"stillIn", true}});
    } else if (event == 3) {
        auto it = m_devices.find(id);
        if (it != m_devices.end()) {
            it->insert(QStringLiteral("to"), double(t));
            it->insert(QStringLiteral("stillIn"), false);
        }
    }
}

void Recorder::onUsbPolicy(uint id, uint, uint targetNew, const QString &rule, uint, const QMap<QString, QString> &attributes)
{
    if (!m_uid) return;
    auto it = m_devices.find(id);
    if (it == m_devices.end()) {
        if (m_devices.size() >= 100) return;
        it = m_devices.insert(id, QJsonObject{{"name", usbName(rule, attributes)}, {"kind", usbKind(rule)}, {"usbId", usbIdOf(rule)}, {"from", double(now())}, {"to", 0},
                                              {"allowed", false}, {"stillIn", true}});
    }
    if (targetNew == 0) it->insert(QStringLiteral("allowed"), true);
}
}
