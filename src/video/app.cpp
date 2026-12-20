#include "app.h"
#include "appactivation.h"

#include "idleinhibit.h"
#include "mpris.h"
#include "askopener.h"
#include "drivemounts.h"
#include "opener.h"
#include "thumbnailer.h"

#include <QCollator>
#include <QCoreApplication>
#include <QDateTime>
#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThreadPool>
#include <limits>
#include <QUrl>
#include <QWindow>
#include <cmath>

namespace Video
{
namespace
{
bool g_persist = true;

QString settingsPath() { return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/ferrix/video.json"); }
QString positionsPath() { return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/ferrix/video/positions.json"); }

const QStringList &videoSuffixes()
{
    static const QStringList s = {"mp4", "m4v", "mkv", "webm", "avi", "mov", "qt", "mpg", "mpeg", "m2v", "ts", "m2ts", "mts", "vob", "wmv", "asf",
                                  "flv", "ogv", "ogm", "3gp", "3g2", "divx", "xvid", "rm", "rmvb", "dv", "mxf", "nut", "y4m", "f4v", "hevc", "h264", "264", "265", "av1", "ivf"};
    return s;
}
const QStringList &audioSuffixes()
{
    static const QStringList s = {"mp3", "m4a", "m4b", "aac", "flac", "ogg", "oga", "opus", "wav", "wma", "ape", "wv", "mka", "ac3", "eac3", "dts",
                                  "aiff", "aif", "alac", "mpc", "spx", "tta", "caf", "amr", "mid"};
    return s;
}

// Drives mounted for you, from the kernel's own list of mounts (drivemounts.h):
// asking each mount means opening its top folder, which the app's wall refuses
QStringList driveMounts()
{
    return ferrix::mountsBelow(ferrix::mountTable(), {QStringLiteral("/media"), QStringLiteral("/run/media")});
}

QVariantMap defaults()
{
    return {{"volume", 100.0}, {"muted", false}, {"subLook", "plain"}, {"subScale", 1.0}, {"subPlace", "bottom"}, {"autoNext", true},
            {"private", false}, {"evenLoudness", false}, {"secondSubs", false}, {"lastFolder", QString()}, {"saveWithSubs", true}};
}

// "Ocean.Light.S01E03.The.Deep.mkv" → {title: "Ocean Light", episode: "Episode 3", name: "The Deep"}
QVariantMap describe(const QString &fileName)
{
    QString base = QFileInfo(fileName).completeBaseName();
    if (!base.contains(QLatin1Char(' '))) base.replace(QRegularExpression(QStringLiteral("[._]")), QStringLiteral(" "));
    static const QRegularExpression ep(QStringLiteral("\\bS(\\d{1,2})\\s*E(\\d{1,3})\\b"), QRegularExpression::CaseInsensitiveOption);
    QVariantMap out{{"title", base}, {"episode", QString()}, {"name", base}, {"season", 0}, {"number", 0}};
    const auto m = ep.match(base);
    if (m.hasMatch()) {
        QString show = base.left(m.capturedStart()).trimmed();
        QString rest = base.mid(m.capturedEnd()).trimmed();
        for (QString *s : {&show, &rest}) {
            while (s->endsWith(QLatin1Char('-')) || s->endsWith(QChar(0x2013))) s->chop(1);
            while (s->startsWith(QLatin1Char('-')) || s->startsWith(QChar(0x2013))) s->remove(0, 1);
            *s = s->trimmed();
        }
        out.insert("title", show.isEmpty() ? base : show);
        out.insert("season", m.captured(1).toInt());
        out.insert("number", m.captured(2).toInt());
        out.insert("episode", QObject::tr("Season %1 · Episode %2").arg(m.captured(1).toInt()).arg(m.captured(2).toInt()));
        out.insert("name", rest.isEmpty() ? QObject::tr("Episode %1").arg(m.captured(2).toInt()) : rest);
    }
    return out;
}
}

bool isMediaFile(const QString &name)
{
    const QString s = QFileInfo(name).suffix().toLower();
    return videoSuffixes().contains(s) || audioSuffixes().contains(s);
}

bool isSubtitleFile(const QString &name)
{
    static const QStringList s = {"srt", "ass", "ssa", "vtt", "sub", "idx", "sup", "smi", "txt"};
    return s.contains(QFileInfo(name).suffix().toLower());
}

VideoApp *VideoApp::instance()
{
    static VideoApp *app = new VideoApp;
    return app;
}

VideoApp *VideoApp::create(QQmlEngine *, QJSEngine *)
{
    VideoApp *app = instance();
    QQmlEngine::setObjectOwnership(app, QQmlEngine::CppOwnership);
    return app;
}

void VideoApp::setPersist(bool on) { g_persist = on; }

VideoApp::VideoApp(QObject *parent) : QObject(parent)
{
    m_player = new Player(this);
    loadSettings();
    loadPositions();
    applySettingsToPlayer();
    m_saveTimer.setInterval(5000);
    connect(&m_saveTimer, &QTimer::timeout, this, &VideoApp::remember);
    connect(m_player, &Player::pausedChanged, this, [this] {
        if (m_player->paused()) remember();
        if (m_player->paused()) m_saveTimer.stop(); else m_saveTimer.start();
        updateAwake();
    });
    connect(m_player, &Player::loadedChanged, this, &VideoApp::updateAwake);
    connect(m_player, &Player::tracksChanged, this, &VideoApp::updateAwake);
    connect(m_player, &Player::fileChanged, this, &VideoApp::titleChanged);
    connect(m_player, &Player::reachedEnd, this, &VideoApp::onEnd);
    connect(m_player, &Player::volumeChanged, this, [this] {
        if (std::abs(m_settings.value("volume").toDouble() - m_player->volume()) > 0.5 || m_settings.value("muted").toBool() != m_player->muted()) {
            m_settings.insert("volume", m_player->volume());
            m_settings.insert("muted", m_player->muted());
            saveSettings();
        }
    });
    connect(m_player, &Player::subtitleChanged, this, [this] {
        m_settings.insert("subLook", m_player->subLook());
        m_settings.insert("subScale", m_player->subScale());
        m_settings.insert("subPlace", m_player->subPlace());
        saveSettings();
    });
    connect(m_player, &Player::fileLoaded, this, [this] {
        // A second subtitle line, if the person likes two languages
        if (m_settings.value("secondSubs").toBool()) {
            const QVariantList subs = m_player->subtitleTracks();
            for (const QVariant &v : subs) {
                const int id = v.toMap().value("id").toInt();
                if (id != m_player->sid()) { m_player->setSecondarySubtitle(id); break; }
            }
        }
        emit titleChanged();
    });
    m_countdown.setInterval(1000);
    connect(&m_countdown, &QTimer::timeout, this, [this] {
        if (--m_countdownLeft <= 0) {
            m_countdown.stop();
            emit countdown(0);
            next();
        } else emit countdown(m_countdownLeft);
    });
    connect(m_player, &Player::fileChanged, this, [this] { if (m_countdown.isActive()) { m_countdown.stop(); emit countdown(0); } });
    m_inhibitor = new IdleInhibitor(this);
    m_mpris = new Mpris(this);
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { remember(); savePositions(); });
}

bool VideoApp::softwareRender() const
{
    return QQuickWindow::sceneGraphBackend() == QLatin1String("software") || qEnvironmentVariable("QT_QUICK_BACKEND") == QLatin1String("software");
}

bool VideoApp::awakeWorks() const { return m_inhibitor && m_inhibitor->available(); }

QString VideoApp::title() const
{
    if (m_player->path().isEmpty()) return {};
    return m_player->isWeb() ? m_player->mediaTitle() : QFileInfo(m_player->path()).fileName();
}

void VideoApp::start(const QStringList &paths)
{
    if (!paths.isEmpty()) open(paths.first());
    // For tests in a real session: start in picture-in-picture
    if (qEnvironmentVariableIsSet("FERRIX_VIDEO_TEST_PIP")) QTimer::singleShot(1500, this, [this] { setPip(true); });
}

// ---- settings and positions ----------------------------------------------------------------------

void VideoApp::loadSettings()
{
    m_settings = defaults();
    QFile f(settingsPath());
    if (g_persist && f.open(QIODevice::ReadOnly)) {
        const QVariantMap saved = QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
        for (auto it = saved.begin(); it != saved.end(); ++it) m_settings.insert(it.key(), it.value());
    }
}

void VideoApp::saveSettings()
{
    emit settingsChanged();
    if (!g_persist) return;
    QDir().mkpath(QFileInfo(settingsPath()).path());
    QSaveFile f(settingsPath());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonObject::fromVariantMap(m_settings)).toJson());
        f.commit();
    }
}

