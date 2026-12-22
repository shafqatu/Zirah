#include "audioapp.h"
#include "appactivation.h"

#include "artcache.h"
#include "askopener.h"
#include "formats.h"
#include "mpris.h"
#include "playlistfile.h"
#include "scanclient.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

namespace Audio
{
namespace
{
bool g_persist = true;

QVariantMap defaults()
{
    QVariantList flat;
    for (int i = 0; i < 10; ++i) flat << 0.0;
    return {{"volume", 80.0}, {"muted", false}, {"replayGain", "album"}, {"preamp", 0.0}, {"eqEnabled", true}, {"eqPreset", "Flat"}, {"eqCustom", flat},
            {"speed", 1.0}, {"device", "auto"}, {"repeat", "off"}, {"folders", QStringList{Library::defaultMusicFolder()}},
            {"albumSort", "name"}, {"songSort", "artist"}};
}

QString localPath(const QString &p) { return QDir::cleanPath(p.startsWith(QLatin1String("file:")) ? QUrl(p).toLocalFile() : p); }
}

AudioApp *AudioApp::instance()
{
    static AudioApp *app = new AudioApp;
    return app;
}

AudioApp *AudioApp::create(QQmlEngine *, QJSEngine *)
{
    AudioApp *app = instance();
    QQmlEngine::setObjectOwnership(app, QQmlEngine::CppOwnership);
    return app;
}

void AudioApp::setPersist(bool on) { g_persist = on; }

QString AudioApp::settingsPath() { return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/zirah/audio.json"); }
QString AudioApp::queuePath() { return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/audio/queue.json"); }

AudioApp::AudioApp(QObject *parent) : QObject(parent)
{
    m_library = new Library(this);
    m_player = new Player(this);
    m_queue = new QueueModel(m_player, m_library, this);
    m_lyrics = new Lyrics(this);
    m_sleep = new SleepTimer(m_player, m_queue, this);
    m_cast = new CastLink(m_player, m_queue, this);
    m_outsideScanner = new ScanClient(ScanClient::Tags, this);
    connect(m_outsideScanner, &ScanClient::result, this, [this](const QJsonObject &line) {
        if (line.contains("art")) ArtCache::store(line.value("art").toObject());
        Song s = Song::fromScan(line);
        if (!s.art.isEmpty() && !ArtCache::has(s.art)) s.art.clear();
        m_queue->setOutsideInfo(s.path, s);
    });

    loadSettings();
    applySettings();

    // The song now, its words, and its play counted once it has mostly been heard
    connect(m_queue, &QueueModel::songChanged, this, [this] {
        updateNowPlaying();
        const Song s = m_queue->currentSong();
        m_lyrics->load(s.path, s.id > 0 ? m_library->lyricsOf(s.path) : s.lyrics);
        m_saveQueue.start();
    });
    connect(m_library, &Library::songsUpdated, this, &AudioApp::updateNowPlaying);
    connect(m_library, &Library::statsChanged, this, [this](const QString &path) { if (path == m_queue->currentPath()) updateNowPlaying(); });
    connect(m_player, &Player::entryStarted, this, [this](qint64 id) { m_playingEntry = id; });
    connect(m_player, &Player::entryEnded, this, [this](qint64 id, bool reachedEnd) {
        if (reachedEnd && id != m_countedEntry) {
            m_countedEntry = id;
            m_library->countPlay(m_queue->pathOfEntry(id));
        }
    });
    connect(m_player, &Player::positionChanged, this, [this] {
        countIfPlayed();
        if (!casting() && !m_demoActive) {
            m_lyrics->setPosition(m_player->position());
            emit positionChanged();
        }
    });
    connect(m_player, &Player::durationChanged, this, &AudioApp::durationChanged);
    connect(m_player, &Player::pausedChanged, this, [this] {
        emit playingChanged();
        if (m_player->paused()) m_saveQueue.start();
    });
    connect(m_player, &Player::endedChanged, this, &AudioApp::playingChanged);
    connect(m_cast, &CastLink::stateChanged, this, [this] {
        if (m_wasCasting != m_cast->active()) {
            m_wasCasting = m_cast->active();
            emit castingChanged();
        }
        emit playingChanged();
        emit durationChanged();
    });
    connect(m_cast, &CastLink::positionChanged, this, [this] {
        if (!casting()) return;
        m_lyrics->setPosition(m_cast->position());
        emit positionChanged();
    });
    connect(m_queue, &QueueModel::countChanged, this, [this] { m_saveQueue.start(); });

    // Settings follow what's changed, a moment later
    m_saveSettings.setSingleShot(true);
    m_saveSettings.setInterval(600);
    connect(&m_saveSettings, &QTimer::timeout, this, &AudioApp::saveSettings);
    auto keep = [this](const char *key, const QVariant &v) {
        if (m_settings.value(key) == v) return;
        m_settings.insert(QLatin1String(key), v);
        emit settingsChanged();
        m_saveSettings.start();
    };
    connect(m_player, &Player::volumeChanged, this, [this, keep] {
        keep("volume", m_player->volume());
        keep("muted", m_player->muted());
    });
    connect(m_player, &Player::soundChanged, this, [this, keep] {
        keep("replayGain", m_player->replayGain());
        keep("preamp", m_player->preamp());
    });
    connect(m_player, &Player::eqChanged, this, [this, keep] {
        keep("eqEnabled", m_player->eqEnabled());
        keep("eqPreset", m_player->eqPreset());
        keep("eqCustom", m_player->presetBands(QStringLiteral("Custom")));
    });
    connect(m_player, &Player::speedChanged, this, [this, keep] { keep("speed", m_player->speed()); });
    connect(m_player, &Player::devicesChanged, this, [this, keep] { keep("device", m_player->device()); });
    connect(m_queue, &QueueModel::repeatChanged, this, [this, keep] { keep("repeat", m_queue->repeat()); });
    connect(m_library, &Library::foldersChanged, this, [this, keep] { keep("folders", m_library->folders()); });

    // The queue and where it was, kept now and then while playing, and at the end
    m_saveQueue.setSingleShot(true);
    m_saveQueue.setInterval(2000);
    connect(&m_saveQueue, &QTimer::timeout, this, &AudioApp::saveQueue);
    auto *every = new QTimer(this);
    every->setInterval(15000);
    connect(every, &QTimer::timeout, this, [this] { if (m_player->playing()) saveQueue(); });
    every->start();
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        saveQueue();
        if (m_saveSettings.isActive()) saveSettings();
    });

    m_mpris = new Mpris(this);
}

double AudioApp::duration() const
{
    if (m_demoActive) return m_demoDuration;
    if (casting() && m_cast->duration() > 0) return m_cast->duration();
    return m_player->duration() > 0 ? m_player->duration() : m_nowPlaying.value("length").toDouble();
}

QString AudioApp::title() const
{
    if (m_nowPlaying.isEmpty()) return {};
    return QStringLiteral("%1 — %2").arg(m_nowPlaying.value("title").toString(), m_nowPlaying.value("artist").toString());
}

void AudioApp::start(const QStringList &paths)
{
    if (!m_library->db()) m_library->open();
    m_library->start();
    if (!paths.isEmpty()) openFiles(paths);
    else restoreQueue();
}

// ---- settings --------------------------------------------------------------------------------------

void AudioApp::loadSettings()
{
    m_settings = defaults();
    QFile f(settingsPath());
    if (g_persist && f.open(QIODevice::ReadOnly)) {
        const QVariantMap saved = QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
        for (auto it = saved.begin(); it != saved.end(); ++it) m_settings.insert(it.key(), it.value());
    }
}

void AudioApp::applySettings()
{
    m_library->setFolders(m_settings.value("folders").toStringList());
    m_player->setVolume(m_settings.value("volume").toDouble());
    m_player->setMuted(m_settings.value("muted").toBool());
    m_player->setReplayGain(m_settings.value("replayGain").toString());
    m_player->setPreamp(m_settings.value("preamp").toDouble());
    m_player->setCustomBands(m_settings.value("eqCustom").toList());
    m_player->setEqPreset(m_settings.value("eqPreset").toString());
    m_player->setEqEnabled(m_settings.value("eqEnabled").toBool());
    m_player->setSpeed(m_settings.value("speed").toDouble());
    m_player->setDevice(m_settings.value("device").toString());
    m_queue->setRepeat(m_settings.value("repeat").toString());
}

void AudioApp::saveSettings()
{
    if (!g_persist) return;
    QDir().mkpath(QFileInfo(settingsPath()).path());
    QSaveFile f(settingsPath());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonObject::fromVariantMap(m_settings)).toJson());
        f.commit();
    }
}

