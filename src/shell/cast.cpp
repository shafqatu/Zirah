#include "cast.h"
#include "buscaller.h"

#include "notifications.h"
#include "shell.h"
#include "trust.hpp"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QUrl>

#include <csignal>
#include <fcntl.h>
#include <unistd.h>

namespace
{
const QString kService = QStringLiteral("org.zirah.Cast");
const QString kPath = QStringLiteral("/org/zirah/Cast");
const QString kIface = QStringLiteral("org.zirah.Cast");
constexpr const char *kCastExe = "/usr/bin/zirah-cast";
const QString kMirror = QStringLiteral("/usr/libexec/zirah-cast-mirror");

bool dev() { return qEnvironmentVariableIntValue("ZIRAH_CAST_DEV") == 1; }

QString mirrorProgram()
{
    // A build tree's mirror, for development only (it can't capture unless
    // the plugin was built to let it, and it still checks its parent)
    const QString own = qEnvironmentVariable("ZIRAH_CAST_MIRROR");
    return dev() && !own.isEmpty() ? own : kMirror;
}

QDBusMessage call(const QString &method, const QVariantList &args = {})
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, method);
    m.setArguments(args);
    return m;
}

QString settingsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/cast.json");
}

QString thumbDir()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/zirah-cast-thumbs");
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    return dir;
}
}

CastAgent::CastAgent(QObject *parent)
    : QObject(parent)
{
    QDBusConnection::sessionBus().connect(kService, kPath, kIface, QStringLiteral("Changed"), this, SLOT(onChanged()));
    m_poll.setInterval(1000);
    connect(&m_poll, &QTimer::timeout, this, &CastAgent::refresh);
    m_thumbTimer.setInterval(2000);
    connect(&m_thumbTimer, &QTimer::timeout, this, &CastAgent::takeThumbnails);
    // Control Panel › Casting's choices: read here, so nothing starts the
    // service to ask (the file is written whole, a new one each time: the
    // folder is watched too)
    m_settingsWatch = new QFileSystemWatcher(this);
    QDir().mkpath(QFileInfo(settingsPath()).path());
    m_settingsWatch->addPath(QFileInfo(settingsPath()).path());
    connect(m_settingsWatch, &QFileSystemWatcher::directoryChanged, this, &CastAgent::readSettings);
    connect(m_settingsWatch, &QFileSystemWatcher::fileChanged, this, &CastAgent::readSettings);
    readSettings();
    // A cast left running by a shell that restarted shows its light again
    QTimer::singleShot(3000, this, [this] {
        QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
        if (bus && bus->isServiceRegistered(kService)) refresh();
    });
}

CastAgent::~CastAgent()
{
    for (const Mirror &m : std::as_const(m_mirrors))
        if (m.process) m.process->terminate();
}

bool CastAgent::casting() const
{
    for (const QVariant &v : m_sessions) {
        const QString phase = v.toMap().value(QStringLiteral("phase")).toString();
        if (phase != QLatin1String("ended") && phase != QLatin1String("not-proven")) return true;
    }
    return false;
}

void CastAgent::watch(bool on)
{
    m_watching = on;
    QDBusConnection::sessionBus().asyncCall(call(QStringLiteral("Look"), {on}));
    if (on) {
        refresh();
        refreshRecent();
        m_poll.start();
    } else if (!casting()) {
        m_poll.stop();
    }
}

void CastAgent::onChanged()
{
    readSettings();
    refresh();
}

void CastAgent::readSettings()
{
    QFile f(settingsPath());
    const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
    if (f.exists() && !m_settingsWatch->files().contains(settingsPath())) m_settingsWatch->addPath(settingsPath());
    const bool on = o.value(QLatin1String("on")).toBool(true);
    const QString sound = o.value(QLatin1String("sound")).toString();
    const QString start = sound == QLatin1String("both") || sound == QLatin1String("here") ? sound : QStringLiteral("tv");
    const bool pointer = o.value(QLatin1String("pointer")).toBool(true);
    if (on == m_on && start == m_startSound && pointer == m_pointer) return;
    m_on = on;
    m_startSound = start;
    m_pointer = pointer;
    emit settingsChanged();
}

