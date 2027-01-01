#include "updated.h"
#include "../common/buscaller.h"
#include "../common/passwordwait.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSocketNotifier>
#include <QTemporaryDir>
#include <QVersionNumber>

#include <algorithm>
#include <memory>

#include "powerstate.h"

#include <linux/ioprio.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <unistd.h>

namespace {
const QString kState = QStringLiteral("/var/lib/zirah-updated");
const QString kRun = QStringLiteral("/run/zirah-updated");
const QString kSysupdate = QStringLiteral("/usr/lib/systemd/systemd-sysupdate");
const QString kEtcConf = QStringLiteral("/etc/zirah/updates.conf");
const QString kUsrConf = QStringLiteral("/usr/lib/zirah/updates.conf");
const QString kCountVar = QStringLiteral("/sys/firmware/efi/efivars/LoaderBootCountPath-4a67b082-0a4c-41cf-b6c7-440b29bb8c4f");
// The entry systemd-boot started (for "Restart without the update, this once")
const QString kSelectedVar = QStringLiteral("/sys/firmware/efi/efivars/LoaderEntrySelected-4a67b082-0a4c-41cf-b6c7-440b29bb8c4f");
const QString kOverrideMark = QStringLiteral("# Written by zirah-updated for the update channel you chose");
// GPT types of /usr partitions (Discoverable Partitions Specification)
const QStringList kUsrTypes{QStringLiteral("b0e01050-ee5f-4390-949a-9101b17104e9"),   // arm64
                            QStringLiteral("8484680c-9521-48c6-9c11-b0720656f69e")};  // x86-64

qint64 now() { return QDateTime::currentSecsSinceEpoch(); }

int vcmp(const QString &a, const QString &b)
{
    return QVersionNumber::compare(QVersionNumber::fromString(a), QVersionNumber::fromString(b));
}

QString iniValue(const QString &path, const QString &key)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.startsWith(key + QLatin1Char('='))) return line.mid(key.size() + 1).trimmed();
    }
    return {};
}

QString run(const QString &program, const QStringList &args, int *code = nullptr)
{
    QProcess p;
    p.start(program, args);
    p.waitForFinished(30000);
    if (code) *code = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
    return QString::fromUtf8(p.readAllStandardOutput());
}

// A channel's address (docs/design.md, "Release builds, keys and
// publishing"): BaseURL + CHANNEL + "/", or, when BaseURL has a {channel}
// placeholder (GitHub releases: one release per architecture and channel,
// e.g. https://github.com/OWNER/REPO/releases/download/x86-64-{channel}),
// BaseURL with it filled in. {arch} (filled in when the image is built) is
// filled in here too, for an address set by hand.
QString channelUrl(QString base, const QString &channel)
{
#if defined(Q_PROCESSOR_ARM_64)
    base.replace(QLatin1String("{arch}"), QLatin1String("arm64"));
#elif defined(Q_PROCESSOR_X86_64)
    base.replace(QLatin1String("{arch}"), QLatin1String("x86-64"));
#endif
    if (base.contains(QLatin1String("{channel}"))) {
        base.replace(QLatin1String("{channel}"), channel);
        if (!base.endsWith(QLatin1Char('/'))) base += QLatin1Char('/');
        return base;
    }
    if (!base.endsWith(QLatin1Char('/'))) base += QLatin1Char('/');
    return base + channel + QLatin1Char('/');
}

QString lastLine(const QString &text)
{
    const QStringList lines = text.trimmed().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    return lines.isEmpty() ? QString() : lines.last().trimmed();
}

// A boot loader variable's text (4 bytes of attributes, then UTF-16LE)
QString readLoaderVar(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QByteArray raw = f.readAll().mid(4);
    QString s = QString::fromUtf16(reinterpret_cast<const char16_t *>(raw.constData()), raw.size() / 2);
    s.remove(QChar(0));
    return s;
}

QString readCountVar()
{
    QFile f(kCountVar);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QByteArray raw = f.readAll().mid(4);   // 4 bytes of attributes, then UTF-16LE
    QString s = QString::fromUtf16(reinterpret_cast<const char16_t *>(raw.constData()), raw.size() / 2);
    s.remove(QChar(0));
    return s.replace(QLatin1Char('\\'), QLatin1Char('/'));
}
}   // namespace

Updates::Updates(QObject *parent) : QObject(parent) {}

// Stopped while pieces are on their way (the computer is turned off): the jobs
// go before m_net, whose replies they let go of
Updates::~Updates() { qDeleteAll(findChildren<PieceJob *>(Qt::FindDirectChildrenOnly)); }

// systemd-sysupdate for the system itself finds the disk to write through
// the block device under /usr (Path=auto). With a system add-on merged, /usr
// is systemd-sysext's overlay, which has none ("Failed to find whole disk
// device for partition backing file system", found testing add-ons on
// 3 Dec 2026). So it runs in a mount namespace of its own with the overlay
// lifted off /usr: there it sees the verified /usr partition it was started
// from, and the running system keeps its add-ons. Propagation "slave", not
// "private": the start-up partition is an automount (/boot, unmounted after
// 2 idle minutes), and in a private namespace the mount systemd makes when
// sysupdate opens it never arrives ("Failed to resolve $BOOT: Too many levels
// of symbolic links", e2e test, 3 Dec 2026); a slave one receives it, and
// lifting /usr there still doesn't reach the running system.
void Updates::setSysupdate(QProcess *p, const QStringList &args)
{
    int overlays = 0;   // (two if an add-on joined meanwhile and the old set couldn't be lifted off: usrsets.h)
    QFile mi(QStringLiteral("/proc/self/mountinfo"));
    if (mi.open(QIODevice::ReadOnly | QIODevice::Text)) {
        // readAll, not atEnd()/readLine(): /proc files report size 0, so
        // QFile's atEnd() is true before anything was read and the overlay
        // was never seen (e2e test, 3 Dec 2026)
        for (const QByteArray &raw : mi.readAll().split('\n')) {
            const QString line = QString::fromUtf8(raw);
            const QStringList f = line.split(QLatin1Char(' '));
            const int dash = f.indexOf(QStringLiteral("-"));
            if (f.size() > 4 && f[4] == QLatin1String("/usr") && dash > 0 && dash + 1 < f.size())
                overlays += f[dash + 1] == QLatin1String("overlay");
        }
    }
    if (overlays == 0) {
        p->setProgram(kSysupdate);
        p->setArguments(args);
        return;
    }
    p->setProgram(QStringLiteral("/usr/bin/unshare"));
    p->setArguments(QStringList{QStringLiteral("--mount"), QStringLiteral("--propagation"), QStringLiteral("slave"), QStringLiteral("/bin/sh"),
                                QStringLiteral("-c"), QStringLiteral("umount -l /usr && ").repeated(overlays) + QStringLiteral("exec %1 \"$@\"").arg(kSysupdate), QStringLiteral("systemd-sysupdate")}
                    + args);
}

bool Updates::start()
{
    QDir().mkpath(kState);
    QDir().mkpath(kRun);
    m_current = iniValue(QStringLiteral("/usr/lib/os-release"), QStringLiteral("IMAGE_VERSION")).remove(QLatin1Char('"'));
    load();
    writeTransferOverrides();
    rescan();
    noteStartup();
    // Updates held for their add-ons: let go of what's gone or complete, and
    // look for the missing add-ons a little after start
    reconsiderHolds();
    QTimer::singleShot(150 * 1000, this, [this] { retryAddons(); });

    // sysupdate tells how far it got through sd_notify(): its own socket
    m_notifyFd = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    sockaddr_un sa{};
    sa.sun_family = AF_UNIX;
    const QByteArray path = (kRun + QStringLiteral("/notify")).toUtf8();
    ::unlink(path.constData());
    qstrncpy(sa.sun_path, path.constData(), sizeof sa.sun_path);
    if (m_notifyFd >= 0 && ::bind(m_notifyFd, reinterpret_cast<sockaddr *>(&sa), sizeof sa) == 0) {
        m_notifier = new QSocketNotifier(m_notifyFd, QSocketNotifier::Read, this);
        connect(m_notifier, &QSocketNotifier::activated, this, [this] { readNotify(); });
    }

    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.registerObject(QStringLiteral("/org/zirah/Updates"), this,
                            QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals | QDBusConnection::ExportAllProperties)
        || !bus.registerService(QStringLiteral("org.zirah.Updates"))) {
        qCritical("zirah-updated: can't take org.zirah.Updates on the system bus: %s", qPrintable(bus.lastError().message()));
        return false;
    }

    // Checks: two minutes after start, then once a day (looked at hourly, so a
    // computer that sleeps through the night still checks when it wakes).
    // "Only when I check" (Mode manual): never by itself.
    QTimer::singleShot(120 * 1000, this, [this] { if (mode() != QLatin1String("manual") && now() - lastCheck() > 3600) runCheck(false); });
    m_daily.setInterval(3600 * 1000);
    connect(&m_daily, &QTimer::timeout, this, [this] {
        if (mode() != QLatin1String("manual") && now() - lastCheck() >= 24 * 3600) runCheck(false);
    });
    m_daily.start();
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, [this] { retryDownload(m_retryVersion); });
    m_infoRetry.setSingleShot(true);
    connect(&m_infoRetry, &QTimer::timeout, this, [this] { Addons(); });   // (asks again if it's still missing)
    m_addonRetry.setSingleShot(true);
    connect(&m_addonRetry, &QTimer::timeout, this, [this] { retryAddons(); });
    // Pieces arrive often: the page hears about them at most every 0.4 s
    m_progressTimer.setSingleShot(true);
    connect(&m_progressTimer, &QTimer::timeout, this, [this] { emit Changed(); });
    // Metered networks: a download waits while on one (and stops if one is
    // joined mid-way), and starts by itself once off it
    auto *meteredWatch = new QTimer(this);
    meteredWatch->setInterval(15 * 1000);
    connect(meteredWatch, &QTimer::timeout, this, [this, meteredWatch] {
        // (quick only while something downloads)
        if (const int every = m_phase == QLatin1String("downloading") ? 15 * 1000 : 60 * 1000; every != meteredWatch->interval()) meteredWatch->setInterval(every);
        // Waiting for the charger: looked at again (plugged in, its security
        // mark arrived, or 3 days have gone); the automatic work done, back
        // to the usual priority
        if (m_powerWait) maybeAutoDownload();
        if (m_gentle && m_phase == QLatin1String("idle")) gentle(false);
        static QString was = metered();
        const QString m = metered();
        if (m == was) return;
        was = m;
        emit Changed();
        if (m == QLatin1String("yes") && waitOnMetered() && m_phase == QLatin1String("downloading")) {
            // (what came so far is kept: it carries on once off the metered connection)
            pauseDownload();
        } else if (m != QLatin1String("yes")) {
            maybeAutoDownload();
        }
    });
    meteredWatch->start();
    // While this version is on trial: notice when it's marked good
    auto *trialWatch = new QTimer(this);
    trialWatch->setInterval(30 * 1000);
    connect(trialWatch, &QTimer::timeout, this, [this, trialWatch] {
        if (trial().isEmpty()) {
            trialWatch->stop();
            rescan();
            noteStartup();
            emit Changed();
        }
    });
    if (!trial().isEmpty()) trialWatch->start();
    return true;
}

