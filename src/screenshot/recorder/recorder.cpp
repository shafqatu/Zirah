#include "recorder.h"
#include "audiomixer.h"
#include "encoder.h"
#include "ffmpegargs.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJSEngine>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlEngine>
#include <QScreen>
#include <QStandardPaths>

namespace {

QString settingsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/screenshot.json");
}

QString stemsFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah/screenshot/stems");
}

QRect rectFrom(const QVariant &v)
{
    const QVariantMap m = v.toMap();
    if (m.isEmpty()) return v.toRect();
    return QRect(m.value("x").toInt(), m.value("y").toInt(),
                 m.value("w", m.value("width")).toInt(), m.value("h", m.value("height")).toInt());
}

QScreen *screenNamed(const QString &name)
{
    for (QScreen *s : QGuiApplication::screens())
        if (s->name() == name) return s;
    return nullptr;
}

QScreen *screenAt(const QPoint &p)
{
    for (QScreen *s : QGuiApplication::screens())
        if (s->geometry().contains(p)) return s;
    return QGuiApplication::primaryScreen();
}

}

Recorder *Recorder::instance()
{
    static Recorder *r = new Recorder(qApp);
    return r;
}

Recorder *Recorder::create(QQmlEngine *, QJSEngine *)
{
    Recorder *r = instance();
    // The app's C++ (D-Bus, command line) uses the same object as QML.
    QJSEngine::setObjectOwnership(r, QJSEngine::CppOwnership);
    return r;
}

Recorder::Recorder(QObject *parent)
    : QObject(parent)
{
    // Tests: 1 = a test picture and test tones, 2 = a test picture and the real sound
    m_test = qEnvironmentVariableIntValue("ZIRAH_RECORDER_TEST");
    m_clock.setInterval(250);
    connect(&m_clock, &QTimer::timeout, this, [this] {
        m_elapsed = m_timeline.nowUs() / 1e6;
        emit elapsedChanged();
    });
    tidyLeftovers();
    // The capture client must go while the Wayland connection is still there,
    // and this object outlives the application's own shutdown.
    connect(qApp, &QCoreApplication::aboutToQuit, this, &Recorder::shutdown);
}

Recorder::~Recorder()
{
    shutdown();
}

void Recorder::shutdown()
{
    // Quitting while recording: end the stream so ffmpeg closes the file
    // properly; it stays as the hidden part file, which the next start names.
    m_quitting = true;
    stopThreads();
    if (m_encoder) {
        m_encoder->disconnect(this);
        m_encoder->finish();
        m_encoder->waitForExit(10000);
        delete m_encoder;
        m_encoder = nullptr;
    }
    if (m_remux) m_remux->waitForFinished(10000);
}

QString Recorder::recordingsFolder()
{
    const QString test = qEnvironmentVariable("ZIRAH_RECORDER_FOLDER");
    if (!test.isEmpty()) return test;
    QString videos = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (videos.isEmpty()) videos = QDir::homePath() + QStringLiteral("/Videos");
    return videos + QStringLiteral("/Screen recordings");
}

void Recorder::setState(State s)
{
    if (m_state == s) return;
    m_state = s;
    emit stateChanged();
}

int Recorder::droppedFrames() const
{
    return m_encoder ? m_encoder->framesDropped() : m_lastDropped;
}

QString Recorder::message(const QString &e) const
{
    if (e == QLatin1String("unavailable")) return tr("Screenshot can't see the screen here (the Zirah capture plugin isn't running).");
    if (e == QLatin1String("locked")) return tr("The screen is locked.");
    if (e == QLatin1String("gone"))
        return m_target.kind == QLatin1String("view") ? tr("The window was closed.") : tr("The screen went away.");
    if (e == QLatin1String("connection")) return tr("The connection to the desktop was lost.");
    if (e == QLatin1String("invalid")) return tr("That part of the screen can't be recorded.");
    return tr("The screen couldn't be recorded (%1).").arg(e);
}

