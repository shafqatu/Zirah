#include "recorder.h"

#include "capture.h"
#include "edits.h"
#include "library.h"
#include "media.h"
#include "sources.h"
#include "tags.h"
#include "trash.h"
#include "writer.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusArgument>
#include <QDBusReply>
#include <QDBusVariant>
#include <unistd.h>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSaveFile>
#include <QtConcurrent/QtConcurrentRun>

#include <cmath>
#include <condition_variable>
#include <deque>
#include <thread>

namespace Rec
{
// The encoder's own thread: samples come in a queue from PipeWire's thread
// and go into the FileWriter, so encoding never holds up the capture
class EncodeWorker
{
  public:
    ~EncodeWorker()
    {
        close();
        if (m_thread.joinable()) m_thread.join();
    }

    bool open(const QString &path, const WriterOptions &o, QString *error)
    {
        m_channels = o.channels;
        if (!m_writer.open(path, o)) {
            *error = m_writer.error();
            return false;
        }
        m_thread = std::thread([this] { run(); });
        return true;
    }

    void push(const float *x, int frames)
    {
        std::lock_guard<std::mutex> l(m_m);
        m_q.emplace_back(x, x + size_t(frames) * m_channels);
        m_cv.notify_one();
    }

    // Everything queued written, the file ended and closed
    bool finish(QString *error)
    {
        close();
        if (m_thread.joinable()) m_thread.join();
        if (failed) {
            *error = m_error;
            m_writer.abandon();
            return false;
        }
        if (!m_writer.finish()) {
            *error = m_writer.error();
            return false;
        }
        return true;
    }

    std::atomic<qint64> bytes{0};
    std::atomic<bool> failed{false};
    QString errorText() const { return failed ? m_error : QString(); }

  private:
    void close()
    {
        std::lock_guard<std::mutex> l(m_m);
        m_closed = true;
        m_cv.notify_one();
    }

    void run()
    {
        for (;;) {
            std::vector<float> block;
            {
                std::unique_lock<std::mutex> l(m_m);
                m_cv.wait(l, [this] { return !m_q.empty() || m_closed; });
                if (m_q.empty()) return;
                block = std::move(m_q.front());
                m_q.pop_front();
            }
            if (failed) continue;
            if (!m_writer.write(block.data(), qint64(block.size() / size_t(m_channels)))) {
                m_error = m_writer.error();
                failed = true;
            }
            bytes = m_writer.bytes();
        }
    }

