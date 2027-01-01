#include "aiclient.h"
#include "onstick.h"
#include "passwordwait.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <QRegularExpression>

namespace {
const QString kService = QStringLiteral("org.zirah.AI");
const QString kPath = QStringLiteral("/org/zirah/AI");
const QString kIface = QStringLiteral("org.zirah.AI1");

// The person's language, for the answer to be in ("sv", "pt_BR", "zh_CN"): as
// Zirah's own words choose it (src/language: LANGUAGE's first, unless LANG is
// C), even where Zirah has no words of its own in it; "" for none.
QString personLanguage()
{
    QString wanted = qEnvironmentVariable("LC_ALL", qEnvironmentVariable("LANG"));
    if (wanted.isEmpty() || wanted.startsWith(u"C.") || wanted == u"C" || wanted == u"POSIX") return {};
    if (const QString list = qEnvironmentVariable("LANGUAGE"); !list.isEmpty()) wanted = list.section(u':', 0, 0);
    return wanted.section(u'.', 0, 0).section(u'@', 0, 0);
}

// Control Panel's pages (src/controlpanel/Items.js), their FxIcon, and the
// words people use for what each holds: zirah-aid offers a page as a button
// only when the question or the answer is about it
struct Page { const char *id, *label, *icon, *words; };
const Page kPages[] = {
    {"appearance", "Appearance", "appearance", "theme dark light colour color accent look style frosted glass gel mono"},
    {"wallpaper", "Wallpaper", "wallpaper", "background picture desktop image"},
    {"fonts", "Fonts", "fonts", "font typeface text size letters"},
    {"desktop", "Desktop & Dock", "desktop", "dock icons desktop favourites favorites pinned"},
    {"notifications", "Notifications", "notifications", "notification alerts disturb quiet banners"},
    {"webapps", "Web Apps", "webapps", "website site streaming netflix youtube teams whatsapp gmail"},
    {"language", "Language & Region", "language", "language region translation urdu english format date time zone timezone clock"},
    {"accessibility", "Accessibility", "accessibility", "zoom contrast reader larger magnifier colourblind colorblind motion transparency"},
    {"users", "Users", "users", "user account password login sign people family child"},
    {"displays", "Displays", "displays", "display screen monitor resolution scale scaling brightness night refresh mirror projector"},
    {"screenshot", "Screenshot & Recording", "screenshot", "screenshot capture record recording screencast"},
    {"sound", "Sound", "sound", "sound volume speaker speakers headphones microphone mic audio mute"},
    {"network", "Network", "network", "network wifi internet ethernet vpn hotspot proxy connection connect wireless"},
    {"bluetooth", "Bluetooth", "bluetooth", "bluetooth pair pairing earbuds airpods headset wireless"},
    {"input", "Keyboard & Mouse", "input", "keyboard mouse trackpad touchpad shortcut shortcuts typing layout pointer scroll"},
    // "scan a page" is Zirah Scan's (its launcher's Keywords); this page is for setting one up
    {"printers", "Printers & Scanners", "printers", "printer printing print scanner setup driver"},
    {"power", "Power & Battery", "power", "power battery sleep suspend charge charging lid energy"},
    {"hardware", "Hardware", "hardware", "hardware processor cpu memory ram device devices"},
    {"drivers", "Drivers", "drivers", "driver drivers nvidia graphics gpu firmware"},
    {"remote", "Remote access", "remote", "remote desktop remote login ssh sharing friend helper"},
    {"casting", "Casting", "cast", "cast casting tv chromecast miracast mirror sharing"},
    {"tasks", "Task Manager", "taskmanager", "task process frozen slow hang stuck kill quit memory"},
    {"disks", "Disks", "diskusage", "disk disks storage space full partition drive"},
    {"env", "Environment & Aliases", "env", "environment variable variables alias aliases path"},
    {"software", "Software", "software", "install uninstall remove software store package packages"},
    {"updates", "Updates & Recovery", "updates", "update updates upgrade recovery restore reset"},
    {"backup", "Backup", "backup", "backup backups restore"},
    {"about", "About", "about", "version release serial"},
    {"security", "Security Center", "security", "security firewall usb virus malware protection"},
    {"netmonitor", "Network Monitor", "netmonitor", "traffic connections bandwidth monitor"},
    {"certificates", "Certificates", "certificates", "certificate certificates tls"},
    {"travel", "Travel", "travel", "travel trip travelling traveling holiday vacation border customs suitcase pack unpack"},
    {"privacy", "Privacy", "privacy", "privacy location camera microphone permission permissions history tracking"},
    {"ai", "Professor", "ai", "assistant model professor ai artificial intelligence"}};

// The settings the professor may change: comfort only, never security,
// sharing or anything that needs an administrator. Asked to, he changes them
// at once with an Undo (src/shell/professoracts.h); offered as a button, they
// change after a confirm box. free: any of the values may be meant without
// being named ("bigger text").
struct Setting { const char *key, *label; QStringList values; const char *words; bool free = false; };
const QList<Setting> &settings()
{
    static const QList<Setting> list{
        {"theme", "Theme", {"Frosted", "Glass", "Gel", "Unix Classic", "Gray Classic", "Mono"}, "theme look style frosted glass gel unix gray grey mono"},
        {"dark", "Dark look", {"on", "off"}, "dark"},
        {"nightLight", "Night light", {"on", "off"}, "night warm blue eyes"},
        {"reduceMotion", "Reduce motion", {"on", "off"}, "motion animation animations moving"},
        {"reduceTransparency", "Reduce transparency", {"on", "off"}, "transparency transparent blur solid"},
        {"doNotDisturb", "Do not disturb", {"on", "off"}, "disturb notification notifications quiet"},
        {"dockPosition", "Where the dock sits", {"bottom", "left", "right"}, "dock"},
        {"topBarSize", "Top bar size", {"Compact", "Standard", "Large"}, "top bar"},
        {"textSize", "Text size", {"Small", "Default", "Large", "Larger"}, "text font size bigger smaller larger small tiny letters", true},
        {"mute", "Mute", {"on", "off"}, "mute muted silence silent unmute sound"}};
    return list;
}

// What the professor can do besides settings (professoracts.h has how): the
// model picks one and fills in its value (needs); ask: the shell's own question first
struct Action { const char *what, *id, *label, *words; QStringList needs; bool ask = false; };
const QList<Action> &actions()
{
    static const QList<Action> list{
        {"volume", "", "Set the sound volume to a level", "volume louder quieter loud quiet sound speaker level percent", {"percent"}},
        {"brightness", "", "Set the screen brightness", "brightness bright brighter dim dimmer darker screen", {"percent"}},
        {"timer", "", "Start a timer", "timer countdown minute minutes hour hours remind", {"minutes", "name"}},
        {"alarm", "", "Set an alarm for a time of day", "alarm wake morning ring clock", {"time", "name"}},
        {"folder", "", "Make a new folder", "folder folders directory new create make", {"name", "place"}},
        {"openFolder", "", "Open one of the home folders in Files", "folder files documents downloads pictures music videos desktop home", {"place"}},
        // A picture of the screen is the person's to allow: Zirah's own capture card asks
        {"screenshot", "", "Take a screenshot of the whole screen", "screenshot capture grab snap", {}, true},
        {"showDesktop", "", "Show the desktop, every window out of the way", "desktop minimise minimize windows clear", {}},
        {"lock", "", "Lock the screen", "lock away", {}},
        {"power", "restart", "Restart the computer", "restart reboot computer", {}, true},
        {"power", "shutdown", "Shut the computer down", "shut shutdown computer", {}, true},
        {"power", "logout", "Sign out", "sign logout signout log", {}, true}};
    return list;
}

// What an app is for, in its own launcher file's words (GenericName, Keywords),
// in English: what zirah-aid matches a question against
QString desktopWords(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QStringList out;
    bool entry = false;
    for (const QByteArray &raw : f.read(64 * 1024).split('\n')) {
        const QByteArray line = raw.trimmed();
        if (line.startsWith('[')) { entry = line == "[Desktop Entry]"; continue; }
        if (entry && (line.startsWith("GenericName=") || line.startsWith("Keywords=")))
            out << QString::fromUtf8(line.mid(line.indexOf('=') + 1)).replace(QLatin1Char(';'), QLatin1Char(' '));
    }
    return out.join(QLatin1Char(' ')).simplified();
}

// A comfort setting's value now, as the shell saved it ("" when unknown), so a
// button never offers what is already so
QString currentSetting(const QString &key)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/");
    auto read = [](const QString &path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
    };
    auto onOff = [](const QJsonValue &v) {
        if (v.isBool()) return v.toBool() ? QStringLiteral("on") : QStringLiteral("off");
        if (v.isString() && (v.toString() == QLatin1String("true") || v.toString() == QLatin1String("false")))
            return v.toString() == QLatin1String("true") ? QStringLiteral("on") : QStringLiteral("off");
        return QString();
    };
    if (key == QLatin1String("doNotDisturb")) return onOff(read(dir + QStringLiteral("notifications.json")).value(QLatin1String("doNotDisturb")));
    const QJsonObject o = read(dir + QStringLiteral("shell.json"));
    if (o.isEmpty()) return {};
    if (key == QLatin1String("theme")) return o.value(QLatin1String("theme")).toString();
    if (key == QLatin1String("dark") || key == QLatin1String("nightLight") || key == QLatin1String("reduceMotion")) return onOff(o.value(key).toBool(false));
    if (key == QLatin1String("reduceTransparency")) return onOff(o.value(QLatin1String("prefs")).toObject().value(QLatin1String("a11y.solid")));
    if (key == QLatin1String("dockPosition")) return o.value(QLatin1String("dock")).toString(QStringLiteral("bottom"));
    if (key == QLatin1String("textSize")) return o.value(QLatin1String("textSize")).toString(QStringLiteral("Default"));
    if (key == QLatin1String("topBarSize")) {
        const QString size = o.value(QLatin1String("topBar")).toObject().value(QLatin1String("size")).toString(QStringLiteral("standard"));
        return size.left(1).toUpper() + size.mid(1);
    }
    return {};
}