// ---- What's on the disk ---------------------------------------------------

QString Updates::espLinux() const
{
    for (const QString &d : {QStringLiteral("/boot"), QStringLiteral("/efi"), QStringLiteral("/boot/efi")})
        if (QFileInfo(d + QStringLiteral("/EFI/Linux")).isDir()) return d + QStringLiteral("/EFI/Linux");
    return {};
}

QList<Updates::Entry> Updates::entries() const
{
    static const QRegularExpression re(QStringLiteral("^zirah_([0-9][0-9.]*?)(?:\\+(\\d+)(?:-(\\d+))?)?\\.efi$"),
                                       QRegularExpression::CaseInsensitiveOption);
    QList<Entry> out;
    const QString dir = espLinux();
    if (dir.isEmpty()) return out;
    for (const QString &f : QDir(dir).entryList(QDir::Files)) {
        const auto m = re.match(f);
        if (!m.hasMatch()) continue;
        Entry e;
        e.file = f;
        e.version = m.captured(1);
        if (m.capturedLength(2)) {
            e.left = m.captured(2).toInt();
            e.done = m.capturedLength(3) ? m.captured(3).toInt() : 0;
        }
        out << e;
    }
    std::sort(out.begin(), out.end(), [](const Entry &a, const Entry &b) { return vcmp(a.version, b.version) > 0; });
    return out;
}

const Updates::Entry *Updates::entryFor(const QString &version) const
{
    for (const Entry &e : m_entries)
        if (e.version == version) return &e;
    return nullptr;
}

void Updates::rescan()
{
    m_entries = entries();
    // The two copies: the usr partitions on the disk / is on, in disk order
    m_slots.clear();
    // Started from a DVD or Ventoy: / is in memory and the medium is read-only,
    // so no copy is this start's to write (and every disk's would match)
    if (!readOnlyStart().isEmpty()) return;
    const QString rootDev = run(QStringLiteral("findmnt"), {QStringLiteral("-n"), QStringLiteral("-o"), QStringLiteral("SOURCE"), QStringLiteral("/")}).trimmed();
    const QString rootDisk = run(QStringLiteral("lsblk"), {QStringLiteral("-n"), QStringLiteral("-o"), QStringLiteral("PKNAME"), rootDev}).trimmed();
    const QJsonArray devs = QJsonDocument::fromJson(run(QStringLiteral("lsblk"), {QStringLiteral("-J"), QStringLiteral("-o"),
                                                                                  QStringLiteral("PATH,PARTLABEL,PARTTYPE,PKNAME")}).toUtf8())
                                .object().value(QLatin1String("blockdevices")).toArray();
    std::function<void(const QJsonArray &)> walk = [&](const QJsonArray &list) {
        for (const QJsonValue &v : list) {
            const QJsonObject d = v.toObject();
            if (kUsrTypes.contains(d.value(QLatin1String("parttype")).toString().toLower())
                && (rootDisk.isEmpty() || d.value(QLatin1String("pkname")).toString() == rootDisk)) {
                Slot s;
                s.path = d.value(QLatin1String("path")).toString();
                s.label = d.value(QLatin1String("partlabel")).toString();
                if (const QLatin1String pre("zirah_"); s.label.startsWith(pre)) s.version = s.label.mid(pre.size());
                m_slots << s;
            }
            walk(d.value(QLatin1String("children")).toArray());
        }
    };
    walk(devs);
}