void Recorder::start(const QVariantMap &what)
{
    if (m_state != Idle) return;
    m_error.clear();
    emit errorChanged();

    // Settings, then what this start asks for
    QVariantMap settings;
    QFile f(settingsPath());
    if (f.open(QIODevice::ReadOnly)) settings = QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
    auto pick = [&](const char *key, const char *settingKey, const QVariant &fallback) {
        if (what.contains(key)) return what.value(key);
        return settings.value(settingKey, fallback);
    };
    m_format = pick("format", "recordFormat", "mp4").toString().toLower() == QLatin1String("webm")
                   ? QStringLiteral("webm") : QStringLiteral("mp4");
    m_fps = pick("fps", "fps", 30).toInt() >= 45 ? 60 : 30;
    m_mic = pick("microphone", "microphone", true).toBool();
    m_app = pick("appSound", "appSound", true).toBool();
    m_micUsed = m_appUsed = false;
    m_userPaused = m_locked = false;
    m_soundProblem.clear();
    m_micLevel = 0;
    m_elapsed = 0;
    m_stopNote.clear();
    m_frameSize = QSize();

    m_target = rec::Target();
    m_target.kind = what.value("kind", "area").toString();
    m_target.rect = rectFrom(what.value("rect"));
    m_target.output = what.value("output").toString();
    m_target.viewId = what.value("viewId").toUInt();
    m_target.clicks = pick("showClicks", "showClicks", true).toBool();
    if (m_target.kind == QLatin1String("output")) {
        QScreen *s = screenNamed(m_target.output);
        if (!s) s = QGuiApplication::primaryScreen();
        if (s) { m_target.output = s->name(); if (m_target.rect.isEmpty()) m_target.rect = s->geometry(); }
    } else if (m_target.kind != QLatin1String("view")) {
        m_target.kind = QStringLiteral("area");
        if (m_target.rect.width() < 2 || m_target.rect.height() < 2) { fail(message("invalid")); return; }
    }
    if (m_target.output.isEmpty() && !m_target.rect.isEmpty())
        if (QScreen *s = screenAt(m_target.rect.center())) m_target.output = s->name();

    rec::FramePump::Factory factory;
    if (m_test) {
        const QSize size = m_target.rect.isEmpty() ? QSize(1280, 720) : m_target.rect.size();
        factory = [size] { return rec::patternSource(size); };
    } else {
        const rec::Target target = m_target;
        factory = [target] { return rec::captureSource(target); };
    }
    m_pump = new rec::FramePump(factory, m_fps, &m_timeline, this);
    connect(m_pump, &rec::FramePump::ready, this, &Recorder::onReady);
    connect(m_pump, &rec::FramePump::failed, this, &Recorder::onPumpFailed);
    connect(m_pump, &rec::FramePump::lockedChanged, this, &Recorder::onLocked);
    setState(Starting);
    emit soundChanged();
    m_pump->start();
}

