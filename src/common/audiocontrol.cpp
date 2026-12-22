#include "audiocontrol.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QtEndian>

#include <sys/prctl.h>
#include <cmath>
#include <csignal>

namespace {
// The app's own name ("Control Panel"), for the streams it opens
QString appName()
{
    QString n = QGuiApplication::applicationDisplayName();
    if (n.isEmpty()) n = QCoreApplication::applicationName();
    return n.remove(u'"');
}

QString kindOf(const QString &name, const QJsonObject &props, bool input)
{
    if (props.value(QLatin1String("device.api")).toString() == QLatin1String("bluez5") || name.startsWith(QLatin1String("bluez_"))) return QStringLiteral("bluetooth");
    if (name.contains(QLatin1String("hdmi")) || name.contains(QLatin1String("displayport"))) return QStringLiteral("hdmi");
    if (name.contains(QLatin1String(".usb-")) || name.contains(QLatin1String("usb"))) return QStringLiteral("usb");
    if (name.contains(QLatin1String("headphone")) || name.contains(QLatin1String("headset"))) return QStringLiteral("headphones");
    return input ? QStringLiteral("mic") : QStringLiteral("speakers");
}

// PipeWire keeps linear volumes; people (and wpctl) use the cubic scale
int percentOf(const QJsonArray &channels)
{
    if (channels.isEmpty()) return 0;
    double sum = 0;
    for (const QJsonValue &c : channels) sum += c.toDouble();
    return int(std::lround(std::cbrt(sum / channels.size()) * 100));
}

double balanceOf(const QJsonArray &channels)
{
    if (channels.size() != 2) return 0;
    const double l = channels.at(0).toDouble(), r = channels.at(1).toDouble(), m = std::max(l, r);
    return m <= 0 ? 0 : (r - l) / m;
}

void run(QObject *ctx, const QString &program, const QStringList &args, std::function<void()> then = {})
{
    auto *p = new QProcess(ctx);
    QObject::connect(p, &QProcess::finished, ctx, [p, then] { p->deleteLater(); if (then) then(); });
    p->start(program, args);
}

// The objects the lists are made from; pw-dump's others (clients, ports,
// links…) come and go with every stream and change nothing here
bool wanted(const QJsonObject &o)
{
    const QString type = o.value(QLatin1String("type")).toString();
    return type == QLatin1String("PipeWire:Interface:Node") || type == QLatin1String("PipeWire:Interface:Device")
        || type == QLatin1String("PipeWire:Interface:Metadata");
}

// pw-dump -m tells only a metadata object's keys that changed (a removed one
// with a null value): laid over the ones it told before
QJsonObject mergedMetadata(const QJsonObject &before, const QJsonObject &now)
{
    QJsonArray entries = before.value(QLatin1String("metadata")).toArray();
    for (const QJsonValue &v : now.value(QLatin1String("metadata")).toArray()) {
        const QJsonObject e = v.toObject();
        for (qsizetype i = entries.size() - 1; i >= 0; --i) {
            const QJsonObject old = entries.at(i).toObject();
            if (old.value(QLatin1String("subject")) == e.value(QLatin1String("subject")) && old.value(QLatin1String("key")) == e.value(QLatin1String("key")))
                entries.removeAt(i);
        }
        if (!e.value(QLatin1String("value")).isNull()) entries.append(e);
    }
    QJsonObject out = now;
    out.insert(QLatin1String("metadata"), entries);
    return out;
}

// A picture of a busy desktop is a few hundred KB; far past that without an
// end, it isn't pw-dump any more
constexpr qsizetype kMaxArray = 32 << 20;
}   // namespace

AudioControl::AudioControl(QObject *parent) : QObject(parent)
{
    // Changes close together (a volume dragged) are read once
    m_soon.setSingleShot(true);
    m_soon.setInterval(100);
    connect(&m_soon, &QTimer::timeout, this, [this] {
        QJsonArray all;
        for (const QJsonObject &o : std::as_const(m_objects)) all.append(o);
        read(all);
    });
    connect(&m_meter, &QProcess::readyReadStandardOutput, this, &AudioControl::readMeter);
    refresh();
}

AudioControl::~AudioControl()
{
    stopMeter();
    stopMonitor();
    if (!m_testFile.isEmpty()) QFile::remove(m_testFile);
}

