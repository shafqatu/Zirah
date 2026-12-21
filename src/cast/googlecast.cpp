#include "googlecast.h"

#include "channel.h"
#include "door.h"
#include "httpserver.h"
#include "livestream.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>
#include <QtConcurrent/QtConcurrentRun>
#include <QFutureWatcher>

namespace
{
const QString kMediaReceiver = QStringLiteral("CC1AD845");   // Google's Default Media Receiver
constexpr int kSubtitleTrack = 1;

QString photoCache()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/zirah-cast");
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    return dir;
}
}

GoogleCastSession::GoogleCastSession(const Screen &screen, const QString &id, QObject *parent)
    : QObject(parent)
    , m_id(id)
    , m_screen(screen)
    , m_since(QDateTime::currentDateTime())
{
    m_caps = media::Capabilities::forModel(screen.model);
    m_channel = new CastChannel(this);
    connect(m_channel, &CastChannel::opened, this, &GoogleCastSession::onOpened);
    connect(m_channel, &CastChannel::message, this, &GoogleCastSession::onMessage);
    connect(m_channel, &CastChannel::closed, this, [this](const QString &why) {
        if (m_phase == Ended) return;
        fail(m_phase == Connecting ? QStringLiteral("Couldn't reach %1: %2").arg(m_screen.name, why)
                                   : QStringLiteral("Lost %1: %2").arg(m_screen.name, why));
    });
    m_slideshow.setSingleShot(false);
    connect(&m_slideshow, &QTimer::timeout, this, [this] {
        if (m_photos.isEmpty()) return;
        showPhoto((m_photo + 1) % int(m_photos.size()));
    });
}

GoogleCastSession::~GoogleCastSession()
{
    if (!m_photoDir.isEmpty()) QDir(m_photoDir).removeRecursively();
}

void GoogleCastSession::start(bool trustUnproven)
{
    m_trust = trustUnproven;
    m_phase = Connecting;
    m_channel->open(m_screen.address, m_screen.port);
    emit changed();
}

void GoogleCastSession::onOpened()
{
    if (!m_channel->proof().genuine && !m_trust) {
        m_phase = NotProven;
        m_notProven = true;
        m_failure = QStringLiteral("%1 couldn't prove it's a genuine Google Cast device: %2.").arg(m_screen.name, m_channel->proof().why);
        emit changed();
        stop(m_failure);
        return;
    }
    if (m_channel->proof().audioOnly && m_what != QLatin1String("music")) {
        m_screen.video = false;
    }
    m_phase = Launching;
    emit changed();
    // Listen now, while the TV opens its player, so the firewall's door is
    // open by the time the TV comes to fetch
    if (m_screen.video || !m_channel->proof().audioOnly) ensureServer();
    launchReceiver();
}

void GoogleCastSession::launchReceiver()
{
    // Join the media player if it already runs (our own earlier cast), else start it
    m_channel->request(QStringLiteral("receiver-0"), castns::Receiver, {{"type", "GET_STATUS"}}, [this](const QJsonObject &answer) {
        if (m_phase == Ended) return;
        readReceiverStatus(answer.value(QLatin1String("status")).toObject());
        if (!m_transport.isEmpty()) return;
        m_channel->request(QStringLiteral("receiver-0"), castns::Receiver, {{"type", "LAUNCH"}, {"appId", kMediaReceiver}},
                           [this](const QJsonObject &answer) {
                               if (m_phase == Ended) return;
                               const QString type = answer.value(QLatin1String("type")).toString();
                               if (type == QLatin1String("LAUNCH_ERROR") || answer.isEmpty()) {
                                   fail(QStringLiteral("%1 didn't open its media player%2.")
                                            .arg(m_screen.name, answer.isEmpty() ? QStringLiteral(" in time")
                                                                                 : QStringLiteral(" (%1)").arg(answer.value(QLatin1String("reason")).toString())));
                                   return;
                               }
                               readReceiverStatus(answer.value(QLatin1String("status")).toObject());
                           },
                           20000);
    });
}

