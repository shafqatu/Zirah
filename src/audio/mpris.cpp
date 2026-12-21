#include "mpris.h"

#include "artcache.h"
#include "audioapp.h"
#include "player.h"
#include "queue.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QUrl>

namespace Audio
{
namespace
{
const QString kPath = QStringLiteral("/org/mpris/MediaPlayer2");
const QString kPlayer = QStringLiteral("org.mpris.MediaPlayer2.Player");
}

Mpris::Mpris(AudioApp *app) : QObject(app), m_app(app)
{
    new MprisRoot(this);
    auto *player = new MprisPlayer(this);
    Player *p = app->player();
    QueueModel *q = app->queue();
    // What the rest of the desktop sees changes with the player
    auto status = [this, player] { notify(kPlayer, {{"PlaybackStatus", player->playbackStatus()}}); };
    connect(p, &Player::pausedChanged, this, status);
    connect(p, &Player::endedChanged, this, status);
    connect(app, &AudioApp::castingChanged, this, status);
    auto song = [this, player] {
        notify(kPlayer, {{"Metadata", player->metadata()}, {"PlaybackStatus", player->playbackStatus()}, {"CanPlay", player->canPlay()},
                         {"CanPause", player->canPause()}, {"CanSeek", player->canSeek()}, {"CanGoNext", player->canGoNext()},
                         {"CanGoPrevious", player->canGoPrevious()}});
    };
    connect(app, &AudioApp::nowPlayingChanged, this, song);
    connect(p, &Player::durationChanged, this, [this, player] { notify(kPlayer, {{"Metadata", player->metadata()}}); });
    connect(p, &Player::volumeChanged, this, [this, player] { notify(kPlayer, {{"Volume", player->volume()}}); });
    connect(p, &Player::speedChanged, this, [this, player] { notify(kPlayer, {{"Rate", player->rate()}}); });
    connect(q, &QueueModel::repeatChanged, this, [this, player] { notify(kPlayer, {{"LoopStatus", player->loopStatus()}}); });
    connect(q, &QueueModel::shuffleChanged, this, [this, player] { notify(kPlayer, {{"Shuffle", player->shuffle()}}); });
    connect(q, &QueueModel::currentChanged, this, [this, player] {
        notify(kPlayer, {{"CanGoNext", player->canGoNext()}, {"CanGoPrevious", player->canGoPrevious()}});
    });
    connect(p, &Player::seeked, this, [player] { emit player->Seeked(player->position()); });
}

bool Mpris::registerOnBus()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return false;
    if (!bus.registerObject(kPath, this)) return false;
    // One name per running player, as MPRIS asks
    if (!bus.registerService(QStringLiteral("org.mpris.MediaPlayer2.zirah_audio")))
        return bus.registerService(QStringLiteral("org.mpris.MediaPlayer2.zirah_audio.instance%1").arg(QCoreApplication::applicationPid()));
    return true;
}