    FileWriter m_writer;
    int m_channels = 1;
    std::thread m_thread;
    std::mutex m_m;
    std::condition_variable m_cv;
    std::deque<std::vector<float>> m_q;
    bool m_closed = false;
    QString m_error;
};

namespace
{
float gainOf(double db)
{
    return float(std::pow(10.0, db / 20.0));
}

QVariantList silentMeter(int channels)
{
    QVariantList l;
    for (int c = 0; c < channels; ++c) l << -90.0;
    return l;
}

QString sidecarFor(const QString &part)
{
    QString p = part;
    if (p.endsWith(QLatin1String(".part"))) p.chop(5);
    return p + QStringLiteral(".json");
}
}

Recorder::Recorder(QObject *parent) : QObject(parent)
{
    m_countdownTimer.setInterval(1000);
    connect(&m_countdownTimer, &QTimer::timeout, this, [this] {
        if (--m_countdownLeft <= 0) {
            m_countdownTimer.stop();
            begin();
        } else {
            emit stateChanged();
        }
    });
    m_tick.setInterval(100);
    connect(&m_tick, &QTimer::timeout, this, &Recorder::tick);
    // The lock screen: logind tells this session (loginctl lock-session, the
    // idle timer); the session's object found once by this process
    QDBusConnection system = QDBusConnection::systemBus();
    if (system.isConnected()) {
        QDBusMessage ask = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
                                                          QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("GetSessionByPID"));
        ask << quint32(::getpid());
        const QDBusReply<QDBusObjectPath> byPid = system.call(ask, QDBus::Block, 2000);
        QString path = byPid.isValid() ? byPid.value().path() : QString();
        if (path.isEmpty()) {
            // Started as an app service (app.slice), outside the session's own
            // scope: the session on the screen is the user's "Display" one
            QDBusMessage user = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
                                                               QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("GetUser"));
            user << quint32(::getuid());
            const QDBusReply<QDBusObjectPath> userPath = system.call(user, QDBus::Block, 2000);
            if (userPath.isValid()) {
                QDBusMessage get = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), userPath.value().path(),
                                                                  QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
                get << QStringLiteral("org.freedesktop.login1.User") << QStringLiteral("Display");
                const QDBusMessage r = system.call(get, QDBus::Block, 2000);
                if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
                    // (so): the session's id and object
                    const QDBusArgument arg = r.arguments().first().value<QDBusVariant>().variant().value<QDBusArgument>();
                    QString id;
                    QDBusObjectPath obj;
                    arg.beginStructure();
                    arg >> id >> obj;
                    arg.endStructure();
                    path = obj.path();
                }
            }
        }
        if (!path.isEmpty() && path != QLatin1String("/"))
            system.connect(QStringLiteral("org.freedesktop.login1"), path, QStringLiteral("org.freedesktop.login1.Session"),
                           QStringLiteral("Lock"), this, SLOT(sessionLocked()));
    }
    m_clipHold.setSingleShot(true);
    m_clipHold.setInterval(1500);
    connect(&m_clipHold, &QTimer::timeout, this, [this] {
        m_clipping = false;
        emit meterChanged();
    });
    m_peakDb = m_rmsDb = silentMeter(1);
    load();
    connect(Sources::instance(), &Sources::changed, this, &Recorder::settingsChanged);
    findLeftovers();
}

Recorder::~Recorder()
{
    stopCapture();
}

Recorder *Recorder::instance()
{
    static Recorder *one = new Recorder;
    return one;
}

Recorder *Recorder::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(instance(), QJSEngine::CppOwnership);
    return instance();
}

// ---- settings (~/.config/zirah/recorder.json) ---------------------------------------------------

void Recorder::load()
{
    QFile f(settingsFile());
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    m_quality = o.value("quality").toString(m_quality);
    m_kind = o.value("kind").toString(m_kind);
    m_input = o.value("input").toString();
    m_inputGainDb = std::clamp(o.value("inputGainDb").toDouble(), -20.0, 20.0);
    m_computerGainDb = std::clamp(o.value("computerGainDb").toDouble(), -20.0, 20.0);
    m_countdown = o.value("countdown").toBool(false);
    m_monitor = o.value("monitor").toBool(false);
    m_keepOnLock = o.value("keepOnLock").toBool(true);
    m_computerAlways = o.value("computerSoundAlways").toBool(false);
    const QString mode = o.value("mode").toString(QStringLiteral("input"));
    // The computer's sound again only if that was allowed for always
    m_mode = (mode == QLatin1String("input") || m_computerAlways) ? mode : QStringLiteral("input");
}

void Recorder::save()
{
    QDir().mkpath(QFileInfo(settingsFile()).absolutePath());
    QSaveFile f(settingsFile());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{"quality", m_quality}, {"kind", m_kind}, {"mode", m_mode}, {"input", m_input},
                                      {"inputGainDb", m_inputGainDb}, {"computerGainDb", m_computerGainDb},
                                      {"countdown", m_countdown}, {"monitor", m_monitor}, {"keepOnLock", m_keepOnLock},
                                      {"computerSoundAlways", m_computerAlways}}).toJson());
    f.commit();
}

bool Recorder::allowedComputer() const
{
    return m_computerAlways || m_computerThisTime;
}

void Recorder::setMode(const QString &mode)
{
    static const QStringList modes = {"input", "computer", "both"};
    if (!modes.contains(mode) || busy()) return;
    if (mode != QLatin1String("input") && !allowedComputer()) {
        // Ask first: the card answers through answerConsent
        m_consentFor = mode;
        emit consentChanged();
        return;
    }
    if (mode == m_mode) return;
    m_mode = mode;
    save();
    emit settingsChanged();
    restartListening();
}