void AudioControl::setWatching(bool on)
{
    if (on == m_watching) return;
    m_watching = on;
    if (on) {
        m_restarts = 0;
        startMonitor();
    } else {
        stopMonitor();
    }
    emit changed();
}

// ---- following PipeWire while watching ---------------------------------------
// One `pw-dump -m -N` that stays running and prints what changes, in place of
// a pw-dump every second: each of those was a PipeWire client coming and
// going, which woke PipeWire and WirePlumber too.

void AudioControl::startMonitor()
{
    if (m_monitor || !m_watching) return;
    static const QString pwDump = QStandardPaths::findExecutable(QStringLiteral("pw-dump"));
    if (pwDump.isEmpty()) return;   // no PipeWire tools: the lists as read at the start
    m_monitorBuffer.clear();
    m_monitorFirst = true;
    m_monitor = new QProcess(this);
    m_monitor->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    // Goes when this app goes, even when it's killed
    m_monitor->setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGTERM); });
    connect(m_monitor, &QProcess::readyReadStandardOutput, this, &AudioControl::readMonitor);
    connect(m_monitor, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        // Never started (finished won't come): the lists as one-off reads make them
        if (e != QProcess::FailedToStart || !m_monitor) return;
        m_monitor->deleteLater();
        m_monitor = nullptr;
    });
    connect(m_monitor, &QProcess::finished, this, [this] {
        // PipeWire restarted (or isn't up yet): start again soon, then less often
        m_monitor->deleteLater();
        m_monitor = nullptr;
        m_live = false;
        if (!m_watching) return;
        QTimer::singleShot(qMin(30000, 2000 * (1 << qMin(m_restarts++, 4))), this, &AudioControl::startMonitor);
    });
    m_monitor->start(pwDump, {QStringLiteral("-m"), QStringLiteral("-N")});
}

void AudioControl::stopMonitor()
{
    m_soon.stop();
    m_live = false;
    m_objects.clear();
    if (!m_monitor) return;
    m_monitor->disconnect(this);
    m_monitor->kill();
    m_monitor->waitForFinished(1000);
    m_monitor->deleteLater();
    m_monitor = nullptr;
}

void AudioControl::readMonitor()
{
    m_monitorBuffer += m_monitor->readAllStandardOutput();
    // One array a change, its brackets alone on their lines at the start
    // (everything inside is indented, and JSON strings hold no newlines)
    qsizetype end;
    while ((end = m_monitorBuffer.indexOf("\n]\n")) >= 0) {
        const QByteArray array = m_monitorBuffer.left(end + 2);
        m_monitorBuffer.remove(0, end + 3);
        if (!takeMonitor(array, m_monitorFirst)) {
            // Out of step with pw-dump: start again from a whole picture
            m_monitorBuffer.clear();
            m_monitor->kill();
            return;
        }
        m_monitorFirst = false;
    }
    if (m_monitorBuffer.size() > kMaxArray) {
        m_monitorBuffer.clear();
        m_monitor->kill();
    }
}

bool AudioControl::takeMonitor(const QByteArray &array, bool first)
{
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(array, &error);
    if (error.error != QJsonParseError::NoError || !doc.isArray()) return false;
    bool mattered = first;
    if (first) m_objects.clear();
    for (const QJsonValue &v : doc.array()) {
        const QJsonObject o = v.toObject();
        const int id = o.value(QLatin1String("id")).toInt(-1);
        if (id < 0) continue;
        if (o.contains(QLatin1String("info")) && o.value(QLatin1String("info")).isNull()) {
            // Gone
            mattered = m_objects.remove(id) > 0 || mattered;
            continue;
        }
        if (!wanted(o)) continue;
        const auto it = m_objects.constFind(id);
        const bool metadata = o.value(QLatin1String("type")).toString() == QLatin1String("PipeWire:Interface:Metadata");
        m_objects.insert(id, metadata && !first && it != m_objects.cend() ? mergedMetadata(*it, o) : o);
        mattered = true;
    }
    if (first) {
        m_restarts = 0;
        m_live = true;
    }
    if (mattered && !m_soon.isActive()) m_soon.start();
    return true;
}

void AudioControl::refresh()
{
    if (m_live) return;   // the running pw-dump tells of every change
    if (m_dump) return;   // one at a time
    m_dump = new QProcess(this);
    connect(m_dump, &QProcess::finished, this, [this] {
        const QByteArray out = m_dump->readAllStandardOutput();
        m_dump->deleteLater();
        m_dump = nullptr;
        read(out);
    });
    m_dump->start(QStringLiteral("pw-dump"), {});
}