void GoogleCastSession::readReceiverStatus(const QJsonObject &status)
{
    if (status.contains(QLatin1String("volume"))) {
        const QJsonObject v = status.value(QLatin1String("volume")).toObject();
        if (v.contains(QLatin1String("level"))) m_volume = v.value(QLatin1String("level")).toDouble();
        if (v.contains(QLatin1String("muted"))) m_muted = v.value(QLatin1String("muted")).toBool();
    }
    if (!status.contains(QLatin1String("applications")) && !m_transport.isEmpty()) {
        emit changed();
        return;
    }
    QString transport, session;
    for (const QJsonValue &a : status.value(QLatin1String("applications")).toArray()) {
        const QJsonObject app = a.toObject();
        if (app.value(QLatin1String("appId")).toString() != kMediaReceiver) continue;
        transport = app.value(QLatin1String("transportId")).toString();
        session = app.value(QLatin1String("sessionId")).toString();
    }
    if (!m_transport.isEmpty() && (transport.isEmpty() || session != m_receiverSession)) {
        // Someone cast something else, or the TV's own remote went home
        fail(QStringLiteral("%1 is showing something else now.").arg(m_screen.name));
        return;
    }
    if (m_transport.isEmpty() && !transport.isEmpty()) {
        m_transport = transport;
        m_receiverSession = session;
        m_channel->connectTo(m_transport);
        m_phase = Loading;
        const auto pending = std::exchange(m_pending, {});
        for (const auto &fn : pending) fn();
    }
    emit changed();
}

void GoogleCastSession::whenReady(std::function<void()> fn)
{
    if (!m_transport.isEmpty()) fn();
    else m_pending.append(std::move(fn));
}

void GoogleCastSession::onMessage(const QString &source, const QString &ns, const QJsonObject &body)
{
    const QString type = body.value(QLatin1String("type")).toString();
    if (ns == castns::Receiver && type == QLatin1String("RECEIVER_STATUS")) {
        readReceiverStatus(body.value(QLatin1String("status")).toObject());
        return;
    }
    if (ns == castns::Connection && type == QLatin1String("CLOSE") && source == m_transport) {
        fail(QStringLiteral("%1 closed its media player.").arg(m_screen.name));
        return;
    }
    if (ns == castns::Media && source == m_transport) {
        if (type == QLatin1String("MEDIA_STATUS")) readMediaStatus(body);
        else if (type == QLatin1String("LOAD_FAILED") || type == QLatin1String("INVALID_REQUEST")) {
            qWarning("cast: %s: %s", qPrintable(m_screen.name), QJsonDocument(body).toJson(QJsonDocument::Compact).constData());
        }
    }
}

