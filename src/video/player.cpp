#include "player.h"

#include <mpv/client.h>

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QLocale>
#include <QProcess>
#include <QRect>
#include <QStandardPaths>
#include <QUrl>
#include <clocale>
#include <cmath>
#include <utility>

namespace Video
{
namespace
{
enum Observed : quint64 {
    ObsDuration = 1, ObsTime, ObsPause, ObsEof, ObsSeeking, ObsVolume, ObsMute, ObsSpeed, ObsChapters, ObsChapter,
    ObsTracks, ObsTitle, ObsSubDelay, ObsAudioDelay, ObsLoopA, ObsLoopB, ObsFrame, ObsFrameCount, ObsVideoParams,
    ObsHwdec, ObsDrops, ObsDevices, ObsDevice, ObsFps, ObsRemainingLoops, ObsCodec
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
    case MPV_FORMAT_BYTE_ARRAY: return QByteArray(static_cast<const char *>(n.u.ba->data), int(n.u.ba->size));
    default: return {};
    }
}

QString languageName(const QString &code)
{
    if (code.isEmpty()) return {};
    const QLocale::Language l = QLocale::codeToLanguage(code, QLocale::AnyLanguageCode);
    if (l == QLocale::AnyLanguage || l == QLocale::C) return code;
    return QLocale(l).nativeLanguageName().isEmpty() ? QLocale::languageToString(l) : QLocale::languageToString(l);
}

QString codecName(const QString &type, const QString &codec)
{
    static const QHash<QString, QString> audio = {
        {"aac", "AAC"}, {"ac3", "AC-3 (Dolby Digital)"}, {"eac3", "E-AC-3 (Dolby Digital Plus)"}, {"truehd", "Dolby TrueHD"},
        {"dts", "DTS"}, {"mp3", "MP3"}, {"mp2", "MP2"}, {"opus", "Opus"}, {"vorbis", "Vorbis"}, {"flac", "FLAC"}, {"alac", "ALAC"},
        {"pcm_s16le", "PCM"}, {"pcm_s24le", "PCM"}, {"wmav2", "WMA"}, {"wmapro", "WMA Pro"}};
    static const QHash<QString, QString> subs = {
        {"subrip", "SRT"}, {"srt", "SRT"}, {"ass", "ASS · styled"}, {"ssa", "SSA · styled"}, {"webvtt", "WebVTT"},
        {"mov_text", "MP4 text"}, {"hdmv_pgs_subtitle", "PGS · pictures"}, {"dvd_subtitle", "VobSub · pictures"},
        {"dvb_subtitle", "DVB · pictures"}, {"microdvd", "MicroDVD"}};
    const auto &map = type == QLatin1String("audio") ? audio : subs;
    return map.value(codec, codec.toUpper());
}

QString channelBadge(int channels)
{
    switch (channels) {
    case 1: return QStringLiteral("mono");
    case 2: return QStringLiteral("2.0");
    case 3: return QStringLiteral("2.1");
    case 6: return QStringLiteral("5.1");
    case 8: return QStringLiteral("7.1");
    default: return channels > 0 ? QString::number(channels) + QStringLiteral(" ch") : QString();
    }
}

QString clockText(double s)
{
    if (s < 0 || !std::isfinite(s)) s = 0;
    const qint64 t = qint64(s);
    return t >= 3600 ? QStringLiteral("%1.%2.%3").arg(t / 3600).arg((t / 60) % 60, 2, 10, QLatin1Char('0')).arg(t % 60, 2, 10, QLatin1Char('0'))
                     : QStringLiteral("%1.%2").arg(t / 60, 2, 10, QLatin1Char('0')).arg(t % 60, 2, 10, QLatin1Char('0'));
}
}

