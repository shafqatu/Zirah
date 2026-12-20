#include "status.h"
#include "memory.h"
#include "pwwatch.h"

#include <algorithm>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QSet>
#include <QSocketNotifier>
#include <QStandardPaths>

#include <sys/inotify.h>
#include <unistd.h>

namespace
{
QByteArray slurp(const QString &path, qint64 max = 64 * 1024)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.read(max) : QByteArray();
}

void push(QList<int> &hist, int v)
{
    hist.append(v);
    while (hist.size() > 16) hist.removeFirst();
}

QVariantList toList(const QList<int> &hist)
{
    QVariantList out;
    for (int v : hist) out << v;
    return out;
}
}

// ---- activity ------------------------------------------------------------------------

ActivityMonitor::ActivityMonitor(QObject *parent) : QObject(parent)
{
    // Every 3 s: each reading redraws the top bar, which costs a computer without
    // a GPU (a VM) a frame drawn in software; 16 readings are 48 s
    m_timer.setInterval(3000);
    connect(&m_timer, &QTimer::timeout, this, &ActivityMonitor::sample);
    findGpu();
}

void ActivityMonitor::setRunning(bool on)
{
    if (on == m_timer.isActive()) return;
    if (on) { sample(); m_timer.start(); }
    else m_timer.stop();
}