void CastAgent::refresh()
{
    if (m_refreshing) return;
    m_refreshing = true;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call(QStringLiteral("Screens"))), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        QDBusPendingReply<QString> screens = *w;
        auto *w2 = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call(QStringLiteral("Status"))), this);
        const QVariantList list = screens.isError() ? QVariantList() : QJsonDocument::fromJson(screens.value().toUtf8()).array().toVariantList();
        connect(w2, &QDBusPendingCallWatcher::finished, this, [this, list](QDBusPendingCallWatcher *w2) {
            w2->deleteLater();
            m_refreshing = false;
            QDBusPendingReply<QString> status = *w2;
            QVariantList sessions = status.isError() ? QVariantList()
                                                     : QJsonDocument::fromJson(status.value().toUtf8()).object().value(QLatin1String("sessions")).toArray().toVariantList();
            // Our own knowledge: is the picture paused here?
            QSet<QString> alive;
            for (QVariant &v : sessions) {
                QVariantMap s = v.toMap();
                const QString id = s.value(QStringLiteral("id")).toString();
                // A Miracast display agreed on the picture: make it now
                if (m_waiting.contains(id) && s.value(QStringLiteral("phase")).toString() == QLatin1String("wants-picture"))
                    feedMiracast(id, s.value(QStringLiteral("wants")).toMap());
                if (s.value(QStringLiteral("phase")).toString() != QLatin1String("ended")) alive.insert(id);
                s.insert(QStringLiteral("paused"), m_mirrors.contains(id) ? m_mirrors.value(id).paused
                                                                         : s.value(QStringLiteral("state")).toString() == QLatin1String("PAUSED"));
                // Why a cast ended, kept for the panel
                const QString phase = s.value(QStringLiteral("phase")).toString();
                if ((phase == QLatin1String("ended") || phase == QLatin1String("not-proven")) && m_mirrors.contains(id)) endMirror(id);
                // A cast that couldn't start or broke off: say why, in the Cast panel
                // (a TV that couldn't prove it's genuine asks there "Cast anyway?")
                const QString why = s.value(QStringLiteral("why")).toString();
                if ((phase == QLatin1String("ended") || phase == QLatin1String("not-proven")) && !m_told.contains(id)) {
                    m_told.insert(id);
                    const bool quietEnd = why.isEmpty() || why == QLatin1String("Stopped.") || why.endsWith(QLatin1String(" finished."))
                                          || why.endsWith(QLatin1String("ended the cast."));
                    if (phase == QLatin1String("not-proven") || !quietEnd) {
                        m_problem = QVariantMap{{"screen", s.value(QStringLiteral("screen"))}, {"screenName", s.value(QStringLiteral("screenName"))},
                                                {"text", why}, {"notProven", phase == QLatin1String("not-proven")}};
                        if (ShellController *shell = ShellController::instance()) shell->setOpenPanel(QStringLiteral("cast"));
                    }
                }
                v = s;
            }
            for (const QString &id : m_mirrors.keys())
                if (!alive.contains(id)) endMirror(id);
            for (const QString &id : m_waiting.keys())
                if (!alive.contains(id)) m_waiting.remove(id);
            m_screens = list;
            m_sessions = sessions;
            if (casting() || m_watching) m_poll.start();
            else m_poll.stop();
            emit changed();
        });
    });
}

QString CastAgent::screenName(const QString &screenId) const
{
    for (const QVariant &v : m_screens)
        if (v.toMap().value(QStringLiteral("id")).toString() == screenId) return v.toMap().value(QStringLiteral("name")).toString();
    return tr("the TV");
}

void CastAgent::handleError(const QString &screenId, const QString &errorName, const QString &message)
{
    m_problem = QVariantMap{{"screen", screenId}, {"screenName", screenName(screenId)}, {"text", message},
                            {"notProven", errorName.endsWith(QLatin1String("NotProven"))}};
    emit changed();
    // The panel closed when Cast was pressed: open it again to say why
    if (ShellController *shell = ShellController::instance(); shell && shell->openPanel() != QLatin1String("cast"))
        shell->setOpenPanel(QStringLiteral("cast"));
}

