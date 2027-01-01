#include "reader.h"
#include "buscaller.h"
#include "notifications.h"
#include "shell.h"
#include "wayfire.h"
#include "passwordwait.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusArgument>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QSaveFile>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QtEndian>
#include <QDebug>

#include <QDBusReply>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <csignal>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
const char *kOrca = "/usr/libexec/zirah-orca";
const char *kManagerName = "org.freedesktop.a11y.Manager";
const char *kManagerPath = "/org/freedesktop/a11y/Manager";
const char *kMonitorIface = "org.freedesktop.a11y.KeyboardMonitor";
const char *kUpdates = "org.zirah.Updates";
const char *kUpdatesPath = "/org/zirah/Updates";
const char *kUpdatesIface = "org.zirah.Updates1";
ScreenReader *s_instance = nullptr;

QString configPath() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/reader.json"); }
QString orcaPrefsDir() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/reader/orca"); }
}   // namespace

// ---- org.freedesktop.a11y.KeyboardMonitor -------------------------------------------

KeyboardMonitor::KeyboardMonitor(ScreenReader *reader) : QDBusVirtualObject(reader), m_reader(reader) {}

QString KeyboardMonitor::introspect(const QString &) const
{
    return QStringLiteral(
        "<interface name=\"org.freedesktop.a11y.KeyboardMonitor\">"
        "<method name=\"GrabKeyboard\"/><method name=\"UngrabKeyboard\"/>"
        "<method name=\"WatchKeyboard\"/><method name=\"UnwatchKeyboard\"/>"
        "<method name=\"SetKeyGrabs\"><arg type=\"au\" name=\"modifiers\" direction=\"in\"/>"
        "<arg type=\"a(uu)\" name=\"keystrokes\" direction=\"in\"/></method>"
        "<signal name=\"KeyEvent\"><arg type=\"b\" name=\"released\"/><arg type=\"u\" name=\"state\"/>"
        "<arg type=\"u\" name=\"keysym\"/><arg type=\"u\" name=\"unichar\"/><arg type=\"q\" name=\"keycode\"/></signal>"
        "</interface>");
}

bool KeyboardMonitor::handleMessage(const QDBusMessage &message, const QDBusConnection &connection)
{
    if (message.type() != QDBusMessage::MethodCallMessage || message.interface() != QLatin1String(kMonitorIface)) return false;
    const QString sender = message.service(), member = message.member();
    auto reply = [&](const QDBusMessage &m) { connection.send(m); return true; };
    // Only the Orca the shell started (by its PID, as the bus knows it)
    if (!m_reader->allowed(sender))
        return reply(message.createErrorReply(QDBusError::AccessDenied, QStringLiteral("Only Zirah's screen reader may watch the keyboard")));
    if (member == QLatin1String("WatchKeyboard")) m_reader->watch(sender, true);
    else if (member == QLatin1String("UnwatchKeyboard")) m_reader->watch(sender, false);
    else if (member == QLatin1String("GrabKeyboard")) m_reader->grabAll(sender, true);
    else if (member == QLatin1String("UngrabKeyboard")) m_reader->grabAll(sender, false);
    else if (member == QLatin1String("SetKeyGrabs")) {
        const QList<QVariant> args = message.arguments();
        if (args.size() != 2 || message.signature() != QLatin1String("aua(uu)"))
            return reply(message.createErrorReply(QDBusError::InvalidArgs, QStringLiteral("Expected (au, a(uu))")));
        QList<uint> modifiers;
        QList<QPair<uint, uint>> keystrokes;
        {
            const QDBusArgument a = args.at(0).value<QDBusArgument>();
            a.beginArray();
            while (!a.atEnd() && modifiers.size() < 64) { uint k = 0; a >> k; modifiers << k; }
            a.endArray();
        }
        {
            const QDBusArgument a = args.at(1).value<QDBusArgument>();
            a.beginArray();
            while (!a.atEnd() && keystrokes.size() < 4096) {
                uint sym = 0, mods = 0;
                a.beginStructure();
                a >> sym >> mods;
                a.endStructure();
                keystrokes << qMakePair(sym, mods);
            }
            a.endArray();
        }
        m_reader->setGrabs(sender, modifiers, keystrokes);
    } else {
        return reply(message.createErrorReply(QDBusError::UnknownMethod, member));
    }
    return reply(message.createReply());
}