void Mpris::notify(const QString &interface, const QVariantMap &changed)
{
    if (!QDBusConnection::sessionBus().isConnected()) return;
    QDBusMessage signal = QDBusMessage::createSignal(kPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
    signal << interface << changed << QStringList();
    QDBusConnection::sessionBus().send(signal);
}

QStringList MprisRoot::mimeTypes() const
{
    return {QStringLiteral("audio/mpeg"), QStringLiteral("audio/mp4"), QStringLiteral("audio/flac"), QStringLiteral("audio/ogg"),
            QStringLiteral("audio/opus"), QStringLiteral("audio/x-wav"), QStringLiteral("audio/x-aiff"), QStringLiteral("audio/x-ms-wma"),
            QStringLiteral("audio/x-ape"), QStringLiteral("audio/x-wavpack"), QStringLiteral("audio/x-dsf"), QStringLiteral("audio/x-dff")};
}

void MprisRoot::Raise() { emit m->app()->raiseRequested(); }
void MprisRoot::Quit() { QCoreApplication::quit(); }

MprisPlayer::MprisPlayer(Mpris *parent) : QDBusAbstractAdaptor(parent), m(parent)
{
    setAutoRelaySignals(false);
}

QString MprisPlayer::playbackStatus() const
{
    AudioApp *a = m->app();
    if (a->casting()) return a->castPaused() ? QStringLiteral("Paused") : QStringLiteral("Playing");
    Player *p = a->player();
    if (!p->loaded() && a->queue()->count() == 0) return QStringLiteral("Stopped");
    return p->playing() ? QStringLiteral("Playing") : QStringLiteral("Paused");
}

QString MprisPlayer::loopStatus() const
{
    const QString r = m->app()->queue()->repeat();
    return r == QLatin1String("one") ? QStringLiteral("Track") : r == QLatin1String("all") ? QStringLiteral("Playlist") : QStringLiteral("None");
}

void MprisPlayer::setLoopStatus(const QString &status)
{
    m->app()->queue()->setRepeat(status == QLatin1String("Track") ? QStringLiteral("one")
                                 : status == QLatin1String("Playlist") ? QStringLiteral("all")
                                                                       : QStringLiteral("off"));
}

double MprisPlayer::rate() const { return m->app()->player()->speed(); }
void MprisPlayer::setRate(double r) { if (r > 0) m->app()->player()->setSpeed(r); }
bool MprisPlayer::shuffle() const { return m->app()->queue()->shuffle(); }
void MprisPlayer::setShuffle(bool on) { m->app()->queue()->setShuffle(on); }

QVariantMap MprisPlayer::metadata() const
{
    AudioApp *a = m->app();
    const QueueModel *q = a->queue();
    if (q->currentIndex() < 0) return {};
    const Song s = q->currentSong();
    QVariantMap md;
    const qint64 entry = q->get(q->currentIndex()).value("entryId").toLongLong();
    md.insert(QStringLiteral("mpris:trackid"), QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/zirah/Audio/track/%1").arg(entry))));
    const double length = a->player()->duration() > 0 ? a->player()->duration() : s.length;
    md.insert(QStringLiteral("mpris:length"), qlonglong(length * 1e6));
    if (const QString art = ArtCache::fileUrl(s.art); !art.isEmpty()) md.insert(QStringLiteral("mpris:artUrl"), art);
    md.insert(QStringLiteral("xesam:title"), s.title);
    md.insert(QStringLiteral("xesam:artist"), QStringList{s.shownArtist()});
    md.insert(QStringLiteral("xesam:albumArtist"), QStringList{s.albumOwner()});
    if (!s.album.isEmpty()) md.insert(QStringLiteral("xesam:album"), s.album);
    if (s.track > 0) md.insert(QStringLiteral("xesam:trackNumber"), s.track);
    if (s.disc > 0) md.insert(QStringLiteral("xesam:discNumber"), s.disc);
    if (!s.genre.isEmpty()) md.insert(QStringLiteral("xesam:genre"), QStringList{s.genre});
    md.insert(QStringLiteral("xesam:url"), QUrl::fromLocalFile(s.path).toString());
    return md;
}

double MprisPlayer::volume() const { return m->app()->player()->volume() / 100.0; }
void MprisPlayer::setVolume(double v) { m->app()->player()->setVolume(v * 100.0); }
qlonglong MprisPlayer::position() const { return qlonglong(m->app()->position() * 1e6); }
bool MprisPlayer::canGoNext() const { return m->app()->queue()->canGoNext(); }
bool MprisPlayer::canGoPrevious() const { return m->app()->queue()->canGoPrevious(); }
bool MprisPlayer::canPlay() const { return m->app()->queue()->count() > 0; }

void MprisPlayer::Next() { m->app()->next(); }
void MprisPlayer::Previous() { m->app()->previous(); }
void MprisPlayer::Pause() { m->app()->setPaused(true); }
void MprisPlayer::PlayPause() { m->app()->togglePause(); }
void MprisPlayer::Stop() { m->app()->setPaused(true); }
void MprisPlayer::Play() { m->app()->setPaused(false); }
void MprisPlayer::Seek(qlonglong offset) { m->app()->seekTo(m->app()->position() + offset / 1e6); }
void MprisPlayer::SetPosition(const QDBusObjectPath &, qlonglong position) { m->app()->seekTo(position / 1e6); }
void MprisPlayer::OpenUri(const QString &uri)
{
    const QUrl url(uri);
    if (url.isLocalFile()) m->app()->openFiles({url.toLocalFile()});
}
}