void AudioApp::set(const QString &key, const QVariant &value)
{
    if (key == QLatin1String("volume")) m_player->setVolume(value.toDouble());
    else if (key == QLatin1String("muted")) m_player->setMuted(value.toBool());
    else if (key == QLatin1String("replayGain")) m_player->setReplayGain(value.toString());
    else if (key == QLatin1String("preamp")) m_player->setPreamp(value.toDouble());
    else if (key == QLatin1String("eqPreset")) m_player->setEqPreset(value.toString());
    else if (key == QLatin1String("eqEnabled")) m_player->setEqEnabled(value.toBool());
    else if (key == QLatin1String("eqCustom")) m_player->setEqBands(value.toList());
    else if (key == QLatin1String("speed")) m_player->setSpeed(value.toDouble());
    else if (key == QLatin1String("device")) m_player->setDevice(value.toString());
    else if (key == QLatin1String("repeat")) m_queue->setRepeat(value.toString());
    else if (key == QLatin1String("shuffle")) m_queue->setShuffle(value.toBool());
    else if (key == QLatin1String("folders")) m_library->setFolders(value.toStringList());
    else {
        // The window's own (sorting, which view…)
        m_settings.insert(key, value);
        emit settingsChanged();
        m_saveSettings.start();
    }
}

// ---- the queue between runs ------------------------------------------------------------------------