void CastAgent::askTrust(const QString &screenId)
{
    m_problem = QVariantMap{{"screen", screenId}, {"screenName", screenName(screenId)},
                            {"text", tr("%1 couldn't prove it's a genuine Google Cast device.").arg(screenName(screenId))}, {"notProven", true}};
    emit changed();
}

void CastAgent::dismissProblem()
{
    m_problem.clear();
    emit changed();
}

bool CastAgent::serviceGenuine()
{
    QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
    if (!bus) return false;
    // Start it if it isn't running, then look at who answers
    QDBusConnection::sessionBus().call(call(QStringLiteral("Status")), QDBus::Block, 5000);
    const zirah::BusCaller service = zirah::busCallerOf(QDBusConnection::sessionBus(), kService);
    if (!service.known()) return false;
    if (dev()) return true;
    if (!zirah_trust::runs(pid_t(service.pid), kCastExe)) {
        qWarning("cast: org.zirah.Cast isn't Zirah's Cast service (pid %u); the screen isn't handed to it", service.pid);
        return false;
    }
    const std::string why = zirah_trust::distrust(pid_t(service.pid), kCastExe);
    if (!why.empty()) {
        qWarning("cast: not trusting the Cast service (pid %u): it %s", service.pid, why.c_str());
        return false;
    }
    return true;
}

void CastAgent::castScreen(const QString &screenId, const QString &output, const QString &sound, bool pointer, bool trust)
{
    startMirror(screenId, {QStringLiteral("--output"), output}, QStringLiteral("screen"), tr("Your screen"), sound, pointer, trust);
}

void CastAgent::castWindow(const QString &screenId, int viewId, const QString &title, const QString &sound, bool pointer, bool trust)
{
    watchThumbnails({});
    startMirror(screenId, {QStringLiteral("--view"), QString::number(viewId)}, QStringLiteral("window"), title, sound, pointer, trust);
}

QString CastAgent::screenKind(const QString &screenId) const
{
    for (const QVariant &v : m_screens)
        if (v.toMap().value(QStringLiteral("id")).toString() == screenId) return v.toMap().value(QStringLiteral("kind")).toString();
    return screenId.section(QLatin1Char(':'), 0, 0);
}

QProcess *CastAgent::launchMirror(const QStringList &args, int *readEnd)
{
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) != 0) return nullptr;
    const int writeEnd = fds[1];
    auto *proc = new QProcess(this);
    proc->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    proc->setStandardOutputFile(QProcess::nullDevice());
    proc->setChildProcessModifier([writeEnd] { ::dup2(writeEnd, 1); });
    proc->start(mirrorProgram(), args);
    ::close(writeEnd);
    if (!proc->waitForStarted(3000)) {
        ::close(fds[0]);
        proc->deleteLater();
        return nullptr;
    }
    *readEnd = fds[0];
    return proc;
}