void Recorder::onReady(QSize size)
{
    if (m_state != Starting) return;
    const QString folder = recordingsFolder();
    if (!QDir().mkpath(folder)) { stopThreads(); fail(tr("Couldn't make the folder “%1”.").arg(folder)); return; }
    QDir().mkpath(stemsFolder());

    // "Screen recording 2026-12-01 at 14.31.10", like the screenshots' names
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd 'at' HH.mm.ss"));
    const QString ext = m_format == QLatin1String("webm") ? QStringLiteral(".webm") : QStringLiteral(".mp4");
    m_name = tr("Screen recording %1").arg(stamp);
    for (int n = 2; QFileInfo::exists(folder + '/' + m_name + ext); ++n)
        m_name = tr("Screen recording %1 (%2)").arg(stamp).arg(n);
    m_final = folder + '/' + m_name + ext;
    // Written beside the final file (same disk, so the last step is quick),
    // hidden until it is done.
    m_partial = folder + QStringLiteral("/.") + m_name + (m_format == QLatin1String("webm") ? QStringLiteral(".part.webm")
                                                                                          : QStringLiteral(".part.mkv"));
    m_stems = stemsFolder() + '/' + m_name + QStringLiteral(".mka");

    m_frameSize = QSize(size.width() & ~1, size.height() & ~1);
    m_encoder = new rec::Encoder(this);
    const QList<rec::mkv::AudioTrack> tracks{{tr("Microphone"), rec::AudioMixer::kRate, rec::AudioMixer::kChannels},
                                             {tr("Sound from apps"), rec::AudioMixer::kRate, rec::AudioMixer::kChannels}};
    if (!m_encoder->start(QStringLiteral("ffmpeg"), rec::ffmpeg::record(m_format, m_fps, m_partial, m_stems), size, m_fps, tracks)) {
        const QString why = m_encoder->errorText();
        delete m_encoder;
        m_encoder = nullptr;
        stopThreads();
        fail(tr("ffmpeg couldn't be started. %1").arg(why));
        return;
    }
    connect(m_encoder, &rec::Encoder::finished, this, &Recorder::onEncoderFinished);

    m_timeline.start();
    m_pump->attach(m_encoder);

    m_audioThread = new QThread(this);
    m_audioThread->setObjectName(QStringLiteral("recorder-sound"));
    m_mixer = new rec::AudioMixer(&m_timeline, m_test == 1);
    m_mixer->moveToThread(m_audioThread);
    connect(m_audioThread, &QThread::finished, m_mixer, &QObject::deleteLater);
    connect(m_mixer, &rec::AudioMixer::level, this, [this](double v) {
        if (qAbs(v - m_micLevel) < 0.01) return;
        m_micLevel = v;
        emit micLevelChanged();
    });
    connect(m_mixer, &rec::AudioMixer::sourceUsed, this, [this](int which) {
        if (which == rec::AudioMixer::Mic) m_micUsed = true;
        else m_appUsed = true;
    });
    connect(m_mixer, &rec::AudioMixer::sourceFailed, this, [this](int which, const QString &why) {
        // The recording goes on without that sound; the bar says why.
        if (which == rec::AudioMixer::Mic) m_mic = false;
        else m_app = false;
        m_soundProblem = (which == rec::AudioMixer::Mic ? tr("Microphone: %1") : tr("Sound from apps: %1")).arg(why);
        emit soundChanged();
    });
    m_audioThread->start();
    QMetaObject::invokeMethod(m_mixer, "begin", Qt::QueuedConnection, Q_ARG(QObject *, m_encoder),
                              Q_ARG(bool, m_mic), Q_ARG(bool, m_app));

    m_clock.start();
    setState(Recording);
    emit started();
}

void Recorder::onPumpFailed(const QString &why)
{
    if (m_state == Starting) {
        stopThreads();
        fail(message(why));
    } else if (m_state == Recording) {
        // The window closed or the screen went away: keep what was recorded.
        m_stopNote = message(why);
        stop();
    }
}

void Recorder::onLocked(bool locked)
{
    if (m_state != Recording || m_locked == locked) return;
    m_locked = locked;
    applyPause();
}

void Recorder::applyPause()
{
    if (m_state != Recording) return;
    const bool pause = m_userPaused || m_locked;
    if (pause && !m_timeline.paused()) {
        m_timeline.pause();
        QMetaObject::invokeMethod(m_mixer, "pause", Qt::QueuedConnection);
    } else if (!pause && m_timeline.paused()) {
        m_timeline.resume();
        QMetaObject::invokeMethod(m_mixer, "resume", Qt::QueuedConnection);
    }
    m_elapsed = m_timeline.nowUs() / 1e6;
    emit elapsedChanged();
    emit stateChanged();
}

void Recorder::pause()
{
    if (m_state != Recording || m_userPaused) return;
    m_userPaused = true;
    applyPause();
}

void Recorder::resume()
{
    if (m_state != Recording || !m_userPaused) return;
    m_userPaused = false;
    applyPause();
}

void Recorder::togglePause()
{
    if (m_userPaused) resume();
    else pause();
}

void Recorder::setMicrophone(bool on)
{
    if (m_mic == on) return;
    m_mic = on;
    if (on) m_soundProblem.clear();
    if (m_mixer) QMetaObject::invokeMethod(m_mixer, "setSource", Qt::QueuedConnection, Q_ARG(int, rec::AudioMixer::Mic), Q_ARG(bool, on));
    if (!on && m_micLevel != 0) { m_micLevel = 0; emit micLevelChanged(); }
    emit soundChanged();
}

