#include "mpris.h"

#include "app.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QFileInfo>
#include <QUrl>

namespace Video
{
namespace
{
const QString kPath = QStringLiteral("/org/mpris/MediaPlayer2");
const QString kPlayer = QStringLiteral("org.mpris.MediaPlayer2.Player");
}

Mpris::Mpris(VideoApp *app) : QObject(app), m_app(app)
{
    new MprisRoot(this);
    auto *player = new MprisPlayer(this);
    Player *p = app->player();
    // What the rest of the desktop sees changes with the player
    connect(p, &Player::pausedChanged, this, [this, player] { notify(kPlayer, {{"PlaybackStatus", player->playbackStatus()}}); });
    connect(p, &Player::endedChanged, this, [this, player] { notify(kPlayer, {{"PlaybackStatus", player->playbackStatus()}}); });
    connect(p, &Player::loadedChanged, this, [this, player] {
        notify(kPlayer, {{"PlaybackStatus", player->playbackStatus()}, {"Metadata", player->metadata()}, {"CanPlay", player->canPlay()},
                         {"CanPause", player->canPause()}, {"CanSeek", player->canSeek()}, {"CanGoNext", player->canGoNext()},
                         {"CanGoPrevious", player->canGoPrevious()}});
    });
    connect(p, &Player::durationChanged, this, [this, player] { notify(kPlayer, {{"Metadata", player->metadata()}}); });
    connect(p, &Player::fileChanged, this, [this, player] { notify(kPlayer, {{"Metadata", player->metadata()}}); });
    connect(p, &Player::volumeChanged, this, [this, player] { notify(kPlayer, {{"Volume", player->volume()}}); });
    connect(p, &Player::speedChanged, this, [this, player] { notify(kPlayer, {{"Rate", player->rate()}}); });
    connect(p, &Player::loopChanged, this, [this, player] { notify(kPlayer, {{"LoopStatus", player->loopStatus()}}); });
    connect(app, &VideoApp::playlistChanged, this, [this, player] { notify(kPlayer, {{"CanGoNext", player->canGoNext()}, {"CanGoPrevious", player->canGoPrevious()}}); });
    connect(p, &Player::seeked, this, [player] { emit player->Seeked(player->position()); });
}

bool Mpris::registerOnBus()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return false;
    if (!bus.registerObject(kPath, this)) return false;
    // One name per running player, as MPRIS asks
    if (!bus.registerService(QStringLiteral("org.mpris.MediaPlayer2.zirah_video")))
        return bus.registerService(QStringLiteral("org.mpris.MediaPlayer2.zirah_video.instance%1").arg(QCoreApplication::applicationPid()));
    return true;
}

void Mpris::notify(const QString &interface, const QVariantMap &changed)
{
    QDBusMessage signal = QDBusMessage::createSignal(kPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
    signal << interface << changed << QStringList();
    QDBusConnection::sessionBus().send(signal);
}

void MprisRoot::Raise() { emit m->app()->raiseRequested(); }
void MprisRoot::Quit() { QCoreApplication::quit(); }

MprisPlayer::MprisPlayer(Mpris *parent) : QDBusAbstractAdaptor(parent), m(parent)
{
    setAutoRelaySignals(false);
}

QString MprisPlayer::playbackStatus() const
{
    Player *p = m->app()->player();
    if (!p->loaded()) return QStringLiteral("Stopped");
    return p->paused() || p->ended() ? QStringLiteral("Paused") : QStringLiteral("Playing");
}

QString MprisPlayer::loopStatus() const { return m->app()->player()->loopB() > 0 ? QStringLiteral("Track") : QStringLiteral("None"); }
double MprisPlayer::rate() const { return m->app()->player()->speed(); }
void MprisPlayer::setRate(double r) { if (r > 0) m->app()->player()->setSpeed(r); }

QVariantMap MprisPlayer::metadata() const
{
    Player *p = m->app()->player();
    if (p->path().isEmpty()) return {};
    QVariantMap md;
    md.insert(QStringLiteral("mpris:trackid"), QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/zirah/Video/track/%1").arg(qHash(p->path())))));
    md.insert(QStringLiteral("mpris:length"), qlonglong(p->duration() * 1e6));
    md.insert(QStringLiteral("xesam:title"), p->mediaTitle().isEmpty() ? m->app()->title() : p->mediaTitle());
    md.insert(QStringLiteral("xesam:url"), p->isWeb() ? p->path() : QUrl::fromLocalFile(p->path()).toString());
    return md;
}

double MprisPlayer::volume() const { return m->app()->player()->volume() / 100.0; }
void MprisPlayer::setVolume(double v) { m->app()->player()->setVolume(v * 100.0); }
qlonglong MprisPlayer::position() const { return qlonglong(m->app()->player()->position() * 1e6); }
bool MprisPlayer::canGoNext() const { return m->app()->canGoNext(); }
bool MprisPlayer::canGoPrevious() const { return m->app()->player()->loaded(); }
bool MprisPlayer::canPlay() const { return m->app()->player()->loaded(); }

void MprisPlayer::Next() { m->app()->next(); }
void MprisPlayer::Previous() { m->app()->previous(); }
void MprisPlayer::Pause() { m->app()->player()->setPaused(true); }
void MprisPlayer::PlayPause() { m->app()->player()->togglePause(); }
void MprisPlayer::Stop() { m->app()->player()->setPaused(true); }
void MprisPlayer::Play() { m->app()->player()->setPaused(false); }
void MprisPlayer::Seek(qlonglong offset) { m->app()->player()->seekBy(offset / 1e6); }
void MprisPlayer::SetPosition(const QDBusObjectPath &, qlonglong position) { m->app()->player()->seekTo(position / 1e6); }
void MprisPlayer::OpenUri(const QString &uri)
{
    const QUrl url(uri);
    if (url.isLocalFile()) m->app()->open(url.toLocalFile());
}
}