void GoogleCastSession::readMediaStatus(const QJsonObject &body)
{
    const QJsonArray list = body.value(QLatin1String("status")).toArray();
    if (list.isEmpty()) return;
    const QJsonObject s = list.first().toObject();
    if (s.contains(QLatin1String("mediaSessionId"))) m_mediaSession = s.value(QLatin1String("mediaSessionId")).toInteger();
    const QString state = s.value(QLatin1String("playerState")).toString(m_state);
    if (s.contains(QLatin1String("currentTime"))) {
        m_time = s.value(QLatin1String("currentTime")).toDouble();
        m_timeAt = QDateTime::currentMSecsSinceEpoch();
    }
    const QJsonObject mediaInfo = s.value(QLatin1String("media")).toObject();
    if (mediaInfo.contains(QLatin1String("duration")) && mediaInfo.value(QLatin1String("duration")).toDouble() > 0 && m_plan.how == media::Plan::AsIs)
        m_duration = mediaInfo.value(QLatin1String("duration")).toDouble();
    if (s.contains(QLatin1String("volume"))) {
        const QJsonObject v = s.value(QLatin1String("volume")).toObject();
        if (v.contains(QLatin1String("level"))) m_volume = v.value(QLatin1String("level")).toDouble();
        if (v.contains(QLatin1String("muted"))) m_muted = v.value(QLatin1String("muted")).toBool();
    }
    m_state = state;
    if (state != QLatin1String("IDLE")) {
        m_phase = Playing;
        m_loading = false;
    } else if (!m_loading) {
        const QString reason = s.value(QLatin1String("idleReason")).toString();
        if (reason == QLatin1String("FINISHED") && m_what != QLatin1String("photo")) {
            stop(QStringLiteral("%1 finished.").arg(m_title));
            return;
        }
        if (reason == QLatin1String("ERROR")) {
            // A file the TV couldn't play as it is: once more, converted
            if (m_what == QLatin1String("video") && m_plan.how != media::Plan::Transcode && !m_file.isEmpty()) {
                qInfo("cast: %s couldn't play %s as it was; converting", qPrintable(m_screen.name), qPrintable(m_file));
                m_plan.how = media::Plan::Transcode;
                m_plan.copyVideo = false;
                m_plan.copyAudio = false;
                m_plan.mime = QStringLiteral("video/mp4");
                if (m_plan.steps.size() >= 3) m_plan.steps[2] = QStringLiteral("Converted as it plays");
                loadCurrentFile(position(), true);
                return;
            }
            fail(QStringLiteral("%1 couldn't play it.").arg(m_screen.name));
            return;
        }
        if (reason == QLatin1String("CANCELLED") || reason == QLatin1String("INTERRUPTED")) {
            fail(QStringLiteral("Stopped on %1.").arg(m_screen.name));
            return;
        }
    }
    emit changed();
}

bool GoogleCastSession::ensureServer()
{
    if (!m_server) {
        m_server = new MediaServer(this);
        connect(m_server, &MediaServer::refused, this, [this](const QHostAddress &peer, const QString &what) {
            qInfo("cast: refused %s asking for %s (only %s may fetch)", qPrintable(peer.toString()), qPrintable(what), qPrintable(m_screen.address.toString()));
        });
        connect(m_server, &MediaServer::itemFailed, this, [this](const QString &, const QString &why) {
            qWarning("cast: preparing the video for %s failed: %s", qPrintable(m_screen.name), qPrintable(why));
        });
    }
    if (m_server->listening()) return true;
    if (!m_server->listen(m_channel->localAddress())) {
        fail(QStringLiteral("Couldn't open a way for %1 to fetch the picture.").arg(m_screen.name));
        return false;
    }
    m_server->allow(m_screen.address);
    // The firewall's door: this port, for this TV only, while it listens
    // (securityd CastDoor); the server itself answers only this TV too
    if (!m_door) m_door = new Door(this);
    m_door->open(m_server->port(), m_screen.address);
    qInfo("cast: serving %s on %s:%u", qPrintable(m_screen.name), qPrintable(m_server->address().toString()), m_server->port());
    return true;
}