void CastAgent::startMirror(const QString &screenId, const QStringList &target, const QString &what, const QString &title, const QString &sound,
                            bool pointer, bool trust)
{
    m_problem.clear();
    trust = trust || m_trusted.contains(screenId);
    if (!serviceGenuine()) {
        handleError(screenId, QString(), tr("Cast isn't available right now."));
        return;
    }
    const QString kind = screenKind(screenId);
    if (kind == QLatin1String("miracast") || kind == QLatin1String("mice")) {
        startMiracast(screenId, target, what, title, sound, pointer);
        return;
    }
    QStringList args = target;
    args << QStringLiteral("--label") << screenName(screenId);
    const bool withSound = sound != QLatin1String("here");
    if (withSound) args << QStringLiteral("--sound");
    if (!pointer) args << QStringLiteral("--no-pointer");
    int readEnd = -1;
    QProcess *proc = launchMirror(args, &readEnd);
    if (!proc) {
        handleError(screenId, QString(), tr("The picture couldn't start."));
        return;
    }
    // "On the TV": sound goes there and stays quiet here while casting
    int muted = -1;
    if (sound == QLatin1String("tv")) {
        QProcess get;
        get.start(QStringLiteral("wpctl"), {QStringLiteral("get-volume"), QStringLiteral("@DEFAULT_AUDIO_SINK@")});
        if (get.waitForFinished(2000) && !get.readAllStandardOutput().contains("MUTED")) {
            QProcess::execute(QStringLiteral("wpctl"), {QStringLiteral("set-mute"), QStringLiteral("@DEFAULT_AUDIO_SINK@"), QStringLiteral("1")});
            muted = 1;
        }
    }
    QVariantMap options{{"trust", trust}};
    QDBusMessage m = call(QStringLiteral("CastStream"), {screenId, QVariant::fromValue(QDBusUnixFileDescriptor(readEnd)), what, title, options});
    ::close(readEnd);   // the message holds its own copy
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 30000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, proc, screenId, withSound, muted](QDBusPendingCallWatcher *) {
        w->deleteLater();
        QDBusPendingReply<QString> reply = *w;
        if (reply.isError()) {
            proc->terminate();
            connect(proc, &QProcess::finished, proc, &QObject::deleteLater);
            if (muted > 0) QProcess::execute(QStringLiteral("wpctl"), {QStringLiteral("set-mute"), QStringLiteral("@DEFAULT_AUDIO_SINK@"), QStringLiteral("0")});
            handleError(screenId, reply.error().name(), reply.error().message());
            return;
        }
        const QString id = reply.value();
        Mirror mir;
        mir.process = proc;
        mir.screenId = screenId;
        mir.sound = withSound;
        mir.restoreMute = muted;
        m_mirrors.insert(id, mir);
        // The picture stopped by itself (the window closed): the cast ends too
        connect(proc, &QProcess::finished, this, [this, id] {
            if (!m_mirrors.contains(id)) return;
            QDBusConnection::sessionBus().asyncCall(call(QStringLiteral("Stop"), {id}));
            endMirror(id);
        });
        refresh();
    });
}

void CastAgent::startMiracast(const QString &screenId, const QStringList &target, const QString &what, const QString &title, const QString &sound,
                              bool pointer)
{
    // Link up and agree on the picture first; the mirror starts once the
    // display said what it takes (feedMiracast)
    auto *w = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(call(QStringLiteral("CastMiracast"), {screenId, what, title, QVariantMap{}}), 30000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, screenId, target, sound, pointer] {
        w->deleteLater();
        QDBusPendingReply<QString> reply = *w;
        if (reply.isError()) {
            handleError(screenId, reply.error().name(), reply.error().message());
            return;
        }
        m_waiting.insert(reply.value(), Waiting{screenId, target, sound, pointer});
        // Its card shows the steps (and asks for the display's number)
        if (ShellController *shell = ShellController::instance()) shell->setOpenPanel(QStringLiteral("casting"));
        refresh();
    });
}

void CastAgent::feedMiracast(const QString &sessionId, const QVariantMap &wants)
{
    const Waiting wait = m_waiting.take(sessionId);
    QStringList args = wait.target;
    args << QStringLiteral("--label") << screenName(wait.screenId) << QStringLiteral("--format") << QStringLiteral("ts")
         << QStringLiteral("--size") << QStringLiteral("%1x%2").arg(wants.value(QStringLiteral("width")).toInt()).arg(wants.value(QStringLiteral("height")).toInt())
         << QStringLiteral("--fps") << QString::number(wants.value(QStringLiteral("fps")).toInt())
         << QStringLiteral("--level") << wants.value(QStringLiteral("level")).toString();
    const QString audio = wants.value(QStringLiteral("audio")).toString();
    if (wait.sound != QLatin1String("here") && audio != QLatin1String("none")) args << QStringLiteral("--sound") << QStringLiteral("--audio") << audio;
    if (!wait.pointer) args << QStringLiteral("--no-pointer");
    int readEnd = -1;
    QProcess *proc = launchMirror(args, &readEnd);
    if (!proc) {
        QDBusConnection::sessionBus().asyncCall(call(QStringLiteral("Stop"), {sessionId}));
        handleError(wait.screenId, QString(), tr("The picture couldn't start."));
        return;
    }
    QDBusMessage m = call(QStringLiteral("GivePicture"), {sessionId, QVariant::fromValue(QDBusUnixFileDescriptor(readEnd))});
    ::close(readEnd);
    QDBusConnection::sessionBus().asyncCall(m);
    Mirror mir;
    mir.process = proc;
    mir.screenId = wait.screenId;
    mir.sound = args.contains(QStringLiteral("--sound"));
    m_mirrors.insert(sessionId, mir);
    connect(proc, &QProcess::finished, this, [this, sessionId] {
        if (!m_mirrors.contains(sessionId)) return;
        QDBusConnection::sessionBus().asyncCall(call(QStringLiteral("Stop"), {sessionId}));
        endMirror(sessionId);
    });
}