// ---- org.zirah.Shell.Reader ----------------------------------------------------------

ReaderBus::ReaderBus(ScreenReader *reader) : QObject(reader), m_reader(reader) {}
void ReaderBus::Toggle() { m_reader->toggle(); }
void ReaderBus::Quiet() { m_reader->stopTalking(); }
QString ReaderBus::State()
{
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"state", m_reader->state()}, {"installed", m_reader->installed()},
                                                       {"error", m_reader->error()}, {"progress", m_reader->progress()}})
                                 .toJson(QJsonDocument::Compact));
}

// ---- The reader -------------------------------------------------------------------------

ScreenReader *ScreenReader::instance() { return s_instance; }

ScreenReader::ScreenReader(QObject *parent) : QObject(parent), m_monitor(new KeyboardMonitor(this)), m_ipc(new WayfireIpc(this))
{
    s_instance = this;
    connect(m_ipc, &WayfireIpc::event, this, &ScreenReader::onIpcEvent);
    // The compositor restarted (or the connection came back): the key monitor's
    // state is the compositor's to forget, so send it again
    connect(m_ipc, &WayfireIpc::connectedChanged, this, [this] { if (m_ipc->connected() && m_state == QLatin1String("on")) sendKeyMonitor(); });
    m_watcher = new QDBusServiceWatcher(this);
    m_watcher->setConnection(QDBusConnection::sessionBus());
    m_watcher->setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, &ScreenReader::forget);
    // The talking light: a little time per word after the last thing said
    m_talkTimer.setSingleShot(true);
    connect(&m_talkTimer, &QTimer::timeout, this, [this] { m_talking = false; emit spokenChanged(); });
    // reader.json changed (Control Panel writes it): Orca reloads its settings.
    // Told by the file system, not looked at every 1.5 s: Control Panel saves
    // it whole (a new file in the folder), and an edit in place changes the file.
    auto *files = new QFileSystemWatcher(this);
    QDir().mkpath(QFileInfo(configPath()).path());
    files->addPath(QFileInfo(configPath()).path());
    if (QFileInfo::exists(configPath())) files->addPath(configPath());
    auto settingsMayHaveChanged = [this, files] {
        if (QFileInfo::exists(configPath()) && !files->files().contains(configPath())) files->addPath(configPath());
        const qint64 stamp = QFileInfo(configPath()).lastModified().toMSecsSinceEpoch();
        if (stamp == m_settingsStamp) return;   // another file in the folder
        m_settingsStamp = stamp;
        emit settingsChanged();
        if (m_state == QLatin1String("on")) { writeOrcaSettings(); send(QJsonObject{{"t", "reload"}}); }
    };
    connect(files, &QFileSystemWatcher::directoryChanged, this, settingsMayHaveChanged);
    connect(files, &QFileSystemWatcher::fileChanged, this, settingsMayHaveChanged);
    m_settingsStamp = QFileInfo(configPath()).lastModified().toMSecsSinceEpoch();
    // Super+Alt+S (src/common/shortcuts.h calls Toggle with busctl) and Control Panel
    QDBusConnection::sessionBus().registerObject(QStringLiteral("/org/zirah/Shell/Reader"), new ReaderBus(this), QDBusConnection::ExportAllSlots);
    // Pictures (ZIRAH_SHELL_PICTURE): the reader at work, "heading|detail", without Orca
    if (const QString sample = qEnvironmentVariable("ZIRAH_READER_SAMPLE"); !sample.isEmpty()) {
        m_state = QStringLiteral("on");
        m_heading = sample.section(QLatin1Char('|'), 0, 0);
        m_detail = sample.section(QLatin1Char('|'), 1);
        m_talking = true;
        return;
    }
    if (ShellController *c = ShellController::instance())
        connect(c, &ShellController::settingsChanged, this, &ScreenReader::followPref);
    QTimer::singleShot(0, this, &ScreenReader::followPref);
    m_follow.setInterval(2000);
    connect(&m_follow, &QTimer::timeout, this, &ScreenReader::checkAddon);
    // The note that says the add-on didn't come: Try again, or the settings
    QTimer::singleShot(0, this, [this] {
        NotificationServer *n = NotificationServer::instance();
        if (!n) return;
        connect(n, &NotificationServer::actionInvoked, this, [this](uint id, const QString &key) {
            if (!m_failNote || id != m_failNote) return;
            m_failNote = 0;
            if (key == QLatin1String("retry")) {
                if (ShellController *c = ShellController::instance()) c->setPref(QStringLiteral("a11y.reader"), true);
            } else if (key == QLatin1String("settings")) {
                openSettings();
            }
        });
        connect(n, &NotificationServer::closed, this, [this](uint id, uint) { if (id == m_failNote) m_failNote = 0; });
    });
}