void GoogleCastSession::load(const QString &url, const QString &mime, bool live, double position, bool autoplay, const QJsonObject &metadata,
                             const QJsonArray &tracks, const QJsonArray &activeTracks)
{
    QJsonObject mediaInfo{{"contentId", url}, {"contentUrl", url}, {"contentType", mime}, {"streamType", live ? "LIVE" : "BUFFERED"},
                          {"metadata", metadata}};
    if (m_duration > 0 && !live) mediaInfo.insert(QStringLiteral("duration"), m_duration - m_offset);
    if (!tracks.isEmpty()) {
        mediaInfo.insert(QStringLiteral("tracks"), tracks);
        // Plain, readable captions: white on a soft shadow, the TV's own font
        mediaInfo.insert(QStringLiteral("textTrackStyle"), QJsonObject{{"backgroundColor", "#00000000"}, {"foregroundColor", "#FFFFFFFF"},
                                                                        {"edgeType", "DROP_SHADOW"}, {"edgeColor", "#000000CC"}, {"fontScale", 1.0}});
    }
    QJsonObject msg{{"type", "LOAD"}, {"media", mediaInfo}, {"autoplay", autoplay}, {"currentTime", position}};
    if (!activeTracks.isEmpty()) msg.insert(QStringLiteral("activeTrackIds"), activeTracks);
    m_loading = true;
    m_phase = Loading;
    emit changed();
    m_channel->request(m_transport, castns::Media, msg, [this](const QJsonObject &answer) {
        if (m_phase == Ended) return;
        const QString type = answer.value(QLatin1String("type")).toString();
        if (type == QLatin1String("MEDIA_STATUS")) return;   // readMediaStatus had it
        m_loading = false;
        if (answer.isEmpty()) fail(QStringLiteral("%1 didn't start playing in time.").arg(m_screen.name));
        else if (m_what == QLatin1String("video") && m_plan.how != media::Plan::Transcode && !m_file.isEmpty()) {
            // LOAD_FAILED for a file sent as it was: convert it instead
            m_plan.how = media::Plan::Transcode;
            m_plan.copyVideo = m_plan.copyAudio = false;
            m_plan.mime = QStringLiteral("video/mp4");
            if (m_plan.steps.size() >= 3) m_plan.steps[2] = QStringLiteral("Converted as it plays");
            loadCurrentFile(m_offset, true);
        } else fail(QStringLiteral("%1 couldn't play it (%2).").arg(m_screen.name, type.isEmpty() ? QStringLiteral("no answer") : type));
    }, 30000);
}

void GoogleCastSession::playFile(const QString &path, double position, const QString &subtitleId, int audioIndex, bool autoplay)
{
    m_slideshow.stop();
    m_photos.clear();
    m_file = path;
    m_subtitle = subtitleId;
    m_vtt.clear();
    m_title = QFileInfo(path).completeBaseName();
    // ffprobe can take a moment on a network folder: off the event loop
    auto *watcher = new QFutureWatcher<media::Probe>(this);
    connect(watcher, &QFutureWatcher<media::Probe>::finished, this, [this, watcher, path, position, audioIndex, autoplay] {
        watcher->deleteLater();
        if (m_phase == Ended || m_file != path) return;
        const media::Probe p = watcher->result();
        if (!p.ok) {
            fail(QStringLiteral("Couldn't read %1: %2.").arg(QFileInfo(path).fileName(), p.error));
            return;
        }
        m_plan = media::plan(path, p, m_caps, audioIndex);
        if (m_plan.how == media::Plan::Unplayable) {
            fail(m_plan.why);
            return;
        }
        if (!p.title.isEmpty()) m_title = p.title;
        // Nobody chose: a subtitle file beside it, or the file's default track; "none" means off
        if (m_subtitle.isEmpty()) m_subtitle = media::defaultSubtitle(m_plan);
        else if (m_subtitle == QLatin1String("none")) m_subtitle.clear();
        m_duration = p.duration;
        m_what = m_plan.audioOnly ? QStringLiteral("music") : QStringLiteral("video");
        if (!m_plan.audioOnly && !m_screen.video) {
            fail(QStringLiteral("%1 plays sound only.").arg(m_screen.name));
            return;
        }
        emit changed();
        whenReady([this, position, autoplay] { loadCurrentFile(position, autoplay); });
    });
    watcher->setFuture(QtConcurrent::run([path] { return media::probe(path); }));
}