Player::Player(QObject *parent) : QObject(parent)
{
    // mpv wants C numbers whatever the person's language is
    std::setlocale(LC_NUMERIC, "C");
    m_mpv = mpv_create();
    if (!m_mpv) {
        m_error = tr("The video engine (libmpv) didn't start.");
        return;
    }
    const bool software = qEnvironmentVariable("QT_QUICK_BACKEND") == QLatin1String("software");
    setOption("vo", "libmpv");
    setOption("terminal", "no");
    setOption("config", "no");
    setOption("input-default-bindings", "no");
    setOption("input-vo-keyboard", "no");
    setOption("input-media-keys", "no");
    setOption("osc", "no");
    setOption("osd-level", "0");
    setOption("osd-bar", "no");
    setOption("idle", "yes");
    setOption("keep-open", "yes");
    // The graphics chip decodes when it can (VA-API); without one (or drawing
    // in software) frames are decoded by the processor
    setOption("hwdec", software ? "no" : "auto-safe");
    setOption("ytdl", "no");
    setOption("load-unsafe-playlists", "no");
    setOption("volume-max", "150");
    setOption("sub-auto", "fuzzy");
    setOption("audio-file-auto", "no");
    setOption("screenshot-format", "png");
    setOption("save-position-on-quit", "no");
    setOption("resume-playback", "no");
    setOption("audio-client-name", "Zirah Video");
    setOption("hr-seek", "yes");
    setOption("hr-seek-framedrop", "no");
    setOption("cache-pause-initial", "yes");
    if (qEnvironmentVariableIsSet("ZIRAH_VIDEO_NO_AUDIO")) setOption("ao", "null");
    if (qEnvironmentVariableIsSet("ZIRAH_VIDEO_DEBUG")) { setOption("terminal", "yes"); setOption("msg-level", "all=v"); }
    if (mpv_initialize(m_mpv) < 0) {
        m_error = tr("The video engine (libmpv) didn't start.");
        mpv_destroy(m_mpv);
        m_mpv = nullptr;
        return;
    }
    const struct { const char *name; mpv_format format; Observed id; } observed[] = {
        {"duration", MPV_FORMAT_DOUBLE, ObsDuration}, {"time-pos", MPV_FORMAT_DOUBLE, ObsTime}, {"pause", MPV_FORMAT_FLAG, ObsPause},
        {"eof-reached", MPV_FORMAT_FLAG, ObsEof}, {"seeking", MPV_FORMAT_FLAG, ObsSeeking}, {"volume", MPV_FORMAT_DOUBLE, ObsVolume},
        {"mute", MPV_FORMAT_FLAG, ObsMute}, {"speed", MPV_FORMAT_DOUBLE, ObsSpeed}, {"chapter-list", MPV_FORMAT_NODE, ObsChapters},
        {"chapter", MPV_FORMAT_INT64, ObsChapter}, {"track-list", MPV_FORMAT_NODE, ObsTracks}, {"media-title", MPV_FORMAT_STRING, ObsTitle},
        {"sub-delay", MPV_FORMAT_DOUBLE, ObsSubDelay}, {"audio-delay", MPV_FORMAT_DOUBLE, ObsAudioDelay},
        {"ab-loop-a", MPV_FORMAT_NODE, ObsLoopA}, {"ab-loop-b", MPV_FORMAT_NODE, ObsLoopB},
        {"estimated-frame-number", MPV_FORMAT_INT64, ObsFrame}, {"estimated-frame-count", MPV_FORMAT_INT64, ObsFrameCount},
        {"video-params", MPV_FORMAT_NODE, ObsVideoParams}, {"hwdec-current", MPV_FORMAT_STRING, ObsHwdec},
        {"frame-drop-count", MPV_FORMAT_INT64, ObsDrops}, {"audio-device-list", MPV_FORMAT_NODE, ObsDevices},
        {"audio-device", MPV_FORMAT_STRING, ObsDevice}, {"container-fps", MPV_FORMAT_DOUBLE, ObsFps},
        {"remaining-ab-loops", MPV_FORMAT_INT64, ObsRemainingLoops}, {"video-codec", MPV_FORMAT_STRING, ObsCodec}};
    for (const auto &o : observed) mpv_observe_property(m_mpv, o.id, o.name, o.format);
    mpv_set_wakeup_callback(m_mpv, [](void *ctx) {
        QMetaObject::invokeMethod(static_cast<Player *>(ctx), "handleEvents", Qt::QueuedConnection);
    }, this);
    m_picture = {{"rotate", 0}, {"flipH", false}, {"flipV", false}, {"aspect", "auto"}, {"zoom", 100}, {"panX", 0.0}, {"panY", 0.0},
                 {"brightness", 0}, {"contrast", 0}, {"saturation", 0}, {"gamma", 0}, {"deinterlace", "auto"}, {"crop", QRect()}};
    // mpv 0.40 deinterlaces only frames marked interlaced when asked to
    if (mpv_set_property_string(m_mpv, "deinterlace", "auto") < 0) mpv_set_property_string(m_mpv, "deinterlace", "no");
    applySubLook();
}

Player::~Player()
{
    if (m_mpv) {
        mpv_set_wakeup_callback(m_mpv, nullptr, nullptr);
        mpv_terminate_destroy(m_mpv);
    }
}

void Player::setDrawer(QObject *view)
{
    if (m_drawer == view) return;
    if (m_drawer) letGoOfVideo();   // (the view that drew frees its render context next)
    m_drawer = view;
    emit drawerChanged();
}

void Player::letGoOfVideo()
{
    // Losing its picture with the video track on counts for mpv as the video
    // failing, and a file with no sound then has nothing left to play: it stops
    // (picture in picture stayed black at 0:00 / 0:00, and back in the window there
    // was the no-picture sign). With the track off first, mpv waits for a picture.
    if (!m_mpv || !m_loaded) return;
    int64_t id = 0;
    if (mpv_get_property(m_mpv, "vid", MPV_FORMAT_INT64, &id) < 0 || id <= 0) return;
    m_heldVideo = int(id);
    setString("vid", QStringLiteral("no"));
}