QVariantMap parse(const QString &json) { return QJsonDocument::fromJson(json.toUtf8()).object().toVariantMap(); }
}   // namespace

AiClient::AiClient(QObject *parent)
    : QObject(parent)
{
    m_sample = qEnvironmentVariable("ZIRAH_AI_SAMPLE");
    m_refreshSoon.setSingleShot(true);
    m_refreshSoon.setInterval(150);
    connect(&m_refreshSoon, &QTimer::timeout, this, &AiClient::refresh);
    m_addonPoll.setInterval(3000);
    connect(&m_addonPoll, &QTimer::timeout, this, &AiClient::refreshPicturesAddon);
    m_picturesAddon = {{"system", QFileInfo(QStringLiteral("/usr/lib/sysupdate.d")).isDir()}, {"available", false}};
    if (!m_sample.isEmpty()) {
        m_checked = true;
        QFile f(m_sample);
        if (f.open(QIODevice::ReadOnly)) setStatus(QJsonDocument::fromJson(f.readAll()).object().toVariantMap());
        return;
    }
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(kService, kPath, kIface, QStringLiteral("Changed"), &m_refreshSoon, SLOT(start()));
    bus.connect(kService, kPath, kIface, QStringLiteral("Token"), this, SLOT(onToken(QString,QString)));
    bus.connect(kService, kPath, kIface, QStringLiteral("Thinking"), this, SLOT(onThinking(QString,QString)));
    bus.connect(kService, kPath, kIface, QStringLiteral("Done"), this, SLOT(onDone(QString,QString)));
    bus.connect(kService, kPath, kIface, QStringLiteral("Failed"), this, SLOT(onFailed(QString,QString)));
    bus.connect(kService, kPath, kIface, QStringLiteral("Chose"), this, SLOT(onChose(QString,QString)));
    bus.connect(kService, kPath, kIface, QStringLiteral("Slow"), this, SLOT(onSlow(QString,int)));
    bus.connect(kService, kPath, kIface, QStringLiteral("PaintProgress"), this, SLOT(onPaintProgress(QString,QString,int,int)));
    bus.connect(kService, kPath, kIface, QStringLiteral("Painted"), this, SLOT(onPainted(QString,QByteArray,QString)));
    bus.connect(kService, kPath, kIface, QStringLiteral("PaintFailed"), this, SLOT(onPaintFailed(QString,QString)));
    bus.connect(kService, kPath, kIface, QStringLiteral("LookedUp"), this, SLOT(onLookedUp(QString,QString)));
    // The service restarted or went away: answers it was giving won't come
    auto *watcher = new QDBusServiceWatcher(kService, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &oldOwner, const QString &) {
        if (!oldOwner.isEmpty()) serviceRestarted();
    });
    refresh();
}