ScreenReader::~ScreenReader()
{
    if (m_orca) { m_orca->disconnect(this); m_orca->terminate(); m_orca->waitForFinished(1500); }
    if (m_link >= 0) ::close(m_link);
    if (s_instance == this) s_instance = nullptr;
}

bool ScreenReader::installed() const { return QFileInfo(QString::fromLatin1(kOrca)).isExecutable(); }

QJsonObject ScreenReader::settings() const
{
    QFile f(configPath());
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

QString ScreenReader::readerKey() const
{
    return settings().value(QLatin1String("key")).toString() == QLatin1String("insert") ? QStringLiteral("Insert") : QStringLiteral("Caps Lock");
}

bool ScreenReader::panel() const { return settings().value(QLatin1String("panel")).toBool(true); }

void ScreenReader::setState(const QString &s, const QString &error)
{
    if (m_state == s && m_error == error) return;
    m_state = s;
    m_error = error;
    emit stateChanged();
}

void ScreenReader::followPref()
{
    ShellController *c = ShellController::instance();
    if (!c) return;
    const bool want = c->prefs().value(QStringLiteral("a11y.reader")).toBool();
    if (want == m_wanted) return;
    m_wanted = want;
    if (want && (m_state == QLatin1String("off") || m_state == QLatin1String("stopping"))) start();
    else if (!want && m_state != QLatin1String("off")) stop();
}

void ScreenReader::toggle()
{
    ShellController *c = ShellController::instance();
    if (!c) return;
    const bool on = m_state == QLatin1String("on") || m_state == QLatin1String("starting") || m_state == QLatin1String("getting");
    c->setPref(QStringLiteral("a11y.reader"), !on);
}

void ScreenReader::openSettings()
{
    if (ShellController *c = ShellController::instance()) c->openSettingsPage(QStringLiteral("accessibility/reader"));
}

void ScreenReader::stopTalking() { send(QJsonObject{{"t", "quiet"}}); }

// The add-on, fetched for this version (an administrator's password, through
// the shell's own polkit agent), then the reader starts
void ScreenReader::getAddon()
{
    if (m_follow.isActive() || m_asking) {   // on its way already
        setState(QStringLiteral("getting"));
        return;
    }
    m_asking = true;
    m_progress = 0;
    m_error.clear();
    setState(QStringLiteral("getting"));
    if (m_failNote) {
        if (NotificationServer *n = NotificationServer::instance()) n->close(m_failNote, 3);
        m_failNote = 0;
    }
    QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kUpdates), QString::fromLatin1(kUpdatesPath),
                                                    QString::fromLatin1(kUpdatesIface), QStringLiteral("InstallAddon"));
    m.setArguments({QStringLiteral("orca")});
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        m_asking = false;
        QDBusPendingReply<> r = *w;
        if (r.isError()) {
            // D-Bus's own words go to the journal, never to the person
            qInfo().noquote() << "zirah-shell: the screen reader add-on wasn't fetched:" << r.error().name() << r.error().message();
            const bool password = r.error().type() == QDBusError::AccessDenied || r.error().name().startsWith(QLatin1String("org.freedesktop.PolicyKit1.Error"))
                               || r.error().message().contains(QLatin1String("uthoriz"));
            if (!m_wanted) { setState(QStringLiteral("off")); return; }   // turned off meanwhile
            addonFailed(password ? tr("Getting the screen reader needs an administrator’s password.")
                                 : tr("Zirah couldn’t get the screen reader right now. It’s an add-on (24 MB); try again in a while."));
            return;
        }
        // Queued: follow it until it's here
        m_fetchSince = QDateTime::currentMSecsSinceEpoch();
        m_follow.start();
        checkAddon();
    });
}