void AudioControl::read(const QByteArray &json)
{
    read(QJsonDocument::fromJson(json).array());
}

void AudioControl::read(const QJsonArray &all)
{
    for (const QJsonValue &v : all) {
        const QJsonObject o = v.toObject();
        if (o.value(QLatin1String("type")).toString() != QLatin1String("PipeWire:Interface:Metadata")) continue;
        if (o.value(QLatin1String("props")).toObject().value(QLatin1String("metadata.name")).toString() != QLatin1String("default")) continue;
        for (const QJsonValue &e : o.value(QLatin1String("metadata")).toArray()) {
            const QJsonObject m = e.toObject();
            const QString key = m.value(QLatin1String("key")).toString();
            QJsonObject value = m.value(QLatin1String("value")).toObject();
            if (value.isEmpty()) value = QJsonDocument::fromJson(m.value(QLatin1String("value")).toString().toUtf8()).object();
            if (key == QLatin1String("default.audio.sink")) m_defaultSink = value.value(QLatin1String("name")).toString();
            if (key == QLatin1String("default.audio.source")) m_defaultSource = value.value(QLatin1String("name")).toString();
        }
    }
    // A sound card keeps the volume of each output and input on its "route"
    // (the card's own mixer), not on the node: "deviceId/cardDevice" → route
    QHash<QString, QJsonObject> routes;
    for (const QJsonValue &v : all) {
        const QJsonObject o = v.toObject();
        if (o.value(QLatin1String("type")).toString() != QLatin1String("PipeWire:Interface:Device")) continue;
        const int dev = o.value(QLatin1String("id")).toInt();
        for (const QJsonValue &r : o.value(QLatin1String("info")).toObject().value(QLatin1String("params")).toObject().value(QLatin1String("Route")).toArray()) {
            const QJsonObject route = r.toObject();
            routes.insert(QStringLiteral("%1/%2").arg(dev).arg(route.value(QLatin1String("device")).toInt()), route);
        }
    }
    QVariantList outs, ins, apps;
    for (const QJsonValue &v : all) {
        const QJsonObject o = v.toObject();
        if (o.value(QLatin1String("type")).toString() != QLatin1String("PipeWire:Interface:Node")) continue;
        const QJsonObject info = o.value(QLatin1String("info")).toObject();
        const QJsonObject props = info.value(QLatin1String("props")).toObject();
        const QString cls = props.value(QLatin1String("media.class")).toString();
        const QJsonArray params = info.value(QLatin1String("params")).toObject().value(QLatin1String("Props")).toArray();
        const QJsonObject p0 = params.isEmpty() ? QJsonObject() : params.first().toObject();
        QJsonArray channels = p0.value(QLatin1String("channelVolumes")).toArray();
        bool muted = p0.value(QLatin1String("mute")).toBool();
        QVariantMap route;
        if (props.contains(QLatin1String("device.id")) && props.contains(QLatin1String("card.profile.device"))) {
            const int dev = props.value(QLatin1String("device.id")).toInt();
            const QJsonObject r = routes.value(QStringLiteral("%1/%2").arg(dev).arg(props.value(QLatin1String("card.profile.device")).toInt()));
            const QJsonObject rp = r.value(QLatin1String("props")).toObject();
            if (rp.contains(QLatin1String("channelVolumes"))) {
                channels = rp.value(QLatin1String("channelVolumes")).toArray();
                muted = rp.value(QLatin1String("mute")).toBool();
                route = {{"device", dev}, {"index", r.value(QLatin1String("index")).toInt()}, {"cardDevice", r.value(QLatin1String("device")).toInt()}};
            }
        }
        const int id = o.value(QLatin1String("id")).toInt();
        const QString name = props.value(QLatin1String("node.name")).toString();
        const QString desc = props.value(QLatin1String("node.description")).toString(props.value(QLatin1String("node.nick")).toString(name));
        if (cls == QLatin1String("Audio/Sink")) {
            outs << QVariantMap{{"id", id}, {"name", name}, {"desc", desc}, {"kind", kindOf(name, props, false)}, {"current", name == m_defaultSink},
                                {"volume", percentOf(channels)}, {"muted", muted}, {"balance", balanceOf(channels)}, {"route", route},
                                // Bluetooth: how the sound goes out (aac, ldac, sbc…) and to which address
                                {"codec", props.value(QLatin1String("api.bluez5.codec")).toString()}, {"address", props.value(QLatin1String("api.bluez5.address")).toString()}};
        } else if (cls == QLatin1String("Audio/Source") && !name.endsWith(QLatin1String(".monitor"))) {
            ins << QVariantMap{{"id", id}, {"name", name}, {"desc", desc}, {"kind", kindOf(name, props, true)}, {"current", name == m_defaultSource},
                               {"volume", percentOf(channels)}, {"muted", muted}};
        } else if (cls == QLatin1String("Stream/Output/Audio")) {
            QString app = props.value(QLatin1String("application.name")).toString();
            if (app.isEmpty()) app = props.value(QLatin1String("media.name")).toString(desc);
            apps << QVariantMap{{"id", id}, {"name", app}, {"app", props.value(QLatin1String("application.id")).toString(props.value(QLatin1String("pipewire.access.portal.app_id")).toString())},
                                {"volume", percentOf(channels)}, {"muted", muted}};
        }
    }
    // The one in use first
    auto inUseFirst = [](const QVariant &a, const QVariant &b) { return a.toMap().value(QStringLiteral("current")).toBool() && !b.toMap().value(QStringLiteral("current")).toBool(); };
    std::stable_sort(outs.begin(), outs.end(), inUseFirst);
    std::stable_sort(ins.begin(), ins.end(), inUseFirst);
    if (outs != m_outputs || ins != m_inputs || apps != m_apps) {
        m_outputs = outs;
        m_inputs = ins;
        m_apps = apps;
        emit changed();
    }
}