void Recorder::answerConsent(bool allow, bool always)
{
    const QString wanted = m_consentFor;
    m_consentFor.clear();
    emit consentChanged();
    if (!allow) {
        setMode(QStringLiteral("input"));
        return;
    }
    m_computerThisTime = true;
    if (always && !m_computerAlways) {
        m_computerAlways = true;
        save();
    }
    setMode(wanted);
}

void Recorder::setInput(const QString &name)
{
    if (name == m_input || busy()) return;
    m_input = name;
    save();
    emit settingsChanged();
    restartListening();
}

void Recorder::setInputGainDb(double db)
{
    db = std::clamp(db, -20.0, 20.0);
    if (qFuzzyCompare(db, m_inputGainDb)) return;
    m_inputGainDb = db;
    if (m_capture && m_mode != QLatin1String("computer")) m_capture->setGain(0, gainOf(db));
    save();
    emit settingsChanged();
}

void Recorder::setComputerGainDb(double db)
{
    db = std::clamp(db, -20.0, 20.0);
    if (qFuzzyCompare(db, m_computerGainDb)) return;
    m_computerGainDb = db;
    if (m_capture) m_capture->setGain(m_mode == QLatin1String("both") ? 1 : 0, gainOf(db));
    save();
    emit settingsChanged();
}

void Recorder::setQuality(const QString &q)
{
    static const QStringList all = {"voice", "smallest", "music", "lossless"};
    if (!all.contains(q) || q == m_quality || busy()) return;
    m_quality = q;
    // Lossless isn't an Opus or M4A thing: the file kind follows
    if (q == QLatin1String("lossless") && (m_kind == QLatin1String("opus") || m_kind == QLatin1String("m4a"))) m_kind = QStringLiteral("flac");
    if (q != QLatin1String("lossless") && (m_kind == QLatin1String("flac") || m_kind == QLatin1String("wav"))) m_kind = QStringLiteral("opus");
    save();
    emit settingsChanged();
    restartListening();
}

void Recorder::setKind(const QString &k)
{
    static const QStringList all = {"opus", "m4a", "flac", "wav"};
    if (!all.contains(k) || k == m_kind || busy()) return;
    m_kind = k;
    if ((k == QLatin1String("flac") || k == QLatin1String("wav"))) m_quality = QStringLiteral("lossless");
    else if (m_quality == QLatin1String("lossless")) m_quality = QString::fromLatin1(k == QLatin1String("m4a") ? "music" : "voice");
    save();
    emit settingsChanged();
    restartListening();
}

QString Recorder::preset() const
{
    return presetFor(m_quality, m_kind).id;
}

QString Recorder::presetLabel() const
{
    const Preset &p = presetFor(m_quality, m_kind);
    switch (p.codec) {
    case Preset::Opus: return tr("%1 · Opus %2 kbit/s").arg(p.name).arg(p.bitrate / 1000);
    case Preset::Flac: return tr("Lossless · FLAC");
    case Preset::Aac: return p.channels == 1 ? tr("M4A · AAC %1 kbit/s").arg(p.bitrate / 1000) : tr("M4A · AAC %1 kbit/s a channel").arg(p.bitrate / 1000);
    case Preset::Pcm: return tr("WAV · %1-bit").arg(recordBits());
    }
    return p.name;
}

void Recorder::setCountdown(bool on)
{
    if (on == m_countdown) return;
    m_countdown = on;
    save();
    emit settingsChanged();
}

void Recorder::setMonitor(bool on)
{
    if (on == m_monitor) return;
    m_monitor = on;
    if (m_capture) m_capture->setMonitor(on);
    save();
    emit settingsChanged();
}

void Recorder::setKeepOnLock(bool on)
{
    if (on == m_keepOnLock) return;
    m_keepOnLock = on;
    save();
    emit settingsChanged();
}