AiClient *AiClient::instance()
{
    static AiClient *client = new AiClient(nullptr);
    return client;
}

AiClient *AiClient::create(QQmlEngine *, QJSEngine *)
{
    AiClient *client = instance();
    QJSEngine::setObjectOwnership(client, QJSEngine::CppOwnership);
    return client;
}

void AiClient::refresh()
{
    if (!m_sample.isEmpty()) return;
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("Status"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 20000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        QDBusPendingReply<QString> r = *w;
        if (r.isError()) {
            if (present() || !m_checked) { m_checked = true; setStatus({}); }
            return;
        }
        m_checked = true;
        setStatus(parse(r.value()));
    });
}

void AiClient::setStatus(const QVariantMap &s)
{
    m_status = s;
    emit changed();
}

void AiClient::setError(const QString &e)
{
    if (m_error == e) return;
    m_error = e;
    emit errorChanged();
}

void AiClient::clearError() { setError({}); }

void AiClient::call(const QString &method, const QVariantList &args, const QString &doing)
{
    if (!m_sample.isEmpty()) return;
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, method);
    m.setArguments(args);
    m_busy = doing;
    emit busyChanged();
    // Calls that need an administrator wait for the password
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 5 * 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        QDBusPendingReply<> r = *w;
        // The error first: whoever watches busy end can tell a refusal from a yes
        if (r.isError()) {
            const QString name = r.error().name();
            if (name == QLatin1String("org.freedesktop.DBus.Error.AccessDenied")) setError(tr("Not allowed."));
            else if (name != QLatin1String("org.freedesktop.DBus.Error.NoReply")) setError(r.error().message());
        }
        m_busy.clear();
        emit busyChanged();
        refresh();
    });
}

void AiClient::setOn(bool on) { call(QStringLiteral("SetOn"), {on}, on ? tr("Turning on") : tr("Turning off")); }
void AiClient::download(const QString &id) { call(QStringLiteral("Download"), {id}, tr("Starting the download")); }
void AiClient::cancelDownload() { call(QStringLiteral("CancelDownload"), {}, tr("Stopping the download")); }
void AiClient::use(const QString &id) { call(QStringLiteral("Use"), {id}, tr("Switching")); }
void AiClient::remove(const QString &id) { call(QStringLiteral("Remove"), {id}, tr("Removing")); }
void AiClient::setIdle(int minutes) { call(QStringLiteral("SetIdle"), {minutes}, QString()); }
void AiClient::setMemory(double gb) { call(QStringLiteral("SetMemory"), {gb}, tr("Changing the memory")); }
void AiClient::setSee(const QString &key, bool on) { call(QStringLiteral("SetSee"), {key, on}, QString()); }
void AiClient::setOffice(const QString &key, bool on) { call(QStringLiteral("SetOffice"), {key, on}, QString()); }
void AiClient::setGpu(const QString &mode) { call(QStringLiteral("SetGpu"), {mode}, QString()); }
void AiClient::pause(int minutes) { call(QStringLiteral("Pause"), {minutes}, tr("Pausing")); }
void AiClient::resume() { call(QStringLiteral("Resume"), {}, QString()); }
void AiClient::sleep() { call(QStringLiteral("Sleep"), {}, tr("Freeing the memory")); }