void ActivityMonitor::findGpu()
{
    const QDir drm("/sys/class/drm");
    for (const QString &card : drm.entryList({"card*"}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (card.contains('-')) continue;
        const QString base = drm.filePath(card);
        if (QFileInfo::exists(base + "/device/gpu_busy_percent")) { m_gpuBusyPath = base + "/device/gpu_busy_percent"; return; }
        for (const QString &idle : {base + "/device/tile0/gt0/gtidle/idle_residency_ms",   // xe
                                    base + "/gt/gt0/rc6_residency_ms",                    // i915
                                    base + "/power/rc6_residency_ms"}) {
            if (QFileInfo::exists(idle)) { m_gpuIdlePath = idle; return; }
        }
    }
}

void ActivityMonitor::sample()
{
    // Processor: the share of time not idle since the last sample
    int cpu = 0;
    {
        const QList<QByteArray> f = slurp("/proc/stat", 4096).split('\n').value(0).simplified().split(' ');
        quint64 total = 0, idle = 0;
        for (int i = 1; i < f.size(); ++i) {
            const quint64 v = f[i].toULongLong();
            total += v;
            if (i == 4 || i == 5) idle += v;   // idle and iowait
        }
        if (m_prevTotal && total > m_prevTotal)
            cpu = qBound(0, int(100.0 * (1.0 - double(idle - m_prevIdle) / double(total - m_prevTotal)) + 0.5), 100);
        m_prevTotal = total; m_prevIdle = idle;
    }
    // Memory and swap
    const ferrix::Memory memory = ferrix::memoryNow();
    const int mem = qRound(memory.percent());
    const int swap = memory.swapTotal > 0 ? qBound(0, qRound(100.0 * double(memory.swapUsed) / double(memory.swapTotal)), 100) : -1;
    // Graphics, where the driver says how busy it is
    int gpu = -1;
    if (!m_gpuBusyPath.isEmpty()) {
        bool ok = false;
        const int v = slurp(m_gpuBusyPath, 32).trimmed().toInt(&ok);
        if (ok) gpu = qBound(0, v, 100);
    } else if (!m_gpuIdlePath.isEmpty()) {
        bool ok = false;
        const qint64 idleMs = slurp(m_gpuIdlePath, 32).trimmed().toLongLong(&ok);
        if (ok) {
            if (m_prevGpuIdleMs >= 0 && m_gpuClock.isValid() && m_gpuClock.elapsed() > 0)
                gpu = qBound(0, int(100.0 - 100.0 * double(idleMs - m_prevGpuIdleMs) / double(m_gpuClock.elapsed()) + 0.5), 100);
            else gpu = 0;
            m_prevGpuIdleMs = idleMs;
            m_gpuClock.restart();
        }
    }
    // Network: everything in and out, except this computer talking to itself
    double down = 0, up = 0;
    {
        quint64 rx = 0, tx = 0;
        const QList<QByteArray> lines = slurp("/proc/net/dev", 65536).split('\n');
        for (int i = 2; i < lines.size(); ++i) {
            const QByteArray line = lines[i].trimmed();
            const int colon = line.indexOf(':');
            if (colon <= 0 || line.left(colon) == "lo") continue;
            const QList<QByteArray> f = line.mid(colon + 1).simplified().split(' ');
            if (f.size() < 9) continue;
            rx += f[0].toULongLong();
            tx += f[8].toULongLong();
        }
        if (m_netClock.isValid() && m_netClock.elapsed() > 0 && rx >= m_prevRx && tx >= m_prevTx) {
            const double secs = m_netClock.elapsed() / 1000.0;
            down = (rx - m_prevRx) / secs;
            up = (tx - m_prevTx) / secs;
        }
        m_prevRx = rx; m_prevTx = tx;
        m_netClock.restart();
        m_netRates.append(down + up);
        while (m_netRates.size() > 16) m_netRates.removeFirst();
    }
    const double scale = qMax(256.0 * 1024, *std::max_element(m_netRates.cbegin(), m_netRates.cend()));
    m_hist[4].clear();
    for (double r : std::as_const(m_netRates)) m_hist[4].append(qBound(0, int(100.0 * r / scale + 0.5), 100));
    const auto rate = [](double b) {
        if (b >= 1048576) return QString::number(b / 1048576, 'f', b >= 10485760 ? 0 : 1) + QStringLiteral(" MB/s");
        if (b >= 1024) return QString::number(qRound(b / 1024)) + QStringLiteral(" KB/s");
        return QString::number(qRound(b)) + QStringLiteral(" B/s");
    };
    const auto shortRate = [](double b) {
        if (b >= 1048576) return QString::number(b / 1048576, 'f', b >= 10485760 ? 0 : 1) + u'M';
        if (b >= 1024) return QString::number(qRound(b / 1024)) + u'K';
        return QString::number(qRound(b));
    };

    push(m_hist[0], cpu);
    push(m_hist[1], qMax(gpu, 0));
    push(m_hist[2], mem);
    push(m_hist[3], qMax(swap, 0));
    m_values = {
        {"cpu", cpu}, {"gpu", gpu}, {"mem", mem}, {"swap", swap},
        {"memText", tr("%1 of %2").arg(ferrix::memorySize(memory.used), ferrix::memorySize(memory.installed))},
        {"swapText", memory.swapTotal > 0 ? tr("%1 of %2").arg(ferrix::memorySize(memory.swapUsed), ferrix::memorySize(memory.swapTotal)) : QString()},
        {"cpuHist", toList(m_hist[0])}, {"gpuHist", toList(m_hist[1])}, {"memHist", toList(m_hist[2])}, {"swapHist", toList(m_hist[3])},
        {"net", m_hist[4].isEmpty() ? 0 : m_hist[4].last()}, {"netDown", qRound64(down)}, {"netUp", qRound64(up)},
        {"netText", QStringLiteral("↓ %1  ↑ %2").arg(rate(down), rate(up))}, {"netShort", QStringLiteral("↓%1").arg(shortRate(down))},
        {"netHist", toList(m_hist[4])}
    };
    emit changed();
}

// ---- privacy -------------------------------------------------------------------------

PrivacyMonitor::PrivacyMonitor(QObject *parent) : QObject(parent)
{
    m_values = {{"camera", false}, {"mic", false}, {"sound", false}, {"cameraBy", QStringList()}, {"micBy", QStringList()}, {"soundBy", QStringList()}};
    // What goes through PipeWire comes from the shell's PipeWire watch the
    // moment it changes (pwwatch.h); cameras opened directly, from who holds
    // /dev/video*, looked at again when one is opened or closed (inotify).
    // Whatever of the two can't be followed is looked at every 3 s, as before.
    PipeWireWatch *pw = PipeWireWatch::instance();
    connect(pw, &PipeWireWatch::changed, this, [this] {
        if (PipeWireWatch::instance()->live()) finish(m_cameraProcs, PipeWireWatch::instance()->objects());
    });
    connect(pw, &PipeWireWatch::liveChanged, this, &PrivacyMonitor::followMode);
    m_scanSoon.setSingleShot(true);
    m_scanSoon.setInterval(200);
    connect(&m_scanSoon, &QTimer::timeout, this, [this] {
        m_cameraProcs = cameraHolders();
        if (PipeWireWatch::instance()->live()) finish(m_cameraProcs, PipeWireWatch::instance()->objects());
    });
    watchCameras();
    m_timer.setInterval(3000);
    connect(&m_timer, &QTimer::timeout, this, &PrivacyMonitor::sample);
    followMode();
    QTimer::singleShot(1500, this, &PrivacyMonitor::sample);
}

void PrivacyMonitor::followMode()
{
    if (m_inotify >= 0 && PipeWireWatch::instance()->live()) {
        m_timer.stop();
        sample();
    } else if (!m_timer.isActive()) {
        m_timer.start();
    }
}

void PrivacyMonitor::watchCameras()
{
    m_inotify = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (m_inotify < 0) return;
    // Cameras that come later, and the access udev gives them a moment after
    if (inotify_add_watch(m_inotify, "/dev", IN_CREATE | IN_ATTRIB | IN_DELETE) < 0) {
        ::close(m_inotify);
        m_inotify = -1;
        return;
    }
    for (const QString &n : QDir(QStringLiteral("/dev")).entryList({QStringLiteral("video*")}, QDir::System))
        inotify_add_watch(m_inotify, QFile::encodeName(QStringLiteral("/dev/") + n).constData(), IN_OPEN | IN_CLOSE);
    auto *note = new QSocketNotifier(m_inotify, QSocketNotifier::Read, this);
    connect(note, &QSocketNotifier::activated, this, [this] {
        alignas(inotify_event) char buf[4096];
        bool look = false;
        ssize_t n;
        while ((n = ::read(m_inotify, buf, sizeof buf)) > 0) {
            for (const char *p = buf; p < buf + n;) {
                const auto *e = reinterpret_cast<const inotify_event *>(p);
                p += sizeof(inotify_event) + e->len;
                if (e->len == 0) { look = true; continue; }   // a camera was opened or closed (or went)
                const QByteArray name(e->name);                // the kernel ends it with zeros
                if (!name.startsWith("video")) continue;
                if (e->mask & (IN_CREATE | IN_ATTRIB))
                    inotify_add_watch(m_inotify, QByteArray("/dev/" + name).constData(), IN_OPEN | IN_CLOSE);
                look = true;
            }
        }
        if (look && !m_scanSoon.isActive()) m_scanSoon.start();
    });
}

QStringList PrivacyMonitor::cameraHolders() const
{
    // Cameras opened directly: this user's processes holding /dev/video*
    QStringList cams;
    const uid_t me = getuid();
    const QDir proc("/proc");
    for (const QString &pid : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!pid.at(0).isDigit()) continue;
        if (QFileInfo(proc.filePath(pid)).ownerId() != me) continue;
        const QDir fds(proc.filePath(pid + "/fd"));
        for (const QFileInfo &fd : fds.entryInfoList(QDir::System | QDir::NoDotAndDotDot)) {
            if (fd.symLinkTarget().startsWith("/dev/video")) {
                const QString comm = QString::fromLocal8Bit(slurp(proc.filePath(pid + "/comm"), 64)).trimmed();
                if (!comm.isEmpty() && !cams.contains(comm)) cams << comm;
                break;
            }
        }
    }
    return cams;
}