// The add-on in zirah-updated's Addons(), every 2 s while it comes
void ScreenReader::checkAddon()
{
    if (!m_follow.isActive() || m_checking) return;
    if (!m_wanted) {
        // Turned off meanwhile: the download goes on, the reader doesn't start
        m_follow.stop();
        setState(QStringLiteral("off"));
        return;
    }
    m_checking = true;
    QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kUpdates), QString::fromLatin1(kUpdatesPath),
                                                    QString::fromLatin1(kUpdatesIface), QStringLiteral("Addons"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        m_checking = false;
        if (!m_follow.isActive()) return;
        QDBusPendingReply<QString> r = *w;
        const qint64 waited = QDateTime::currentMSecsSinceEpoch() - m_fetchSince;
        QJsonObject o;
        if (!r.isError())
            for (const QJsonValue &v : QJsonDocument::fromJson(r.value().toUtf8()).array())
                if (v.toObject().value(QLatin1String("name")).toString() == QLatin1String("orca")) o = v.toObject();
        const QString state = o.value(QLatin1String("state")).toString();
        if (installed() || state == QLatin1String("on")) {
            m_follow.stop();
            if (!installed()) {
                addonFailed(tr("The screen reader add-on came, but didn’t join the system. Restart, then turn it on again."));
                return;
            }
            start();
            return;
        }
        if (o.contains(QLatin1String("error")) || state == QLatin1String("bad")) {
            qInfo().noquote() << "zirah-shell: the screen reader add-on failed:" << o.value(QLatin1String("error")).toString()
                              << o.value(QLatin1String("reason")).toString();
            addonFailed(tr("Zirah couldn’t get the screen reader right now. It’s an add-on (24 MB); try again in a while."));
            return;
        }
        if (state == QLatin1String("waiting") || state == QLatin1String("ready")) {
            // Fetched, not joined: a live add-on joins within moments, otherwise at the next start
            if (waited > 20000) addonFailed(tr("The screen reader is here and starts after a restart. Turn it on again then."));
            return;
        }
        if (state == QLatin1String("installing")) {
            const int pc = o.value(QLatin1String("progress")).toInt();
            if (pc != m_progress) {
                m_progress = pc;
                emit stateChanged();
            }
            return;
        }
        // The service went away, or forgot it
        if (waited > (r.isError() ? 60000 : 15000))
            addonFailed(tr("Zirah couldn’t get the screen reader right now. It’s an add-on (24 MB); try again in a while."));
    });
}

static void attentionSound();