QVariantMap AudioControl::output() const
{
    for (const QVariant &v : m_outputs) if (v.toMap().value(QStringLiteral("current")).toBool()) return v.toMap();
    return m_outputs.isEmpty() ? QVariantMap() : m_outputs.first().toMap();
}

QVariantMap AudioControl::input() const
{
    for (const QVariant &v : m_inputs) if (v.toMap().value(QStringLiteral("current")).toBool()) return v.toMap();
    return m_inputs.isEmpty() ? QVariantMap() : m_inputs.first().toMap();
}

void AudioControl::setDefault(int id)
{
    run(this, QStringLiteral("wpctl"), {QStringLiteral("set-default"), QString::number(id)}, [this] {
        refresh();
        // The meter listens to the input in use
        if (m_meter.state() != QProcess::NotRunning) { stopMeter(); startMeter(); }
    });
}

void AudioControl::setVolume(int id, int percent)
{
    run(this, QStringLiteral("wpctl"), {QStringLiteral("set-volume"), QString::number(id), QString::number(qBound(0, percent, 150) / 100.0, 'f', 2)},
        [this] { refresh(); });
}

void AudioControl::setMuted(int id, bool muted)
{
    run(this, QStringLiteral("wpctl"), {QStringLiteral("set-mute"), QString::number(id), muted ? QStringLiteral("1") : QStringLiteral("0")}, [this] { refresh(); });
}

void AudioControl::setBalance(int id, double balance)
{
    for (const QVariant &v : m_outputs) {
        const QVariantMap o = v.toMap();
        if (o.value(QStringLiteral("id")).toInt() != id) continue;
        const double cubic = o.value(QStringLiteral("volume")).toInt() / 100.0;
        const double lin = cubic * cubic * cubic;
        const double b = qBound(-1.0, balance, 1.0);
        const double l = lin * (b > 0 ? 1 - b : 1), r = lin * (b < 0 ? 1 + b : 1);
        // A card's output: on its route, as WirePlumber keeps it; else on the node
        const QVariantMap route = o.value(QStringLiteral("route")).toMap();
        if (!route.isEmpty())
            run(this, QStringLiteral("pw-cli"), {QStringLiteral("set-param"), route.value(QStringLiteral("device")).toString(), QStringLiteral("Route"),
                                                 QStringLiteral("{ index: %1, device: %2, props: { mute: %3, channelVolumes: [ %4, %5 ] }, save: true }")
                                                     .arg(route.value(QStringLiteral("index")).toInt()).arg(route.value(QStringLiteral("cardDevice")).toInt())
                                                     .arg(o.value(QStringLiteral("muted")).toBool() ? QStringLiteral("true") : QStringLiteral("false"))
                                                     .arg(l, 0, 'f', 6).arg(r, 0, 'f', 6)},
                [this] { refresh(); });
        else
            run(this, QStringLiteral("pw-cli"), {QStringLiteral("set-param"), QString::number(id), QStringLiteral("Props"),
                                                 QStringLiteral("{ channelVolumes: [ %1, %2 ] }").arg(l, 0, 'f', 6).arg(r, 0, 'f', 6)},
                [this] { refresh(); });
        return;
    }
}