QString AiClient::ask(const QVariantMap &request)
{
    const QString local = QStringLiteral("q%1").arg(m_next++);
    if (!m_sample.isEmpty()) {
        QTimer::singleShot(300, this, [this, local, request] { sampleAnswer(local, request); });
        return local;
    }
    QVariantMap req = request;
    if (!req.contains(QStringLiteral("language")))
        if (const QString l = personLanguage(); !l.isEmpty()) req.insert(QStringLiteral("language"), l);
    // The professor knows how this computer is set now (the shell says; professoracts.h)
    if (req.contains(QStringLiteral("suggest"))) {
        QDBusMessage now = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"), QStringLiteral("org.zirah.Shell"),
                                                          QStringLiteral("ProfessorSettingsNow"));
        const QDBusMessage r = QDBusConnection::sessionBus().call(now, QDBus::Block, 1500);
        if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty() && !r.arguments().first().toString().isEmpty()) {
            QVariantList facts = req.value(QStringLiteral("facts")).toList();
            facts.append(QVariantMap{{"from", "Settings now on this computer"}, {"text", r.arguments().first().toString()}});
            req.insert(QStringLiteral("facts"), facts);
        }
    }
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("Ask"));
    m.setArguments({QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(req)).toJson(QJsonDocument::Compact))});
    m_asking.insert(local);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, local](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (!m_asking.remove(local)) return;      // given up on already (the service restarted)
        QDBusPendingReply<QString> r = *w;
        if (r.isError()) {
            m_stopEarly.remove(local);
            emit failed(local, r.error().message());
            return;
        }
        m_ids.insert(r.value(), local);
        // Stopped while the question was on its way: stop it now
        if (m_stopEarly.remove(local)) call(QStringLiteral("Stop"), {r.value()}, QString());
        // Anything that came before the id did
        for (const QString &line : m_early.take(r.value())) {
            const QString kind = line.section(QLatin1Char('\t'), 0, 0), rest = line.section(QLatin1Char('\t'), 1);
            if (kind == QLatin1String("T")) emit token(local, rest);
            else if (kind == QLatin1String("K")) emit thinking(local, rest);
            else if (kind == QLatin1String("D")) { QVariantMap d = parse(rest); d.insert(QStringLiteral("ref"), r.value()); emit done(local, d); m_ids.remove(r.value()); }
            else if (kind == QLatin1String("F")) { emit failed(local, rest); m_ids.remove(r.value()); }
            else if (kind == QLatin1String("C")) emit chose(local, parse(rest));
            else if (kind == QLatin1String("S")) emit slow(local, rest.toInt());
        }
    });
    return local;
}

void AiClient::onToken(const QString &id, const QString &text)
{
    if (!m_ids.contains(id)) { m_early[id].append(QStringLiteral("T\t") + text); return; }
    emit token(m_ids.value(id), text);
}

void AiClient::onThinking(const QString &id, const QString &text)
{
    if (!m_ids.contains(id)) { m_early[id].append(QStringLiteral("K\t") + text); return; }
    emit thinking(m_ids.value(id), text);
}

void AiClient::onDone(const QString &id, const QString &result)
{
    if (!m_ids.contains(id)) { m_early[id].append(QStringLiteral("D\t") + result); return; }
    QVariantMap r = parse(result);
    r.insert(QStringLiteral("ref"), id);    // what used() names
    emit done(m_ids.take(id), r);
}

void AiClient::onChose(const QString &id, const QString &json)
{
    if (!m_ids.contains(id)) { m_early[id].append(QStringLiteral("C\t") + json); return; }
    emit chose(m_ids.value(id), parse(json));
}

void AiClient::onSlow(const QString &id, int minutes)
{
    if (!m_ids.contains(id)) { m_early[id].append(QStringLiteral("S\t") + QString::number(minutes)); return; }
    emit slow(m_ids.value(id), minutes);
}

void AiClient::onFailed(const QString &id, const QString &why)
{
    if (!m_ids.contains(id)) { m_early[id].append(QStringLiteral("F\t") + why); return; }
    emit failed(m_ids.take(id), why);
}

void AiClient::stop(const QString &id)
{
    const QString service = m_ids.key(id);
    if (service.isEmpty()) {
        if (m_asking.contains(id)) m_stopEarly.insert(id);
        return;
    }
    call(QStringLiteral("Stop"), {service}, QString());
}

// zirah-aid restarted (or stopped): every answer still awaited ends with a
// plain line, so no window keeps "thinking" for ever
void AiClient::serviceRestarted()
{
    const QStringList waiting = m_ids.values() + QStringList(m_asking.values());
    m_ids.clear();
    m_early.clear();
    m_asking.clear();
    m_stopEarly.clear();
    for (const QString &local : waiting) emit failed(local, tr("The assistant restarted. Ask again."));
    const QStringList painting = m_paintIds.values() + QStringList(m_paintAsking.values());
    m_paintIds.clear();
    m_paintEarly.clear();
    m_paintAsking.clear();
    m_paintStopEarly.clear();
    for (const QString &local : painting) emit paintFailed(local, tr("The professor’s AI restarted. Try again."));
    refresh();
}

// ---- pictures -------------------------------------------------------------------------------

void AiClient::getPictures() { call(QStringLiteral("GetPictures"), {}, tr("Starting the download")); }

// The add-on as zirah-updated sees it (sealed Zirah)
void AiClient::refreshPicturesAddon()
{
    if (!m_sample.isEmpty() || !m_picturesAddon.value(QStringLiteral("system")).toBool()) return;
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Updates"), QStringLiteral("/org/zirah/Updates"),
                                                    QStringLiteral("org.zirah.Updates1"), QStringLiteral("Addons"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        QDBusPendingReply<QString> r = *w;
        QVariantMap out{{"system", true}, {"available", false}, {"error", m_picturesAddon.value(QStringLiteral("error"))}};
        if (!r.isError()) {
            const QJsonDocument doc = QJsonDocument::fromJson(r.value().toUtf8());
            const QJsonArray list = doc.isArray() ? doc.array() : doc.object().value(QLatin1String("addons")).toArray();
            for (const QJsonValue &v : list) {
                const QJsonObject a = v.toObject();
                if (a.value(QLatin1String("name")).toString() != QLatin1String("ai-pictures")) continue;
                const bool offered = a.value(QLatin1String("published")).toBool() || a.value(QLatin1String("installed")).toBool()
                                     || a.value(QLatin1String("merged")).toBool();
                out = QVariantMap{{"system", true}, {"available", offered}, {"state", a.value(QLatin1String("state")).toString()},
                                  {"progress", a.value(QLatin1String("job")).toObject().value(QLatin1String("progress")).toInt()},
                                  {"size", a.value(QLatin1String("downloadSize")).toVariant()},
                                  {"error", a.value(QLatin1String("error")).toString()}};
            }
        }
        // Keep asking while it comes; once it's on, the service sees the painter
        const QString st = out.value(QStringLiteral("state")).toString();
        if (st == QLatin1String("installing") || st == QLatin1String("waiting")) { if (!m_addonPoll.isActive()) m_addonPoll.start(); }
        else if (m_addonPoll.isActive()) { m_addonPoll.stop(); refresh(); }
        if (out != m_picturesAddon) { m_picturesAddon = out; emit picturesAddonChanged(); }
    });
}