void GoogleCastSession::loadCurrentFile(double position, bool autoplay)
{
    if (!ensureServer()) return;
    m_server->unpublishAll();
    QString url;
    double startAt = position;
    if (m_plan.how == media::Plan::AsIs) {
        m_offset = 0;
        url = m_server->url(m_server->publishFile(m_file, m_plan.mime)).toString();
    } else {
        // The stream the TV gets starts here; the TV's own clock starts at 0
        m_offset = position;
        startAt = 0;
        url = m_server->url(m_server->publishProcess(QStringLiteral("ffmpeg"), media::streamArgs(m_file, m_plan, position), m_plan.mime,
                                                     QFileInfo(m_file).completeBaseName() + (m_plan.mime.startsWith(QLatin1String("audio")) ? QStringLiteral(".m4a") : m_plan.mime == QLatin1String("video/webm") ? QStringLiteral(".webm") : QStringLiteral(".mp4"))))
                  .toString();
    }
    const QJsonObject metadata{{"metadataType", m_what == QLatin1String("music") ? 3 : 1}, {"title", m_title},
                               {"subtitle", QFileInfo(m_file).fileName()}};
    loadSubtitleThen(m_offset, [this, url, startAt, autoplay, metadata](const QString &vttUrl) {
        QJsonArray tracks, active;
        if (!vttUrl.isEmpty()) {
            QString lang, name;
            for (const media::Subtitle &s : std::as_const(m_plan.subtitles))
                if (s.id == m_subtitle) {
                    lang = s.language;
                    name = s.name;
                }
            QJsonObject t{{"trackId", kSubtitleTrack}, {"type", "TEXT"}, {"trackContentId", vttUrl}, {"trackContentType", "text/vtt"},
                          {"subtype", "SUBTITLES"}, {"name", name}};
            if (!lang.isEmpty()) t.insert(QStringLiteral("language"), lang);
            tracks.append(t);
            active.append(kSubtitleTrack);
        }
        load(url, m_plan.mime, false, startAt, autoplay, metadata, tracks, active);
    });
}

void GoogleCastSession::loadSubtitleThen(double shift, std::function<void(QString)> then)
{
    const media::Subtitle *sub = nullptr;
    for (const media::Subtitle &s : std::as_const(m_plan.subtitles))
        if (s.id == m_subtitle && !s.picture) sub = &s;
    if (!sub) {
        then(QString());
        return;
    }
    auto publish = [this, shift, then] {
        const QByteArray vtt = media::shiftVtt(m_vtt, shift);
        then(m_server->url(m_server->publishBytes(vtt, QStringLiteral("text/vtt; charset=utf-8"), QStringLiteral("subtitles.vtt"))).toString());
    };
    if (!m_vtt.isEmpty()) {
        publish();
        return;
    }
    auto *ff = new QProcess(this);
    const QString id = m_subtitle;
    connect(ff, &QProcess::finished, this, [this, ff, publish, then, id](int code) {
        ff->deleteLater();
        if (m_phase == Ended || id != m_subtitle) return;
        if (code == 0) m_vtt = ff->readAllStandardOutput();
        if (m_vtt.isEmpty()) {
            qWarning("cast: subtitles couldn't be read: %s", ff->readAllStandardError().constData());
            then(QString());
            return;
        }
        publish();
    });
    ff->start(QStringLiteral("ffmpeg"), media::subtitleArgs(m_file, *sub));
}

void GoogleCastSession::showPhotos(const QStringList &paths, int index, int slideshowSeconds)
{
    m_file.clear();
    m_photos = paths;
    m_what = QStringLiteral("photo");
    if (m_photoDir.isEmpty()) {
        m_photoDir = photoCache() + QLatin1Char('/') + m_id;
        QDir().mkpath(m_photoDir);
    }
    if (slideshowSeconds > 0) m_slideshow.start(slideshowSeconds * 1000);
    else m_slideshow.stop();
    showPhoto(qBound(0, index, int(paths.size()) - 1));
}