QJsonObject Updates::trial() const
{
    // systemd-boot names the counted file it started; once blessed it's gone
    const QString path = readCountVar();
    if (path.isEmpty()) return {};
    // espLinux() is <esp>/EFI/Linux; the variable's path starts at the ESP's root
    const QString dir = espLinux();
    if (dir.isEmpty() || !QFileInfo::exists(dir.left(dir.size() - 10) + path)) return {};
    static const QRegularExpression re(QStringLiteral("\\+(\\d+)(?:-(\\d+))?\\.efi$"), QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(path);
    if (!m.hasMatch()) return {};
    const int left = m.captured(1).toInt(), done = m.capturedLength(2) ? m.captured(2).toInt() : 0;
    return QJsonObject{{"version", m_current}, {"try", done}, {"of", left + done}};
}

// Once per start (and once a version on trial is marked good): what changed
// since the last start goes into the history.
void Updates::noteStartup()
{
    if (!trial().isEmpty()) return;   // not yet: it may still go back
    const QString last = m_state.value(QLatin1String("lastBooted")).toString();
    if (last.isEmpty()) {
        addHistory(m_current, QStringLiteral("installed"), QStringLiteral("The version this computer started with."));
    } else if (last != m_current && vcmp(m_current, last) > 0) {
        addHistory(m_current, QStringLiteral("updated"), QStringLiteral("Switched over from %1.").arg(last));
        QJsonObject at = m_state.value(QLatin1String("updatedAt")).toObject();
        at[m_current] = now();
        m_state[QStringLiteral("updatedAt")] = at;
    }
    m_state[QStringLiteral("lastBooted")] = m_current;

    // A newer version that has no tries left and wasn't left with Go back
    // didn't start: the computer came back here by itself. Skip it until
    // a fixed one, or Try again.
    const QString wb = wentBack();
    QJsonObject seen = m_state.value(QLatin1String("wentBackSeen")).toObject();
    if (!wb.isEmpty() && !seen.contains(wb)) {
        seen[wb] = now();
        m_state[QStringLiteral("wentBackSeen")] = seen;
        QJsonArray sk = m_state.value(QLatin1String("skipped")).toArray();
        if (!sk.contains(wb)) sk.append(wb);
        m_state[QStringLiteral("skipped")] = sk;
        addHistory(wb, QStringLiteral("went-back"),
                   QStringLiteral("Didn't start on this computer, so it went back to %1 by itself. Skipped until a fixed version.").arg(m_current));
    }
    save();
}

// ---- Properties --------------------------------------------------------------

QString Updates::previous() const
{
    for (const Entry &e : m_entries) {
        if (vcmp(e.version, m_current) >= 0 || e.left == 0) continue;
        for (const Slot &s : m_slots)
            if (s.version == e.version) return e.version;
    }
    return {};
}

QString Updates::ready() const
{
    const QStringList sk = skipped();
    for (const Entry &e : m_entries)
        if (vcmp(e.version, m_current) > 0 && e.left > 0 && e.done == 0 && !sk.contains(e.version)) return e.version;
    return {};
}

QString Updates::available() const
{
    const QStringList sk = skipped();
    QString best;
    for (const QString &v : m_offered) {
        if (vcmp(v, m_current) <= 0 || entryFor(v) || sk.contains(v)) continue;
        if (best.isEmpty() || vcmp(v, best) > 0) best = v;
    }
    return best;
}

QString Updates::state() const
{
    if (m_phase != QLatin1String("idle")) return m_phase;
    if (!ready().isEmpty()) return QStringLiteral("ready");
    if (!m_error.isEmpty()) return QStringLiteral("error");
    return QStringLiteral("idle");
}

qulonglong Updates::size() const
{
    const QString v = ready().isEmpty() ? (m_downloading.isEmpty() ? available() : m_downloading) : ready();
    return qulonglong(m_state.value(QLatin1String("info")).toObject().value(v).toObject().value(QLatin1String("size")).toDouble());
}

QString Updates::channel() const
{
    const QString c = iniValue(kEtcConf, QStringLiteral("Channel"));
    return c.isEmpty() ? iniValue(kUsrConf, QStringLiteral("Channel")) : c;
}

QString Updates::baseUrl() const
{
    QString b = iniValue(kEtcConf, QStringLiteral("BaseURL"));
    if (b.isEmpty()) b = iniValue(kUsrConf, QStringLiteral("BaseURL"));
    if (!b.endsWith(QLatin1Char('/'))) b += QLatin1Char('/');
    return b;
}

QString Updates::defaultUrl() const
{
    return channelUrl(iniValue(kUsrConf, QStringLiteral("BaseURL")), iniValue(kUsrConf, QStringLiteral("Channel")));
}

QString Updates::sourceUrl() const { return channelUrl(baseUrl(), channel()); }

// How updates come (Control Panel › Updates, Welcome; docs/design.md "Update
// choices"): auto (by themselves, the default), ask (Zirah looks once a day
// and says so; nothing downloads until Download) or manual (only when the
// person checks). Before 0.9.6 there was only the switch autoDownload.
QString Updates::mode() const
{
    const QString m = m_state.value(QLatin1String("mode")).toString();
    if (m == QLatin1String("auto") || m == QLatin1String("ask") || m == QLatin1String("manual")) return m;
    return m_state.value(QLatin1String("autoDownload")).toBool(true) ? QStringLiteral("auto") : QStringLiteral("ask");
}

bool Updates::autoDownload() const { return mode() == QLatin1String("auto"); }

QStringList Updates::userSkipped() const
{
    QStringList out;
    for (const QJsonValue &v : m_state.value(QLatin1String("userSkipped")).toArray()) out << v.toString();
    return out;
}
QString Updates::metered() const
{
    QFile f(QStringLiteral("/run/zirah-net/network.json"));
    if (!f.open(QIODevice::ReadOnly)) return QStringLiteral("unknown");
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    if (!o.contains(QLatin1String("metered"))) return QStringLiteral("unknown");
    return o.value(QLatin1String("metered")).toBool() ? QStringLiteral("yes") : QStringLiteral("no");
}

bool Updates::waitOnMetered() const { return m_state.value(QLatin1String("waitOnMetered")).toBool(true); }
qlonglong Updates::lastCheck() const { return qlonglong(m_state.value(QLatin1String("lastCheck")).toDouble()); }

QString Updates::wentBack() const
{
    const QString user = m_state.value(QLatin1String("userWentBack")).toString();
    const QStringList held = heldVersions();
    const QStringList chose = userSkipped();
    for (const Entry &e : m_entries)
        if (vcmp(e.version, m_current) > 0 && e.left == 0 && e.version != user && !held.contains(e.version) && !chose.contains(e.version)) return e.version;
    return {};
}

QStringList Updates::skipped() const
{
    QStringList out;
    for (const QJsonValue &v : m_state.value(QLatin1String("skipped")).toArray()) out << v.toString();
    return out;
}

QString Updates::historyJson() const
{
    return QString::fromUtf8(QJsonDocument(m_state.value(QLatin1String("history")).toArray()).toJson(QJsonDocument::Compact));
}

QString Updates::Status()
{
    // The start files can change under us (systemd-bless-boot, a restart);
    // the partitions only through this service, which rescans then.
    m_entries = entries();
    const QString rd = ready(), av = available(), wb = wentBack();
    // Left with Go back: as long as that version's start file has no tries left
    QString user = m_state.value(QLatin1String("userWentBack")).toString();
    if (const Entry *e = entryFor(user); !e || e->left != 0) user.clear();
    // What's new: in the version coming, or (Updated) the one running
    const QString about = !rd.isEmpty() ? rd : !m_downloading.isEmpty() ? m_downloading : !av.isEmpty() ? av : m_current;
    const QJsonObject info = m_state.value(QLatin1String("info")).toObject().value(about).toObject();

    // The tries of the version that went back, from the start check's log
    QJsonArray tries;
    if (!wb.isEmpty()) {
        QFile log(kState + QStringLiteral("/starts.log"));
        QList<QJsonObject> failed;
        if (log.open(QIODevice::ReadOnly | QIODevice::Text)) {
            while (!log.atEnd()) {
                const QStringList f = QString::fromUtf8(log.readLine()).trimmed().split(QLatin1Char(' '));
                if (f.size() >= 5 && f[1] == wb && f[4] == QLatin1String("failed"))
                    failed << QJsonObject{{"time", f[0].toLongLong()}, {"try", f[2].toInt()}, {"of", f[3].toInt()}, {"result", "failed"},
                                          {"reason", f.mid(5).join(QLatin1Char(' '))}};
            }
        }
        // The last round of tries (a Try again starts a new one)
        int from = int(failed.size()) - 1;
        while (from > 0 && failed[from].value(QLatin1String("try")).toInt() > failed[from - 1].value(QLatin1String("try")).toInt()) --from;
        for (int i = std::max(from, 0); i < failed.size(); ++i) tries.append(failed[i]);
        const qint64 back = qint64(m_state.value(QLatin1String("wentBackSeen")).toObject().value(wb).toDouble());
        tries.append(QJsonObject{{"time", back}, {"try", 0}, {"of", 0}, {"result", "back"}, {"version", m_current}});
    }

    QJsonArray slotList;
    const QStringList sk = skipped();
    for (int i = 0; i < m_slots.size() && i < 2; ++i) {
        const Slot &s = m_slots[i];
        QString st;
        if (s.version == m_current) st = QStringLiteral("in-use");
        else if (!rd.isEmpty() && s.version == rd) st = QStringLiteral("ready");
        else if (!s.version.isEmpty() && heldVersions().contains(s.version)) st = QStringLiteral("waiting");
        else if (m_phase == QLatin1String("downloading") && (s.version.isEmpty() || s.version == m_downloading)) st = QStringLiteral("writing");
        else if (!s.version.isEmpty() && s.version == wb) st = QStringLiteral("failed");
        else if (!s.version.isEmpty() && sk.contains(s.version)) st = QStringLiteral("skipped");
        else if (s.version.isEmpty()) st = QStringLiteral("empty");
        else st = QStringLiteral("kept");
        // The add-ons each copy has (installed ones, for that copy's version)
        QJsonArray slotAddons;
        for (const QString &name : installedAddons())
            if (!s.version.isEmpty()) slotAddons.append(QJsonObject{{"name", name}, {"here", addonHas(name, s.version)}});
        slotList.append(QJsonObject{{"letter", QString(QChar(u'A' + i))}, {"version", s.version}, {"state", st}, {"addons", slotAddons}});
    }

    const QJsonObject t = trial();
    QJsonObject o{
        {"Current", m_current},
        {"Previous", previous()},
        {"Available", av},
        {"Ready", rd},
        {"ReadySince", rd.isEmpty() ? 0 : m_state.value(QLatin1String("readySince")).toObject().value(rd).toDouble()},
        {"State", state()},
        {"Progress", int(m_progress)},
        {"Size", double(size())},
        {"Security", info.value(QLatin1String("security")).toBool()},
        {"Notes", info.value(QLatin1String("notes")).toArray()},
        {"Channel", channel()},
        {"AutoDownload", autoDownload()},
        {"Mode", mode()},
        // (since when: "Only when I check" says so once after 30 days without a check)
        {"ModeSince", m_state.value(QLatin1String("modeSince")).toDouble()},
        {"UserSkipped", QJsonArray::fromStringList(userSkipped())},
        {"WaitOnMetered", waitOnMetered()},
        {"Metered", metered()},
        // (an automatic download waits for the charger: waitForPower)
        {"WaitsForPower", m_powerWait},
        // (the network's name, for "You're on …, which counts data")
        {"NetworkName", [] {
             QFile f(QStringLiteral("/run/zirah-net/network.json"));
             return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("name")).toString() : QString();
         }()},
        {"LastCheck", double(lastCheck())},
        {"Error", m_error},
        {"WentBack", wb},
        {"WentBackTries", tries},
        {"UserWentBack", user},
        {"Skipped", QJsonArray::fromStringList(sk)},
        {"History", m_state.value(QLatin1String("history")).toArray()},
        {"UpdatedAt", m_state.value(QLatin1String("updatedAt")).toObject().value(m_current).toDouble()},
        {"Trial", t.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(t)},
        {"Slots", slotList},
    };
    // An update downloaded but waiting for its add-ons: which, since when,
    // and whether it's a security fix (then it may go in without them)
    const QJsonObject heldMap = m_state.value(QLatin1String("held")).toObject();
    if (!heldMap.isEmpty()) {
        QString hv;
        for (auto it = heldMap.begin(); it != heldMap.end(); ++it)
            if (hv.isEmpty() || vcmp(it.key(), hv) > 0) hv = it.key();
        QJsonObject h = heldMap.value(hv).toObject();
        h[QStringLiteral("version")] = hv;
        h[QStringLiteral("security")] = m_state.value(QLatin1String("info")).toObject().value(hv).toObject().value(QLatin1String("security")).toBool();
        h[QStringLiteral("size")] = m_state.value(QLatin1String("info")).toObject().value(hv).toObject().value(QLatin1String("size")).toDouble();
        o[QStringLiteral("Held")] = h;
    } else {
        o[QStringLiteral("Held")] = QJsonValue(QJsonValue::Null);
    }
    o[QStringLiteral("AddonJob")] = addonBusy() ? QJsonValue(QJsonObject{{"name", m_addonJob.name}, {"version", m_addonJob.version}, {"progress", int(m_addonProgress)},
                                                                     {"pieces", m_addonPieces != nullptr}})
                                                : QJsonValue(QJsonValue::Null);
    // Smaller updates: how the download goes (pieces or whole), what the
    // version coming costs to download, and what the last ones cost
    const QJsonObject dl = downloadStatus();
    o[QStringLiteral("Download")] = dl.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(dl);
    if (!dl.isEmpty() && m_pieced && m_pc.step == QLatin1String("writing")) {
        QJsonObject d = dl;
        d[QStringLiteral("writePct")] = int(m_writePct);
        o[QStringLiteral("Download")] = d;
    }
    o[QStringLiteral("Estimate")] = sizeEstimate(!av.isEmpty() ? av : m_downloading);
    o[QStringLiteral("Downloads")] = downloadHistory();
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

// ---- Checking -----------------------------------------------------------------

void Updates::Check()
{
    authorize(QStringLiteral("org.zirah.updates.check"), [this] {
        runCheck(true);
        return QString();
    });
}

void Updates::runCheck(bool manual)
{
    Q_UNUSED(manual);
    if (m_phase != QLatin1String("idle")) return;
    m_phase = QStringLiteral("checking");
    m_error.clear();
    emit Changed();
    auto *p = new QProcess(this);
    setSysupdate(p, {QStringLiteral("--json=short"), QStringLiteral("--no-pager"), QStringLiteral("list")});
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
        p->deleteLater();
        const QString err = QString::fromUtf8(p->readAllStandardError());
        m_phase = QStringLiteral("idle");
        if (st != QProcess::NormalExit || code != 0) {
            qWarning("zirah-updated: checking failed: %s", qPrintable(err.right(2000)));
            const QString trouble = downloadTrouble(err);
            setError(trouble == QLatin1String("unreachable") || trouble == QLatin1String("brokeOff")
                         ? QStringLiteral("Zirah couldn't reach its update server. It tries again later.")
                     : trouble == QLatin1String("invalid")
                         ? QStringLiteral("The list of updates wasn't signed by Zirah, so nothing was downloaded.")
                         : QStringLiteral("Checking for updates didn't work: %1").arg(lastLine(err)));
            emit Changed();
            return;
        }
        const QJsonObject o = QJsonDocument::fromJson(p->readAllStandardOutput()).object();
        m_offered.clear();
        for (const QJsonValue &v : o.value(QLatin1String("all")).toArray()) m_offered << v.toString();
        m_state[QStringLiteral("offered")] = QJsonArray::fromStringList(m_offered);
        m_state[QStringLiteral("lastCheck")] = double(now());
        save();
        rescan();
        const QString av = available();
        if (!av.isEmpty()) fetchInfo(av);
        // What each version costs to download from this one (smaller updates)
        fetchSizes();
        cleanStaging();
        // What the channel has in add-ons, for this version and the next
        m_infoWhy.clear();
        m_infoAsked = 0;
        wantAddonInfo();
        if (!av.isEmpty()) fetchAddonInfo(av);
        emit Changed();
        maybeAutoDownload();
        retryAddons();
    });
    p->start();
}