void AiClient::installPicturesAddon()
{
    if (!m_sample.isEmpty()) return;
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Updates"), QStringLiteral("/org/zirah/Updates"),
                                                    QStringLiteral("org.zirah.Updates1"), QStringLiteral("InstallAddon"));
    m << QStringLiteral("ai-pictures");
    m.setInteractiveAuthorizationAllowed(true);
    m_picturesAddon.insert(QStringLiteral("state"), QStringLiteral("installing"));
    m_picturesAddon.insert(QStringLiteral("error"), QString());
    emit picturesAddonChanged();
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (w->isError()) {
            const QDBusError e = w->error();
            const bool password = e.type() == QDBusError::AccessDenied || e.name().startsWith(QLatin1String("org.freedesktop.PolicyKit1.Error"));
            m_picturesAddon.insert(QStringLiteral("state"), QString());
            m_picturesAddon.insert(QStringLiteral("error"), password ? tr("Not fetched: an administrator’s password is needed for add-ons.")
                                                                     : tr("Not fetched: Zirah’s updates didn’t answer."));
            emit picturesAddonChanged();
            return;
        }
        m_addonPoll.start();
        refreshPicturesAddon();
    });
}
void AiClient::removePictures() { call(QStringLiteral("RemovePictures"), {}, tr("Removing")); }

QString AiClient::paint(const QVariantMap &request)
{
    const QString local = QStringLiteral("p%1").arg(m_next++);
    if (!m_sample.isEmpty()) {
        // Pictures of the app (ZIRAH_AI_SAMPLE): the steps, then ZIRAH_AI_SAMPLE_PICTURE
        for (int i = 0; i <= 8; ++i)
            QTimer::singleShot(200 + i * 250, this, [this, local, i] { emit paintProgress(local, i == 0 ? QStringLiteral("words") : QStringLiteral("painting"), i, 8); });
        QTimer::singleShot(2600, this, [this, local] {
            const QString pic = qEnvironmentVariable("ZIRAH_AI_SAMPLE_PICTURE");
            if (pic.isEmpty()) emit paintFailed(local, tr("No sample picture."));
            else emit painted(local, QUrl::fromLocalFile(pic).toString(), {{"ms", 58000}, {"width", 512}, {"height", 512}});
        });
        return local;
    }
    QVariantMap req = request;
    if (!req.contains(QStringLiteral("language")))
        if (const QString l = personLanguage(); !l.isEmpty()) req.insert(QStringLiteral("language"), l);
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("Paint"));
    m.setArguments({QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(req)).toJson(QJsonDocument::Compact))});
    m_paintAsking.insert(local);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, local](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (!m_paintAsking.remove(local)) return;
        QDBusPendingReply<QString> r = *w;
        if (r.isError()) {
            m_paintStopEarly.remove(local);
            emit paintFailed(local, r.error().message());
            return;
        }
        m_paintIds.insert(r.value(), local);
        if (m_paintStopEarly.remove(local)) call(QStringLiteral("StopPaint"), {r.value()}, QString());
        for (const auto &f : m_paintEarly.take(r.value())) f();
    });
    return local;
}

void AiClient::stopPaint(const QString &id)
{
    const QString service = m_paintIds.key(id);
    if (service.isEmpty()) {
        if (m_paintAsking.contains(id)) m_paintStopEarly.insert(id);
        return;
    }
    call(QStringLiteral("StopPaint"), {service}, QString());
}

void AiClient::onPaintProgress(const QString &id, const QString &stage, int done, int total)
{
    if (!m_paintIds.contains(id)) { m_paintEarly[id].append([=, this] { onPaintProgress(id, stage, done, total); }); return; }
    emit paintProgress(m_paintIds.value(id), stage, done, total);
}

void AiClient::onPainted(const QString &id, const QByteArray &png, const QString &info)
{
    if (!m_paintIds.contains(id)) { m_paintEarly[id].append([=, this] { onPainted(id, png, info); }); return; }
    const QString local = m_paintIds.take(id);
    // Kept in the person's runtime folder (theirs alone, gone at log-out)
    // until they save it; named by the service's id, unique on this computer
    static const QRegularExpression safe(QStringLiteral("^[a-z0-9]{1,20}$"));
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/zirah-pictures");
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    const QString path = dir + QLatin1Char('/') + (safe.match(id).hasMatch() ? id : QStringLiteral("p%1").arg(m_next++)) + QStringLiteral(".png");
    QSaveFile f(path);
    if (!png.startsWith("\x89PNG") || !f.open(QIODevice::WriteOnly) || f.write(png) != png.size() || !f.commit()) {
        emit paintFailed(local, tr("The picture couldn’t be kept."));
        return;
    }
    emit painted(local, QUrl::fromLocalFile(path).toString(), parse(info));
}

void AiClient::onPaintFailed(const QString &id, const QString &why)
{
    if (!m_paintIds.contains(id)) { m_paintEarly[id].append([=, this] { onPaintFailed(id, why); }); return; }
    emit paintFailed(m_paintIds.take(id), why);
}

QString AiClient::aboutTime(int seconds) const
{
    if (seconds < 50) return tr("under a minute");
    if (seconds < 90) return tr("about a minute");
    // Always two or more here, so English needs no "(s)" (no translation file in English)
    const int minutes = qMax(2, qRound(seconds / 60.0));
    return tr("about %n minutes", nullptr, minutes);
}

void AiClient::used(const QString &id, const QString &what)
{
    // The service id is gone once the answer is done; Ask Professor passes the one done() gave
    if (!m_sample.isEmpty()) return;
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("Used"));
    m.setArguments({id, what});
    QDBusConnection::systemBus().asyncCall(m);
}