void Recorder::setComputerSoundAlways(bool on)
{
    if (on == m_computerAlways) return;
    m_computerAlways = on;
    if (!on && m_mode != QLatin1String("input") && !m_computerThisTime && !busy()) m_mode = QStringLiteral("input");
    save();
    emit settingsChanged();
}

QString Recorder::sourceLabel() const
{
    const QVariantMap in = Sources::instance()->input(m_input);
    const QString mic = in.isEmpty() ? tr("Microphone") : in.value("label").toString();
    if (m_mode == QLatin1String("computer")) return tr("This computer's sound");
    if (m_mode == QLatin1String("both")) return tr("%1 + this computer's sound").arg(mic);
    return mic;
}

int Recorder::recordChannels() const
{
    const Preset &p = presetFor(m_quality, m_kind);
    if (p.channels > 0) return p.channels;
    if (m_mode != QLatin1String("input")) return 2;
    const QVariantMap in = Sources::instance()->input(m_input);
    return in.isEmpty() ? 2 : std::clamp(in.value("channels").toInt(), 1, 2);
}

int Recorder::recordBits() const
{
    int bits = 16;
    if (m_mode != QLatin1String("computer")) bits = std::max(bits, Sources::instance()->input(m_input).value("bits", 16).toInt());
    if (m_mode != QLatin1String("input")) bits = std::max(bits, Sources::instance()->outputBits());
    return bits > 16 ? 24 : 16;
}

// ---- the capture ---------------------------------------------------------------------------------

void Recorder::setListening(bool on)
{
    if (on == m_listening) return;
    m_listening = on;
    emit listeningChanged();
    restartListening();
}

void Recorder::restartListening()
{
    if (busy() || m_demoElapsed >= 0) return;
    stopCapture();
    if (m_listening) {
        QString why;
        m_channels = recordChannels();
        if (!startCapture(&why)) setMessage(why);
    }
}

bool Recorder::startCapture(QString *error)
{
    stopCapture();
    QList<CaptureInput> inputs;
    // A chosen (or the default) microphone by name, so it isn't swapped for another if it goes
    QString target = m_input.isEmpty() ? Sources::instance()->defaultInput() : m_input;
    if (m_mode != QLatin1String("computer")) inputs << CaptureInput{target, false, gainOf(m_inputGainDb)};
    if (m_mode != QLatin1String("input")) inputs << CaptureInput{QString(), true, gainOf(m_computerGainDb)};
    m_capture = std::make_unique<Capture>();
    connect(m_capture.get(), &Capture::lost, this, &Recorder::sourceLost);
    {
        std::lock_guard<std::mutex> l(m_lock);
        m_meterCount = 0;
        m_meterPeak[0] = m_meterPeak[1] = 0;
        m_meterSum[0] = m_meterSum[1] = 0;
        m_meterClip = false;
    }
    const int ch = m_channels;
    // On PipeWire's thread: the meter always, the file and the waveform while recording
    auto sink = [this, ch](const float *x, int frames) {
        std::lock_guard<std::mutex> l(m_lock);
        for (int i = 0; i < frames; ++i)
            for (int c = 0; c < ch; ++c) {
                const float v = x[i * ch + c], a = std::abs(v);
                m_meterPeak[c] = std::max(m_meterPeak[c], a);
                m_meterSum[c] += double(v) * v;
                if (a >= 0.999f) m_meterClip = true;
            }
        m_meterCount += frames;
        if (m_writing && m_worker) {
            m_worker->push(x, frames);
            m_frames += frames;
            m_peaks.add(x, frames, ch, m_newPeaks);
        }
        if (m_meterCount < kRate / 30) return;
        QVariantList peak, rms;
        for (int c = 0; c < ch; ++c) {
            peak << (m_meterPeak[c] > 0 ? std::max(-90.0, 20 * std::log10(double(m_meterPeak[c]))) : -90.0);
            const double ms = m_meterSum[c] / m_meterCount;
            rms << (ms > 0 ? std::max(-90.0, 10 * std::log10(ms)) : -90.0);
            m_meterPeak[c] = 0;
            m_meterSum[c] = 0;
        }
        const bool clip = m_meterClip;
        m_meterClip = false;
        m_meterCount = 0;
        QByteArray fresh = std::exchange(m_newPeaks, QByteArray());
        QMetaObject::invokeMethod(this, [this, peak, rms, clip, fresh] {
            if (m_state == QLatin1String("paused")) return;
            m_peakDb = peak;
            m_rmsDb = rms;
            if (clip) {
                m_clipping = true;
                m_clipHold.start();
            }
            if (!fresh.isEmpty()) {
                m_live += fresh;
                emit livePeaksChanged();
            }
            emit meterChanged();
        }, Qt::QueuedConnection);
    };
    if (!m_capture->start(inputs, ch, sink, error)) {
        m_capture.reset();
        return false;
    }
    if (m_monitor) m_capture->setMonitor(true);
    return true;
}