// The ML-DSA-65 signature of a SHA256SUMS, checked with the image's key
// (/etc/zirah/mldsa.d/zirah.pem for another update server's key, like
// /etc/systemd/import-pubring.gpg, else /usr/lib/zirah/mldsa.d/zirah.pem).
// The context string "zirah-updates" keeps an add-on's signature from
// passing for a list's. Checked with the openssl command, the same OpenSSL
// and the same call as zirah-addons-link's add-on check (a shell script,
// which can only use the command), so both have one tested path and this
// service needs no libcrypto of its own.
bool Updates::mlDsaVerifies(const QString &list, const QString &sig)
{
    QString key = QStringLiteral("/etc/zirah/mldsa.d/zirah.pem");
    if (!QFileInfo::exists(key)) key = QStringLiteral("/usr/lib/zirah/mldsa.d/zirah.pem");
    if (!QFileInfo::exists(key)) {
        qWarning("zirah-updated: no ML-DSA key in /usr/lib/zirah/mldsa.d");
        return false;
    }
    int code = -1;
    run(QStringLiteral("openssl"), {QStringLiteral("pkeyutl"), QStringLiteral("-verify"), QStringLiteral("-pubin"), QStringLiteral("-inkey"), key,
                                    QStringLiteral("-rawin"), QStringLiteral("-in"), list, QStringLiteral("-sigfile"), sig,
                                    QStringLiteral("-pkeyopt"), QStringLiteral("context-string:zirah-updates")},
        &code);
    return code == 0;
}