// It didn't come: the reader is off again, and the person is told where they
// are (a note with Try again; a sound, since nothing reads the note aloud)
void ScreenReader::addonFailed(const QString &why)
{
    m_follow.stop();
    m_progress = 0;
    m_wanted = false;
    if (ShellController *c = ShellController::instance()) c->setPref(QStringLiteral("a11y.reader"), false);
    setState(QStringLiteral("off"), why);
    if (NotificationServer *n = NotificationServer::instance())
        m_failNote = n->notify(tr("Screen reader"), m_failNote, QStringLiteral("preferences-desktop-accessibility"), tr("The screen reader didn’t start"), why,
                               {QStringLiteral("retry"), tr("Try again"), QStringLiteral("settings"), tr("Settings…")},
                               {{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.ControlPanel")}, {QStringLiteral("urgency"), 2}}, 0);
    attentionSound();
}

// Two falling notes, for something that went wrong where nothing reads it
// aloud: the sound theme's warning when it's installed (Zirah's images have
// no sound theme), else a chime made here once (a 48 kHz WAV in the runtime
// folder), played with PipeWire's pw-play
static void attentionSound()
{
    const QString player = QStandardPaths::findExecutable(QStringLiteral("pw-play"));
    if (player.isEmpty()) return;
    QString file = QStringLiteral("/usr/share/sounds/freedesktop/stereo/dialog-warning.oga");
    if (!QFileInfo::exists(file)) {
        file = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/zirah-attention.wav");
        if (!QFileInfo::exists(file)) {
            const int rate = 48000;
            QByteArray pcm;
            auto note = [&](double hz, double secs) {
                const int n = int(rate * secs), fade = rate / 100;
                for (int i = 0; i < n; ++i) {
                    const double env = std::min({1.0, double(i) / fade, double(n - i) / fade});
                    const qint16 v = qint16(std::sin(2 * M_PI * hz * i / rate) * env * 0.3 * 32767);
                    pcm.append(char(v & 0xff)).append(char((v >> 8) & 0xff));
                }
            };
            note(880, 0.12);
            note(660, 0.2);
            auto le32 = [](quint32 v) { QByteArray b(4, 0); qToLittleEndian(v, b.data()); return b; };
            auto le16 = [](quint16 v) { QByteArray b(2, 0); qToLittleEndian(v, b.data()); return b; };
            QByteArray wav = "RIFF" + le32(36 + pcm.size()) + "WAVEfmt " + le32(16) + le16(1) + le16(1) + le32(rate) + le32(rate * 2) + le16(2) + le16(16)
                           + "data" + le32(pcm.size()) + pcm;
            QSaveFile f(file);
            if (!f.open(QIODevice::WriteOnly) || f.write(wav) != wav.size() || !f.commit()) return;
        }
    }
    QProcess::startDetached(player, {file});
}

void ScreenReader::start()
{
    if (m_orca) return;
    if (!installed()) { getAddon(); return; }
    setState(QStringLiteral("starting"));
    m_heading.clear(); m_detail.clear();
    emit spokenChanged();
    // An add-on merged while this session runs: the user manager and the
    // session bus learn its units and services (the accessibility bus is one)
    if (!m_reloaded) {
        m_reloaded = true;
        QProcess::execute(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("daemon-reload")});
        QDBusConnection::sessionBus().call(QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                                                          QStringLiteral("org.freedesktop.DBus"), QStringLiteral("ReloadConfig")), QDBus::Block, 3000);
    }
    writeOrcaSettings();
    // The key monitor first: libatspi looks for its name once, when Orca starts
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerVirtualObject(QString::fromLatin1(kManagerPath), m_monitor, QDBusConnection::SingleNode))
        qWarning("zirah-shell: the reader's key monitor couldn't be registered");
    m_nameOwned = bus.registerService(QString::fromLatin1(kManagerName));
    if (!m_nameOwned) {
        bus.unregisterObject(QString::fromLatin1(kManagerPath));
        setState(QStringLiteral("off"), tr("Another program answers for the keyboard monitor; the screen reader can’t start."));
        return;
    }
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) != 0) {
        stop();
        setState(QStringLiteral("off"), tr("The screen reader couldn’t start (%1).").arg(QString::fromLocal8Bit(strerror(errno))));
        return;
    }
    m_link = sv[0];
    const int theirs = sv[1];
    fcntl(m_link, F_SETFL, fcntl(m_link, F_GETFL) | O_NONBLOCK);
    m_linkNotifier = new QSocketNotifier(m_link, QSocketNotifier::Read, this);
    connect(m_linkNotifier, &QSocketNotifier::activated, this, &ScreenReader::readLink);

    m_orca = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("DISPLAY"));
    env.insert(QStringLiteral("GDK_BACKEND"), QStringLiteral("wayland"));
    env.insert(QStringLiteral("ZIRAH_READER_FD"), QStringLiteral("3"));
    // Orca's own speech settings come from the file written above, not from
    // GNOME's settings; the accessibility bus finds apps by itself
    env.insert(QStringLiteral("GSETTINGS_BACKEND"), QStringLiteral("memory"));
    m_orca->setProcessEnvironment(env);
    m_orca->setProcessChannelMode(QProcess::ForwardedChannels);
    m_orca->setChildProcessModifier([theirs] {
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);   // ends with the desktop (endswithus.h)
        if (theirs == 3) { fcntl(3, F_SETFD, 0); return; }
        dup2(theirs, 3);
    });
    connect(m_orca, &QProcess::started, this, [this] {
        m_orcaPid = m_orca->processId();
        setA11yBus(true);
    });
    connect(m_orca, &QProcess::finished, this, [this](int code, QProcess::ExitStatus st) {
        const bool meant = m_state == QLatin1String("stopping") || !m_wanted;
        if (!meant) qWarning("zirah-shell: the screen reader stopped by itself (%s %d)", st == QProcess::CrashExit ? "crash" : "exit", code);
        m_orca->deleteLater();
        m_orca = nullptr;
        if (!meant) {
            m_wanted = false;
            m_error = tr("The screen reader stopped by itself. Turn it on again to restart it.");
            if (ShellController *c = ShellController::instance()) c->setPref(QStringLiteral("a11y.reader"), false);
        }
        stop();
    });
    connect(m_orca, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        setState(QStringLiteral("off"), tr("The screen reader couldn’t start."));
    });
    m_orca->start(QString::fromLatin1(kOrca), {});
    ::close(theirs);
}