void Recorder::stopCapture()
{
    if (!m_capture) return;
    m_capture->stop();
    m_capture.reset();
    m_peakDb = m_rmsDb = silentMeter(std::max(1, m_channels));
    emit meterChanged();
}

// ---- recording -----------------------------------------------------------------------------------

void Recorder::record()
{
    if (m_state == QLatin1String("paused")) {
        resume();
        return;
    }
    if (m_state != QLatin1String("idle")) return;
    if (m_mode != QLatin1String("input") && !allowedComputer()) {
        m_consentFor = m_mode;
        emit consentChanged();
        return;
    }
    if (m_countdown) {
        m_countdownLeft = 3;
        setState(QStringLiteral("countdown"));
        m_countdownTimer.start();
        return;
    }
    begin();
}

void Recorder::cancel()
{
    if (m_state != QLatin1String("countdown")) return;
    m_countdownTimer.stop();
    setState(QStringLiteral("idle"));
}

void Recorder::begin()
{
    const Preset &p = presetFor(m_quality, m_kind);
    m_presetId = p.id;
    m_channels = recordChannels();
    m_started = QDateTime::currentDateTime();
    m_finalPath = Edit::uniquePath(recordingsFolder(), Edit::newRecordingName(m_started), p.extension);
    m_partPath = partPathFor(m_finalPath);
    if (!QDir().mkpath(recordingsFolder()) || !QDir().mkpath(inProgressFolder())) {
        setMessage(tr("The folder for recordings couldn't be made."));
        setState(QStringLiteral("idle"));
        return;
    }
    WriterOptions o;
    o.preset = &p;
    o.channels = m_channels;
    o.bits = recordBits();
    o.part = true;
    m_worker = std::make_unique<EncodeWorker>();
    QString why;
    if (!m_worker->open(m_partPath, o, &why)) {
        m_worker.reset();
        setMessage(why);
        setState(QStringLiteral("idle"));
        return;
    }
    m_markers.clear();
    m_live.clear();
    m_frames = 0;
    m_bytes = 0;
    m_demoElapsed = -1;
    writeSidecar();
    if (!startCapture(&why)) {
        QString ignored;
        m_worker->finish(&ignored);
        m_worker.reset();
        QFile::remove(m_partPath);
        QFile::remove(sidecarFor(m_partPath));
        setMessage(why);
        setState(QStringLiteral("idle"));
        return;
    }
    {
        std::lock_guard<std::mutex> l(m_lock);
        m_peaks.reset();
        m_newPeaks.clear();
        m_writing = true;
    }
    m_tick.start();
    emit markersChanged();
    emit livePeaksChanged();
    setState(QStringLiteral("recording"));
}

void Recorder::pause()
{
    if (m_state != QLatin1String("recording")) return;
    // The microphone is let go: no sound comes, the light goes out, and the
    // file goes on later where it stopped
    if (m_capture) m_capture->setActive(false);
    m_peakDb = m_rmsDb = silentMeter(m_channels);
    emit meterChanged();
    setState(QStringLiteral("paused"));
}