void GoogleCastSession::showPhoto(int index)
{
    if (index < 0 || index >= m_photos.size()) return;
    m_photo = index;
    const QString path = m_photos.at(index);
    m_title = QFileInfo(path).fileName();
    m_plan = media::Plan();
    m_plan.how = media::Plan::AsIs;
    m_plan.mime = QStringLiteral("video/mp4");
    m_plan.steps = {m_title, QStringLiteral("Fitted to the TV"), QStringLiteral("Sent as a still picture"), QStringLiteral("TV shows it")};
    emit changed();
    const QString out = m_photoDir + QStringLiteral("/%1.mp4").arg(index);
    const QSize screen = m_caps.screen;
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, index, out] {
        watcher->deleteLater();
        if (m_phase == Ended || m_photo != index || m_what != QLatin1String("photo")) return;
        const QString error = watcher->result();
        if (!error.isEmpty()) {
            qWarning("cast: photo %s: %s", qPrintable(m_title), qPrintable(error));
            fail(QStringLiteral("Couldn't prepare %1 for the TV.").arg(m_title));
            return;
        }
        whenReady([this, out] {
            if (!ensureServer()) return;
            m_server->unpublishAll();
            m_offset = 0;
            m_duration = 0;
            const QString url = m_server->url(m_server->publishFile(out, QStringLiteral("video/mp4"))).toString();
            load(url, QStringLiteral("video/mp4"), false, 0, true, QJsonObject{{"metadataType", 4}, {"title", m_title}}, {}, {});
        });
    });
    watcher->setFuture(QtConcurrent::run([path, out, screen] {
        if (QFileInfo::exists(out)) return QString();
        QString error;
        return media::photoToVideo(path, out, screen, &error) ? QString() : (error.isEmpty() ? QStringLiteral("unknown") : error);
    }));
}

void GoogleCastSession::playLive(LiveStream *live, const QString &what, const QString &title)
{
    m_slideshow.stop();
    m_photos.clear();
    m_file.clear();
    m_live = live;
    live->setParent(this);
    m_what = what;
    m_title = title;
    m_offset = 0;
    m_duration = 0;
    m_plan = media::Plan();
    m_plan.how = media::Plan::Transcode;
    m_plan.mime = QStringLiteral("video/mp4");
    m_plan.steps = {what == QLatin1String("window") ? title : QStringLiteral("Your screen"), QStringLiteral("Live, H.264"),
                    QStringLiteral("About 1 s behind"), QStringLiteral("TV shows it")};
    connect(live, &LiveStream::ended, this, [this] {
        if (m_phase != Ended) stop(QStringLiteral("The picture stopped."));
    });
    emit changed();
    whenReady([this] {
        if (!ensureServer() || !m_live) return;
        m_server->unpublishAll();
        const QString url = m_server->url(m_server->publishLive(m_live, QStringLiteral("video/mp4"), QStringLiteral("screen.mp4"))).toString();
        load(url, QStringLiteral("video/mp4"), true, 0, true, QJsonObject{{"metadataType", 0}, {"title", m_title}}, {}, {});
    });
}

void GoogleCastSession::mediaCommand(const QString &type, QJsonObject extra)
{
    if (m_mediaSession < 0 || m_transport.isEmpty()) return;
    extra.insert(QStringLiteral("type"), type);
    extra.insert(QStringLiteral("mediaSessionId"), m_mediaSession);
    m_channel->send(m_transport, castns::Media, extra);
}

void GoogleCastSession::play()
{
    mediaCommand(QStringLiteral("PLAY"));
}

void GoogleCastSession::pause()
{
    mediaCommand(QStringLiteral("PAUSE"));
}

void GoogleCastSession::seek(double seconds)
{
    if (m_what == QLatin1String("video") || m_what == QLatin1String("music")) {
        if (m_plan.how != media::Plan::AsIs) {
            // A stream made as it plays can't jump: start a new one from there
            loadCurrentFile(qMax(0.0, seconds), m_state != QLatin1String("PAUSED"));
            return;
        }
        mediaCommand(QStringLiteral("SEEK"), {{"currentTime", qMax(0.0, seconds)}});
    }
}