void AiClient::loadLog(bool everyone)
{
    if (!m_sample.isEmpty()) {
        emit logLoaded(m_status.value(QStringLiteral("sampleLog")).toList(), everyone);
        return;
    }
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("Log"));
    m.setArguments({everyone});
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 5 * 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, everyone](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        QDBusPendingReply<QString> r = *w;
        if (r.isError()) {
            setError(r.error().name() == QLatin1String("org.freedesktop.DBus.Error.AccessDenied") ? tr("Not allowed.") : r.error().message());
            return;
        }
        emit logLoaded(QJsonDocument::fromJson(r.value().toUtf8()).array().toVariantList(), everyone);
    });
}

QVariantMap AiClient::suggestCatalog() const
{
    QVariantList pages, apps, sets;
    for (const Page &p : kPages)
        pages.append(QVariantMap{{"id", QString::fromLatin1(p.id)}, {"label", QString::fromLatin1(p.label)}, {"words", QString::fromLatin1(p.words)}});
    // Apps people can open: what Apps shows
    QStringList dirs = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    dirs << QStringLiteral("/var/lib/flatpak/exports/share/applications");
    QSet<QString> seen;
    for (const QString &dir : std::as_const(dirs)) {
        for (const QString &name : QDir(dir).entryList({QStringLiteral("*.desktop")}, QDir::Files, QDir::Name)) {
            if (seen.contains(name) || apps.size() >= 60) continue;
            QSettings d(dir + QLatin1Char('/') + name, QSettings::IniFormat);
            d.beginGroup(QStringLiteral("Desktop Entry"));
            if (d.value(QStringLiteral("NoDisplay")).toString() == QLatin1String("true") || d.value(QStringLiteral("Hidden")).toString() == QLatin1String("true")
                || d.value(QStringLiteral("Type")).toString() != QLatin1String("Application")
                || zirah::stickOnlyHere(d.value(QStringLiteral("X-Zirah-StickOnly")).toString()))
                continue;
            seen.insert(name);
            apps.append(QVariantMap{{"id", name.chopped(8)}, {"name", d.value(QStringLiteral("Name")).toString()},
                                    {"words", desktopWords(dir + QLatin1Char('/') + name)}});
        }
    }
    for (const Setting &s : settings()) {
        QVariantMap one{{"key", QString::fromLatin1(s.key)}, {"label", QString::fromLatin1(s.label)}, {"values", s.values},
                        {"words", QString::fromLatin1(s.words)}, {"now", currentSetting(QString::fromLatin1(s.key))}};
        if (s.free) one.insert(QStringLiteral("free"), true);
        sets.append(one);
    }
    QVariantList acts;
    for (const Action &a : actions()) {
        QVariantMap one{{"do", QString::fromLatin1(a.what)}, {"label", QString::fromLatin1(a.label)}, {"words", QString::fromLatin1(a.words)}};
        if (*a.id) one.insert(QStringLiteral("id"), QString::fromLatin1(a.id));
        if (!a.needs.isEmpty()) one.insert(QStringLiteral("needs"), a.needs);
        if (a.ask) one.insert(QStringLiteral("ask"), true);
        acts.append(one);
    }
    return {{"pages", pages}, {"apps", apps}, {"settings", sets}, {"actions", acts}};
}

QVariantMap AiClient::describe(const QVariantMap &s) const
{
    const QString what = s.value(QStringLiteral("do")).toString();
    if (what == QLatin1String("page")) {
        for (const Page &p : kPages)
            if (s.value(QStringLiteral("id")).toString() == QLatin1String(p.id))
                return {{"label", tr("Open %1").arg(QString::fromLatin1(p.label))}, {"does", tr("Control Panel › %1").arg(QString::fromLatin1(p.label))},
                        {"icon", QString::fromLatin1(p.icon)}, {"confirm", QString()}, {"done", tr("Opened %1").arg(QString::fromLatin1(p.label))},
                        {"sub", tr("Control Panel › %1").arg(QString::fromLatin1(p.label))}};
    } else if (what == QLatin1String("app")) {
        const QString id = s.value(QStringLiteral("id")).toString();
        QString name = id;
        const QVariantList apps = suggestCatalog().value(QStringLiteral("apps")).toList();
        for (const QVariant &a : apps)
            if (a.toMap().value(QStringLiteral("id")).toString() == id) name = a.toMap().value(QStringLiteral("name")).toString();
        return {{"label", tr("Open %1").arg(name)}, {"does", tr("Starts the app")}, {"icon", QString()}, {"app", id}, {"confirm", QString()},
                {"done", tr("Opened %1").arg(name)}, {"sub", QString()}};
    } else if (what == QLatin1String("copy")) {
        return {{"label", tr("Copy the answer")}, {"does", tr("To the clipboard")}, {"icon", QString()}, {"confirm", QString()}};
    } else if (what == QLatin1String("set")) {
        const QString key = s.value(QStringLiteral("key")).toString(), value = s.value(QStringLiteral("value")).toString();
        // Already so: no button (the pictures' made-up answers aside)
        if (m_sample.isEmpty() && currentSetting(key) == value) return {};
        for (const Setting &st : settings()) {
            if (key != QLatin1String(st.key)) continue;
            const QString label = QString::fromLatin1(st.label);
            const bool onOff = st.values == QStringList{QStringLiteral("on"), QStringLiteral("off")};
            const QString title = onOff ? (value == QLatin1String("on") ? tr("Turn on %1").arg(label) : tr("Turn off %1").arg(label))
                                        : tr("%1: %2").arg(label, value);
            const QString confirm = onOff ? (value == QLatin1String("on") ? tr("Turn %1 on?").arg(label) : tr("Turn %1 off?").arg(label))
                                          : tr("Change %1 to %2?").arg(label.toLower(), value);
            return {{"label", title}, {"does", tr("Changes a setting; asks first")}, {"icon", QString()}, {"confirm", confirm}};
        }
    }
    return {};
}