void ScreenReader::stop()
{
    if (m_orca) {
        setState(QStringLiteral("stopping"));
        send(QJsonObject{{"t", "quit"}});
        // Orca says "Screen reader off" and leaves; if it doesn't, it's stopped
        QProcess *p = m_orca;
        QTimer::singleShot(4000, p, [p] { if (p->state() != QProcess::NotRunning) p->terminate(); });
        QTimer::singleShot(7000, p, [p] { if (p->state() != QProcess::NotRunning) p->kill(); });
        return;
    }
    // Orca has gone: everything it had goes too
    m_watchers.clear(); m_grabbers.clear(); m_modifiers.clear(); m_grabs.clear(); m_pids.clear();
    for (const QString &s : m_watcher->watchedServices()) m_watcher->removeWatchedService(s);
    sendKeyMonitor();
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (m_nameOwned) { bus.unregisterService(QString::fromLatin1(kManagerName)); m_nameOwned = false; }
    bus.unregisterObject(QString::fromLatin1(kManagerPath));
    if (m_linkNotifier) { m_linkNotifier->deleteLater(); m_linkNotifier = nullptr; }
    if (m_link >= 0) { ::close(m_link); m_link = -1; }
    m_orcaPid = 0;
    setA11yBus(false);
    m_heading.clear(); m_detail.clear(); m_talking = false;
    emit spokenChanged();
    if (m_state != QLatin1String("off")) setState(QStringLiteral("off"), m_error);
    // Turned on again while it was stopping
    if (m_wanted) QTimer::singleShot(0, this, &ScreenReader::start);
}

