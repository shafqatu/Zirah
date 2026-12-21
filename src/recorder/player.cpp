#include "player.h"

#include "basics.h"

#include <mpv/client.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QVariantMap>
#include <clocale>
#include <cmath>

namespace Rec
{
namespace
{
enum Observed : quint64 { ObsDuration = 1, ObsTime, ObsPause, ObsEof, ObsIdle };

QString minutes(double s)
{
    if (s < 0 || !std::isfinite(s)) s = 0;
    const qint64 t = qint64(s);
    return t >= 3600 ? QStringLiteral("%1:%2:%3").arg(t / 3600).arg((t / 60) % 60, 2, 10, QLatin1Char('0')).arg(t % 60, 2, 10, QLatin1Char('0'))
                     : QStringLiteral("%1:%2").arg(t / 60).arg(t % 60, 2, 10, QLatin1Char('0'));
}
}

Player::Player(QObject *parent) : QObject(parent)
{
    std::setlocale(LC_NUMERIC, "C");   // mpv wants C numbers
    m_mpv = mpv_create();
    if (!m_mpv) {
        m_error = tr("The player (libmpv) didn't start.");
        return;
    }
    auto opt = [this](const char *n, const char *v) { mpv_set_option_string(m_mpv, n, v); };
    opt("vo", "null");
    opt("vid", "no");
    opt("audio-display", "no");
    opt("terminal", "no");
    opt("config", "no");
    opt("input-default-bindings", "no");
    opt("input-vo-keyboard", "no");
    opt("idle", "yes");
    opt("keep-open", "yes");
    opt("ytdl", "no");
    opt("load-unsafe-playlists", "no");
    opt("access-references", "no");
    opt("resume-playback", "no");
    opt("audio-client-name", "Zirah Recorder");
    opt("audio-pitch-correction", "yes");
    opt("hr-seek", "yes");
    // Recordings are local files: FFmpeg gets no network protocols
    opt("demuxer-lavf-o", "protocol_whitelist=[file]");
    opt("stream-lavf-o", "protocol_whitelist=[file]");
    if (qEnvironmentVariableIsSet("ZIRAH_RECORDER_NO_AUDIO")) opt("ao", "null");
    if (mpv_initialize(m_mpv) < 0) {
        mpv_destroy(m_mpv);
        m_mpv = nullptr;
        m_error = tr("The player (libmpv) didn't start.");
        return;
    }
    mpv_observe_property(m_mpv, ObsDuration, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(m_mpv, ObsTime, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(m_mpv, ObsPause, "pause", MPV_FORMAT_FLAG);
    mpv_observe_property(m_mpv, ObsEof, "eof-reached", MPV_FORMAT_FLAG);
    mpv_observe_property(m_mpv, ObsIdle, "idle-active", MPV_FORMAT_FLAG);
    mpv_set_wakeup_callback(m_mpv, [](void *ctx) {
        QMetaObject::invokeMethod(static_cast<Player *>(ctx), "handleEvents", Qt::QueuedConnection);
    }, this);
}

Player::~Player()
{
    if (m_mpv) {
        mpv_set_wakeup_callback(m_mpv, nullptr, nullptr);
        mpv_terminate_destroy(m_mpv);
    }
}

Player *Player::instance()
{
    static Player *one = new Player;
    return one;
}

Player *Player::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(instance(), QJSEngine::CppOwnership);
    return instance();
}

void Player::command(const QList<QByteArray> &args)
{
    if (!m_mpv) return;
    QVector<const char *> argv;
    for (const QByteArray &a : args) argv << a.constData();
    argv << nullptr;
    mpv_command(m_mpv, argv.data());
}

void Player::setFlag(const char *name, bool on)
{
    if (!m_mpv) return;
    int f = on ? 1 : 0;
    mpv_set_property(m_mpv, name, MPV_FORMAT_FLAG, &f);
}

void Player::setError(const QString &e)
{
    if (e == m_error) return;
    m_error = e;
    emit errorChanged();
}

bool Player::open(const QString &path, bool playNow, double at)
{
    if (!m_mpv) return false;
    if (!QFileInfo(path).isFile()) {
        setError(tr("“%1” isn't there any more.").arg(QFileInfo(path).fileName()));
        return false;
    }
    setError({});
    m_path = path;
    m_loaded = false;
    m_position = std::max(0.0, at);
    m_duration = 0;
    emit fileChanged();
    emit positionChanged();
    emit durationChanged();
    const QByteArray start = at > 0 ? QByteArray::number(at, 'f', 3) : QByteArray("none");
    mpv_set_property_string(m_mpv, "start", start.constData());
    setFlag("pause", !playNow);
    command({"loadfile", path.toUtf8(), "replace"});
    return true;
}

void Player::close()
{
    command({"stop"});
    m_path.clear();
    m_loaded = false;
    m_duration = m_position = 0;
    emit fileChanged();
    emit durationChanged();
    emit positionChanged();
}

void Player::play()
{
    // At the end, play starts again from the top
    if (m_duration > 0 && m_position >= m_duration - 0.05) seek(0);
    setFlag("pause", false);
}

void Player::pause()
{
    setFlag("pause", true);
}

void Player::togglePlay()
{
    if (playing()) pause();
    else play();
}

void Player::seek(double seconds)
{
    if (!m_loaded) {
        m_position = seconds;
        emit positionChanged();
        return;
    }
    const double t = std::clamp(seconds, 0.0, std::max(0.0, m_duration));
    command({"seek", QByteArray::number(t, 'f', 3), "absolute+exact"});
    m_position = t;
    emit positionChanged();
}

void Player::skip(double seconds)
{
    seek(m_position + seconds);
}

void Player::setSpeed(double s)
{
    s = std::clamp(s, 0.5, 2.0);
    if (qFuzzyCompare(s, m_speed)) return;
    m_speed = s;
    if (m_mpv) mpv_set_property(m_mpv, "speed", MPV_FORMAT_DOUBLE, &s);
    emit speedChanged();
}

void Player::setSkipSilence(bool on)
{
    if (on == m_skip) return;
    m_skip = on;
    applyFilter();
    emit skipSilenceChanged();
}

void Player::applyFilter()
{
    if (!m_mpv) return;
    // Pauses longer than 0.6 s at −45 dB shrink to a short breath (0.25 s)
    const char *af = m_skip ? "lavfi=[silenceremove=start_periods=0:stop_periods=-1:stop_duration=0.6:stop_threshold=-45dB:stop_silence=0.25]" : "";
    mpv_set_property_string(m_mpv, "af", af);
}

void Player::setMarkers(const QVariantList &m)
{
    if (m == m_markers) return;
    m_markers = m;
    emit markersChanged();
}

void Player::jumpToMarker(int index)
{
    if (index < 0 || index >= m_markers.size()) return;
    seek(m_markers[index].toMap().value("time").toDouble());
}

void Player::nextMarker()
{
    for (const QVariant &v : std::as_const(m_markers)) {
        const double t = v.toMap().value("time").toDouble();
        if (t > m_position + 0.25) {
            seek(t);
            return;
        }
    }
}

void Player::previousMarker()
{
    // Two seconds in, "previous" means the start of this one
    double best = 0;
    for (const QVariant &v : std::as_const(m_markers)) {
        const double t = v.toMap().value("time").toDouble();
        if (t < m_position - 2.0) best = t;
    }
    seek(best);
}

QString Player::positionText() const
{
    const double tenths = std::floor(m_position * 10) / 10;
    const qint64 t = qint64(tenths);
    return QStringLiteral("%1.%2 / %3").arg(minutes(t)).arg(qint64(tenths * 10) % 10).arg(minutes(m_duration));
}

void Player::handleEvents()
{
    while (m_mpv) {
        mpv_event *e = mpv_wait_event(m_mpv, 0);
        if (e->event_id == MPV_EVENT_NONE) break;
        handle(e);
    }
}

bool Player::waitFor(const std::function<bool()> &done, int timeoutMs)
{
    QElapsedTimer t;
    t.start();
    while (!done()) {
        if (t.elapsed() > timeoutMs) return false;
        if (m_mpv) {
            mpv_event *e = mpv_wait_event(m_mpv, 0.02);
            if (e->event_id != MPV_EVENT_NONE) handle(e);
        }
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    }
    return true;
}

void Player::handle(mpv_event *e)
{
    if (m_demo) return;   // screenshots: the made-up state stays
    switch (e->event_id) {
    case MPV_EVENT_FILE_LOADED:
        m_loaded = true;
        emit fileChanged();
        emit playingChanged();
        break;
    case MPV_EVENT_END_FILE: {
        auto *end = static_cast<mpv_event_end_file *>(e->data);
        if (end->reason == MPV_END_FILE_REASON_ERROR) setError(tr("This can't be played: %1.").arg(QString::fromUtf8(mpv_error_string(end->error))));
        break;
    }
    case MPV_EVENT_PROPERTY_CHANGE: {
        auto *p = static_cast<mpv_event_property *>(e->data);
        const bool none = p->format == MPV_FORMAT_NONE;
        switch (e->reply_userdata) {
        case ObsDuration:
            m_duration = none ? 0 : *static_cast<double *>(p->data);
            emit durationChanged();
            emit positionChanged();
            break;
        case ObsTime:
            if (!none) {
                m_position = *static_cast<double *>(p->data);
                emit positionChanged();
            }
            break;
        case ObsPause: {
            const bool playing = none ? false : *static_cast<int *>(p->data) == 0;
            if (playing != m_playing) {
                m_playing = playing;
                emit playingChanged();
            }
            break;
        }
        case ObsEof:
            if (!none && *static_cast<int *>(p->data)) {
                setFlag("pause", true);
                emit ended();
            }
            break;
        default: break;
        }
        break;
    }
    default: break;
    }
}

void Player::setDemo(const QString &path, double position, double duration)
{
    m_demo = true;
    m_playing = false;
    m_path = path;
    m_loaded = true;
    m_position = position;
    m_duration = duration;
    emit fileChanged();
    emit durationChanged();
    emit positionChanged();
}
}