void Recorder::sessionLocked()
{
    if (m_keepOnLock || m_state != QLatin1String("recording")) return;
    pause();
    setMessage(tr("Paused when the screen locked. Press Resume to carry on."));
}

void Recorder::resume()
{
    if (m_state != QLatin1String("paused")) return;
    if (m_capture) m_capture->setActive(true);
    setState(QStringLiteral("recording"));
}

void Recorder::togglePause()
{
    if (m_state == QLatin1String("recording")) pause();
    else if (m_state == QLatin1String("paused")) resume();
    else record();
}

void Recorder::addMarker(const QString &name)
{
    if (m_state != QLatin1String("recording") && m_state != QLatin1String("paused")) return;
    m_markers << Marker{name.isEmpty() ? nextMarkerName(m_markers) : name, elapsed()};
    sortMarkers(m_markers);
    writeSidecar();
    emit markersChanged();
}

void Recorder::renameMarker(int index, const QString &name)
{
    if (index < 0 || index >= m_markers.size() || name.trimmed().isEmpty()) return;
    m_markers[index].name = name.trimmed();
    writeSidecar();
    emit markersChanged();
}

void Recorder::removeMarker(int index)
{
    if (index < 0 || index >= m_markers.size()) return;
    m_markers.removeAt(index);
    writeSidecar();
    emit markersChanged();
}

void Recorder::writeSidecar()
{
    // Beside the .part: what a recovery after a crash needs to know
    QJsonArray markers;
    for (const Marker &m : std::as_const(m_markers)) markers.append(QJsonObject{{"name", m.name}, {"time", m.time}});
    QSaveFile f(sidecarFor(m_partPath));
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{"final", m_finalPath}, {"preset", m_presetId}, {"channels", m_channels},
                                      {"started", m_started.toString(Qt::ISODate)}, {"markers", markers}}).toJson());
    f.commit();
}

void Recorder::tick()
{
    if (m_worker) {
        m_bytes = m_worker->bytes;
        if (m_worker->failed) {
            setMessage(tr("Recording stopped: %1 What was recorded is saved.").arg(m_worker->errorText()));
            stop();
            return;
        }
    }
    emit timeChanged();
}

void Recorder::sourceLost(const QString &why)
{
    if (m_state == QLatin1String("recording") || m_state == QLatin1String("paused")) {
        setMessage(tr("%1 went away, so the recording stopped. Everything up to then is saved.").arg(sourceLabel()));
        stop();
    } else {
        stopCapture();
        setMessage(why);
    }
}

void Recorder::stop()
{
    if (m_state == QLatin1String("countdown")) {
        cancel();
        return;
    }
    if (m_state != QLatin1String("recording") && m_state != QLatin1String("paused")) return;
    setState(QStringLiteral("saving"));
    m_tick.stop();
    {
        std::lock_guard<std::mutex> l(m_lock);
        m_writing = false;
        m_peaks.flush(m_newPeaks);
        m_live += m_newPeaks;
        m_newPeaks.clear();
    }
    stopCapture();
    emit livePeaksChanged();

    // Finishing the file and putting it in place happen off the window's thread
    std::shared_ptr<EncodeWorker> worker(m_worker.release());
    const QString part = m_partPath, finalPath = m_finalPath, presetId = m_presetId;
    const Markers markers = m_markers;
    const double duration = elapsed();
    const QDateTime started = m_started;
    const QVariantMap tags = Tags::defaults(QFileInfo(finalPath).completeBaseName(), started.toString(QStringLiteral("yyyy-MM-dd")));
    auto *watch = new QFutureWatcher<QPair<Edit::Result, Entry>>(this);
    connect(watch, &QFutureWatcherBase::finished, this, [this, watch] {
        const auto [r, e] = watch->result();
        watch->deleteLater();
        if (r.ok) {
            Recordings::instance()->put(e, m_live);
            QFile::remove(sidecarFor(m_partPath));
            m_last = r.path;
            emit saved(r.path);
        } else {
            setMessage(tr("The recording couldn't be finished (%1). It's kept, and can be recovered.").arg(r.error));
            emit failed(r.error);
            findLeftovers();
        }
        finishSaving();
    });
    watch->setFuture(QtConcurrent::run([worker, part, finalPath, presetId, markers, duration, started, tags] {
        QPair<Edit::Result, Entry> out;
        QString why;
        if (!worker->finish(&why)) {
            out.first.error = why;
            return out;
        }
        out.first = Edit::finalize(part, finalPath, *presetById(presetId), markers, tags, duration);
        if (out.first.ok) {
            out.second = Recordings::readFile(out.first.path, nullptr);
            out.second.preset = presetId;
            out.second.markers = out.first.markers;
            out.second.recorded = started;
        }
        return out;
    }));
}