void Recorder::setAppSound(bool on)
{
    if (m_app == on) return;
    m_app = on;
    if (on) m_soundProblem.clear();
    if (m_mixer) QMetaObject::invokeMethod(m_mixer, "setSource", Qt::QueuedConnection, Q_ARG(int, rec::AudioMixer::App), Q_ARG(bool, on));
    emit soundChanged();
}

void Recorder::stopThreads()
{
    if (m_pump) {
        m_pump->stop();
        m_pump->deleteLater();
        m_pump = nullptr;
    }
    if (m_mixer) {
        // Blocking: the last sound reaches the encoder before its stream ends.
        QMetaObject::invokeMethod(m_mixer, "end", Qt::BlockingQueuedConnection);
        m_mixer = nullptr;   // deleted with its thread
    }
    if (m_audioThread) {
        m_audioThread->quit();
        m_audioThread->wait();
        m_audioThread->deleteLater();
        m_audioThread = nullptr;
    }
}

void Recorder::stop()
{
    if (m_state == Starting) {
        stopThreads();
        setState(Idle);
        return;
    }
    if (m_state != Recording) return;
    m_clock.stop();
    m_elapsed = m_timeline.nowUs() / 1e6;
    emit elapsedChanged();
    setState(Finishing);
    stopThreads();
    m_micLevel = 0;
    emit micLevelChanged();
    // The pipe closes once the queue is written; ffmpeg then finishes the file.
    m_encoder->finish();
}

void Recorder::onEncoderFinished(bool ok, const QString &error)
{
    if (m_state == Recording) {
        // ffmpeg stopped by itself (disk full, a crash): end here and keep
        // whatever made it into the file.
        m_clock.stop();
        setState(Finishing);
        stopThreads();
        m_stopNote = tr("Recording stopped: %1").arg(error.isEmpty() ? tr("ffmpeg ended unexpectedly.") : error);
        finalize(false, error);
        return;
    }
    if (m_state == Finishing) finalize(ok, error);
}

void Recorder::finalize(bool encoderOk, const QString &encoderError)
{
    if (m_encoder) {
        m_lastDropped = m_encoder->framesDropped();
        m_encoder->deleteLater();
        m_encoder = nullptr;
    }
    const QFileInfo partial(m_partial);
    if (!partial.exists() || partial.size() == 0) {
        QFile::remove(m_partial);
        QFile::remove(m_stems);
        fail(encoderError.isEmpty() ? tr("Nothing was recorded.") : tr("The recording failed: %1").arg(encoderError));
        return;
    }
    // Which sounds were really recorded, for the trim window's switches. The
    // separate tracks are only worth keeping when there are two to choose from.
    {
        QJsonObject info{{"recording", m_final}, {"mic", m_micUsed}, {"app", m_appUsed}};
        QFile f(stemsFolder() + '/' + m_name + QStringLiteral(".json"));
        if (f.open(QIODevice::WriteOnly)) f.write(QJsonDocument(info).toJson(QJsonDocument::Compact));
        if (!(m_micUsed && m_appUsed)) QFile::remove(m_stems);
    }
    if (!encoderOk && !m_stopNote.isEmpty()) {
        // Keep the Matroska file as it is: it plays even unfinished.
        const QString kept = QFileInfo(m_final).path() + '/' + m_name + (m_format == QLatin1String("webm") ? ".webm" : ".mkv");
        QFile::rename(m_partial, kept);
        m_error = m_stopNote;
        emit errorChanged();
        emit failed(m_stopNote);
        done(kept);
        return;
    }
    if (m_format == QLatin1String("webm")) {
        QFile::rename(m_partial, m_final);
        done(m_final);
        return;
    }
    // MP4: the recording was written as Matroska (safe if anything crashed);
    // now the same streams go into MP4, without re-encoding.
    m_remux = new QProcess(this);
    m_remux->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_remux, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        QProcess *p = m_remux;
        m_remux = nullptr;
        p->deleteLater();
        if (status == QProcess::NormalExit && code == 0 && QFileInfo(m_final).size() > 0) {
            QFile::remove(m_partial);
            done(m_final);
        } else {
            // Keep the recording rather than lose it.
            QFile::remove(m_final);
            const QString kept = QFileInfo(m_final).path() + '/' + m_name + QStringLiteral(".mkv");
            QFile::rename(m_partial, kept);
            done(kept);
        }
    });
    m_remux->start(QStringLiteral("ffmpeg"), rec::ffmpeg::remuxToMp4(m_partial, m_final));
}