void VideoApp::set(const QString &key, const QVariant &value)
{
    m_settings.insert(key, value);
    if (key == QLatin1String("private") && value.toBool()) forgetAll();
    if (key == QLatin1String("evenLoudness")) m_player->setEvenLoudness(value.toBool());
    if (key == QLatin1String("secondSubs") && !value.toBool()) m_player->setSecondarySubtitle(0);
    saveSettings();
}

void VideoApp::applySettingsToPlayer()
{
    m_player->setVolume(m_settings.value("volume").toDouble());
    if (m_settings.value("muted").toBool()) m_player->toggleMute();
    m_player->setSubLook(m_settings.value("subLook").toString());
    m_player->setSubScale(m_settings.value("subScale").toDouble());
    m_player->setSubPlace(m_settings.value("subPlace").toString());
    m_player->setEvenLoudness(m_settings.value("evenLoudness").toBool());
}

void VideoApp::loadPositions()
{
    m_positions.clear();
    QFile f(positionsPath());
    if (g_persist && f.open(QIODevice::ReadOnly)) m_positions = QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
}

void VideoApp::savePositions()
{
    if (!g_persist) return;
    QDir().mkpath(QFileInfo(positionsPath()).path());
    QSaveFile f(positionsPath());
    if (f.open(QIODevice::WriteOnly)) {
        f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        f.write(QJsonDocument(QJsonObject::fromVariantMap(m_positions)).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

void VideoApp::remember()
{
    if (m_settings.value("private").toBool() || m_player->isWeb() || m_player->path().isEmpty() || !m_player->loaded()) return;
    const double dur = m_player->duration();
    if (dur < 60) return;                        // short clips start from the beginning
    double pos = m_player->position();
    if (m_player->ended() || pos > dur - 20) pos = dur;   // watched to the end
    m_positions.insert(m_player->path(), QVariantMap{{"pos", pos}, {"dur", dur}, {"at", QDateTime::currentMSecsSinceEpoch()}});
    // The last 200
    if (m_positions.size() > 200) {
        QString oldest;
        qint64 at = std::numeric_limits<qint64>::max();
        for (auto it = m_positions.begin(); it != m_positions.end(); ++it)
            if (it.value().toMap().value("at").toLongLong() < at) { at = it.value().toMap().value("at").toLongLong(); oldest = it.key(); }
        m_positions.remove(oldest);
    }
    savePositions();
    emit recentChanged();
    // The playlist's watched bars
    for (int i = 0; i < m_playlist.size(); ++i) {
        QVariantMap e = m_playlist[i].toMap();
        if (e.value("path") == m_player->path()) { e.insert("watched", watchedFraction(m_player->path())); m_playlist[i] = e; emit playlistChanged(); break; }
    }
}

double VideoApp::watchedFraction(const QString &path) const
{
    const QVariantMap p = m_positions.value(path).toMap();
    const double dur = p.value("dur").toDouble();
    return dur > 0 ? std::clamp(p.value("pos").toDouble() / dur, 0.0, 1.0) : 0.0;
}

QVariantList VideoApp::recent() const
{
    QList<QPair<qint64, QString>> order;
    for (auto it = m_positions.begin(); it != m_positions.end(); ++it) order << qMakePair(it.value().toMap().value("at").toLongLong(), it.key());
    std::sort(order.begin(), order.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    QVariantList out;
    for (const auto &[at, path] : order) {
        if (!QFileInfo::exists(path)) continue;
        const QVariantMap p = m_positions.value(path).toMap();
        out << QVariantMap{{"path", path}, {"name", QFileInfo(path).completeBaseName()}, {"position", p.value("pos")}, {"duration", p.value("dur")},
                           {"watched", watchedFraction(path)}};
        if (out.size() >= 6) break;
    }
    return out;
}

void VideoApp::forgetAll()
{
    m_positions.clear();
    if (g_persist) QFile::remove(positionsPath());
    emit recentChanged();
    for (int i = 0; i < m_playlist.size(); ++i) { QVariantMap e = m_playlist[i].toMap(); e.insert("watched", 0.0); m_playlist[i] = e; }
    emit playlistChanged();
}

void VideoApp::carryOn()
{
    m_resume.clear();
    emit resumeChanged();
    m_player->setPaused(false);
}

void VideoApp::startOver()
{
    m_resume.clear();
    emit resumeChanged();
    m_player->seekTo(0);
    m_player->setPaused(false);
}

// ---- files ---------------------------------------------------------------------------------------

bool VideoApp::open(const QString &pathOrUrl)
{
    QString path = pathOrUrl;
    if (path.startsWith(QLatin1String("file:"))) path = QUrl(path).toLocalFile();
    if (path.contains(QLatin1String("://"))) return openAddress(path);
    remember();
    m_resume.clear();
    const QFileInfo fi(path);
    double startAt = 0;
    const QVariantMap p = m_positions.value(fi.absoluteFilePath()).toMap();
    if (!m_settings.value("private").toBool() && p.value("pos").toDouble() >= 30 && p.value("pos").toDouble() < p.value("dur").toDouble() - 20) {
        startAt = p.value("pos").toDouble();
        m_resume = {{"position", startAt}, {"label", clock(startAt)}};
    }
    if (!m_player->open(fi.absoluteFilePath(), startAt)) { emit resumeChanged(); return false; }
    // Carry on, or start over? Held still until the person says
    if (!m_resume.isEmpty()) m_player->setPaused(true);
    emit resumeChanged();
    buildPlaylist(fi.absoluteFilePath());
    m_settings.insert("lastFolder", fi.absolutePath());
    saveSettings();
    return true;
}

bool VideoApp::openAddress(const QString &address)
{
    remember();
    m_resume.clear();
    emit resumeChanged();
    if (!m_player->openAddress(address)) return false;
    m_playlist.clear();
    m_index = -1;
    m_folderName.clear();
    emit playlistChanged();
    return true;
}

void VideoApp::buildPlaylist(const QString &path)
{
    const QFileInfo fi(path);
    const bool audio = audioSuffixes().contains(fi.suffix().toLower());
    QDir dir = fi.absoluteDir();
    QStringList names;
    for (const QFileInfo &e : dir.entryInfoList(QDir::Files | QDir::Readable)) {
        const QString s = e.suffix().toLower();
        if (audio ? audioSuffixes().contains(s) : videoSuffixes().contains(s)) names << e.fileName();
    }
    QCollator natural;
    natural.setNumericMode(true);
    natural.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(names.begin(), names.end(), [&natural](const QString &a, const QString &b) { return natural.compare(a, b) < 0; });
    m_playlist.clear();
    m_index = -1;
    for (const QString &n : names) {
        const QString p = dir.absoluteFilePath(n);
        QVariantMap e = describe(n);
        e.insert("path", p);
        e.insert("file", n);
        e.insert("watched", watchedFraction(p));
        e.insert("duration", m_positions.value(p).toMap().value("dur", 0.0));
        e.insert("audio", audio);
        if (p == fi.absoluteFilePath()) m_index = int(m_playlist.size());
        m_playlist << e;
    }
    m_folderName = dir.dirName();
    emit playlistChanged();
    // How long each one plays, found quietly in the background
    const QVariantList list = m_playlist;
    QThreadPool::globalInstance()->start([this, list] {
        for (const QVariant &v : list) {
            const QString p = v.toMap().value("path").toString();
            if (v.toMap().value("duration").toDouble() > 0) continue;
            const double d = Thumbnailer::instance()->duration(p);
            QMetaObject::invokeMethod(this, [this, p, d] {
                for (int i = 0; i < m_playlist.size(); ++i) {
                    QVariantMap e = m_playlist[i].toMap();
                    if (e.value("path") == p) { e.insert("duration", d); m_playlist[i] = e; emit playlistChanged(); break; }
                }
            }, Qt::QueuedConnection);
        }
    });
}

void VideoApp::playIndex(int index)
{
    if (index < 0 || index >= m_playlist.size()) return;
    open(m_playlist[index].toMap().value("path").toString());
}

void VideoApp::next() { if (canGoNext()) playIndex(m_index + 1); }
void VideoApp::previous()
{
    // Back to the start first, as players do, then to the one before
    if (m_player->position() > 5 || !canGoPrevious()) m_player->seekTo(0);
    else playIndex(m_index - 1);
}

void VideoApp::onEnd()
{
    remember();
    if (m_player->loopB() > 0) return;
    if (m_settings.value("autoNext").toBool() && canGoNext()) {
        m_countdownLeft = 8;
        emit countdown(m_countdownLeft);
        m_countdown.start();
    }
}

QVariantList VideoApp::places() const
{
    QVariantList out;
    auto add = [&out](const QString &name, const QString &path) { if (QFileInfo(path).isDir()) out << QVariantMap{{"name", name}, {"path", path}}; };
    add(tr("Videos"), QStandardPaths::writableLocation(QStandardPaths::MoviesLocation));
    add(tr("Music"), QStandardPaths::writableLocation(QStandardPaths::MusicLocation));
    add(tr("Downloads"), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    add(tr("Desktop"), QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
    add(tr("Home"), QDir::homePath());
    for (const QString &drive : driveMounts())
        add(QFileInfo(drive).fileName(), drive);   // named after the drive's label
    return out;
}

QVariantList VideoApp::listFolder(const QString &folder) const
{
    QVariantList out;
    QDir dir(folder);
    QCollator natural;
    natural.setNumericMode(true);
    natural.setCaseSensitivity(Qt::CaseInsensitive);
    QFileInfoList entries = dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Readable);
    std::sort(entries.begin(), entries.end(), [&natural](const QFileInfo &a, const QFileInfo &b) {
        if (a.isDir() != b.isDir()) return a.isDir();
        return natural.compare(a.fileName(), b.fileName()) < 0;
    });
    for (const QFileInfo &e : entries) {
        if (e.isDir()) out << QVariantMap{{"name", e.fileName()}, {"path", e.absoluteFilePath()}, {"folder", true}, {"media", false}};
        else if (isMediaFile(e.fileName()))
            out << QVariantMap{{"name", e.fileName()}, {"path", e.absoluteFilePath()}, {"folder", false}, {"media", true},
                               {"audio", audioSuffixes().contains(e.suffix().toLower())}, {"size", e.size()}};
    }
    return out;
}

QVariantList VideoApp::subtitleFiles() const
{
    QVariantList out;
    QStringList folders;
    if (!m_player->path().isEmpty() && !m_player->isWeb()) {
        const QString d = QFileInfo(m_player->path()).absolutePath();
        folders << d << d + QStringLiteral("/Subs") << d + QStringLiteral("/Subtitles");
    }
    folders << QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    for (const QString &f : folders) {
        for (const QFileInfo &e : QDir(f).entryInfoList(QDir::Files | QDir::Readable, QDir::Name))
            if (isSubtitleFile(e.fileName()) && e.suffix().toLower() != QLatin1String("txt"))
                out << QVariantMap{{"name", e.fileName()}, {"path", e.absoluteFilePath()}, {"where", QDir(f).dirName()}};
    }
    return out;
}

QString VideoApp::fileName(const QString &path) const { return QFileInfo(path).fileName(); }
QString VideoApp::folderOf(const QString &path) const { return QFileInfo(path).absolutePath(); }

void VideoApp::showInFiles(const QString &path)
{
    // Files at the folder with the video picked, started by ferrix-open (Video's walls let
    // it start no other app)
    const QFileInfo info(path);
    if (info.isDir()) ferrix::askOpener({QStringLiteral("folder"), info.absoluteFilePath()});
    else ferrix::askOpener({QStringLiteral("folder"), info.absolutePath(), info.fileName()});
}

QString VideoApp::thumbUrl(const QString &path, double seconds, int width) const
{
    if (path.isEmpty() || path.contains(QLatin1String("://"))) return {};
    // Put together by hand: the encoded path is full of "%2F", which arg() would take for its own
    return QStringLiteral("image://videothumb/") + QString::number(seconds, 'f', 1) + QLatin1Char('/')
         + QString::fromLatin1(QUrl::toPercentEncoding(path)) + QStringLiteral("?w=") + QString::number(width);
}

bool VideoApp::cropBlackBars(bool on)
{
    if (!on || m_player->isWeb() || m_player->path().isEmpty()) { m_player->setCrop(QRect()); return true; }
    const QRect r = Thumbnailer::instance()->contentRect(m_player->path(), m_player->duration());
    m_player->setCrop(r);
    return !r.isEmpty();
}

// ---- picture-in-picture and staying awake ---------------------------------------------------------

void VideoApp::setPip(bool on)
{
    if (m_pip == on) return;
    m_pip = on;
    emit pipChanged();
}

void VideoApp::setAwakeWindow(QObject *window)
{
    m_awakeWindow = qobject_cast<QWindow *>(window);
    if (m_awake && m_inhibitor) m_inhibitor->hold(nullptr);
    m_awake = false;
    updateAwake();
}

void VideoApp::updateAwake()
{
    const bool want = m_player->loaded() && !m_player->paused() && m_player->hasVideo() && m_awakeWindow;
    if (m_inhibitor) m_inhibitor->hold(want ? m_awakeWindow.data() : nullptr);
    const bool now = m_inhibitor && m_inhibitor->holding();
    if (now != m_awake) {
        m_awake = now;
        emit awakeChanged();
    }
}

// ---- small helpers -------------------------------------------------------------------------------

QString VideoApp::clock(double s) const
{
    if (s < 0 || !std::isfinite(s)) s = 0;
    const qint64 t = qint64(s);
    return t >= 3600 ? QStringLiteral("%1:%2:%3").arg(t / 3600).arg((t / 60) % 60, 2, 10, QLatin1Char('0')).arg(t % 60, 2, 10, QLatin1Char('0'))
                     : QStringLiteral("%1:%2").arg(t / 60).arg(t % 60, 2, 10, QLatin1Char('0'));
}

QString VideoApp::clockMs(double s) const
{
    if (s < 0 || !std::isfinite(s)) s = 0;
    const qint64 ms = qint64(std::llround(s * 1000));
    const qint64 t = ms / 1000;
    const QString hm = t >= 3600 ? QStringLiteral("%1:%2:%3").arg(t / 3600).arg((t / 60) % 60, 2, 10, QLatin1Char('0')).arg(t % 60, 2, 10, QLatin1Char('0'))
                                 : QStringLiteral("%1:%2").arg(t / 60).arg(t % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1.%2").arg(hm).arg(ms % 1000, 3, 10, QLatin1Char('0'));
}

// ---- the design's steps, for --screenshot ---------------------------------------------------------

void VideoApp::setUpDemo(const QString &step, const QString &sample)
{
    if (sample.isEmpty() || !open(sample)) return;
    m_resume.clear();
    emit resumeChanged();
    m_player->waitFor([this] { return m_player->loaded() && m_player->duration() > 0; }, 15000);
    const double dur = m_player->duration();
    auto at = [this](double t) {
        m_player->seekTo(t);
        m_player->waitFor([this, t] { return !m_player->seeking() && std::abs(m_player->position() - t) < 1.5; }, 8000);
    };
    if (step == QLatin1String("Up next")) {
        at(std::max(0.0, dur - 8));
        m_player->setPaused(true);
        m_countdownLeft = 8;
        emit countdown(8);
    } else if (step == QLatin1String("Loop & frames")) {
        const bool longOne = dur > 1300;
        m_player->setLoop(longOne ? 1264.2 : dur * 0.4, longOne ? 1291.6 : dur * 0.42);
        m_player->setLoopTimes(0);
        at(longOne ? 1272.48 : dur * 0.41);
        m_player->setPaused(true);
        // The pictures Up next shows, ready before the screenshot
        for (const QVariant &v : m_playlist) {
            const QVariantMap e = v.toMap();
            double d = e.value("duration").toDouble();
            if (d <= 0) d = Thumbnailer::instance()->duration(e.value("path").toString());
            Thumbnailer::instance()->frame(e.value("path").toString(), std::min(60.0, (d > 0 ? d : 600) * 0.1), 160);
        }
        for (const QVariant &c : m_player->chapters()) Thumbnailer::instance()->frame(m_player->path(), c.toMap().value("time").toDouble() + 2, 96);
    } else if (step == QLatin1String("Subtitles") || step == QLatin1String("Sound")) {
        const QVariantList subs = m_player->subtitleTracks();
        if (!subs.isEmpty()) m_player->setSubtitleTrack(subs.first().toMap().value("id").toInt());
        if (step == QLatin1String("Subtitles") && subs.size() > 2) m_player->setSecondarySubtitle(subs.at(2).toMap().value("id").toInt());
        if (step == QLatin1String("Sound")) m_player->setEvenLoudness(true);
        at(dur > 800 ? 761.0 : dur * 0.26);
        m_player->setPaused(true);
    } else if (step == QLatin1String("On top")) {
        at(dur > 800 ? 761.0 : dur * 0.26);
    } else {
        at(dur > 800 ? 761.0 : dur * 0.26);
        m_player->setPaused(step != QLatin1String("Playing") && step != QLatin1String("Picture") && step != QLatin1String("On top"));
    }
    if (step == QLatin1String("Playing") || step == QLatin1String("Picture")) m_player->setPaused(false);
    // The board's Playing step shows the seek bar's picture, not a subtitle under it
    if (step == QLatin1String("Playing")) m_player->setSubtitleTrack(0);
    // Let the frame after the seek reach the screen
    m_player->waitFor([] { return false; }, 700);
}

// ---- D-Bus ---------------------------------------------------------------------------------------

Service::Service(VideoApp *app) : QObject(app), m_app(app) {}

bool Service::registerOnBus()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return false;
    // org.freedesktop.Application too: a second start hands over its activation token
    new ferrix::AppActivation(this);
    if (!bus.registerObject(QStringLiteral("/org/ferrix/Video"), this, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportAdaptors)) return false;
    if (!bus.registerService(QStringLiteral("org.ferrix.Video"))) {
        bus.unregisterObject(QStringLiteral("/org/ferrix/Video"));
        return false;
    }
    return true;
}

bool Service::Open(const QStringList &paths)
{
    QStringList usable;
    for (const QString &p : paths) {
        const QFileInfo fi(p.startsWith(QLatin1String("file:")) ? QUrl(p).toLocalFile() : p);
        if (fi.isAbsolute() && fi.isFile() && isMediaFile(fi.fileName())) usable << fi.absoluteFilePath();
    }
    if (usable.isEmpty()) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Open needs the full paths of video or music files"));
        return false;
    }
    emit m_app->raiseRequested();
    emit m_app->openRequested(usable);
    return true;
}

void Service::Activate()
{
    emit m_app->raiseRequested();
}
}