void Recorder::finishSaving()
{
    m_frames = 0;
    m_bytes = 0;
    m_markers.clear();
    m_live.clear();
    m_finalPath.clear();
    emit markersChanged();
    emit livePeaksChanged();
    emit timeChanged();
    setState(QStringLiteral("idle"));
    restartListening();
}

bool Recorder::waitUntilIdle(int timeoutMs)
{
    QElapsedTimer t;
    t.start();
    while (m_state != QLatin1String("idle") && t.elapsed() < timeoutMs) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return m_state == QLatin1String("idle");
}

void Recorder::setState(const QString &s)
{
    if (s == m_state) return;
    m_state = s;
    emit stateChanged();
    emit timeChanged();
}

void Recorder::setMessage(const QString &m)
{
    if (m == m_message) return;
    m_message = m;
    emit messageChanged();
}

void Recorder::clearMessage()
{
    setMessage({});
}

double Recorder::elapsed() const
{
    if (m_demoElapsed >= 0) return m_demoElapsed;
    return double(m_frames.load()) / kRate;
}

QString Recorder::elapsedText() const
{
    const double s = elapsed();
    const qint64 tenths = qint64(s * 10);
    const qint64 sec = tenths / 10;
    const QString frac = QStringLiteral(".%1").arg(tenths % 10);
    if (sec >= 3600)
        return QStringLiteral("%1:%2:%3").arg(sec / 3600).arg((sec / 60) % 60, 2, 10, QLatin1Char('0')).arg(sec % 60, 2, 10, QLatin1Char('0')) + frac;
    return QStringLiteral("%1:%2").arg(sec / 60, 2, 10, QLatin1Char('0')).arg(sec % 60, 2, 10, QLatin1Char('0')) + frac;
}

double Recorder::level() const
{
    double m = -90;
    for (const QVariant &v : m_peakDb) m = std::max(m, v.toDouble());
    return m;
}

QString Recorder::currentName() const
{
    return m_finalPath.isEmpty() ? QString() : QFileInfo(m_finalPath).completeBaseName();
}

QString Recorder::statusText() const
{
    Presets *presets = Presets::instance();
    const QString id = preset();
    double mbh = presets->mbPerHour(id, recordChannels());
    // After half a minute, what this recording really costs
    if (busy() && elapsed() > 30 && m_bytes > 0) mbh = double(m_bytes) / elapsed() * 3600 / 1e6;
    const double hours = mbh > 0 ? double(presets->freeBytes()) / (mbh * 1e6) : 0;
    const QString room = hours >= 100 ? tr("room for %L1 hours").arg(qRound(hours / 100) * 100) : tr("room for %1 hours").arg(qRound(hours));
    const QString rate = tr("about %1 MB an hour").arg(mbh >= 100 ? qRound(mbh / 10) * 10 : qRound(mbh));
    if (m_state == QLatin1String("paused")) return tr("The microphone is off while paused · %1 so far").arg(sizeText(m_bytes));
    if (m_state == QLatin1String("recording")) return tr("%1 so far · %2 · %3").arg(sizeText(m_bytes), rate, room);
    if (m_state == QLatin1String("saving")) return tr("Saving…");
    if (m_state == QLatin1String("countdown")) return tr("Starting in %1…").arg(m_countdownLeft);
    if (m_listening) return tr("Listening for levels only · nothing is kept until you press Record");
    return tr("%1 · %2").arg(rate.left(1).toUpper() + rate.mid(1), room);
}