void Player::ensureVideo()
{
    if (!m_mpv || !m_loaded) return;
    // The video track that should show: the one switched off for the hand-over,
    // the selected one, or the first
    int id = std::exchange(m_heldVideo, 0);
    const QVariantList tracks = id ? QVariantList() : get("track-list").toList();
    for (const QVariant &v : tracks) {
        const QVariantMap m = v.toMap();
        if (m.value("type") != QLatin1String("video") || m.value("albumart").toBool()) continue;
        if (m.value("selected").toBool()) { id = m.value("id").toInt(); break; }
        if (id == 0) id = m.value("id").toInt();
    }
    if (id == 0) return;
    // Choosing it again builds the video chain afresh, onto the new render
    // context; an exact seek to where it is starts decoding from a whole frame
    const double at = m_position;
    setString("vid", QStringLiteral("no"));
    setString("vid", QString::number(id));
    command({QStringLiteral("seek"), QString::number(at, 'f', 3), QStringLiteral("absolute+exact")});
}

void Player::setOption(const char *name, const char *value)
{
    if (const int rc = mpv_set_option_string(m_mpv, name, value); rc < 0)
        qWarning("zirah-video: option %s=%s: %s", name, value, mpv_error_string(rc));
}

void Player::setString(const char *name, const QString &value)
{
    if (!m_mpv) return;
    const QByteArray v = value.toUtf8();
    if (const int rc = mpv_set_property_string(m_mpv, name, v.constData()); rc < 0)
        qWarning("zirah-video: %s=%s: %s", name, v.constData(), mpv_error_string(rc));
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

void Player::setInt(const char *name, qint64 value)
{
    if (!m_mpv) return;
    int64_t v = value;
    mpv_set_property(m_mpv, name, MPV_FORMAT_INT64, &v);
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

QVariant Player::mpvProperty(const QString &name) const
{
    return get(name.toUtf8().constData());
}

bool Player::command(const QStringList &args)
{
    if (!m_mpv || args.isEmpty()) return false;
    QList<QByteArray> bytes;
    for (const QString &a : args) bytes << a.toUtf8();
    QVector<const char *> argv;
    for (const QByteArray &b : bytes) argv << b.constData();
    argv << nullptr;
    const int rc = mpv_command(m_mpv, argv.data());
    if (rc < 0) qWarning("zirah-video: %s: %s", bytes.first().constData(), mpv_error_string(rc));
    return rc >= 0;
}

bool Player::waitFor(const std::function<bool()> &done, int timeoutMs)
{
    QElapsedTimer timer;
    timer.start();
    while (!done()) {
        if (timer.elapsed() > timeoutMs) return false;
        if (m_mpv) {
            mpv_event *e = mpv_wait_event(m_mpv, 0.02);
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
    case MPV_EVENT_START_FILE:
        m_heldVideo = 0;
        if (m_loaded) { m_loaded = false; emit loadedChanged(); }
        break;
    case MPV_EVENT_FILE_LOADED:
        m_loaded = true;
        m_ended = false;
        setErrorText({});
        readTracks();
        readVideo();
        emit loadedChanged();
        emit endedChanged();
        emit fileLoaded();
        break;
    case MPV_EVENT_END_FILE: {
        auto *end = static_cast<mpv_event_end_file *>(event->data);
        if (end->reason == MPV_END_FILE_REASON_ERROR)
            setErrorText(tr("This can't be played: %1.").arg(QString::fromUtf8(mpv_error_string(end->error))));
        break;
    }
    case MPV_EVENT_PLAYBACK_RESTART:
        if (m_seeking) { m_seeking = false; emit seekingChanged(); }
        emit seeked();
        break;
    case MPV_EVENT_PROPERTY_CHANGE: {
        auto *p = static_cast<mpv_event_property *>(event->data);
        const bool none = p->format == MPV_FORMAT_NONE;
        auto dbl = [p, none](double fallback) { return none ? fallback : *static_cast<double *>(p->data); };
        auto flag = [p, none] { return !none && *static_cast<int *>(p->data) != 0; };
        auto i64 = [p, none](qint64 fallback) { return none ? fallback : qint64(*static_cast<int64_t *>(p->data)); };
        auto node = [p, none]() -> QVariant { return none ? QVariant() : fromNode(*static_cast<mpv_node *>(p->data)); };
        switch (event->reply_userdata) {
        case ObsDuration: m_duration = dbl(0); emit durationChanged(); break;
        case ObsTime:
            m_position = dbl(0);
            // mpv doesn't always say when the frame number moves; it follows the time
            m_frame = get("estimated-frame-number").toLongLong();
            emit positionChanged();
            break;
        case ObsPause: m_paused = flag(); emit pausedChanged(); break;
        case ObsEof: {
            const bool was = m_ended;
            m_ended = flag();
            if (m_ended != was) {
                emit endedChanged();
                if (m_ended) emit reachedEnd();
            }
            break;
        }
        case ObsSeeking: if (m_seeking != flag()) { m_seeking = flag(); emit seekingChanged(); } break;
        case ObsVolume: m_volume = dbl(100); emit volumeChanged(); break;
        case ObsMute: m_muted = flag(); emit volumeChanged(); break;
        case ObsSpeed: m_speed = dbl(1); emit speedChanged(); break;
        case ObsChapters: {
            m_chapters.clear();
            int i = 0;
            for (const QVariant &v : node().toList()) {
                const QVariantMap m = v.toMap();
                QString title = m.value("title").toString();
                if (title.isEmpty()) title = tr("Chapter %1").arg(i + 1);
                m_chapters << QVariantMap{{"title", title}, {"time", m.value("time").toDouble()}, {"index", i++}};
            }
            emit chaptersChanged();
            break;
        }
        case ObsChapter: m_chapter = int(i64(-1)); emit chapterChanged(); break;
        case ObsTracks: readTracks(); break;
        case ObsTitle: m_mediaTitle = none ? QString() : QString::fromUtf8(*static_cast<char **>(p->data)); emit fileChanged(); break;
        case ObsSubDelay: m_subDelay = dbl(0); emit subtitleChanged(); break;
        case ObsAudioDelay: m_audioDelay = dbl(0); emit audioChanged(); break;
        case ObsLoopA: case ObsLoopB: {
            const QVariant v = node();
            const double t = (v.typeId() == QMetaType::Double) ? v.toDouble() : -1;
            if (event->reply_userdata == ObsLoopA) m_loopA = t; else m_loopB = t;
            emit loopChanged();
            break;
        }
        case ObsRemainingLoops: {
            const qint64 left = i64(-1);
            if (m_loopTimes > 0 && left >= 0) { m_loopsDone = int(m_loopTimes - left); emit loopChanged(); }
            break;
        }
        case ObsFrame: m_frame = i64(0); emit positionChanged(); break;
        case ObsFrameCount: m_frameCount = i64(0); emit durationChanged(); break;
        case ObsFps: m_fps = dbl(0); readVideo(); break;
        case ObsVideoParams: case ObsHwdec: case ObsDrops: case ObsCodec: readVideo(); break;
        case ObsDevices: case ObsDevice: readAudioDevices(); break;
        }
        break;
    }
    default:
        break;
    }
}

bool Player::hasVideo() const
{
    for (const QVariant &v : m_tracks)
        if (v.toMap().value("type") == QLatin1String("video") && !v.toMap().value("albumart").toBool()) return true;
    return false;
}

void Player::readTracks()
{
    m_tracks = get("track-list").toList();
    const QVariant a = get("aid"), s = get("sid"), s2 = get("secondary-sid");
    auto idOf = [](const QVariant &v) { bool ok = false; const int i = v.toInt(&ok); return ok ? i : 0; };
    m_aid = idOf(a);
    m_sid = idOf(s);
    m_sid2 = idOf(s2);
    emit tracksChanged();
}

static QVariantList tracksOf(const QVariantList &all, const QString &type)
{
    QVariantList out;
    int n = 0;
    for (const QVariant &v : all) {
        const QVariantMap m = v.toMap();
        if (m.value("type").toString() != type) continue;
        ++n;
        const QString lang = m.value("lang").toString();
        QString title = m.value("title").toString();
        const QString langName = languageName(lang);
        if (title.isEmpty()) title = !langName.isEmpty() ? langName : (type == QLatin1String("audio") ? QObject::tr("Sound %1").arg(n) : QObject::tr("Subtitles %1").arg(n));
        QString detail = codecName(type, m.value("codec").toString());
        if (m.value("external").toBool()) {
            const QString file = QFileInfo(m.value("external-filename").toString()).fileName();
            detail = file.isEmpty() ? detail : QObject::tr("%1 · file beside the video").arg(detail);
        }
        if (!langName.isEmpty() && !title.contains(langName)) detail = langName + QStringLiteral(" · ") + detail;
        out << QVariantMap{{"id", m.value("id").toInt()}, {"title", title}, {"detail", detail}, {"lang", lang},
                           {"codec", m.value("codec")}, {"badge", channelBadge(m.value("demux-channel-count").toInt())},
                           {"external", m.value("external").toBool()}, {"selected", m.value("selected").toBool()},
                           {"isDefault", m.value("default").toBool()}};
    }
    return out;
}

QVariantList Player::audioTracks() const { return tracksOf(m_tracks, QStringLiteral("audio")); }
QVariantList Player::subtitleTracks() const { return tracksOf(m_tracks, QStringLiteral("sub")); }

void Player::readVideo()
{
    const QVariantMap p = get("video-params").toMap();
    const QString gamma = p.value("gamma").toString();
    const QString hw = get("hwdec-current").toString();
    QString hdr;
    if (gamma == QLatin1String("pq")) hdr = QStringLiteral("HDR10");
    else if (gamma == QLatin1String("hlg")) hdr = QStringLiteral("HLG");
    const int w = p.value("w").toInt(), h = p.value("h").toInt();
    QString size;
    if (h >= 2000 || w >= 3800) size = QStringLiteral("4K");
    else if (h >= 1400) size = QStringLiteral("1440p");
    else if (h >= 1000 || w >= 1900) size = QStringLiteral("HD");
    else if (h >= 700) size = QStringLiteral("720p");
    else if (h > 0) size = QStringLiteral("SD");
    static const QHash<QString, QString> names = {
        {"h264", "H.264"}, {"hevc", "HEVC (H.265)"}, {"av1", "AV1"}, {"vp9", "VP9"}, {"vp8", "VP8"}, {"mpeg2video", "MPEG-2"},
        {"mpeg1video", "MPEG-1"}, {"mpeg4", "MPEG-4 Part 2"}, {"msmpeg4v3", "DivX 3"}, {"prores", "ProRes"}, {"dnxhd", "DNxHD"},
        {"vc1", "VC-1"}, {"wmv3", "WMV 9"}, {"wmv2", "WMV 8"}, {"theora", "Theora"}, {"rv40", "RealVideo 4"}, {"rv30", "RealVideo 3"},
        {"mjpeg", "Motion JPEG"}, {"h263", "H.263"}, {"dvvideo", "DV"}, {"ffv1", "FFV1"}, {"cfhd", "CineForm"}};
    const QString format = get("video-format").toString();
    QString codec = names.value(format, format.toUpper());
    const QString depth = p.value("pixelformat").toString();
    if (depth.contains(QLatin1String("10"))) codec += QStringLiteral(" · 10-bit");
    m_video = {{"codec", codec}, {"format", format},
               {"width", w}, {"height", h}, {"fps", m_fps > 0 ? m_fps : get("container-fps").toDouble()},
               {"hwdec", hw.isEmpty() || hw == QLatin1String("no") ? QString() : hw}, {"hdr", hdr}, {"gamma", gamma},
               {"primaries", p.value("primaries")}, {"pixfmt", p.value("hw-pixelformat").toString().isEmpty() ? p.value("pixelformat") : p.value("hw-pixelformat")},
               {"dropped", get("frame-drop-count").toLongLong() + get("decoder-frame-drop-count").toLongLong()},
               {"sizeLabel", size}};
    emit videoChanged();
}

void Player::readAudioDevices()
{
    m_audioDevices.clear();
    for (const QVariant &v : get("audio-device-list").toList()) {
        const QVariantMap m = v.toMap();
        m_audioDevices << QVariantMap{{"name", m.value("name")}, {"description", m.value("description")}};
    }
    m_audioDevice = get("audio-device").toString();
    emit audioChanged();
}

void Player::setErrorText(const QString &text)
{
    if (m_error == text) return;
    m_error = text;
    emit errorChanged();
}

// ---- files ---------------------------------------------------------------------------------------

void Player::loadFile(const QString &target, bool local, double startAt)
{
    if (!m_mpv) return;
    // A local file can't reach the network: FFmpeg's demuxers and streams
    // get only local protocols, and references in it (playlists, EDL, other
    // files' chapters) aren't followed
    setString("demuxer-lavf-o", local ? QStringLiteral("protocol_whitelist=[file,crypto,data]") : QString());
    setString("stream-lavf-o", local ? QStringLiteral("protocol_whitelist=[file,crypto,data]") : QString());
    setString("access-references", local ? QStringLiteral("no") : QStringLiteral("yes"));
    setString("start", startAt > 0 ? QString::number(startAt, 'f', 3) : QStringLiteral("none"));
    clearLoop();
    m_loopsDone = 0;
    // Forget the last file's state until the new one has loaded
    m_loaded = false;
    m_ended = false;
    m_duration = 0;
    m_position = 0;
    m_frame = m_frameCount = 0;
    m_tracks.clear();
    m_chapters.clear();
    m_chapter = -1;
    m_video.clear();
    setErrorText({});
    emit loadedChanged();
    emit endedChanged();
    emit durationChanged();
    emit positionChanged();
    emit tracksChanged();
    emit chaptersChanged();
    emit chapterChanged();
    emit videoChanged();
    command({QStringLiteral("loadfile"), target, QStringLiteral("replace")});
    setPaused(false);
}

bool Player::open(const QString &path, double startAt)
{
    const QFileInfo fi(path.startsWith(QLatin1String("file:")) ? QUrl(path).toLocalFile() : path);
    if (!fi.isFile()) {
        setErrorText(tr("“%1” isn't there any more.").arg(fi.fileName()));
        return false;
    }
    m_path = fi.absoluteFilePath();
    m_web = false;
    m_mediaTitle = fi.completeBaseName();
    emit fileChanged();
    loadFile(m_path, true, startAt);
    return true;
}

bool Player::openAddress(const QString &address)
{
    const QUrl url = QUrl::fromUserInput(address.trimmed());
    static const QStringList schemes = {"http", "https", "rtsp", "rtsps", "rtmp", "rtmps", "srt", "udp", "rtp"};
    if (!url.isValid() || !schemes.contains(url.scheme().toLower())) {
        setErrorText(tr("That isn't a web address a video can play from."));
        return false;
    }
    m_path = url.toString();
    m_web = true;
    m_mediaTitle = url.fileName().isEmpty() ? url.host() : url.fileName();
    emit fileChanged();
    loadFile(m_path, false, 0);
    return true;
}

void Player::stop()
{
    command({QStringLiteral("stop")});
    m_path.clear();
    m_mediaTitle.clear();
    m_loaded = false;
    emit fileChanged();
    emit loadedChanged();
}

// ---- playing -------------------------------------------------------------------------------------

void Player::togglePause()
{
    if (m_ended && m_loopA < 0) { seekTo(0); setPaused(false); return; }
    setPaused(!m_paused);
}

void Player::setPaused(bool on) { setFlag("pause", on); }

void Player::seekTo(double seconds, bool exact)
{
    if (!m_loaded) return;
    m_seeking = true;
    emit seekingChanged();
    command({QStringLiteral("seek"), QString::number(std::max(0.0, seconds), 'f', 3), exact ? QStringLiteral("absolute+exact") : QStringLiteral("absolute+keyframes")});
}

void Player::seekBy(double seconds)
{
    if (!m_loaded) return;
    command({QStringLiteral("seek"), QString::number(seconds, 'f', 3), QStringLiteral("relative+exact")});
}

void Player::frameStep(bool forward)
{
    if (!m_loaded) return;
    command({forward ? QStringLiteral("frame-step") : QStringLiteral("frame-back-step")});
}

void Player::chapterStep(int step)
{
    if (m_chapters.isEmpty()) return;
    command({QStringLiteral("add"), QStringLiteral("chapter"), QString::number(step)});
}

void Player::setVolume(double v) { setDouble("volume", std::clamp(v, 0.0, 150.0)); if (m_muted && v > 0) setFlag("mute", false); }
void Player::toggleMute() { setFlag("mute", !m_muted); }
void Player::setSpeed(double s) { setDouble("speed", std::clamp(s, 0.25, 4.0)); }

// ---- tracks and subtitles ------------------------------------------------------------------------

void Player::setAudioTrack(int id) { setString("aid", id > 0 ? QString::number(id) : QStringLiteral("no")); readTracks(); }
void Player::setSubtitleTrack(int id) { setString("sid", id > 0 ? QString::number(id) : QStringLiteral("no")); readTracks(); }
void Player::setSecondarySubtitle(int id) { setString("secondary-sid", id > 0 ? QString::number(id) : QStringLiteral("no")); readTracks(); }

void Player::cycleSubtitles()
{
    const QVariantList subs = subtitleTracks();
    if (subs.isEmpty()) return;
    int at = -1;
    for (int i = 0; i < subs.size(); ++i) if (subs[i].toMap().value("id").toInt() == m_sid) at = i;
    // Off after the last; the second line's track isn't offered for the first
    int next = at + 1;
    while (next < subs.size() && subs[next].toMap().value("id").toInt() == m_sid2) ++next;
    setSubtitleTrack(next < subs.size() ? subs[next].toMap().value("id").toInt() : 0);
}

bool Player::addSubtitleFile(const QString &path)
{
    const QString local = path.startsWith(QLatin1String("file:")) ? QUrl(path).toLocalFile() : path;
    if (!QFileInfo(local).isFile()) return false;
    const bool ok = command({QStringLiteral("sub-add"), local, QStringLiteral("select")});
    readTracks();
    return ok;
}

void Player::setSubDelay(double seconds) { setDouble("sub-delay", seconds); }
void Player::setSubScale(double scale) { m_subScale = std::clamp(scale, 0.5, 2.5); setDouble("sub-scale", m_subScale); emit subtitleChanged(); }

void Player::setSubPlace(const QString &place)
{
    m_subPlace = place;
    if (place == QLatin1String("top")) { setString("sub-align-y", QStringLiteral("top")); setInt("sub-pos", 4); }
    else { setString("sub-align-y", QStringLiteral("bottom")); setInt("sub-pos", place == QLatin1String("higher") ? 86 : 100); }
    emit subtitleChanged();
}

void Player::setSubRoom(double share)
{
    // mpv measures the margin on a 720-line picture; 22 is its own default
    const qint64 margin = std::max<qint64>(22, qRound64(std::clamp(share, 0.0, 0.5) * 720));
    setInt("sub-margin-y", margin);
    // The second language sits at the top, under the title while the controls show
    if (m_mpv) {
        int64_t pos = share > 0 ? 24 : 4;
        mpv_set_property(m_mpv, "secondary-sub-pos", MPV_FORMAT_INT64, &pos);
    }
}

void Player::setSubLook(const QString &look)
{
    m_subLook = look;
    applySubLook();
    emit subtitleChanged();
}

void Player::applySubLook()
{
    if (!m_mpv) return;
    // Plain-text subtitles (SRT, WebVTT…) take the look; styled ones (ASS) keep their own
    const QString look = m_subLook;
    setString("sub-font", QStringLiteral("Inter"));
    setString("sub-bold", QStringLiteral("yes"));
    setString("sub-color", look == QLatin1String("yellow") ? QStringLiteral("#FFE14D") : QStringLiteral("#FFFFFF"));
    setString("sub-border-style", look == QLatin1String("box") ? QStringLiteral("background-box") : QStringLiteral("outline-and-shadow"));
    setString("sub-back-color", look == QLatin1String("box") ? QStringLiteral("#C0101014") : QStringLiteral("#00000000"));
    setString("sub-outline-color", QStringLiteral("#000000"));
    setDouble("sub-outline-size", look == QLatin1String("outline") ? 3.6 : look == QLatin1String("box") ? 0.0 : 1.8);
    setDouble("sub-shadow-offset", look == QLatin1String("outline") || look == QLatin1String("box") ? 0.0 : 1.0);
}

// ---- sound ---------------------------------------------------------------------------------------

void Player::setAudioDelay(double seconds) { setDouble("audio-delay", seconds); }

void Player::setEvenLoudness(bool on)
{
    m_evenLoudness = on;
    applyFilters();
    emit audioChanged();
}

void Player::setAudioDevice(const QString &name) { setString("audio-device", name); }

// ---- A–B loop ------------------------------------------------------------------------------------

void Player::markLoop()
{
    if (!m_loaded) return;
    // Kept here as well as set in mpv: mpv says nothing when a point goes
    // back to the value it had before a clear
    if (m_loopA < 0) { m_loopA = m_position; setDouble("ab-loop-a", m_position); emit loopChanged(); }
    else if (m_loopB < 0) {
        if (m_position > m_loopA + 0.05) { m_loopB = m_position; setDouble("ab-loop-b", m_position); emit loopChanged(); }
        else clearLoop();
    } else clearLoop();
}

void Player::setLoop(double a, double b)
{
    m_loopA = a;
    m_loopB = b;
    setDouble("ab-loop-a", a);
    setDouble("ab-loop-b", b);
    emit loopChanged();
}

void Player::clearLoop()
{
    setString("ab-loop-a", QStringLiteral("no"));
    setString("ab-loop-b", QStringLiteral("no"));
    m_loopA = m_loopB = -1;
    m_loopsDone = 0;
    emit loopChanged();
}

void Player::setLoopTimes(int times)
{
    m_loopTimes = std::max(0, times);
    m_loopsDone = 0;
    setString("ab-loop-count", m_loopTimes > 0 ? QString::number(m_loopTimes) : QStringLiteral("inf"));
    emit loopChanged();
}

// ---- frames and clips ----------------------------------------------------------------------------

QString Player::picturesFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + QStringLiteral("/Video frames");
}

QString Player::saveFrame(bool withSubtitles, const QString &folder)
{
    if (!m_loaded) return {};
    const QString dir = folder.isEmpty() ? picturesFolder() : folder;
    QDir().mkpath(dir);
    const QString base = m_web ? QStringLiteral("Video") : QFileInfo(m_path).completeBaseName();
    QString name = QStringLiteral("%1 %2.png").arg(base, clockText(m_position));
    for (int n = 2; QFileInfo::exists(dir + QLatin1Char('/') + name); ++n)
        name = QStringLiteral("%1 %2 (%3).png").arg(base, clockText(m_position)).arg(n);
    const QString out = dir + QLatin1Char('/') + name;
    if (!command({QStringLiteral("screenshot-to-file"), out, withSubtitles ? QStringLiteral("subtitles") : QStringLiteral("video")})) return {};
    return QFileInfo::exists(out) ? out : QString();
}

bool Player::copyFrame(bool withSubtitles)
{
    if (!m_mpv || !m_loaded) return false;
    const char *args[] = {"screenshot-raw", withSubtitles ? "subtitles" : "video", "bgra", nullptr};
    mpv_node result;
    if (mpv_command_ret(m_mpv, args, &result) < 0) return false;
    const QVariantMap m = fromNode(result).toMap();
    mpv_free_node_contents(&result);
    const int w = m.value("w").toInt(), h = m.value("h").toInt(), stride = m.value("stride").toInt();
    const QByteArray data = m.value("data").toByteArray();
    if (w <= 0 || h <= 0 || data.size() < stride * h) return false;
    const QImage image = QImage(reinterpret_cast<const uchar *>(data.constData()), w, h, stride, QImage::Format_ARGB32).copy();
    if (auto *cb = QGuiApplication::clipboard()) cb->setImage(image);
    return true;
}

void Player::saveClip(const QString &folder)
{
    if (m_web || m_path.isEmpty() || m_loopA < 0 || m_loopB <= m_loopA) {
        emit clipFailed(tr("Mark where the clip starts and ends first (L, twice)."));
        return;
    }
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty()) { emit clipFailed(tr("FFmpeg isn't on this computer.")); return; }
    const QString dir = folder.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + QStringLiteral("/Clips") : folder;
    QDir().mkpath(dir);
    const QFileInfo in(m_path);
    QString name = QStringLiteral("%1, %2 to %3.%4").arg(in.completeBaseName(), clockText(m_loopA), clockText(m_loopB), in.suffix());
    for (int n = 2; QFileInfo::exists(dir + QLatin1Char('/') + name); ++n)
        name = QStringLiteral("%1, %2 to %3 (%4).%5").arg(in.completeBaseName(), clockText(m_loopA), clockText(m_loopB)).arg(n).arg(in.suffix());
    const QString out = dir + QLatin1Char('/') + name;
    auto *proc = new QProcess(this);
    // Copies the streams as they are, from the nearest whole frame before A: no re-encoding, nothing lost
    proc->setProgram(ffmpeg);
    proc->setArguments({QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"), QStringLiteral("error"), QStringLiteral("-nostdin"),
                        QStringLiteral("-protocol_whitelist"), QStringLiteral("file,pipe"),
                        QStringLiteral("-ss"), QString::number(m_loopA, 'f', 3), QStringLiteral("-to"), QString::number(m_loopB, 'f', 3),
                        QStringLiteral("-i"), m_path, QStringLiteral("-map"), QStringLiteral("0"), QStringLiteral("-c"), QStringLiteral("copy"),
                        QStringLiteral("-avoid_negative_ts"), QStringLiteral("make_zero"), QStringLiteral("-y"), out});
    connect(proc, &QProcess::finished, this, [this, proc, out](int code, QProcess::ExitStatus status) {
        if (status == QProcess::NormalExit && code == 0 && QFileInfo(out).size() > 0) emit clipSaved(out);
        else {
            QFile::remove(out);
            emit clipFailed(tr("The clip couldn't be saved: %1").arg(QString::fromUtf8(proc->readAllStandardError()).trimmed().left(200)));
        }
        proc->deleteLater();
    });
    proc->start();
}

// ---- the picture ---------------------------------------------------------------------------------

void Player::setPicture(const QString &key, const QVariant &value)
{
    m_picture.insert(key, value);
    if (key == QLatin1String("rotate")) setInt("video-rotate", ((value.toInt() % 360) + 360) % 360);
    else if (key == QLatin1String("flipH") || key == QLatin1String("flipV")) applyFilters();
    else if (key == QLatin1String("aspect")) {
        const QString a = value.toString();
        setString("keepaspect", a == QLatin1String("fill") ? QStringLiteral("no") : QStringLiteral("yes"));
        setString("video-aspect-override", a == QLatin1String("auto") || a == QLatin1String("fill") ? QStringLiteral("no") : a);
    } else if (key == QLatin1String("zoom")) setDouble("video-zoom", std::log2(std::max(10.0, value.toDouble()) / 100.0));
    else if (key == QLatin1String("panX")) setDouble("video-pan-x", value.toDouble());
    else if (key == QLatin1String("panY")) setDouble("video-pan-y", value.toDouble());
    else if (key == QLatin1String("brightness") || key == QLatin1String("contrast") || key == QLatin1String("saturation") || key == QLatin1String("gamma"))
        setInt(key.toUtf8().constData(), std::clamp(value.toInt(), -100, 100));
    else if (key == QLatin1String("deinterlace")) {
        if (mpv_set_property_string(m_mpv, "deinterlace", value.toString().toUtf8().constData()) < 0)
            setString("deinterlace", value.toString() == QLatin1String("no") ? QStringLiteral("no") : QStringLiteral("yes"));
    }
    emit pictureChanged();
}

void Player::setCrop(const QRect &crop)
{
    m_picture.insert(QStringLiteral("crop"), crop);
    setString("video-crop", crop.isEmpty() ? QString() : QStringLiteral("%1x%2+%3+%4").arg(crop.width()).arg(crop.height()).arg(crop.x()).arg(crop.y()));
    emit pictureChanged();
}

void Player::resetPicture()
{
    for (const QString &k : {QStringLiteral("rotate"), QStringLiteral("brightness"), QStringLiteral("contrast"), QStringLiteral("saturation"), QStringLiteral("gamma")})
        setPicture(k, 0);
    setPicture(QStringLiteral("flipH"), false);
    setPicture(QStringLiteral("flipV"), false);
    setPicture(QStringLiteral("aspect"), QStringLiteral("auto"));
    setPicture(QStringLiteral("zoom"), 100);
    setPicture(QStringLiteral("panX"), 0.0);
    setPicture(QStringLiteral("panY"), 0.0);
    setCrop(QRect());
}

void Player::applyFilters()
{
    QStringList vf;
    if (m_picture.value("flipH").toBool()) vf << QStringLiteral("hflip");
    if (m_picture.value("flipV").toBool()) vf << QStringLiteral("vflip");
    setString("vf", vf.join(QLatin1Char(',')));
    // Even out loud and quiet: FFmpeg's dynamic loudness normaliser
    setString("af", m_evenLoudness ? QStringLiteral("lavfi=[dynaudnorm=f=250:g=31:p=0.6:m=8]") : QString());
}
}