void AudioApp::saveQueue()
{
    m_saveQueue.stop();
    if (!g_persist) return;
    QDir().mkpath(QFileInfo(queuePath()).path());
    QSaveFile f(queuePath());
    if (f.open(QIODevice::WriteOnly)) {
        QJsonObject state = m_queue->state();
        if (casting()) state.insert("position", m_cast->position());
        f.write(QJsonDocument(state).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

void AudioApp::restoreQueue()
{
    QFile f(queuePath());
    if (!g_persist || !f.open(QIODevice::ReadOnly)) return;
    const QJsonObject state = QJsonDocument::fromJson(f.readAll()).object();
    m_queue->restore(state);
    QStringList outside;
    for (const QString &p : m_queue->paths())
        if (!m_library->contains(p)) outside << p;
    readOutside(outside);
}

// ---- playing ---------------------------------------------------------------------------------------

void AudioApp::togglePause()
{
    if (casting()) m_cast->togglePause();
    else m_player->togglePause();
}

void AudioApp::setPaused(bool on)
{
    if (casting()) m_cast->setPaused(on);
    else m_player->setPaused(on);
}

void AudioApp::next() { m_queue->next(); }

void AudioApp::previous()
{
    if (!casting()) {
        m_queue->previous();
        return;
    }
    // On the device: its song's start first, after 3 s
    if (m_cast->position() > 3 || m_queue->currentIndex() <= 0) m_cast->seek(0);
    else m_player->command({QStringLiteral("playlist-prev")});
}

void AudioApp::seekTo(double seconds)
{
    if (casting()) m_cast->seek(seconds);
    else m_player->seekTo(seconds);
}

void AudioApp::countIfPlayed()
{
    // Heard: half the song, or four minutes of it
    if (m_playingEntry < 0 || m_countedEntry == m_playingEntry) return;
    const double d = m_player->duration(), p = m_player->position();
    if (d <= 0 || (p < d * 0.5 && p < 240)) return;
    m_countedEntry = m_playingEntry;
    m_library->countPlay(m_queue->currentPath());
}

// ---- what to play ----------------------------------------------------------------------------------

void AudioApp::setQueueFrom(const QString &from)
{
    if (from == m_queueFrom) return;
    m_queueFrom = from;
    emit queueFromChanged();
}

void AudioApp::play(const QStringList &paths, int index, const QString &from)
{
    setQueueFrom(from);
    m_queue->play(paths, index);
}

void AudioApp::shufflePlay(const QStringList &paths, const QString &from)
{
    setQueueFrom(from);
    m_queue->shufflePlay(paths);
}
void AudioApp::playNext(const QStringList &paths) { m_queue->playNext(paths); }
void AudioApp::addToQueue(const QStringList &paths) { m_queue->add(paths); }

void AudioApp::playAlbum(qint64 albumId, int index, bool shuffled)
{
    const QStringList paths = m_library->albumPaths(albumId);
    setQueueFrom(m_library->albumInfo(albumId).value("title").toString());
    if (shuffled) m_queue->shufflePlay(paths);
    else m_queue->play(paths, index);
}

void AudioApp::playArtist(qint64 artistId, bool shuffled)
{
    const QStringList paths = m_library->artistPaths(artistId);
    setQueueFrom(m_library->artistInfo(artistId).value("name").toString());
    if (shuffled) m_queue->shufflePlay(paths);
    else m_queue->play(paths, 0);
}

void AudioApp::playPlaylist(const QString &playlist, int index, bool shuffled)
{
    QStringList paths;
    for (const QString &p : m_library->playlistPaths(playlist))
        if (QFileInfo(p).isFile()) paths << p;
    setQueueFrom(PlaylistFile::name(playlist));
    if (shuffled) m_queue->shufflePlay(paths);
    else m_queue->play(paths, index);
    QStringList outside;
    for (const QString &p : std::as_const(paths))
        if (!m_library->contains(p)) outside << p;
    readOutside(outside);
}

void AudioApp::openFiles(const QStringList &paths)
{
    QStringList files;
    for (const QString &raw : paths) {
        const QString p = localPath(raw);
        if (isPlaylistFile(p)) {
            for (const QString &s : PlaylistFile::read(p))
                if (QFileInfo(s).isFile()) files << s;
        } else if (QFileInfo(p).isFile()) {
            files << QFileInfo(p).absoluteFilePath();
        }
    }
    if (files.isEmpty()) return;
    setQueueFrom(files.size() == 1 ? QFileInfo(files.first()).completeBaseName() : QFileInfo(files.first()).dir().dirName());
    m_queue->play(files, 0);
    // What the library hasn't read is read now (sealed), for showing only
    QStringList outside;
    for (const QString &p : std::as_const(files))
        if (!m_library->contains(p)) outside << p;
    readOutside(outside);
}

// One question at a time; nothing happens when the chooser is cancelled
void AudioApp::chooseFiles()
{
    if (m_choosing) return;
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;
    const QString token = QStringLiteral("zirahaudio%1").arg(QRandomGenerator::global()->bounded(1000000));
    // The request's path is known ahead (sender name and token): listen before asking
    const QString sender = bus.baseService().mid(1).replace(QLatin1Char('.'), QLatin1Char('_'));
    bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token),
                QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"), this, SLOT(onFilesChosen(uint, QVariantMap)));
    m_choosing = true;
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
                                                    QStringLiteral("org.freedesktop.portal.FileChooser"), QStringLiteral("OpenFile"));
    m << QString() << QString()   // (the chooser's own title: Open Files)
      << QVariantMap{{QStringLiteral("handle_token"), token}, {QStringLiteral("modal"), true}, {QStringLiteral("multiple"), true}};
    auto *watch = new QDBusPendingCallWatcher(bus.asyncCall(m), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (w->isError()) {   // no portal: nothing will answer
            m_choosing = false;
            emit toast(tr("Files couldn’t open to choose: %1").arg(w->error().message()), QString());
        }
    });
}