// ---- unfinished recordings -----------------------------------------------------------------------

void Recorder::findLeftovers()
{
    QVariantList list;
    for (const QFileInfo &fi : QDir(inProgressFolder()).entryInfoList({QStringLiteral("*.part")}, QDir::Files, QDir::Time)) {
        if (fi.absoluteFilePath() == m_partPath && busy()) continue;
        const Media::Info info = Media::probe(fi.absoluteFilePath());
        list << QVariantMap{{"path", fi.absoluteFilePath()}, {"name", QFileInfo(finalPathForPart(fi.absoluteFilePath())).completeBaseName()},
                            {"size", fi.size()}, {"sizeText", sizeText(fi.size())}, {"duration", info.duration},
                            {"durationText", clockText(info.duration)}};
    }
    if (list != m_leftovers) {
        m_leftovers = list;
        emit leftoversChanged();
    }
}

bool Recorder::recover(const QString &partPath)
{
    const QFileInfo fi(partPath);
    if (fi.absolutePath() != QFileInfo(inProgressFolder()).absoluteFilePath() || !isPartFile(fi.fileName())) return false;
    QFile f(sidecarFor(partPath));
    QJsonObject side;
    if (f.open(QIODevice::ReadOnly)) side = QJsonDocument::fromJson(f.readAll()).object();
    Markers markers;
    for (const QJsonValue &v : side.value("markers").toArray()) markers << Marker{v.toObject().value("name").toString(), v.toObject().value("time").toDouble()};
    const Preset *preset = presetById(side.value("preset").toString());
    QDateTime started = QDateTime::fromString(side.value("started").toString(), Qt::ISODate);
    if (!started.isValid()) started = fi.lastModified();
    const QVariantMap tags = Tags::defaults(QFileInfo(finalPathForPart(partPath)).completeBaseName(), started.toString(QStringLiteral("yyyy-MM-dd")));
    const Edit::Result r = Edit::recover(partPath, preset, markers, tags);
    if (!r.ok) {
        setMessage(tr("“%1” couldn't be recovered: %2").arg(QFileInfo(finalPathForPart(partPath)).completeBaseName(), r.error));
        return false;
    }
    f.close();
    QFile::remove(sidecarFor(partPath));
    Entry e = Recordings::readFile(r.path, nullptr);
    if (preset) e.preset = preset->id;
    e.markers = r.markers;
    e.recorded = started;
    Recordings::instance()->put(e, {});
    findLeftovers();
    return true;
}

void Recorder::discardLeftover(const QString &partPath)
{
    const QFileInfo fi(partPath);
    if (fi.absolutePath() != QFileInfo(inProgressFolder()).absoluteFilePath() || !isPartFile(fi.fileName())) return;
    // Into the Trash under the name it would have had, so it can still be had back
    Trash::move(partPath, finalPathForPart(partPath));
    QFile::remove(sidecarFor(partPath));
    findLeftovers();
}

void Recorder::setDemo(const QString &state, double elapsedSeconds, qint64 bytes, const Markers &markers, const QByteArray &peaks,
                       const QVariantList &peakDb)
{
    m_demoElapsed = elapsedSeconds;
    m_bytes = bytes;
    m_markers = markers;
    m_live = peaks;
    m_peakDb = m_rmsDb = peakDb;
    m_channels = int(peakDb.size());
    m_state = state;
    if (state != QLatin1String("idle")) m_finalPath = recordingsFolder() + u'/' + tr("Team call, 3 Dec") + QStringLiteral(".opus");
    emit stateChanged();
    emit timeChanged();
    emit markersChanged();
    emit meterChanged();
    emit livePeaksChanged();
}
}