// Orca's settings, from Zirah's (reader.json): only what Zirah offers; the
// rest are Orca's defaults. Written at each start and on each change.
void ScreenReader::writeOrcaSettings()
{
    const QJsonObject s = settings();
    const int rate = qBound(0, s.value(QLatin1String("rate")).toInt(50), 100);
    const int pitch = qBound(0, s.value(QLatin1String("pitch")).toInt(50), 100);
    const bool laptop = s.value(QLatin1String("key")).toString() != QLatin1String("insert");
    const QString typing = s.value(QLatin1String("typing")).toString(QStringLiteral("words"));
    const QString punct = s.value(QLatin1String("punctuation")).toString(QStringLiteral("some"));
    QJsonObject voice{{"rate", qMin(99, rate * 99 / 100)}, {"average-pitch", qMin(9.0, pitch / 10.0)}, {"gain", 10.0}};
    const QJsonObject v = s.value(QLatin1String("voice")).toObject();
    if (!v.value(QLatin1String("name")).toString().isEmpty())
        voice[QStringLiteral("family")] = QJsonObject{{"name", v.value(QLatin1String("name")).toString()},
                                                      {"lang", v.value(QLatin1String("lang")).toString()},
                                                      {"dialect", v.value(QLatin1String("dialect")).toString()},
                                                      {"variant", v.value(QLatin1String("variant")).toVariant().isNull() ? QJsonValue() : v.value(QLatin1String("variant"))}};
    QJsonObject profile{
        {"profile", QJsonArray{"Default", "default"}},
        {"voices", QJsonObject{{"default", voice}, {"uppercase", QJsonObject{{"average-pitch", 7.0}}}, {"hyperlink", QJsonObject{}}, {"system", QJsonObject{}}}},
        {"speechServerFactory", "speechdispatcherfactory"},
        {"enableSpeech", true},
        {"enableBraille", false},          // no BRLTTY in Zirah yet
        {"enableBrailleMonitor", false},
        {"enableMouseReview", false},      // needs X11's window list
        {"keyboardLayout", laptop ? 2 : 1},
        {"orcaModifierKeys", laptop ? QJsonArray{"Caps_Lock", "Shift_Lock"} : QJsonArray{"Insert", "KP_Insert"}},
        {"enableKeyEcho", typing == QLatin1String("letters") || typing == QLatin1String("both")},
        {"enableEchoByCharacter", false},
        {"enableEchoByWord", typing == QLatin1String("words") || typing == QLatin1String("both")},
        {"verbalizePunctuationStyle", punct == QLatin1String("none") ? 3 : punct == QLatin1String("most") ? 1 : punct == QLatin1String("all") ? 0 : 2},
    };
    const QJsonObject doc{{"general", QJsonObject{{"startingProfile", QJsonArray{"Default", "default"}}, {"activeProfile", QJsonArray{"Default", "default"}}}},
                          {"profiles", QJsonObject{{"default", profile}}},
                          {"pronunciations", QJsonObject{}},
                          {"keybindings", QJsonObject{}}};
    QDir().mkpath(orcaPrefsDir());
    QFile::setPermissions(orcaPrefsDir(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    // Written in place (not replaced): Orca reopens it on a reload
    QFile f(orcaPrefsDir() + QStringLiteral("/user-settings.conf"));
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(QJsonDocument(doc).toJson());
}

// The accessibility bus's switches (org.a11y.Status on org.a11y.Bus): apps
// that speak AT-SPI (Qt, GTK) talk to it only while they're on
void ScreenReader::setA11yBus(bool on)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!on && !bus.interface()->isServiceRegistered(QStringLiteral("org.a11y.Bus"))) return;
    for (const char *prop : {"IsEnabled", "ScreenReaderEnabled"}) {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.a11y.Bus"), QStringLiteral("/org/a11y/bus"),
                                                        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Set"));
        m.setArguments({QStringLiteral("org.a11y.Status"), QString::fromLatin1(prop), QVariant::fromValue(QDBusVariant(on))});
        bus.asyncCall(m, 3000);
    }
    // Off: the bus itself stops (it's started again when needed)
    if (!on) QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("stop"), QStringLiteral("at-spi-dbus-bus.service")});
}

void ScreenReader::send(const QJsonObject &message)
{
    if (m_link < 0) return;
    const QByteArray b = QJsonDocument(message).toJson(QJsonDocument::Compact);
    ::send(m_link, b.constData(), size_t(b.size()), MSG_NOSIGNAL | MSG_DONTWAIT);
}

void ScreenReader::readLink()
{
    char buf[65536];
    for (int i = 0; i < 64; ++i) {
        const ssize_t n = ::recv(m_link, buf, sizeof(buf), MSG_DONTWAIT);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
        if (n <= 0) { if (m_linkNotifier) m_linkNotifier->setEnabled(false); return; }
        for (const QByteArray &line : QByteArray(buf, int(n)).split('\n'))
            if (!line.trimmed().isEmpty()) heard(QJsonDocument::fromJson(line).object());
    }
}