void PrivacyMonitor::sample()
{
    if (m_dump) return;   // the last look hasn't finished
    const QStringList cams = m_cameraProcs = cameraHolders();
    if (PipeWireWatch::instance()->live()) { finish(cams, PipeWireWatch::instance()->objects()); return; }
    static const QString pwDump = QStandardPaths::findExecutable("pw-dump");
    if (pwDump.isEmpty()) { finish(cams, {}); return; }
    m_dump = new QProcess(this);
    connect(m_dump, &QProcess::finished, this, [this, cams](int, QProcess::ExitStatus) {
        const QByteArray out = m_dump->readAllStandardOutput();
        m_dump->deleteLater();
        m_dump = nullptr;
        finish(cams, QJsonDocument::fromJson(out).array());
    });
    connect(m_dump, &QProcess::errorOccurred, this, [this, cams](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart || !m_dump) return;
        m_dump->deleteLater();
        m_dump = nullptr;
        finish(cams, {});
    });
    m_dump->start(pwDump, {"-N"});
}

void PrivacyMonitor::finish(const QStringList &cameraProcs, const QJsonArray &objects)
{
    QStringList cams;
    QStringList mics;
    QStringList sounds;
    // PipeWire itself holds the camera for apps that use it through PipeWire;
    // those show up as video capture streams below.
    for (const QString &c : cameraProcs)
        if (c != "pipewire" && c != "wireplumber") cams << c;
    // What feeds each capture stream. A screen share is a picture an app makes
    // (the screen-sharing portal's stream), not a camera; recording the sound
    // apps play takes a speaker's monitor, not a microphone. So a stream
    // counts when a device feeds it, or when its links aren't known.
    QHash<int, QString> classOf;    // node → media.class
    QSet<int> appPictures;          // video nodes an app makes, not a device
    QMultiHash<int, int> feeds;     // capture node → the nodes feeding it
    for (const QJsonValue &v : objects) {
        const QJsonObject o = v.toObject();
        const QString type = o.value("type").toString();
        const QJsonObject info = o.value("info").toObject();
        if (type == "PipeWire:Interface:Link") {
            feeds.insert(info.value("input-node-id").toInt(), info.value("output-node-id").toInt());
        } else if (type == "PipeWire:Interface:Node") {
            const QJsonObject props = info.value("props").toObject();
            const QString cls = props.value("media.class").toString();
            classOf.insert(o.value("id").toInt(), cls);
            if (cls.contains("Video") && !props.contains("device.id")
                && (props.contains("application.name") || props.contains("application.process.binary")))
                appPictures.insert(o.value("id").toInt());
        }
    }
    auto fromCamera = [&](int node) {
        const QList<int> from = feeds.values(node);
        return from.isEmpty() || std::any_of(from.cbegin(), from.cend(), [&](int n) { return !appPictures.contains(n); });
    };
    // Recording what the computer plays: a capture stream fed by a speaker's
    // monitor (Ferrix Recorder's "computer sound", a call app recording both
    // sides). Not a microphone, but just as private, so it gets its own words.
    auto fromSpeakers = [&](int node) {
        const QList<int> from = feeds.values(node);
        return std::any_of(from.cbegin(), from.cend(), [&](int n) { return classOf.value(n).startsWith("Audio/Sink"); });
    };
    auto fromMicrophone = [&](int node) {
        const QList<int> from = feeds.values(node);
        return from.isEmpty() || std::any_of(from.cbegin(), from.cend(), [&](int n) {
            const QString c = classOf.value(n);
            return c.startsWith("Audio/Source") || c.startsWith("Audio/Duplex");
        });
    };
    for (const QJsonValue &v : objects) {
        const QJsonObject o = v.toObject();
        if (o.value("type").toString() != "PipeWire:Interface:Node") continue;
        const QJsonObject info = o.value("info").toObject();
        if (info.value("state").toString() != "running") continue;
        const QJsonObject props = info.value("props").toObject();
        const QString cls = props.value("media.class").toString();
        QString who = props.value("application.name").toString();
        if (who.isEmpty()) who = props.value("application.process.binary").toString();
        if (who.isEmpty()) continue;   // PipeWire's own nodes, not an app
        const int id = o.value("id").toInt();
        if (cls == "Stream/Input/Audio" && fromMicrophone(id) && !mics.contains(who)) mics << who;
        if (cls == "Stream/Input/Audio" && fromSpeakers(id) && !sounds.contains(who)) sounds << who;
        if (cls == "Stream/Input/Video" && fromCamera(id) && !cams.contains(who)) cams << who;
    }
    if (cams.isEmpty() && cameraProcs.contains("pipewire")) cams << QString();   // in use, by whom unknown
    const QVariantMap next{{"camera", !cams.isEmpty()}, {"mic", !mics.isEmpty()}, {"sound", !sounds.isEmpty()},
                           {"cameraBy", cams}, {"micBy", mics}, {"soundBy", sounds}};
    if (next != m_values) { m_values = next; emit changed(); }
}
