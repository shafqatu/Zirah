#include "player.h"

#include <mpv/client.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHash>
#include <QThread>

#include <clocale>
#include <cmath>
#include <complex>

namespace Audio
{
namespace
{
enum Observed : quint64 {
    ObsPath = 1, ObsDuration, ObsTime, ObsPause, ObsEof, ObsSpeed, ObsPlaylist, ObsPlaylistPos, ObsDevices, ObsParams, ObsCodec, ObsMute
};

QVariant fromNode(const mpv_node &n)
{
    switch (n.format) {
    case MPV_FORMAT_STRING: return QString::fromUtf8(n.u.string);
    case MPV_FORMAT_FLAG: return bool(n.u.flag);
    case MPV_FORMAT_INT64: return qlonglong(n.u.int64);
    case MPV_FORMAT_DOUBLE: return n.u.double_;
    case MPV_FORMAT_NODE_ARRAY: {
        QVariantList list;
        for (int i = 0; i < n.u.list->num; ++i) list << fromNode(n.u.list->values[i]);
        return list;
    }
    case MPV_FORMAT_NODE_MAP: {
        QVariantMap map;
        for (int i = 0; i < n.u.list->num; ++i) map.insert(QString::fromUtf8(n.u.list->keys[i]), fromNode(n.u.list->values[i]));
        return map;
    }
    default: return {};
    }
}

// The presets' ten gains (31 Hz … 16 kHz)
const QHash<QString, QList<double>> &presets()
{
    static const QHash<QString, QList<double>> p = {
        {"Flat", {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
        {"Bass", {6, 5.5, 4.5, 2.5, 1, 0, 0, 0, 0, 0}},
        {"Treble", {0, 0, 0, 0, 0, 0.5, 2, 3.5, 5, 6}},
        {"Voice", {-4, -3, -1.5, 0.5, 2.5, 3.5, 3.5, 2, 0, -2}},
        {"Loudness", {5, 4, 2, 0, -1, -1, 0, 1.5, 3.5, 4.5}},
    };
    return p;
}

QString kindOf(const QString &name)
{
    const QString n = name.toLower();
    if (n.contains(QLatin1String("bluez"))) return QStringLiteral("bluetooth");
    if (n.contains(QLatin1String("hdmi")) || n.contains(QLatin1String("displayport"))) return QStringLiteral("hdmi");
    if (n.contains(QLatin1String("usb"))) return QStringLiteral("usb");
    if (n.contains(QLatin1String("headphone")) || n.contains(QLatin1String("headset"))) return QStringLiteral("headphones");
    return QStringLiteral("speakers");
}
}

const QList<double> &Player::frequencies()
{
    static const QList<double> f = {31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
    return f;
}

Player::Player(QObject *parent) : QObject(parent)
{
    // mpv wants C numbers whatever the person's language is
    std::setlocale(LC_NUMERIC, "C");
    m_bands = presets().value(QStringLiteral("Flat"));
    m_custom = m_bands;
    m_mpv = mpv_create();
    if (!m_mpv) {
        m_error = tr("The sound engine (libmpv) didn't start.");
        return;
    }
    setOption("terminal", "no");
    setOption("config", "no");
    setOption("input-default-bindings", "no");
    setOption("input-vo-keyboard", "no");
    setOption("input-media-keys", "no");
    setOption("osc", "no");
    // Sound only: no video, and a cover in the file isn't shown as one
    setOption("vo", "null");
    setOption("vid", "no");
    setOption("audio-display", "no");
    setOption("cover-art-auto", "no");
    setOption("audio-file-auto", "no");
    setOption("sub-auto", "no");
    setOption("idle", "yes");
    // At the queue's end it stays on the last song, paused
    setOption("keep-open", "yes");
    // Albums without gaps: the next song is opened before this one ends and
    // the sound goes on without a break when they share a format
    setOption("gapless-audio", "weak");
    setOption("prefetch-playlist", "yes");
    // Local files can't reach the network
    setOption("ytdl", "no");
    setOption("load-unsafe-playlists", "no");
    setOption("access-references", "no");
    setOption("demuxer-lavf-o", "protocol_whitelist=[file,crypto,data]");
    setOption("stream-lavf-o", "protocol_whitelist=[file,crypto,data]");
    setOption("save-position-on-quit", "no");
    setOption("resume-playback", "no");
    setOption("audio-client-name", "Zirah Audio");
    setOption("volume-max", "100");
    setOption("audio-pitch-correction", "yes");
    // ReplayGain lowers the gain where it would clip
    setOption("replaygain", "album");
    setOption("replaygain-clip", "no");
    setOption("replaygain-fallback", "0");
    if (qEnvironmentVariableIsSet("ZIRAH_AUDIO_NO_AUDIO")) setOption("ao", "null");
    if (qEnvironmentVariableIsSet("ZIRAH_AUDIO_FAST")) setOption("ao-null-untimed", "yes");
    if (qEnvironmentVariableIsSet("ZIRAH_AUDIO_DEBUG")) {
        setOption("terminal", "yes");
        setOption("msg-level", "all=v");
    }
    if (mpv_initialize(m_mpv) < 0) {
        m_error = tr("The sound engine (libmpv) didn't start.");
        mpv_destroy(m_mpv);
        m_mpv = nullptr;
        return;
    }
    const struct { const char *name; mpv_format format; Observed id; } observed[] = {
        {"path", MPV_FORMAT_STRING, ObsPath}, {"duration", MPV_FORMAT_DOUBLE, ObsDuration}, {"time-pos", MPV_FORMAT_DOUBLE, ObsTime},
        {"pause", MPV_FORMAT_FLAG, ObsPause}, {"eof-reached", MPV_FORMAT_FLAG, ObsEof}, {"speed", MPV_FORMAT_DOUBLE, ObsSpeed},
        {"playlist", MPV_FORMAT_NODE, ObsPlaylist}, {"playlist-pos", MPV_FORMAT_INT64, ObsPlaylistPos},
        {"audio-device-list", MPV_FORMAT_NODE, ObsDevices}, {"audio-params", MPV_FORMAT_NODE, ObsParams},
        {"audio-codec-name", MPV_FORMAT_STRING, ObsCodec}, {"mute", MPV_FORMAT_FLAG, ObsMute}};
    for (const auto &o : observed) mpv_observe_property(m_mpv, o.id, o.name, o.format);
    mpv_set_wakeup_callback(m_mpv, [](void *ctx) {
        QMetaObject::invokeMethod(static_cast<Player *>(ctx), "handleEvents", Qt::QueuedConnection);
    }, this);
    applyVolume();
}

Player::~Player()
{
    if (m_mpv) {
        mpv_set_wakeup_callback(m_mpv, nullptr, nullptr);
        mpv_terminate_destroy(m_mpv);
    }
}

void Player::setOption(const char *name, const char *value)
{
    if (const int rc = mpv_set_option_string(m_mpv, name, value); rc < 0)
        qWarning("zirah-audio: option %s=%s: %s", name, value, mpv_error_string(rc));
}

void Player::setString(const char *name, const QString &value)
{
    if (!m_mpv) return;
    const QByteArray v = value.toUtf8();
    if (const int rc = mpv_set_property_string(m_mpv, name, v.constData()); rc < 0)
        qWarning("zirah-audio: %s=%s: %s", name, v.constData(), mpv_error_string(rc));
}

void Player::setFlag(const char *name, bool on)
{
    if (!m_mpv) return;
    int f = on ? 1 : 0;
    mpv_set_property(m_mpv, name, MPV_FORMAT_FLAG, &f);
}

void Player::setDouble(const char *name, double value)
{
    if (!m_mpv) return;
    mpv_set_property(m_mpv, name, MPV_FORMAT_DOUBLE, &value);
}

QVariant Player::get(const char *name) const
{
    if (!m_mpv) return {};
    mpv_node node;
    if (mpv_get_property(m_mpv, name, MPV_FORMAT_NODE, &node) < 0) return {};
    const QVariant v = fromNode(node);
    mpv_free_node_contents(&node);
    return v;
}

QVariant Player::mpvProperty(const QString &name) const { return get(name.toUtf8().constData()); }

bool Player::command(const QStringList &args)
{
    if (!m_mpv || args.isEmpty()) return false;
    QList<QByteArray> bytes;
    for (const QString &a : args) bytes << a.toUtf8();
    QVector<const char *> argv;
    for (const QByteArray &b : bytes) argv << b.constData();
    argv << nullptr;
    const int rc = mpv_command(m_mpv, argv.data());
    if (rc < 0) qWarning("zirah-audio: %s: %s", bytes.first().constData(), mpv_error_string(rc));
    return rc >= 0;
}

bool Player::waitFor(const std::function<bool()> &done, int timeoutMs)
{
    QElapsedTimer timer;
    timer.start();
    while (!done()) {
        if (timer.elapsed() > timeoutMs) return false;
        if (m_mpv) {
            mpv_event *e = mpv_wait_event(m_mpv, 0.01);
            if (e->event_id != MPV_EVENT_NONE) handle(e);
        }
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    }
    return true;
}

void Player::handleEvents()
{
    while (m_mpv) {
        mpv_event *e = mpv_wait_event(m_mpv, 0);
        if (e->event_id == MPV_EVENT_NONE) break;
        handle(e);
    }
}

void Player::handle(mpv_event *event)
{
    switch (event->event_id) {
    case MPV_EVENT_START_FILE: {
        const auto *start = static_cast<mpv_event_start_file *>(event->data);
        if (m_loaded) {
            m_loaded = false;
            emit loadedChanged();
        }
        emit entryStarted(start ? start->playlist_entry_id : 0);
        break;
    }
    case MPV_EVENT_FILE_LOADED:
        m_loaded = true;
        setErrorText({});
        // A start position asked for (the queue as it was left) is for this song only
        if (m_pendingStart > 0) {
            m_pendingStart = 0;
            setString("start", QStringLiteral("none"));
        }
        readFormat();
        emit loadedChanged();
        emit pausedChanged();
        emit fileLoaded();
        break;
    case MPV_EVENT_END_FILE: {
        const auto *end = static_cast<mpv_event_end_file *>(event->data);
        if (end->reason == MPV_END_FILE_REASON_ERROR)
            setErrorText(tr("A song couldn't be played: %1.").arg(QString::fromUtf8(mpv_error_string(end->error))));
        emit entryEnded(end->playlist_entry_id, end->reason == MPV_END_FILE_REASON_EOF);
        break;
    }
    case MPV_EVENT_PLAYBACK_RESTART:
        emit seeked();
        break;
    case MPV_EVENT_PROPERTY_CHANGE: {
        auto *p = static_cast<mpv_event_property *>(event->data);
        const bool none = p->format == MPV_FORMAT_NONE;
        auto dbl = [p, none](double fallback) { return none ? fallback : *static_cast<double *>(p->data); };
        auto flag = [p, none] { return !none && *static_cast<int *>(p->data) != 0; };
        switch (event->reply_userdata) {
        case ObsPath: {
            const QString path = none ? QString() : QString::fromUtf8(*static_cast<char **>(p->data));
            if (path != m_path) {
                m_path = path;
                emit fileChanged();
            }
            break;
        }
        case ObsDuration: m_duration = dbl(0); emit durationChanged(); break;
        case ObsTime: m_position = dbl(0); emit positionChanged(); break;
        case ObsPause: m_paused = flag(); emit pausedChanged(); break;
        case ObsEof:
            if (m_ended != flag()) {
                m_ended = flag();
                emit endedChanged();
                emit pausedChanged();
            }
            break;
        case ObsSpeed: m_speed = dbl(1); emit speedChanged(); break;
        case ObsPlaylist: case ObsPlaylistPos: readPlaylist(); break;
        case ObsDevices: readDevices(); break;
        case ObsParams: case ObsCodec: readFormat(); break;
        case ObsMute: m_muted = flag(); emit volumeChanged(); break;
        }
        break;
    }
    default:
        break;
    }
}

void Player::setErrorText(const QString &text)
{
    if (m_error == text) return;
    m_error = text;
    emit errorChanged();
}

void Player::readPlaylist()
{
    m_playlist = get("playlist").toList();
    bool ok = false;
    const int pos = get("playlist-pos").toInt(&ok);
    m_playlistPos = ok ? pos : -1;
    emit playlistChanged();
}

void Player::readDevices()
{
    if (m_demoDevices) return;
    const QVariantList raw = get("audio-device-list").toList();
    bool pipewire = false;
    for (const QVariant &v : raw)
        if (v.toMap().value("name").toString().startsWith(QLatin1String("pipewire/"))) pipewire = true;
    QVariantList list{QVariantMap{{"name", "auto"}, {"description", tr("Same as the computer")}, {"kind", "computer"}}};
    for (const QVariant &v : raw) {
        const QVariantMap m = v.toMap();
        const QString name = m.value("name").toString();
        // One sound system's outputs (PipeWire's when it runs), not its "default" entry
        if (name == QLatin1String("auto") || !name.contains(u'/')) continue;
        if (pipewire && !name.startsWith(QLatin1String("pipewire/"))) continue;
        list << QVariantMap{{"name", name}, {"description", m.value("description").toString()}, {"kind", kindOf(name)}};
    }
    if (list != m_devices) {
        m_devices = list;
        emit devicesChanged();
    }
    // The chosen output gone (headphones switched off): the computer's choice until it's back
    bool present = m_device == QLatin1String("auto");
    for (const QVariant &v : std::as_const(m_devices))
        if (v.toMap().value("name").toString() == m_device) present = true;
    const QString want = present ? m_device : QStringLiteral("auto");
    if (get("audio-device").toString() != want) setString("audio-device", want);
}

void Player::readFormat()
{
    const QVariantMap params = get("audio-params").toMap();
    QVariantMap f{{"codec", get("audio-codec-name").toString()}, {"rate", params.value("samplerate").toInt()},
                  {"channels", params.value("channel-count").toInt()}, {"bitrate", qRound(get("audio-bitrate").toDouble() / 1000)}};
    if (f != m_format) {
        m_format = f;
        emit formatChanged();
    }
}

// ---- playing ---------------------------------------------------------------------------------------

void Player::togglePause() { setPaused(!(m_paused || m_ended)); }

void Player::setPaused(bool on)
{
    // At the queue's end, playing starts it again
    if (!on && m_ended && !m_playlist.isEmpty()) {
        setFlag("pause", false);
        command({QStringLiteral("playlist-play-index"), QStringLiteral("0")});
        return;
    }
    setFlag("pause", on);
}

void Player::seekTo(double seconds)
{
    if (!m_loaded) return;
    command({QStringLiteral("seek"), QString::number(std::max(0.0, seconds), 'f', 3), QStringLiteral("absolute+exact")});
}

void Player::seekBy(double seconds)
{
    if (!m_loaded) return;
    command({QStringLiteral("seek"), QString::number(seconds, 'f', 3), QStringLiteral("relative+exact")});
}

void Player::setVolume(double v)
{
    m_volume = std::clamp(v, 0.0, 100.0);
    applyVolume();
    if (m_muted && v > 0) setMuted(false);
    emit volumeChanged();
}

void Player::applyVolume() { setDouble("volume", m_volume * std::clamp(m_fade, 0.0, 1.0)); }

void Player::setFade(double factor)
{
    m_fade = std::clamp(factor, 0.0, 1.0);
    applyVolume();
}

void Player::setMuted(bool on)
{
    setFlag("mute", on);
    m_muted = on;
    emit volumeChanged();
}

void Player::setSpeed(double s)
{
    setDouble("speed", std::clamp(s, 0.5, 2.0));
    m_speed = std::clamp(s, 0.5, 2.0);
    emit speedChanged();
}

// ---- sound -----------------------------------------------------------------------------------------

void Player::setReplayGain(const QString &mode)
{
    const QString m = mode == QLatin1String("track") || mode == QLatin1String("album") ? mode : QStringLiteral("off");
    m_replayGain = m;
    setString("replaygain", m == QLatin1String("off") ? QStringLiteral("no") : m);
    emit soundChanged();
}

void Player::setPreamp(double db)
{
    m_preamp = std::clamp(db, -15.0, 15.0);
    setDouble("replaygain-preamp", m_preamp);
    emit soundChanged();
}

QVariantList Player::eqBands() const
{
    QVariantList out;
    for (double g : m_bands) out << g;
    return out;
}

QVariantList Player::eqFrequencies() const
{
    QVariantList out;
    for (double f : frequencies()) out << f;
    return out;
}

QStringList Player::eqPresets() const
{
    return {QStringLiteral("Flat"), QStringLiteral("Bass"), QStringLiteral("Treble"), QStringLiteral("Voice"), QStringLiteral("Loudness"),
            QStringLiteral("Custom")};
}

QVariantList Player::presetBands(const QString &name) const
{
    const QList<double> b = name == QLatin1String("Custom") ? m_custom : presets().value(name, presets().value(QStringLiteral("Flat")));
    QVariantList out;
    for (double g : b) out << g;
    return out;
}

void Player::setEqEnabled(bool on)
{
    if (on == m_eqEnabled) return;
    m_eqEnabled = on;
    applyEq();
}

void Player::setDemoDevices(const QVariantList &devices, const QString &chosen)
{
    m_demoDevices = true;
    m_devices = devices;
    m_device = chosen;
    emit devicesChanged();
}

void Player::setEqPreset(const QString &name)
{
    if (!eqPresets().contains(name)) return;
    m_eqPreset = name;
    m_bands = name == QLatin1String("Custom") ? m_custom : presets().value(name);
    applyEq();
}

void Player::setEqBand(int band, double db)
{
    if (band < 0 || band >= m_bands.size()) return;
    if (m_eqPreset != QLatin1String("Custom")) m_custom = m_bands;
    m_custom[band] = std::clamp(db, -12.0, 12.0);
    m_bands = m_custom;
    m_eqPreset = QStringLiteral("Custom");
    applyEq();
}

void Player::setEqBands(const QVariantList &bands)
{
    if (bands.size() != frequencies().size()) return;
    QList<double> b;
    for (const QVariant &v : bands) b << std::clamp(v.toDouble(), -12.0, 12.0);
    m_custom = b;
    m_bands = b;
    m_eqPreset = QStringLiteral("Custom");
    applyEq();
}

void Player::setCustomBands(const QVariantList &bands)
{
    if (bands.size() != frequencies().size()) return;
    m_custom.clear();
    for (const QVariant &v : bands) m_custom << std::clamp(v.toDouble(), -12.0, 12.0);
    if (m_eqPreset == QLatin1String("Custom")) {
        m_bands = m_custom;
        applyEq();
    }
}

void Player::applyEq()
{
    setString("af", eqFilter());
    emit eqChanged();
}

double Player::response(const QList<double> &bands, double f)
{
    // FFmpeg's equalizer is a peaking biquad (the RBJ cookbook's), here an
    // octave wide; their product is the curve. Measured at 48 kHz.
    const double fs = 48000;
    const std::complex<double> z1 = std::polar(1.0, -2 * M_PI * f / fs), z2 = z1 * z1;
    std::complex<double> h = 1;
    for (int i = 0; i < bands.size() && i < frequencies().size(); ++i) {
        const double g = bands[i];
        if (std::abs(g) < 0.05) continue;
        const double A = std::pow(10.0, g / 40), w0 = 2 * M_PI * frequencies()[i] / fs;
        const double alpha = std::sin(w0) * std::sinh(std::log(2.0) / 2 * 1.0 * w0 / std::sin(w0));
        const double b0 = 1 + alpha * A, b1 = -2 * std::cos(w0), b2 = 1 - alpha * A;
        const double a0 = 1 + alpha / A, a1 = b1, a2 = 1 - alpha / A;
        h *= (b0 + b1 * z1 + b2 * z2) / (a0 + a1 * z1 + a2 * z2);
    }
    return 20 * std::log10(std::max(1e-9, std::abs(h)));
}

QString Player::filterFor(const QList<double> &bands)
{
    bool flat = true;
    for (double g : bands)
        if (std::abs(g) >= 0.05) flat = false;
    if (flat) return {};
    // The loudest the curve gets is taken off first: boosting can't clip
    double peak = 0;
    for (int i = 0; i <= 96; ++i) peak = std::max(peak, response(bands, 20 * std::pow(1000.0, i / 96.0)));
    QStringList parts;
    if (peak > 0.05) parts << QStringLiteral("volume=%1dB").arg(-peak, 0, 'f', 2);
    for (int i = 0; i < bands.size() && i < frequencies().size(); ++i)
        if (std::abs(bands[i]) >= 0.05)
            parts << QStringLiteral("equalizer=f=%1:t=o:w=1:g=%2").arg(frequencies()[i]).arg(bands[i], 0, 'f', 1);
    return QStringLiteral("lavfi=[%1]").arg(parts.join(u','));
}

QVariantList Player::eqCurve() const
{
    QVariantList out;
    for (int i = 0; i < 64; ++i) {
        const double f = 20 * std::pow(1000.0, i / 63.0);
        out << QVariantMap{{"f", f}, {"db", response(m_bands, f)}};
    }
    return out;
}

void Player::setDevice(const QString &name)
{
    m_device = name.isEmpty() ? QStringLiteral("auto") : name;
    emit devicesChanged();
    readDevices();
}

// ---- the playlist ----------------------------------------------------------------------------------

void Player::loadList(const QStringList &paths, int start, double startAt, bool paused)
{
    setFlag("pause", paused);
    command({QStringLiteral("stop")});
    // The last song's state is forgotten until the new one has started
    m_loaded = m_ended = false;
    m_paused = paused;
    m_position = m_duration = 0;
    m_path.clear();
    emit loadedChanged();
    emit endedChanged();
    emit pausedChanged();
    emit positionChanged();
    emit durationChanged();
    emit fileChanged();
    for (const QString &p : paths) command({QStringLiteral("loadfile"), p, QStringLiteral("append")});
    if (startAt > 0.5) {
        m_pendingStart = startAt;
        setString("start", QString::number(startAt, 'f', 3));
    }
    if (!paths.isEmpty()) command({QStringLiteral("playlist-play-index"), QString::number(std::clamp(start, 0, int(paths.size()) - 1))});
    readPlaylist();
}

void Player::appendFiles(const QStringList &paths)
{
    for (const QString &p : paths) command({QStringLiteral("loadfile"), p, QStringLiteral("append")});
    readPlaylist();
}

void Player::insertFiles(int at, const QStringList &paths)
{
    int i = at;
    for (const QString &p : paths) command({QStringLiteral("loadfile"), p, QStringLiteral("insert-at"), QString::number(i++)});
    readPlaylist();
}

void Player::moveEntry(int from, int to)
{
    // mpv puts the entry before the one at its second index
    if (from == to) return;
    command({QStringLiteral("playlist-move"), QString::number(from), QString::number(to > from ? to + 1 : to)});
    readPlaylist();
}

void Player::removeEntry(int index)
{
    command({QStringLiteral("playlist-remove"), QString::number(index)});
    readPlaylist();
}

void Player::clearList()
{
    command({QStringLiteral("stop")});
    readPlaylist();
}

void Player::playIndex(int index)
{
    setFlag("pause", false);
    command({QStringLiteral("playlist-play-index"), QString::number(index)});
    readPlaylist();
}

void Player::next() { command({QStringLiteral("playlist-next")}); }

void Player::previous()
{
    if (m_position > 3 || m_playlistPos <= 0) {
        seekTo(0);
        return;
    }
    command({QStringLiteral("playlist-prev")});
}

void Player::setLoop(const QString &repeat)
{
    setString("loop-file", repeat == QLatin1String("one") ? QStringLiteral("inf") : QStringLiteral("no"));
    setString("loop-playlist", repeat == QLatin1String("all") ? QStringLiteral("inf") : QStringLiteral("no"));
}
}