void CastAgent::setPin(const QString &sessionId, const QString &pin)
{
    QDBusConnection::sessionBus().asyncCall(call(QStringLiteral("SetPin"), {sessionId, pin}));
}

void CastAgent::endMirror(const QString &sessionId)
{
    const Mirror m = m_mirrors.take(sessionId);
    if (m.restoreMute > 0)
        QProcess::execute(QStringLiteral("wpctl"), {QStringLiteral("set-mute"), QStringLiteral("@DEFAULT_AUDIO_SINK@"), QStringLiteral("0")});
    if (m.process) {
        QProcess *p = m.process;
        p->disconnect(this);
        if (p->state() != QProcess::NotRunning) {
            ::kill(pid_t(p->processId()), SIGTERM);
            connect(p, &QProcess::finished, p, &QObject::deleteLater);
            QTimer::singleShot(3000, p, [p] { p->kill(); });
        } else {
            p->deleteLater();
        }
    }
}

void CastAgent::castFile(const QString &screenId, const QString &path, bool trust)
{
    m_problem.clear();
    trust = trust || m_trusted.contains(screenId);
    const QString suffix = QFileInfo(path).suffix().toLower();
    static const QStringList photos{"jpg", "jpeg", "png", "webp", "heic", "heif", "avif", "gif", "bmp", "tif", "tiff", "dng", "cr2", "nef", "arw"};
    const bool photo = photos.contains(suffix);
    QDBusMessage m = photo ? call(QStringLiteral("CastPhotos"), {screenId, QStringList{path}, 0, QVariantMap{{"trust", trust}}})
                           : call(QStringLiteral("CastFile"), {screenId, path, QVariantMap{{"trust", trust}}});
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 30000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, screenId] {
        w->deleteLater();
        QDBusPendingReply<QString> reply = *w;
        if (reply.isError()) handleError(screenId, reply.error().name(), reply.error().message());
        refresh();
    });
}

void CastAgent::stop(const QString &sessionId)
{
    endMirror(sessionId);
    QDBusConnection::sessionBus().asyncCall(call(QStringLiteral("Stop"), {sessionId}));
}

void CastAgent::stopAll()
{
    for (const QString &id : m_mirrors.keys()) endMirror(id);
    QDBusConnection::sessionBus().asyncCall(call(QStringLiteral("StopAll")));
}

void CastAgent::togglePause(const QString &sessionId)
{
    auto it = m_mirrors.find(sessionId);
    if (it != m_mirrors.end()) {
        if (it->process && it->process->state() == QProcess::Running) {
            ::kill(pid_t(it->process->processId()), SIGUSR1);
            it->paused = !it->paused;
        }
        refresh();
        return;
    }
    for (const QVariant &v : std::as_const(m_sessions)) {
        const QVariantMap s = v.toMap();
        if (s.value(QStringLiteral("id")).toString() != sessionId) continue;
        const bool paused = s.value(QStringLiteral("state")).toString() == QLatin1String("PAUSED");
        QDBusConnection::sessionBus().asyncCall(call(paused ? QStringLiteral("Play") : QStringLiteral("Pause"), {sessionId}));
    }
}

void CastAgent::setVolume(const QString &sessionId, double level)
{
    QDBusConnection::sessionBus().asyncCall(call(QStringLiteral("SetVolume"), {sessionId, level}));
}