void GoogleCastSession::setVolume(double level)
{
    m_volume = qBound(0.0, level, 1.0);
    m_channel->send(QStringLiteral("receiver-0"), castns::Receiver, {{"type", "SET_VOLUME"}, {"volume", QJsonObject{{"level", m_volume}}}});
    emit changed();
}

void GoogleCastSession::setMuted(bool muted)
{
    m_muted = muted;
    m_channel->send(QStringLiteral("receiver-0"), castns::Receiver, {{"type", "SET_VOLUME"}, {"volume", QJsonObject{{"muted", muted}}}});
    emit changed();
}

void GoogleCastSession::setSubtitle(const QString &id)
{
    if (id == m_subtitle) return;
    m_subtitle = id;
    m_vtt.clear();
    if (m_what != QLatin1String("video") || m_file.isEmpty()) return;
    // Captions on, off or another language: load again from here (the TV
    // only takes tracks with the media)
    loadCurrentFile(position(), m_state != QLatin1String("PAUSED"));
}

double GoogleCastSession::position() const
{
    double t = m_time;
    if (m_state == QLatin1String("PLAYING") && m_timeAt > 0) t += (QDateTime::currentMSecsSinceEpoch() - m_timeAt) / 1000.0;
    return m_offset + t;
}

void GoogleCastSession::stop(const QString &why)
{
    if (m_phase == Ended) return;
    m_slideshow.stop();
    if (m_channel->state() == CastChannel::Open && !m_receiverSession.isEmpty())
        m_channel->send(QStringLiteral("receiver-0"), castns::Receiver, {{"type", "STOP"}, {"sessionId", m_receiverSession}});
    m_channel->close();
    if (m_server) m_server->close();
    if (m_door) m_door->close();
    if (m_live) m_live->deleteLater();
    m_phase = Ended;
    if (!why.isEmpty()) m_failure = why;
    emit changed();
    emit ended(why);
}

void GoogleCastSession::fail(const QString &why)
{
    qWarning("cast: %s", qPrintable(why));
    stop(why);
}

QString GoogleCastSession::proof() const
{
    if (m_channel->state() == CastChannel::Open || m_channel->state() == CastChannel::Closed)
        if (m_channel->proof().genuine || !m_channel->proof().why.isEmpty()) return m_channel->proof().genuine ? QStringLiteral("yes") : QStringLiteral("no");
    return QString();
}

QJsonObject GoogleCastSession::status() const
{
    static const char *phases[] = {"connecting", "not-proven", "launching", "loading", "playing", "ended"};
    QJsonArray subs;
    for (const media::Subtitle &s : m_plan.subtitles)
        subs.append(QJsonObject{{"id", s.id}, {"name", s.name}, {"language", s.language}, {"picture", s.picture}});
    QJsonObject o{
        {"id", m_id},
        {"screen", m_screen.id},
        {"screenName", m_screen.name},
        {"model", m_screen.model},
        {"kind", m_screen.kind},
        {"what", m_what},
        {"title", m_title},
        {"file", m_file},
        {"phase", m_notProven ? QStringLiteral("not-proven") : QString::fromLatin1(phases[m_phase])},
        {"state", m_state},
        {"position", position()},
        {"duration", m_duration},
        {"volume", m_volume},
        {"muted", m_muted},
        {"since", m_since.toSecsSinceEpoch()},
        {"genuine", proof()},
        {"why", m_failure},
        {"steps", QJsonArray::fromStringList(m_plan.steps)},
        {"how", m_plan.how == media::Plan::AsIs ? "as-is" : m_plan.how == media::Plan::Remux ? "remux" : "convert"},
        {"subtitles", subs},
        {"subtitle", m_subtitle},
        {"seekable", m_what == QLatin1String("video") || m_what == QLatin1String("music")},
    };
    if (m_what == QLatin1String("photo")) o.insert(QStringLiteral("photo"), QJsonObject{{"index", m_photo}, {"count", int(m_photos.size())}, {"slideshow", m_slideshow.isActive()}});
    return o;
}