void Recorder::done(const QString &path)
{
    // Record where the separate tracks belong if the file got another name.
    if (path != m_final) {
        QFile f(stemsFolder() + '/' + m_name + QStringLiteral(".json"));
        if (f.open(QIODevice::ReadWrite)) {
            QJsonObject info = QJsonDocument::fromJson(f.readAll()).object();
            info["recording"] = path;
            f.resize(0);
            f.seek(0);
            f.write(QJsonDocument(info).toJson(QJsonDocument::Compact));
        }
    }
    m_lastFile = path;
    emit lastFileChanged();
    setState(Idle);
    if (m_quitting) return;   // no trim window while the app goes
    if (!m_stopNote.isEmpty() && m_error.isEmpty()) {
        m_error = m_stopNote;
        emit errorChanged();
    }
    emit finished(path);
}

void Recorder::fail(const QString &message)
{
    m_error = message;
    emit errorChanged();
    setState(Idle);
    emit failed(message);
}

// ---- the separate sound tracks, for the trim window -------------------------

static QString infoPathFor(const QString &recording)
{
    // Found by the recording's name; a recording kept as .mkv after a
    // failed remux still matches its json's "recording".
    const QString base = QFileInfo(recording).completeBaseName();
    return stemsFolder() + '/' + base + QStringLiteral(".json");
}

QVariantMap Recorder::soundInfo(const QString &recording)
{
    QVariantMap out{{"mic", false}, {"app", false}, {"stems", QString()}, {"known", false}};
    QFile f(infoPathFor(recording));
    if (!f.open(QIODevice::ReadOnly)) return out;
    const QJsonObject info = QJsonDocument::fromJson(f.readAll()).object();
    if (QFileInfo(info.value("recording").toString()).canonicalFilePath() != QFileInfo(recording).canonicalFilePath())
        return out;
    out["known"] = true;
    out["mic"] = info.value("mic").toBool();
    out["app"] = info.value("app").toBool();
    const QString stems = stemsFolder() + '/' + QFileInfo(recording).completeBaseName() + QStringLiteral(".mka");
    if (QFileInfo::exists(stems)) out["stems"] = stems;
    return out;
}

void Recorder::dropStems(const QString &recording)
{
    const QString base = stemsFolder() + '/' + QFileInfo(recording).completeBaseName();
    QFile::remove(base + QStringLiteral(".mka"));
    QFile::remove(base + QStringLiteral(".json"));
}

void Recorder::tidyLeftovers()
{
    // A recording cut short by a crash or a power cut stays as a hidden part
    // file (Matroska plays unfinished): give it its name back.
    const QString folder = recordingsFolder();
    for (const QFileInfo &fi : QDir(folder).entryInfoList({QStringLiteral(".*.part.mkv"), QStringLiteral(".*.part.webm")},
                                                         QDir::Files | QDir::Hidden)) {
        const QString name = fi.fileName().mid(1).chopped(QStringLiteral(".part.").size() + fi.suffix().size()) + '.' + fi.suffix();
        if (!QFileInfo::exists(folder + '/' + name)) QFile::rename(fi.absoluteFilePath(), folder + '/' + name);
    }

    // Tracks for recordings nobody trimmed: kept a week, then let go.
    const QDateTime cutoff = QDateTime::currentDateTime().addDays(-7);
    for (const QFileInfo &fi : QDir(stemsFolder()).entryInfoList(QDir::Files))
        if (fi.lastModified() < cutoff) QFile::remove(fi.absoluteFilePath());
}