void AudioApp::onFilesChosen(uint response, const QVariantMap &results)
{
    m_choosing = false;
    if (response != 0) return;
    QStringList paths;
    for (const QString &uri : results.value(QStringLiteral("uris")).toStringList()) paths << QUrl(uri).toLocalFile();
    openFiles(paths);
}

void AudioApp::readOutside(const QStringList &paths)
{
    if (paths.isEmpty()) return;
    QStringList roots;
    for (const QString &p : paths) {
        const QString dir = QFileInfo(p).absolutePath();
        if (!roots.contains(dir)) roots << dir;
    }
    m_outsideScanner->start(roots, {paths});
}

// ---- songs -----------------------------------------------------------------------------------------

void AudioApp::updateNowPlaying()
{
    QVariantMap m;
    if (m_queue->currentIndex() >= 0) {
        // Read afresh: tags just written, or loved
        const QString path = m_queue->currentPath();
        Song s = m_library->contains(path) ? m_library->song(path) : m_queue->song(path);
        m = s.toMap();
        m.insert("canAddToLibrary", !m_demoActive && !m_library->inLibrary(path));
        m.insert("lyricsText", s.lyrics);
    }
    if (m == m_nowPlaying) return;
    m_nowPlaying = m;
    emit nowPlayingChanged();
    emit durationChanged();
}