QString AiClient::bytes(double n) const
{
    if (n >= 1e9) return QStringLiteral("%1 GB").arg(QString::number(n / 1e9, 'f', 1));
    if (n >= 1e6) return QStringLiteral("%1 MB").arg(qRound(n / 1e6));
    if (n >= 1e3) return QStringLiteral("%1 KB").arg(qRound(n / 1e3));
    return QStringLiteral("%1 bytes").arg(qRound(n));
}

// For pictures: a made-up answer, streamed a word at a time
void AiClient::sampleAnswer(const QString &id, const QVariantMap &request)
{
    const bool explain = request.value(QStringLiteral("purpose")).toString() == QLatin1String("explain");
    // A conversation's name (the chat window's sidebar)
    if (request.value(QStringLiteral("purpose")).toString() == QLatin1String("title")) {
        emit done(id, {{"text", tr("Camping by the sea")}, {"ms", 600}, {"model", "qwen3-4b"}, {"modelName", "Qwen3 4B"}, {"ref", id}});
        return;
    }
    // Think it through: a few words of thinking first
    if (request.value(QStringLiteral("think")).toBool() && !explain) {
        const QStringList thought = tr("Two nights by the sea, so the list needs shelter, warmth and cooking. They have the tent and stove; "
                                       "pegs, matches and warm layers are missing.").split(QLatin1Char(' '));
        for (int k = 0; k < thought.size(); ++k) emit thinking(id, (k ? QStringLiteral(" ") : QString()) + thought.at(k));
    }
    // Something handed (selected text, a file): the boards' packing list
    const bool handed = !request.value(QStringLiteral("handed")).toList().isEmpty();
    const QString text = explain
        ? tr("Stellar Chat is a chat app from the store. The address carries its own name, and 443 is the usual port for encrypted "
             "traffic, so this looks like the app reaching its own server to fetch your messages. If you allow it, your chats arrive "
             "and send. If you block it, the app opens but stays offline.")
        : handed
        ? tr("It’s a good list. For two nights by the sea I’d add:\n\n1. Tent pegs, a mallet and a groundsheet.\n2. Matches or a lighter "
             "for the stove.\n3. Warm layers and hats: nights on the coast get cold.\n\nA spare gas canister is worth it too, in case "
             "the first one runs out.")
        : tr("In the call, press Huddle Meet’s Share button. Zirah then asks what to share:\n\n1. Pick the whole screen or one window "
             "in Zirah’s picker.\n2. A red “Screen shared” light stays in the top bar while you share.\n3. Click that light, or Stop in "
             "the call, to end it.\n\nIf Share does nothing, Huddle Meet may not be allowed to ask: Control Panel › Privacy has the switch.");
    const QStringList words = text.split(QLatin1Char(' '));
    auto *t = new QTimer(this);
    t->setInterval(25);
    auto *i = new int(0);
    connect(t, &QTimer::timeout, this, [this, t, i, words, id, explain, handed] {
        if (*i < words.size()) {
            emit token(id, (*i ? QStringLiteral(" ") : QString()) + words.at(*i));
            ++*i;
            return;
        }
        t->stop();
        t->deleteLater();
        delete i;
        QVariantList sugg;
        if (handed && !explain)
            sugg = {QVariantMap{{"do", "copy"}}};
        else if (!explain)
            sugg = {QVariantMap{{"do", "page"}, {"id", "privacy"}}, QVariantMap{{"do", "set"}, {"key", "doNotDisturb"}, {"value", "on"}}, QVariantMap{{"do", "copy"}}};
        emit done(id, {{"text", words.join(QLatin1Char(' '))}, {"ms", explain ? 2800 : handed ? 3200 : 4100}, {"model", "qwen3-8b"}, {"modelName", "Qwen3 8B"},
                       {"suggestions", sugg}, {"ref", id}});
    });
    t->start();
}

// ---- the person's own models ----