void CastAgent::seek(const QString &sessionId, double seconds)
{
    QDBusConnection::sessionBus().asyncCall(call(QStringLiteral("Seek"), {sessionId, seconds}));
}

void CastAgent::refreshRecent()
{
    // The newest videos and photos in the usual folders (and one level down)
    static const QStringList video{"*.mp4", "*.mkv", "*.webm", "*.mov", "*.m4v", "*.avi"};
    static const QStringList photo{"*.jpg", "*.jpeg", "*.png", "*.webp", "*.heic", "*.avif"};
    QFileInfoList found;
    auto scan = [&](const QString &dir, const QStringList &filters) {
        QDir d(dir);
        found += d.entryInfoList(filters, QDir::Files | QDir::Readable, QDir::Time);
        for (const QFileInfo &sub : d.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable, QDir::Time).mid(0, 8))
            found += QDir(sub.absoluteFilePath()).entryInfoList(filters, QDir::Files | QDir::Readable, QDir::Time).mid(0, 8);
    };
    scan(QStandardPaths::writableLocation(QStandardPaths::MoviesLocation), video);
    scan(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation), photo);
    scan(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation), video + photo);
    std::sort(found.begin(), found.end(), [](const QFileInfo &a, const QFileInfo &b) { return a.lastModified() > b.lastModified(); });
    QVariantList out;
    QSet<QString> seen;
    for (const QFileInfo &f : std::as_const(found)) {
        if (seen.contains(f.absoluteFilePath()) || f.absoluteFilePath().contains(QLatin1String("/Screenshots/"))) continue;
        seen.insert(f.absoluteFilePath());
        const bool isVideo = video.contains(QStringLiteral("*.") + f.suffix().toLower());
        out.append(QVariantMap{{"path", f.absoluteFilePath()}, {"name", f.fileName()}, {"kind", isVideo ? "video" : "photo"},
                               {"url", QUrl::fromLocalFile(f.absoluteFilePath()).toString()}});
        if (out.size() >= 6) break;
    }
    if (out != m_recent) {
        m_recent = out;
        emit recentChanged();
    }
}

void CastAgent::watchThumbnails(const QVariantList &viewIds)
{
    m_thumbViews = viewIds;
    if (viewIds.isEmpty()) {
        m_thumbTimer.stop();
        m_thumbs.clear();
        QDir(thumbDir()).removeRecursively();
        emit thumbnailsChanged();
        return;
    }
    takeThumbnails();
    m_thumbTimer.start();
}

void CastAgent::takeThumbnails()
{
    if (m_thumbViews.isEmpty()) return;
    QStringList ids;
    for (const QVariant &v : std::as_const(m_thumbViews)) ids << QString::number(v.toInt());
    const QString dir = thumbDir();
    // The same capture program, in its picture mode: protected windows come out black
    auto *proc = new QProcess(this);
    proc->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    connect(proc, &QProcess::finished, this, [this, proc, ids, dir] {
        proc->deleteLater();
        ++m_thumbRound;
        QVariantMap thumbs;
        for (const QString &id : ids) {
            const QString f = dir + QLatin1Char('/') + id + QStringLiteral(".png");
            if (QFileInfo::exists(f)) thumbs.insert(id, QUrl::fromLocalFile(f).toString() + QStringLiteral("?") + QString::number(m_thumbRound));
        }
        if (m_thumbViews.isEmpty()) return;
        m_thumbs = thumbs;
        emit thumbnailsChanged();
    });
    proc->start(mirrorProgram(), {QStringLiteral("--thumbnails"), ids.join(QLatin1Char(',')), QStringLiteral("--dir"), dir});
}

bool CastAgent::hideNotifications() const
{
    NotificationServer *n = NotificationServer::instance();
    return !n || n->settings().value(QStringLiteral("whileSharing"), true).toBool();
}

void CastAgent::setHideNotifications(bool on)
{
    if (NotificationServer *n = NotificationServer::instance()) n->setSetting(QStringLiteral("whileSharing"), on ? QStringLiteral("true") : QStringLiteral("false"));
    emit changed();
}