void AudioApp::toggleLoved(const QString &path) { m_library->setLoved(path, !m_library->isLoved(path)); }

QString AudioApp::addToLibrary(const QString &path)
{
    const QString added = m_library->addToLibrary(localPath(path), m_queue->song(localPath(path)).toMap());
    if (!added.isEmpty()) emit toast(tr("Added to your library"), QFileInfo(added).absolutePath());
    return added;
}

void AudioApp::showInFiles(const QString &path)
{
    // Files at the folder with the song picked, started by zirah-open (the app's walls let it start no other)
    const QFileInfo info(localPath(path));
    if (info.isDir()) zirah::askOpener({QStringLiteral("folder"), info.absoluteFilePath()});
    else zirah::askOpener({QStringLiteral("folder"), info.absolutePath(), info.fileName()});
}

QString AudioApp::clock(double seconds) const { return clockText(seconds); }

QVariantList AudioApp::pictureFiles(const QStringList &songPaths) const
{
    QStringList folders;
    for (const QString &p : songPaths) {
        const QString d = QFileInfo(localPath(p)).absolutePath();
        if (!folders.contains(d)) folders << d;
    }
    folders << QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)
            << QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    QVariantList out;
    for (const QString &folder : std::as_const(folders)) {
        const QFileInfoList files = QDir(folder).entryInfoList({QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"), QStringLiteral("*.png"),
                                                                QStringLiteral("*.webp"), QStringLiteral("*.JPG"), QStringLiteral("*.PNG")},
                                                               QDir::Files | QDir::Readable, QDir::Time);
        for (const QFileInfo &fi : files) {
            out << QVariantMap{{"name", fi.fileName()}, {"path", fi.absoluteFilePath()}, {"folder", QDir(folder).dirName()},
                               {"url", QUrl::fromLocalFile(fi.absoluteFilePath()).toString()}};
            if (out.size() >= 120) return out;
        }
    }
    return out;
}

void AudioApp::quit()
{
    saveQueue();
    if (m_saveSettings.isActive()) saveSettings();
    QCoreApplication::quit();
}
QString AudioApp::artUrl(const QString &key, int size) const { return ArtCache::url(key, size); }

// ---- D-Bus: one copy runs ------------------------------------------------------------------------

Service::Service(AudioApp *app) : QObject(app), m_app(app) {}

bool Service::registerOnBus()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return false;
    // org.freedesktop.Application too: a second start hands over its activation token
    new zirah::AppActivation(this);
    if (!bus.registerObject(QStringLiteral("/org/zirah/Audio"), this, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportAdaptors)) return false;
    if (!bus.registerService(QStringLiteral("org.zirah.Audio"))) {
        bus.unregisterObject(QStringLiteral("/org/zirah/Audio"));
        return false;
    }
    return true;
}

bool Service::Open(const QStringList &paths)
{
    QStringList usable;
    for (const QString &p : paths) {
        const QFileInfo fi(localPath(p));
        if (fi.isAbsolute() && fi.isFile() && (isAudioFile(fi.fileName()) || isPlaylistFile(fi.fileName()))) usable << fi.absoluteFilePath();
    }
    if (usable.isEmpty()) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Open needs the full paths of sound or playlist files"));
        return false;
    }
    emit m_app->raiseRequested();
    m_app->openFiles(usable);
    return true;
}

void Service::Activate() { emit m_app->raiseRequested(); }
}