// What Orca said, for the speech panel: an utterance that interrupts starts
// over (the first part is the heading, what follows the detail)
void ScreenReader::heard(const QJsonObject &m)
{
    const QString t = m.value(QLatin1String("t")).toString();
    if (t == QLatin1String("started")) { setState(QStringLiteral("on")); return; }
    if (t == QLatin1String("settings")) { openSettings(); return; }
    if (t == QLatin1String("stop")) { m_talking = false; m_talkTimer.stop(); emit spokenChanged(); return; }
    if (t != QLatin1String("speak") && t != QLatin1String("key")) return;
    const QString text = m.value(QLatin1String("text")).toString().simplified().left(400);
    if (text.isEmpty()) return;
    if (t == QLatin1String("key") || m.value(QLatin1String("interrupt")).toBool(true) || m_heading.isEmpty()) {
        m_heading = text;
        m_detail.clear();
    } else {
        m_detail = (m_detail.isEmpty() ? text : m_detail + QLatin1Char(' ') + text).right(400);
    }
    m_talking = true;
    // About 150 words a minute at the middle speed
    const int words = int((m_heading + m_detail).count(QLatin1Char(' '))) + 1;
    m_talkTimer.start(qBound(600, words * 400, 15000));
    emit spokenChanged();
}

// ---- The key monitor ---------------------------------------------------------------

bool ScreenReader::allowed(const QString &sender)
{
    if (!m_orcaPid || sender.isEmpty()) return false;
    auto it = m_pids.constFind(sender);
    if (it == m_pids.constEnd()) {
        const zirah::BusCaller who = zirah::busCallerOf(QDBusConnection::sessionBus(), sender);
        if (!who.known()) return false;   // (gone already: nobody, never the screen reader)
        it = m_pids.insert(sender, qint64(who.pid));
        m_watcher->addWatchedService(sender);
    }
    if (it.value() != m_orcaPid) {
        qWarning("zirah-shell: refused the keyboard monitor to %s (pid %lld): not the screen reader", qPrintable(sender), it.value());
        return false;
    }
    return true;
}

void ScreenReader::forget(const QString &sender)
{
    m_pids.remove(sender);
    m_watcher->removeWatchedService(sender);
    const bool had = m_watchers.remove(sender) | m_grabbers.remove(sender);
    if (had) sendKeyMonitor();
}

void ScreenReader::watch(const QString &sender, bool on)
{
    if (on) m_watchers.insert(sender); else m_watchers.remove(sender);
    sendKeyMonitor();
}

void ScreenReader::grabAll(const QString &sender, bool on)
{
    if (on) m_grabbers.insert(sender); else m_grabbers.remove(sender);
    sendKeyMonitor();
}

void ScreenReader::setGrabs(const QString &sender, const QList<uint> &modifiers, const QList<QPair<uint, uint>> &keystrokes)
{
    Q_UNUSED(sender)
    m_modifiers = modifiers;
    m_grabs = keystrokes;
    sendKeyMonitor();
}

void ScreenReader::sendKeyMonitor()
{
    QJsonArray mods, grabs;
    for (uint k : std::as_const(m_modifiers)) mods.append(double(k));
    for (const auto &g : std::as_const(m_grabs)) grabs.append(QJsonArray{double(g.first), double(g.second)});
    const bool on = m_orcaPid && (!m_watchers.isEmpty() || !m_grabbers.isEmpty());
    m_ipc->call(QStringLiteral("zirah-a11y/key-monitor"),
                QJsonObject{{"watch", on}, {"grab_all", on && !m_grabbers.isEmpty()},
                            {"modifiers", on ? mods : QJsonArray()}, {"grabs", on ? grabs : QJsonArray()}},
                [](const QJsonObject &r) {
                    if (r.contains(QLatin1String("error")))
                        qWarning("zirah-shell: the compositor's key monitor: %s", qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
                });
}

void ScreenReader::onIpcEvent(const QString &name, const QJsonObject &d)
{
    if (name != QLatin1String("zirah-a11y-key") || !m_orcaPid) return;
    QSet<QString> to = m_watchers;
    to.unite(m_grabbers);
    for (const QString &dest : std::as_const(to)) {
        QDBusMessage sig = QDBusMessage::createTargetedSignal(dest, QString::fromLatin1(kManagerPath), QString::fromLatin1(kMonitorIface), QStringLiteral("KeyEvent"));
        sig << d.value(QLatin1String("released")).toBool()
            << uint(d.value(QLatin1String("state")).toDouble())
            << uint(d.value(QLatin1String("keysym")).toDouble())
            << uint(d.value(QLatin1String("unichar")).toDouble())
            << quint16(d.value(QLatin1String("keycode")).toDouble());
        QDBusConnection::sessionBus().send(sig);
    }
}