// ---- the level meter ---------------------------------------------------------

void AudioControl::startMeter()
{
    if (m_meter.state() != QProcess::NotRunning) return;
    const QString target = input().value(QStringLiteral("name")).toString();
    QStringList args{QStringLiteral("--raw"), QStringLiteral("--rate"), QStringLiteral("16000"), QStringLiteral("--channels"), QStringLiteral("1"),
                     QStringLiteral("--format"), QStringLiteral("s16"),
                     // Named for the app, so the top bar's microphone light says who listens
                     QStringLiteral("-P"), QStringLiteral("{ application.name = \"%1\" media.name = \"Microphone level\" }").arg(appName())};
    if (!target.isEmpty()) args << QStringLiteral("--target") << target;
    args << QStringLiteral("-");
    m_meter.start(QStringLiteral("pw-record"), args);
}

void AudioControl::stopMeter()
{
    if (m_meter.state() == QProcess::NotRunning) return;
    m_meter.terminate();
    if (!m_meter.waitForFinished(1000)) m_meter.kill();
    m_level = 0;
    emit levelChanged();
}

void AudioControl::readMeter()
{
    const QByteArray data = m_meter.readAllStandardOutput();
    int peak = 0;
    for (int i = 0; i + 1 < data.size(); i += 2) peak = std::max(peak, std::abs(int(qFromLittleEndian<qint16>(data.constData() + i))));
    // On a decibel scale: −60 dB is empty, 0 dB is full
    const double db = peak > 0 ? 20 * std::log10(peak / 32768.0) : -96;
    const double level = qBound(0.0, (db + 60) / 60, 1.0);
    // Falls back slowly, rises at once
    m_level = level > m_level ? level : m_level * 0.85 + level * 0.15;
    emit levelChanged();
}

// ---- a test sound --------------------------------------------------------------

void AudioControl::testSound()
{
    // Two soft notes, made here (no sound files needed): a WAV in the runtime folder
    if (m_testFile.isEmpty()) {
        const int rate = 48000, n = rate * 7 / 10;
        QByteArray pcm(n * 2 * 2, '\0');
        for (int i = 0; i < n; ++i) {
            const double t = double(i) / rate;
            const double f = t < 0.3 ? 660.0 : 880.0;
            const double tt = t < 0.3 ? t : t - 0.3, len = t < 0.3 ? 0.3 : 0.4;
            const double env = std::min(1.0, tt / 0.01) * std::max(0.0, 1 - tt / len);
            const qint16 s = qint16(std::sin(2 * M_PI * f * t) * env * 0.25 * 32767);
            qToLittleEndian<qint16>(s, pcm.data() + i * 4);
            qToLittleEndian<qint16>(s, pcm.data() + i * 4 + 2);
        }
        QByteArray wav = "RIFF";
        auto u32 = [&wav](quint32 v) { char b[4]; qToLittleEndian<quint32>(v, b); wav.append(b, 4); };
        auto u16 = [&wav](quint16 v) { char b[2]; qToLittleEndian<quint16>(v, b); wav.append(b, 2); };
        u32(36 + pcm.size()); wav += "WAVEfmt "; u32(16); u16(1); u16(2); u32(rate); u32(rate * 4); u16(4); u16(16);
        wav += "data"; u32(pcm.size()); wav += pcm;
        m_testFile = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/zirah-test-sound.wav");
        QFile f(m_testFile);
        if (!f.open(QIODevice::WriteOnly)) return;
        f.write(wav);
    }
    QStringList args;
    const QString target = output().value(QStringLiteral("name")).toString();
    if (!target.isEmpty()) args << QStringLiteral("--target") << target;
    args << QStringLiteral("-P") << QStringLiteral("{ application.name = \"%1\" media.name = \"Test sound\" }").arg(appName());
    args << m_testFile;
    run(this, QStringLiteral("pw-play"), args);
}