// Files the channel lists in its signed SHA256SUMS (as sysupdate checks its
// own): the list and both its signatures first (GnuPG, which sysupdate checks
// too, and ML-DSA-65: hybrid, so a broken one alone doesn't let anything
// in), then each wanted file whose SHA-256 matches; done(name, body) for
// each one that does, failed(why) once if anything didn't.
void Updates::fetchListed(const QStringList &names, const std::function<void(const QString &, const QByteArray &)> &done,
                          const std::function<void(const QString &)> &failed)
{
    const QString base = sourceUrl();
    // (GitHub answers release downloads with a redirect to its file servers:
    // followed, never from https to http; Qt 6's default, said here)
    auto get = [this](const QString &url) {
        QNetworkRequest req{QUrl(url)};
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        req.setTransferTimeout(30 * 1000);   // (small files; a network that swallows everything must not hold the add-ons up)
        return m_net.get(req);
    };
    auto fail = [failed](const QString &why) { if (failed) failed(why); };
    QNetworkReply *sums = get(base + QStringLiteral("SHA256SUMS"));
    connect(sums, &QNetworkReply::finished, this, [this, sums, base, names, done, get, fail] {
        sums->deleteLater();
        if (sums->error() != QNetworkReply::NoError) { fail(QStringLiteral("unreachable")); return; }
        const QByteArray list = sums->readAll();
        QNetworkReply *sig = get(base + QStringLiteral("SHA256SUMS.gpg"));
        connect(sig, &QNetworkReply::finished, this, [this, sig, list, base, names, done, get, fail] {
            sig->deleteLater();
            if (sig->error() != QNetworkReply::NoError) { fail(QStringLiteral("unsigned")); return; }
            const QByteArray gpgSig = sig->readAll();
            QNetworkReply *mlr = get(base + QStringLiteral("SHA256SUMS.mldsa"));
            connect(mlr, &QNetworkReply::finished, this, [this, mlr, list, gpgSig, base, names, done, get, fail] {
                mlr->deleteLater();
                if (mlr->error() != QNetworkReply::NoError) {
                    qWarning("zirah-updated: the channel has no SHA256SUMS.mldsa; nothing taken from it");
                    fail(QStringLiteral("unsigned"));
                    return;
                }
                QTemporaryDir dir(kRun + QStringLiteral("/verify-XXXXXX"));
                if (!dir.isValid()) { fail(QStringLiteral("local")); return; }
                QFile a(dir.filePath(QStringLiteral("SHA256SUMS"))), b(dir.filePath(QStringLiteral("SHA256SUMS.gpg"))),
                    c(dir.filePath(QStringLiteral("SHA256SUMS.mldsa")));
                if (!a.open(QIODevice::WriteOnly) || !b.open(QIODevice::WriteOnly) || !c.open(QIODevice::WriteOnly)) { fail(QStringLiteral("local")); return; }
                a.write(list); a.close();
                b.write(gpgSig); b.close();
                c.write(mlr->readAll()); c.close();
                const QString keyring = QFileInfo::exists(QStringLiteral("/etc/systemd/import-pubring.gpg")) ? QStringLiteral("/etc/systemd/import-pubring.gpg")
                                                                                                            : QStringLiteral("/usr/lib/systemd/import-pubring.gpg");
                QDir().mkpath(dir.filePath(QStringLiteral("home")));
                QFile::setPermissions(dir.filePath(QStringLiteral("home")), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
                int code = -1;
                run(QStringLiteral("gpg"), {QStringLiteral("--homedir"), dir.filePath(QStringLiteral("home")), QStringLiteral("--no-default-keyring"),
                                            QStringLiteral("--keyring"), keyring, QStringLiteral("--trust-model"), QStringLiteral("always"),
                                            QStringLiteral("--batch"), QStringLiteral("--verify"), b.fileName(), a.fileName()},
                    &code);
                run(QStringLiteral("gpgconf"), {QStringLiteral("--homedir"), dir.filePath(QStringLiteral("home")), QStringLiteral("--kill"), QStringLiteral("all")});
                if (code != 0) {
                    qWarning("zirah-updated: SHA256SUMS isn't signed by Zirah's key (GnuPG); nothing taken from it");
                    fail(QStringLiteral("gpg"));
                    return;
                }
                if (!mlDsaVerifies(a.fileName(), c.fileName())) {
                    qWarning("zirah-updated: SHA256SUMS's ML-DSA signature isn't Zirah's; nothing taken from it");
                    fail(QStringLiteral("mldsa"));
                    return;
                }
                // (smaller updates check every file they put together against it)
                if (base == sourceUrl()) noteSums(list);
                for (const QString &name : names) {
                    QByteArray want;
                    for (const QByteArray &line : list.split('\n')) {
                        const QList<QByteArray> f = line.simplified().split(' ');
                        if (f.size() == 2 && (f[1] == name.toUtf8() || f[1] == "*" + name.toUtf8())) want = f[0];
                    }
                    if (want.isEmpty()) { fail(QStringLiteral("unlisted")); continue; }
                    QNetworkReply *js = get(base + name);
                    connect(js, &QNetworkReply::finished, this, [js, want, name, done, fail] {
                        js->deleteLater();
                        const QByteArray body = js->readAll();
                        if (js->error() != QNetworkReply::NoError || QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex() != want) {
                            fail(QStringLiteral("mismatch"));
                            return;
                        }
                        done(name, body);
                    });
                }
            });
        });
    });
}

// What's new, how big and whether it's a security fix: zirah_<version>.json
void Updates::fetchInfo(const QString &version)
{
    if (m_state.value(QLatin1String("info")).toObject().contains(version)) return;
    fetchListed({QStringLiteral("zirah_%1.json").arg(version)}, [this, version](const QString &, const QByteArray &body) {
        QJsonObject info = m_state.value(QLatin1String("info")).toObject();
        info[version] = QJsonDocument::fromJson(body).object();
        m_state[QStringLiteral("info")] = info;
        save();
        emit Changed();
    });
}

// The add-ons the channel has for a version: addon-NAME_<version>.json
// (download size, driver version) for each add-on this computer knows
void Updates::fetchAddonInfo(const QString &version)
{
    QStringList names;
    for (const QJsonValue &v : addonCatalog())
        names << QStringLiteral("addon-%1_%2.json").arg(v.toObject().value(QLatin1String("name")).toString(), version);
    if (names.isEmpty()) return;
    fetchListed(names, [this, version](const QString &file, const QByteArray &body) { storeAddonInfo(version, file, body); });
}

void Updates::storeAddonInfo(const QString &version, const QString &file, const QByteArray &body)
{
    QJsonObject o = QJsonDocument::fromJson(body).object();
    // NVIDIA's list of cards goes into a file of its own (it's large)
    if (o.contains(QLatin1String("gpus"))) {
        QSaveFile g(QStringLiteral("/var/lib/zirah-updated/addon-gpus.json"));
        if (g.open(QIODevice::WriteOnly)) {
            g.write(QJsonDocument(o.value(QLatin1String("gpus")).toObject()).toJson(QJsonDocument::Compact));
            g.commit();
        }
        o.remove(QStringLiteral("gpus"));
    }
    const QString name = o.value(QLatin1String("name")).toString();
    if (name.isEmpty() || file != QStringLiteral("addon-%1_%2.json").arg(name, version)) return;
    QJsonObject all = m_state.value(QLatin1String("addonInfo")).toObject();
    QJsonObject per = all.value(name).toObject();
    per[version] = o;
    all[name] = per;
    m_state[QStringLiteral("addonInfo")] = all;
    save();
    emit Changed();
}

// ---- Downloading ----------------------------------------------------------------

// What went wrong in a systemd-sysupdate run, from its own words and
// systemd-pull's (systemd 257): "space"; "unreachable", no connection to the
// server; "brokeOff", the connection dropped part-way or the file came short;
// "invalid", a checksum or the signature didn't match; "" for anything else.
// The log of every run names SHA256SUMS ("Acquiring manifest file …/SHA256SUMS")
// and gpg's "Signature made", so words like those say nothing on their own:
// matching them blamed a download cut at 99% on the signature (e2e, 4 Dec).
// A run stops at its first failure, so one log has one of these.
QString Updates::downloadTrouble(const QString &log)
{
    auto has = [&log](const char *s) { return log.contains(QLatin1String(s), Qt::CaseInsensitive); };
    if (has("No space left") || has("not enough free space")) return QStringLiteral("space");
    if (has("DOWNLOAD INVALID") || has("did not check out") || has("Signature verification failed") || has("BAD signature"))
        return QStringLiteral("invalid");
    // curl's words after pull's "Transfer failed: " (old and new spellings)
    if (has("resolve host") || has("connect to server") || has("Connection refused") || has("Network is unreachable")
        || has("No route to host"))
        return QStringLiteral("unreachable");
    if (has("Download truncated") || has("Premature connection termination") || has("Transfer failed") || has("partial file")
        || has("receiving data") || has("sending data") || has("Connection reset") || has("Timeout was reached")
        || has("Server returned nothing"))
        return QStringLiteral("brokeOff");
    return {};
}

void Updates::Download()
{
    authorize(QStringLiteral("org.zirah.updates.download"), [this] {
        // Asked for: at once, on battery too, and at the usual priority
        gentle(false);
        if (m_powerWait) { m_powerWait = false; emit Changed(); }
        const QString v = available();
        if (m_phase == QLatin1String("downloading")) return QString();
        if (v.isEmpty()) return QStringLiteral("There's no newer version to download.");
        // Asked for: the tries after a broken-off download start over
        m_retry.stop();
        m_retries = 0;
        startDownload(v);
        return QString();
    });
}

// A download that broke off starts again, if it's still wanted
void Updates::retryDownload(const QString &version)
{
    if (version.isEmpty() || available() != version || !ready().isEmpty() || m_phase != QLatin1String("idle")) return;
    if (addonBusy()) {   // an add-on's download first
        m_retry.start(60 * 1000);
        return;
    }
    if (waitOnMetered() && metered() == QLatin1String("yes")) {
        setError(autoDownload() ? QStringLiteral("The download broke off; Zirah tries again once this computer is off the metered connection.")
                                : QStringLiteral("The download broke off. Try again later."));
        emit Changed();
        return;
    }
    qInfo("zirah-updated: downloading %s again (try %d)", qPrintable(version), m_retries + 1);
    startDownload(version);
}

void Updates::maybeAutoDownload()
{
    const QString v = available();
    if (v.isEmpty() || !autoDownload() || m_phase != QLatin1String("idle") || !ready().isEmpty()) return;
    // (refused for its signatures: not again by itself, only when asked)
    if (m_refused.contains(v)) return;
    // (an add-on download first; this comes after it)
    if (addonBusy()) return;
    if (waitOnMetered() && metered() == QLatin1String("yes")) return;
    // A game plays: after it (a security fix doesn't wait; the timer looks again)
    if (zirah::power::gameWaits() && !securityFix(v)) return;
    if (waitForPower(v)) return;
    gentle(true);
    startDownload(v);
}

bool Updates::securityFix(const QString &version) const
{
    return m_state.value(QLatin1String("info")).toObject().value(version).toObject().value(QLatin1String("security")).toBool();
}

bool Updates::waitForPower(const QString &version)
{
    const bool was = m_powerWait;
    QJsonObject since = m_state.value(QLatin1String("powerWaitSince")).toObject();
    m_powerWait = false;
    if (zirah::power::read().onBattery && !securityFix(version)) {
        if (!since.contains(version)) {
            // (one version at a time: an older one's wait is forgotten)
            since = QJsonObject{{version, double(now())}};
            m_state[QStringLiteral("powerWaitSince")] = since;
            save();
        }
        m_powerWait = now() - qint64(since.value(version).toDouble()) < 3 * 24 * 3600;
        if (!m_powerWait) qInfo("zirah-updated: %s waited 3 days for the charger; downloading on battery", qPrintable(version));
    }
    if (m_powerWait != was) emit Changed();
    return m_powerWait;
}

void Updates::gentle(bool on)
{
    if (m_gentle == on) return;
    m_gentle = on;
    // Linux keeps these per thread: every thread there is now (Qt's network
    // thread lives on from the first download), and what they start later
    // (checksums, systemd-sysupdate) takes them on
    const int nice = on ? 10 : 0;
    const int io = on ? IOPRIO_PRIO_VALUE(IOPRIO_CLASS_IDLE, 0) : IOPRIO_PRIO_VALUE(IOPRIO_CLASS_NONE, 0);
    const QStringList tasks = QDir(QStringLiteral("/proc/self/task")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &t : tasks) {
        bool ok = false;
        const int tid = t.toInt(&ok);
        if (!ok) continue;
        setpriority(PRIO_PROCESS, id_t(tid), nice);
        syscall(SYS_ioprio_set, IOPRIO_WHO_PROCESS, tid, io);
    }
}

void Updates::startDownload(const QString &version)
{
    if (m_phase != QLatin1String("idle")) return;
    if (const QString from = readOnlyStart(); !from.isEmpty()) {
        setError(from == QLatin1String("ventoy")
                     ? QStringLiteral("Zirah started from Ventoy, so it doesn’t update itself. Install Zirah, or put it on a USB stick of its own.")
                     : QStringLiteral("Zirah started from a DVD, which it can’t write to, so it doesn’t update itself. Install Zirah, or put it on a USB stick."));
        emit Changed();
        return;
    }
    m_phase = QStringLiteral("downloading");
    m_downloading = version;
    m_progress = 0;
    m_error.clear();
    m_powerWait = false;
    m_pausing = false;
    m_procErr.clear();
    emit Changed();
    // First the channel's list with both its signatures (hybrid: GnuPG,
    // which systemd-sysupdate checks too, and ML-DSA-65) and, through it, what
    // the version is, including its start file's SHA-256. Only then the
    // download; a list either signature doesn't vouch for gets nothing.
    m_verifiedUki.remove(version);
    const QString name = QStringLiteral("zirah_%1.json").arg(version);
    auto refused = std::make_shared<bool>(false);
    fetchListed({name}, [this, version](const QString &, const QByteArray &body) {
        if (m_phase != QLatin1String("downloading") || m_downloading != version || m_proc || m_pieced) return;
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        QJsonObject info = m_state.value(QLatin1String("info")).toObject();
        info[version] = o;
        m_state[QStringLiteral("info")] = info;
        save();
        const QString uki = o.value(QLatin1String("ukiSha256")).toString();
        if (!QRegularExpression(QStringLiteral("^[0-9a-f]{64}$")).match(uki).hasMatch()) {
            m_phase = QStringLiteral("idle");
            m_downloading.clear();
            if (!m_refused.contains(version)) m_refused << version;
            addHistory(version, QStringLiteral("refused"), QStringLiteral("Not downloaded: its description lacks the start file's checksum."));
            setError(QStringLiteral("Zirah %1 wasn't downloaded: its description lacks what Zirah checks it with.").arg(version));
            emit Changed();
            nextAddon();
            return;
        }
        m_verifiedUki[version] = uki;
        m_refused.removeAll(version);
        // Only the pieces this computer doesn't have, put together here and
        // written by systemd-sysupdate from there
        if (!startPieces(version)) {
            // (a channel mid-publish, not every file listed yet: the next check looks again)
            qWarning("zirah-updated: %s isn't complete in the channel's list", qPrintable(version));
            m_phase = QStringLiteral("idle");
            m_downloading.clear();
            setError(QStringLiteral("Zirah %1 isn't complete on the update server yet. Zirah tries again later.").arg(version));
            emit Changed();
        }
        nextAddon();   // (one asked for meanwhile goes first)
    }, [this, version, refused](const QString &why) {
        if (*refused || m_phase != QLatin1String("downloading") || m_downloading != version || m_proc || m_pieced) return;
        *refused = true;
        m_phase = QStringLiteral("idle");
        m_downloading.clear();
        m_progress = 0;
        if (why == QLatin1String("unreachable")) {
            setError(QStringLiteral("Zirah couldn't reach its update server. It tries again later."));
        } else {
            // (not marked refused: nothing was downloaded, and the next check
            // looks again; a channel mid-publish, its list and signatures
            // not all replaced yet, comes right by itself)
            qWarning("zirah-updated: %s not downloaded: the channel's list didn't check out (%s)", qPrintable(version), qPrintable(why));
            addHistory(version, QStringLiteral("refused"),
                       why == QLatin1String("mldsa") ? QStringLiteral("Not downloaded: the list of updates lacked Zirah's post-quantum (ML-DSA) signature.")
                       : why == QLatin1String("gpg") ? QStringLiteral("Not downloaded: the list of updates lacked Zirah's GnuPG signature.")
                                                     : QStringLiteral("Not downloaded: the list of updates didn't check out (%1).").arg(why));
            setError(QStringLiteral("The list of updates wasn't signed with both of Zirah's keys, so nothing was downloaded."));
        }
        emit Changed();
        nextAddon();
    });
}

void Updates::readNotify()
{
    char buf[4096];
    for (;;) {
        const ssize_t n = ::recv(m_notifyFd, buf, sizeof buf - 1, 0);
        if (n <= 0) break;
        const QStringList lines = QString::fromUtf8(buf, int(n)).split(QLatin1Char('\n'));
        for (const QString &l : lines) {
            if (l.startsWith(QLatin1String("X_SYSUPDATE_PROGRESS=")) && m_addonProc && m_phase != QLatin1String("downloading")) {
                const uint p = std::min(l.mid(21).toUInt(), 100u);
                if (p != m_addonProgress) {
                    m_addonProgress = p;
                    emit Changed();
                }
            } else if (l.startsWith(QLatin1String("X_SYSUPDATE_PROGRESS=")) && m_pieced && m_pc.step == QLatin1String("writing")) {
                // (writing what was put together here: the download is done)
                m_writePct = std::min(l.mid(21).toUInt(), 100u);
                if (!m_progressTimer.isActive()) m_progressTimer.start(400);
            } else if (l.startsWith(QLatin1String("X_SYSUPDATE_PROGRESS="))) {
                const uint p = l.mid(21).toUInt();
                if (p != m_progress && m_phase == QLatin1String("downloading")) {
                    m_progress = std::min(p, 100u);
                    emit Changed();
                }
            }
        }
    }
}

void Updates::finishDownload(int code, const QString &err)
{
    if (m_proc) m_proc->deleteLater();
    m_proc = nullptr;
    const QString v = m_downloading;
    // (put together from pieces here, and written by systemd-sysupdate from that)
    const bool pieced = m_pieced && m_pc.version == v;
    bool written = false;
    m_phase = QStringLiteral("idle");
    m_downloading.clear();
    m_writePct = 0;
    // The partition systemd-sysupdate just labelled zirah_<version>: udev
    // reads the new label a moment later, and lsblk (rescan) reads udev's
    // copy, so wait for it, and look once more shortly after (the copies
    // showed "Empty" for a downloaded version otherwise, seen 3 Dec 2026)
    run(QStringLiteral("udevadm"), {QStringLiteral("settle"), QStringLiteral("--timeout=10")});
    QTimer::singleShot(5000, this, [this] { rescan(); emit Changed(); });
    rescan();
    if (m_pausing) {
        m_pausing = false;
        m_progress = 0;
    } else if (code == 0 && entryFor(v) && !checkDownloaded(v)) {
        // The start file isn't the one both signatures vouch for: removed,
        // so this version never starts (checkDownloaded said why)
        m_progress = 0;
        m_retry.stop();
        m_retries = 0;
    } else if (code == 0 && entryFor(v)) {
        m_progress = 100;
        m_retry.stop();
        m_retries = 0;
        QJsonObject rs = m_state.value(QLatin1String("readySince")).toObject();
        rs[v] = double(now());
        m_state[QStringLiteral("readySince")] = rs;
        save();
        written = true;
        qInfo("zirah-updated: Zirah %s is downloaded", qPrintable(v));
        // Its add-ons come with it; until they're here it waits
        afterDownload(v);
    } else {
        qWarning("zirah-updated: downloading %s failed: %s", qPrintable(v), qPrintable(err.right(2000)));
        const QString trouble = downloadTrouble(err);
        // Part of it came, then the connection went: it broke off
        const bool cut = trouble == QLatin1String("brokeOff") || (trouble == QLatin1String("unreachable") && m_progress > 0);
        if (trouble == QLatin1String("space")) {
            setError(QStringLiteral("There's no room for the new version on the start-up partition."));
        } else if (cut || trouble == QLatin1String("unreachable")) {
            // Start again shortly, three times (each try is a whole download:
            // systemd-sysupdate doesn't resume); after that the daily check
            // tries again (with downloads by itself on), or Try again does
            if (m_retryVersion != v) {
                m_retryVersion = v;
                m_retries = 0;
            }
            static const int kWaitSeconds[] = {60, 5 * 60, 15 * 60};
            const bool again = m_retries < 3;
            if (again) m_retry.start(kWaitSeconds[m_retries++] * 1000);
            else m_retry.stop();
            const QString when = again ? QStringLiteral(" in a few minutes") : QStringLiteral(" later");
            if (cut)
                setError(again || autoDownload() ? QStringLiteral("The download broke off; Zirah tries again%1.").arg(when)
                                                 : QStringLiteral("The download broke off. Try again later."));
            else
                setError(again || autoDownload() ? QStringLiteral("Zirah couldn't reach its update server. It tries again%1.").arg(when)
                                                 : QStringLiteral("Zirah couldn't reach its update server."));
        } else if (trouble == QLatin1String("invalid")) {
            setError(QStringLiteral("The download didn't match what Zirah signed, so it wasn't used. It tries again later."));
        } else {
            setError(QStringLiteral("Downloading Zirah %1 stopped: %2").arg(v, lastLine(err)));
        }
        m_progress = 0;
    }
    if (pieced) piecesWritten(v, written);
    else if (written) noteDownloaded(v, qint64(m_state.value(QLatin1String("info")).toObject().value(v).toObject().value(QLatin1String("size")).toDouble()),
                                     QStringLiteral("whole"));
    if (!pieced) m_fallback.clear();
    emit Changed();
    nextAddon();
}

// The start file systemd-sysupdate just wrote must be the one the channel's
// doubly signed list describes (zirah_<version>.json's ukiSha256, taken
// before the download): systemd-sysupdate fetches the list again itself and
// checks only its GnuPG signature, so this is what makes the ML-DSA one bind
// the version that starts. The start file pins /usr (usrhash=). When it
// isn't the one, it goes, so the version can't start.
bool Updates::checkDownloaded(const QString &version)
{
    const Entry *e = entryFor(version);
    if (!e) return false;
    const QString path = espLinux() + QLatin1Char('/') + e->file;
    const QString want = m_verifiedUki.value(version);
    QFile f(path);
    QCryptographicHash h(QCryptographicHash::Sha256);
    const bool read = f.open(QIODevice::ReadOnly) && h.addData(&f);
    f.close();
    const QString got = read ? QString::fromLatin1(h.result().toHex()) : QString();
    if (!want.isEmpty() && got == want) return true;
    qWarning("zirah-updated: %s's start file isn't the one both signatures vouch for (%s, want %s); removed",
             qPrintable(version), qPrintable(got), qPrintable(want.isEmpty() ? QStringLiteral("nothing verified") : want));
    QFile::remove(path);
    rescan();
    if (!m_refused.contains(version)) m_refused << version;
    addHistory(version, QStringLiteral("refused"), QStringLiteral("Downloaded, but its start file wasn't the one Zirah signed; it was removed and won't start."));
    setError(QStringLiteral("Zirah %1 didn't match what Zirah signed, so it won't start.").arg(version));
    return false;
}

void Updates::Pause()
{
    authorize(QStringLiteral("org.zirah.updates.download"), [this] {
        if (m_phase == QLatin1String("downloading")) pauseDownload();
        m_aside.clear();
        return QString();
    });
}

// Stops a download; pieces that came are kept (smaller updates), so it
// carries on from there
void Updates::pauseDownload()
{
    if (m_proc && m_phase == QLatin1String("downloading")) {
        m_pausing = true;
        m_proc->terminate();
    } else if (m_pieced) {
        stopPieces();
        m_phase = QStringLiteral("idle");
        m_downloading.clear();
        m_progress = 0;
        emit Changed();
        nextAddon();
    }
}

// An add-on that waited for Zirah's own download
void Updates::nextAddon()
{
    if (!m_addonJobs.isEmpty()) QTimer::singleShot(0, this, [this] { runAddonJobs(); });
}

// ---- Restarting, going back -------------------------------------------------------

// While the computer is lent (src/lend's status), it never restarts for an
// update: the owner's apps wait behind, locked, and only the owner ends it
QString Updates::readOnlyStart()
{
    QFile f(QStringLiteral("/run/zirah/read-only-start"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QString kind = QString::fromUtf8(f.read(64)).trimmed();
    return kind == QLatin1String("ventoy") ? kind : QStringLiteral("disc");
}

bool Updates::lentNow()
{
    QFile f(QStringLiteral("/run/zirah/lend.json"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QString s = QJsonDocument::fromJson(f.read(64 * 1024)).object().value(QLatin1String("state")).toString();
    return !s.isEmpty() && s != QLatin1String("none") && s != QLatin1String("back");
}

void Updates::reboot(const QString &switchingTo)
{
    // For the shutdown screen: "Switching to Zirah X" (zirah-plymouth-message)
    QFile f(QStringLiteral("/run/zirah-switching-to"));
    if (!switchingTo.isEmpty() && f.open(QIODevice::WriteOnly)) f.write(switchingTo.toUtf8());
    f.close();
    QTimer::singleShot(500, this, [] {
        QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("reboot"), QStringLiteral("--check-inhibitors=no"), QStringLiteral("--no-wall")});
    });
}

void Updates::RestartToUpdate()
{
    authorize(QStringLiteral("org.zirah.updates.restart"), [this] {
        if (lentNow()) return QStringLiteral("This computer is lent just now. It restarts once it’s back.");
        rescan();
        const QString v = ready();
        if (v.isEmpty()) return QStringLiteral("No new version is waiting for a restart.");
        reboot(v);
        return QString();
    });
}

bool Updates::renameEntry(const Entry &e, int left, int done)
{
    const QString dir = espLinux();
    const QString to = QStringLiteral("zirah_%1+%2-%3.efi").arg(e.version).arg(left).arg(done);
    const bool ok = QFile::rename(dir + QLatin1Char('/') + e.file, dir + QLatin1Char('/') + to);
    if (ok) ::sync();
    return ok;
}

void Updates::GoBack()
{
    authorize(QStringLiteral("org.zirah.updates.goback"), [this] {
        if (lentNow()) return QStringLiteral("This computer is lent just now. It restarts once it’s back.");
        rescan();
        const QString prev = previous();
        const Entry *cur = entryFor(m_current);
        if (prev.isEmpty() || !cur) return QStringLiteral("There's no previous version on this computer to go back to.");
        // No tries left for this version: systemd-boot starts the previous one
        if (!renameEntry(*cur, 0, cur->done)) return QStringLiteral("The start-up partition couldn't be changed.");
        m_state[QStringLiteral("userWentBack")] = m_current;
        addHistory(m_current, QStringLiteral("gone-back"), QStringLiteral("You went back to %1.").arg(prev));
        save();
        reboot(prev);
        return QString();
    });
}

void Updates::TryAgain(const QString &version)
{
    // After the computer came back by itself (the version didn't start), trying
    // again is a restart. A version someone chose to go back from (which takes
    // an administrator) takes one to bring back too.
    const bool chosen = m_state.value(QLatin1String("userWentBack")).toString() == version;
    authorize(chosen ? QStringLiteral("org.zirah.updates.goback") : QStringLiteral("org.zirah.updates.restart"), [this, version] {
        if (lentNow()) return QStringLiteral("This computer is lent just now. It restarts once it’s back.");
        rescan();
        const Entry *e = entryFor(version);
        if (!e || e->left != 0) return QStringLiteral("Zirah %1 isn't on this computer to try again.").arg(version);
        // One more try; if it doesn't start, the computer comes back by itself
        if (!renameEntry(*e, 1, 0)) return QStringLiteral("The start-up partition couldn't be changed.");
        QJsonArray sk;
        for (const QJsonValue &v : m_state.value(QLatin1String("skipped")).toArray())
            if (v.toString() != version) sk.append(v);
        m_state[QStringLiteral("skipped")] = sk;
        QJsonObject seen = m_state.value(QLatin1String("wentBackSeen")).toObject();
        seen.remove(version);
        m_state[QStringLiteral("wentBackSeen")] = seen;
        if (m_state.value(QLatin1String("userWentBack")).toString() == version) m_state.remove(QStringLiteral("userWentBack"));
        addHistory(version, QStringLiteral("tried-again"), QStringLiteral("Started once more, on trial."));
        save();
        reboot(version);
        return QString();
    });
}

void Updates::Skip(const QString &version)
{
    authorize(QStringLiteral("org.zirah.updates.download"), [this, version] {
        if (version.isEmpty() || version == m_current) return QStringLiteral("That's the version running now.");
        QJsonArray sk = m_state.value(QLatin1String("skipped")).toArray();
        if (!sk.contains(version)) sk.append(version);
        m_state[QStringLiteral("skipped")] = sk;
        // (chosen, not a version that didn't start: "Take it after all" brings it back)
        QJsonArray chose = m_state.value(QLatin1String("userSkipped")).toArray();
        if (!chose.contains(version)) chose.append(version);
        m_state[QStringLiteral("userSkipped")] = chose;
        // Downloaded already: it mustn't take over at the next restart
        rescan();
        if (const Entry *e = entryFor(version); e && e->left != 0 && vcmp(version, m_current) > 0) renameEntry(*e, 0, e->done);
        QJsonObject heldMap = m_state.value(QLatin1String("held")).toObject();
        heldMap.remove(version);
        m_state[QStringLiteral("held")] = heldMap;
        addHistory(version, QStringLiteral("skipped"), QStringLiteral("Skipped; Zirah waits for a newer version."));
        save();
        rescan();
        emit Changed();
        return QString();
    });
}

// "Take it after all": a version the person skipped is offered again; one
// already downloaded gets its tries back and goes in at the next restart
void Updates::Unskip(const QString &version)
{
    authorize(QStringLiteral("org.zirah.updates.download"), [this, version] {
        if (!userSkipped().contains(version)) return QStringLiteral("Zirah %1 wasn't skipped.").arg(version);
        const auto without = [this](const QString &key, const QString &v) {
            QJsonArray out;
            for (const QJsonValue &x : m_state.value(key).toArray())
                if (x.toString() != v) out.append(x);
            m_state[key] = out;
        };
        without(QStringLiteral("skipped"), version);
        without(QStringLiteral("userSkipped"), version);
        rescan();
        if (const Entry *e = entryFor(version); e && e->left == 0 && e->done == 0 && vcmp(version, m_current) > 0) {
            renameEntry(*e, 3, 0);   // (as systemd-sysupdate writes it: 20-uki.transfer's TriesLeft)
            QJsonObject since = m_state.value(QLatin1String("readySince")).toObject();
            since[version] = now();
            m_state[QStringLiteral("readySince")] = since;
        }
        addHistory(version, QStringLiteral("unskipped"), QStringLiteral("Taken after all."));
        save();
        rescan();
        emit Changed();
        QTimer::singleShot(0, this, [this] { maybeAutoDownload(); });
        return QString();
    });
}

// The power menu's plain Restart or Shut down while an update is ready: the
// next start is the running version's, this once (systemd-boot's one-shot
// entry; the ready version keeps its tries and goes in at the start after)
void Updates::KeepForNextStart()
{
    authorize(QStringLiteral("org.zirah.updates.restart"), [this] {
        const QString entry = readLoaderVar(kSelectedVar);
        if (entry.isEmpty()) return QStringLiteral("This computer's start-up doesn't say which version it started.");
        int code = -1;
        run(QStringLiteral("bootctl"), {QStringLiteral("set-oneshot"), entry}, &code);
        if (code != 0) return QStringLiteral("The start-up choice couldn't be set.");
        qInfo("zirah-updated: the next start is %s, this once", qPrintable(entry));
        return QString();
    });
}

// ---- Settings ----------------------------------------------------------------------

void Updates::SetChannel(const QString &channel)
{
    authorize(QStringLiteral("org.zirah.updates.channel"), [this, channel] {
        if (channel != QLatin1String("stable") && channel != QLatin1String("beta")) return QStringLiteral("The channel is stable or beta.");
        // A beta or release candidate (ZIRAH_STAGE, scripts/release.conf)
        // follows beta: stable has nothing until the first finished release,
        // whose update moves this computer over by itself
        if (channel == QLatin1String("stable") && !iniValue(QStringLiteral("/usr/lib/os-release"), QStringLiteral("ZIRAH_STAGE")).isEmpty())
            return QStringLiteral("Stable opens with the first finished release.");
        QDir().mkpath(QFileInfo(kEtcConf).path());
        QSaveFile f(kEtcConf);
        if (!f.open(QIODevice::WriteOnly)) return QStringLiteral("The setting couldn't be saved.");
        QString text = QStringLiteral("# Where Zirah's updates come from (Control Panel › Updates & Recovery). Defaults: %1\n[Updates]\nChannel=%2\n")
                           .arg(kUsrConf, channel);
        const QString base = iniValue(kEtcConf, QStringLiteral("BaseURL"));
        if (!base.isEmpty()) text += QStringLiteral("BaseURL=%1\n").arg(base);
        f.write(text.toUtf8());
        if (!f.commit()) return QStringLiteral("The setting couldn't be saved.");
        writeTransferOverrides();
        m_offered.clear();
        m_state.remove(QStringLiteral("offered"));
        save();
        emit Changed();
        QTimer::singleShot(0, this, [this] { runCheck(true); });
        return QString();
    });
}

void Updates::SetMode(const QString &how)
{
    authorize(QStringLiteral("org.zirah.updates.download"), [this, how] {
        if (how != QLatin1String("auto") && how != QLatin1String("ask") && how != QLatin1String("manual"))
            return QStringLiteral("Updates come by themselves (auto), after asking (ask) or when checked (manual).");
        if (how != mode() || !m_state.contains(QLatin1String("mode"))) m_state[QStringLiteral("modeSince")] = double(now());
        m_state[QStringLiteral("mode")] = how;
        m_state.remove(QStringLiteral("autoDownload"));
        save();
        emit Changed();
        if (how == QLatin1String("auto")) QTimer::singleShot(0, this, [this] { maybeAutoDownload(); });
        return QString();
    });
}

// (before 0.9.6: on is "auto", off "ask")
void Updates::SetAutoDownload(bool on) { SetMode(on ? QStringLiteral("auto") : QStringLiteral("ask")); }

void Updates::SetWaitOnMetered(bool on)
{
    authorize(QStringLiteral("org.zirah.updates.download"), [this, on] {
        m_state[QStringLiteral("waitOnMetered")] = on;
        save();
        emit Changed();
        return QString();
    });
}

// The transfer files in /usr/lib/sysupdate.d point at the image's channel.
// Another one gets copies in /etc/sysupdate.d (which take their place),
// written again at every start so they follow a newer version's files. The
// same for each system add-on's component (/usr/lib/sysupdate.addon-NAME.d).
void Updates::writeTransferOverrides()
{
    const bool custom = sourceUrl() != defaultUrl();
    QStringList dirs{QStringLiteral("sysupdate.d")};
    for (const QString &d : QDir(QStringLiteral("/usr/lib")).entryList({QStringLiteral("sysupdate.addon-*.d")}, QDir::Dirs | QDir::NoDotAndDotDot))
        dirs << d;
    for (const QString &d : QDir(QStringLiteral("/etc")).entryList({QStringLiteral("sysupdate.addon-*.d")}, QDir::Dirs | QDir::NoDotAndDotDot))
        if (!dirs.contains(d)) dirs << d;
    for (const QString &dirName : dirs) {
        const QDir usr(QStringLiteral("/usr/lib/") + dirName), etc(QStringLiteral("/etc/") + dirName);
        for (const QString &name : etc.entryList({QStringLiteral("*.transfer")}, QDir::Files)) {
            QFile f(etc.filePath(name));
            if (f.open(QIODevice::ReadOnly) && f.readLine().startsWith(kOverrideMark.toUtf8())) {
                f.close();
                if (!custom || !usr.exists(name)) QFile::remove(etc.filePath(name));
            }
        }
        if (!custom || !usr.exists()) continue;
        QDir().mkpath(etc.path());
        for (const QString &name : usr.entryList({QStringLiteral("*.transfer")}, QDir::Files)) {
            QFile in(usr.filePath(name));
            if (!in.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
            QString text = kOverrideMark + QStringLiteral(" (%1)\n").arg(kEtcConf);
            while (!in.atEnd()) {
                const QString line = QString::fromUtf8(in.readLine());
                text += line.startsWith(QLatin1String("Path=")) && line.contains(QLatin1String("://")) ? QStringLiteral("Path=%1\n").arg(sourceUrl()) : line;
            }
            QSaveFile out(etc.filePath(name));
            if (out.open(QIODevice::WriteOnly)) {
                out.write(text.toUtf8());
                out.commit();
            }
        }
    }
}

void Updates::load()
{
    QFile f(kState + QStringLiteral("/state.json"));
    if (f.open(QIODevice::ReadOnly)) m_state = QJsonDocument::fromJson(f.readAll()).object();
    for (const QJsonValue &v : m_state.value(QLatin1String("offered")).toArray()) m_offered << v.toString();
}

void Updates::save()
{
    QSaveFile f(kState + QStringLiteral("/state.json"));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(m_state).toJson());
        f.commit();
    }
}

void Updates::addHistory(const QString &version, const QString &event, const QString &text)
{
    QJsonArray h = m_state.value(QLatin1String("history")).toArray();
    h.prepend(QJsonObject{{"version", version}, {"time", double(now())}, {"event", event}, {"text", text}});
    while (h.size() > 100) h.removeLast();
    m_state[QStringLiteral("history")] = h;
}

void Updates::setError(const QString &text)
{
    m_error = text;
}

// ---- polkit ---------------------------------------------------------------------------

uint Updates::callerUid() const
{
    // A caller the bus can't name any more (it sent the call and left at
    // once) is nobody, kNoCaller, never root (src/common/buscaller.h)
    static_assert(kNoCaller == zirah::BusCaller::kNobody);
    if (!calledFromDBus()) return 0;
    return zirah::busCaller(connection(), message()).uid;
}

// Ask polkit whether the caller may do this, then do it and reply. The reply
// waits (for the administrator's password, when the action needs one).
void Updates::authorize(const QString &action, const std::function<QString()> &then)
{
    if (!calledFromDBus() || callerUid() == 0) {
        const QString why = then();
        if (!why.isEmpty() && calledFromDBus()) sendErrorReply(QDBusError::Failed, why);
        return;
    }
    setDelayedReply(true);
    const QDBusMessage msg = message();
    QDBusConnection conn = connection();
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.PolicyKit1"), QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                                       QStringLiteral("org.freedesktop.PolicyKit1.Authority"), QStringLiteral("CheckAuthorization"));
    QDBusArgument subject;
    subject.beginStructure();
    subject << QStringLiteral("system-bus-name");
    subject.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QDBusVariant>());
    subject.beginMapEntry();
    subject << QStringLiteral("name") << QDBusVariant(msg.service());
    subject.endMapEntry();
    subject.endMap();
    subject.endStructure();
    QDBusArgument details;
    details.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QString>());
    details.endMap();
    // A prompt nobody answers in time is withdrawn (see passwordwait.h): a
    // password typed after this service gave up would do nothing here
    static uint asked = 0;
    const QString cancelId = QStringLiteral("zirah-updated-%1").arg(++asked);
    call << QVariant::fromValue(subject) << action << QVariant::fromValue(details) << uint(1) << cancelId;
    auto *watcher = new QDBusPendingCallWatcher(conn.asyncCall(call, ZirahPassword::kServiceWaitMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [msg, conn, then, cancelId](QDBusPendingCallWatcher *w) mutable {
        w->deleteLater();
        bool authorized = false;
        const QDBusMessage reply = w->reply();
        if (reply.type() == QDBusMessage::ErrorMessage
            && (reply.errorName() == QLatin1String("org.freedesktop.DBus.Error.NoReply") || reply.errorName() == QLatin1String("org.freedesktop.DBus.Error.Timeout"))) {
            QDBusMessage cancel = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.PolicyKit1"), QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                                                 QStringLiteral("org.freedesktop.PolicyKit1.Authority"), QStringLiteral("CancelCheckAuthorization"));
            cancel << cancelId;
            conn.call(cancel, QDBus::NoBlock);
        }
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            const QDBusArgument arg = reply.arguments().first().value<QDBusArgument>();
            arg.beginStructure();
            arg >> authorized;
            arg.endStructure();
        }
        if (!authorized) {
            conn.send(msg.createErrorReply(QDBusError::AccessDenied, QStringLiteral("Not allowed.")));
            return;
        }
        const QString why = then();
        conn.send(why.isEmpty() ? msg.createReply() : msg.createErrorReply(QDBusError::Failed, why));
    });
}