void AiClient::lookUp(const QString &link)
{
    if (!m_sample.isEmpty()) {
        // Pictures of the app: a page with a few files, or (a name not ending in
        // GGUF) a model in the form it was trained in, with its .gguf copies
        QTimer::singleShot(700, this, [this, link] {
            const double gb = 1024.0 * 1024 * 1024;
            // A model too big for this computer, with its MTP helper beside it (0.9.9)
            if (link.contains(QLatin1String("DeepSeek-V4-Flash"), Qt::CaseInsensitive)) {
                auto file = [](const QString &path, double bytes, double need, const QString &mem, bool fits) {
                    return QVariantMap{{"path", path}, {"bytes", bytes}, {"quant", path.section(QLatin1Char('-'), -1).section(QLatin1Char('.'), 0, 0)},
                                       {"needGB", need}, {"memText", mem}, {"fits", fits}};
                };
                QVariantMap mtp = file(QStringLiteral("DeepSeek-V4-Flash-MTP-Q4K-Q8_0-F32.gguf"), 3807602400.0, 5, QStringLiteral("8 GB"), true);
                mtp.insert(QStringLiteral("why"), QStringLiteral("A helper that makes another model quicker, not a model of its own"));
                mtp.insert(QStringLiteral("whyKey"), QStringLiteral("helper"));
                emit lookedUp({{"ok", true}, {"repo", link.section(QLatin1Char('/'), -2)}, {"revision", QStringLiteral("0123456789abcdef0123456789abcdef01234567")},
                               {"page", QStringLiteral("https://huggingface.co/") + link.section(QLatin1Char('/'), -2)}, {"pick", QString()},
                               {"files", QVariantList{mtp,
                                                      file(QStringLiteral("DeepSeek-V4-Flash-Q2.gguf"), 86720111200.0, 90, QStringLiteral("192 GB"), false),
                                                      file(QStringLiteral("DeepSeek-V4-Flash-Q2_K.gguf"), 99705676384.0, 103.5, QStringLiteral("256 GB"), false),
                                                      file(QStringLiteral("DeepSeek-V4-Flash-Q4_K.gguf"), 164633502304.0, 170, QStringLiteral("512 GB"), false)}},
                               {"tooBig", QVariantMap{{"least", 90}, {"most", 170}, {"can", 9}}}});
                return;
            }
            if (!link.endsWith(QLatin1String("GGUF"), Qt::CaseInsensitive)) {
                const QString repo = link.section(QLatin1Char('/'), -2), name = repo.section(QLatin1Char('/'), 1);
                emit lookedUp({{"ok", false}, {"repo", repo}, {"why", QStringLiteral("That page has the model in a form Zirah can’t run. These pages have it as .gguf:")},
                               {"copies", QVariantList{
                                    QVariantMap{{"repo", repo + QStringLiteral("-GGUF")}, {"downloads", 1573580}, {"makers", true}},
                                    QVariantMap{{"repo", QStringLiteral("AtomicChat/") + name + QStringLiteral("-Uncensored-GGUF")}, {"downloads", 3311434}, {"makers", false}},
                                    QVariantMap{{"repo", QStringLiteral("unsloth/") + name + QStringLiteral("-GGUF")}, {"downloads", 2784389}, {"makers", false}},
                                    QVariantMap{{"repo", QStringLiteral("ISTA-DASLab/") + name + QStringLiteral("-GSQ-RCO-GGUF")}, {"downloads", 538169}, {"makers", false}},
                                    QVariantMap{{"repo", QStringLiteral("ggml-org/") + name + QStringLiteral("-GGUF")}, {"downloads", 328804}, {"makers", false}},
                                    QVariantMap{{"repo", QStringLiteral("bartowski/") + name + QStringLiteral("-GGUF")}, {"downloads", 174558}, {"makers", false}}}}});
                return;
            }
            emit lookedUp({{"ok", true}, {"repo", link.section(QLatin1Char('/'), -2)}, {"revision", QStringLiteral("0123456789abcdef0123456789abcdef01234567")},
                           {"page", QStringLiteral("https://huggingface.co/") + link.section(QLatin1Char('/'), -2)}, {"pick", QString()},
                           {"files", QVariantList{
                                QVariantMap{{"path", QStringLiteral("Qwen3-14B-Q3_K_M.gguf")}, {"bytes", 6.8 * gb}, {"quant", QStringLiteral("Q3_K_M")}, {"needGB", 8.5}, {"memText", QStringLiteral("16 GB")}, {"fits", true}},
                                QVariantMap{{"path", QStringLiteral("Qwen3-14B-Q4_K_M.gguf")}, {"bytes", 8.4 * gb}, {"quant", QStringLiteral("Q4_K_M")}, {"needGB", 10.5}, {"memText", QStringLiteral("24 GB")}, {"fits", false}},
                                QVariantMap{{"path", QStringLiteral("Qwen3-14B-Q8_0.gguf")}, {"bytes", 14.6 * gb}, {"quant", QStringLiteral("Q8_0")}, {"needGB", 17.5}, {"memText", QStringLiteral("48 GB")}, {"fits", false}},
                                QVariantMap{{"path", QStringLiteral("Qwen3-14B-BF16-00001-of-00002.gguf")}, {"bytes", 27.5 * gb}, {"quant", QStringLiteral("BF16")}, {"needGB", 31.5}, {"memText", QStringLiteral("64 GB")}, {"fits", false}, {"parts", 2}, {"why", QStringLiteral("Comes in 2 files: Zirah takes models in one file")}, {"whyKey", QStringLiteral("parts")}},
                                QVariantMap{{"path", QStringLiteral("dflash-Qwen3-14B-Q4_K_M.gguf")}, {"bytes", 0.9 * gb}, {"quant", QStringLiteral("Q4_K_M")}, {"needGB", 2.5}, {"memText", QStringLiteral("4 GB")}, {"fits", true},
                                            {"why", QStringLiteral("A helper that makes another model quicker, not a model of its own")}, {"whyKey", QStringLiteral("helper")}}}}});
        });
        return;
    }
    m_lookToken.clear();
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("LookUp"));
    m.setArguments({link});
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        QDBusPendingReply<QString> r = *w;
        if (r.isError()) {
            emit lookedUp({{"ok", false}, {"why", r.error().name() == QLatin1String("org.freedesktop.DBus.Error.AccessDenied") ? tr("Not allowed.") : r.error().message()}});
            return;
        }
        m_lookToken = r.value();
    });
}

void AiClient::onLookedUp(const QString &token, const QString &json)
{
    if (token.isEmpty() || token != m_lookToken) return;
    emit lookedUp(QJsonDocument::fromJson(json.toUtf8()).object().toVariantMap());
}

void AiClient::addLink(const QString &repo, const QString &revision, const QString &path)
{
    call(QStringLiteral("AddLink"), {repo, revision, path}, tr("Adding the model"));
}

void AiClient::addFile(const QString &pathOrUrl)
{
    if (!m_sample.isEmpty()) return;
    const QString path = pathOrUrl.startsWith(QLatin1String("file:")) ? QUrl(pathOrUrl).toLocalFile() : pathOrUrl;
    // Opened here, as the person: the service gets the open file, never a name it would open as root
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { setError(tr("That file couldn’t be opened.")); return; }
    const QDBusUnixFileDescriptor fd(f.handle());
    f.close();
    call(QStringLiteral("AddFile"), {QVariant::fromValue(fd), QFileInfo(path).fileName()}, tr("Adding the model"));
}
