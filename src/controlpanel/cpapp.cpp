#include "cpapp.h"
#include "wallpapers.h"
#include "opener.h"
#include "sysfacts.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDir>
#include <QDirIterator>
#include <QUrl>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QSysInfo>
#include <unistd.h>

static ControlPanelApp *s_instance = nullptr;
static QString s_startPage;

static QString configDir() { return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/zirah"; }

ControlPanelApp::ControlPanelApp(QObject *parent) : QObject(parent)
{
    QSettings s(configDir() + "/controlpanel.conf", QSettings::IniFormat);
    m_offerNonFree = s.value("offerNonFree", true).toBool();
    m_view = s.value("view").toString() == "list" ? "list" : "grid";
    m_lastPage = s.value("lastPage").toString();
    // Decided once: a page seen before this version (its lastPage kept) shows the note
    if (!s.contains("splitNote")) s.setValue("splitNote", s.contains("lastPage") || s.contains("view"));
    m_splitNote = s.value("splitNote").toBool();
}

ControlPanelApp *ControlPanelApp::instance()
{
    if (!s_instance) s_instance = new ControlPanelApp;
    return s_instance;
}

ControlPanelApp *ControlPanelApp::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(instance(), QJSEngine::CppOwnership);
    return instance();
}

void ControlPanelApp::setStartPage(const QString &page) { s_startPage = page; }
QString ControlPanelApp::startPage() const { return s_startPage; }

void ControlPanelApp::setOfferNonFree(bool on)
{
    if (on == m_offerNonFree) return;
    m_offerNonFree = on;
    QSettings s(configDir() + "/controlpanel.conf", QSettings::IniFormat);
    s.setValue("offerNonFree", on);
    emit settingsChanged();
}

void ControlPanelApp::setView(const QString &view)
{
    const QString v = view == "list" ? "list" : "grid";
    if (v == m_view) return;
    m_view = v;
    QSettings s(configDir() + "/controlpanel.conf", QSettings::IniFormat);
    s.setValue("view", v);
    emit viewChanged();
}

void ControlPanelApp::setLastPage(const QString &page)
{
    if (page == m_lastPage) return;
    m_lastPage = page;
    QSettings s(configDir() + "/controlpanel.conf", QSettings::IniFormat);
    s.setValue("lastPage", page);
    emit viewChanged();
}

void ControlPanelApp::closeSplitNote()
{
    if (!m_splitNote) return;
    m_splitNote = false;
    QSettings s(configDir() + "/controlpanel.conf", QSettings::IniFormat);
    s.setValue("splitNote", false);
    emit viewChanged();
}

QVariantMap ControlPanelApp::about() const
{
    char host[256] = {};
    gethostname(host, sizeof host - 1);
    const QStorageInfo root = QStorageInfo::root();
    return {{"os", zirah::osPrettyName()}, {"version", zirah::osVersion()}, {"stage", zirah::osStage()},
            {"kernel", QSysInfo::kernelVersion()}, {"architecture", QSysInfo::currentCpuArchitecture()},
            {"hostName", QString::fromLocal8Bit(host)}, {"qt", QString::fromLatin1(qVersion())},
            {"licences", QFileInfo::exists("/usr/share/common-licenses") ? "/usr/share/common-licenses" : ""},
            // The disk Zirah is on, for About's picture (when the page opened)
            {"diskTotal", root.isValid() ? root.bytesTotal() : qint64(0)}, {"diskFree", root.isValid() ? root.bytesAvailable() : qint64(0)},
            {"diskText", root.isValid() ? zirah::humanSize(root.bytesTotal()) : QString()},
            {"diskFreeText", root.isValid() ? zirah::humanSize(root.bytesAvailable()) : QString()}};
}

bool ControlPanelApp::nightLightAvailable() const { return !QStandardPaths::findExecutable("wlsunset").isEmpty(); }

// Ask the running shell to change a setting. Without a shell (a test run on
// its own), change ~/.config/zirah/shell.json directly instead: nobody else
// writes it then.
void ControlPanelApp::shell(const QString &method, const QVariantList &args, const QString &key, const QJsonValue &value)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface()->isServiceRegistered("org.zirah.Shell")) {
        QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Shell", "/org/zirah/Shell", "org.zirah.Shell", method);
        m.setArguments(args);
        bus.call(m, QDBus::Block, 3000);
        return;
    }
    const QString path = configDir() + "/shell.json";
    QJsonObject o;
    QFile in(path);
    if (in.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(in.read(64 * 1024)).object();
    in.close();
    if (key == "wallpaper") {
        QJsonObject walls = o.value("wallpapers").toObject();
        const QJsonObject w = value.toObject();
        if (w.value("value").toString().isEmpty()) walls.remove(w.value("theme").toString());
        else walls[w.value("theme").toString()] = w.value("value");
        o["wallpapers"] = walls;
    } else if (key == "topBar") {
        // {key, value} as the shell's SetTopBar takes them
        QJsonObject bar = o.value("topBar").toObject();
        const QString k = value.toObject().value("key").toString(), v = value.toObject().value("value").toString();
        if (k.startsWith("meter.")) {
            QJsonObject m = bar.value("meters").toObject(); m[k.mid(6)] = (v == "on"); bar["meters"] = m;
        } else if (k.startsWith("item.")) {
            QJsonObject c = bar.value("custom").toObject(); c[k.mid(5)] = v; bar["custom"] = c;
        } else if (k == "layout") {
            // (the shell puts it in order when it starts: Start first, Power last)
            const QJsonDocument doc = QJsonDocument::fromJson(v.toUtf8());
            if (doc.isObject()) bar["layout"] = doc.object();
        } else if (k == "style" || k == "activity" || k == "size" || k == "keyboard") {
            bar[k] = v;
        } else {
            return;   // the rest (presets, one item on or off, the lights) only with the shell
        }
        o["topBar"] = bar;
    } else if (key == "pref") {
        QJsonObject prefs = o.value("prefs").toObject();
        prefs[value.toObject().value("key").toString()] = value.toObject().value("value");
        o["prefs"] = prefs;
    } else if (key == "fonts") {
        const QJsonObject f = value.toObject();
        o["uiFont"] = f.value("ui"); o["monoFont"] = f.value("mono");
    } else {
        o[key] = value;
    }
    QDir().mkpath(configDir());
    QSaveFile out(path);
    if (out.open(QIODevice::WriteOnly)) { out.write(QJsonDocument(o).toJson()); out.commit(); }
}

void ControlPanelApp::setTheme(const QString &name) { shell("SetTheme", {name}, "theme", name); }
void ControlPanelApp::setAccent(const QString &color) { shell("SetAccent", {color}, "accent", color); }
void ControlPanelApp::setEffects(const QString &level) { shell("SetEffects", {level}, "effects", level); }
void ControlPanelApp::setReduceMotion(bool on) { shell("SetReduceMotion", {on}, "reduceMotion", on); }
void ControlPanelApp::setDark(bool on) { shell("SetDark", {on}, "dark", on); }
void ControlPanelApp::setDockPosition(const QString &p) { shell("SetDockPosition", {p}, "dock", p); }
void ControlPanelApp::setFonts(const QString &ui, const QString &mono)
{
    shell("SetFonts", {ui, mono}, "fonts", QJsonObject{{"ui", ui}, {"mono", mono}});
}
void ControlPanelApp::setTextSize(const QString &size) { shell("SetTextSize", {size}, "textSize", size); }
void ControlPanelApp::setNightLight(bool on) { shell("SetNightLight", {on}, "nightLight", on); }
void ControlPanelApp::setWallpaper(const QString &theme, const QString &value)
{
    shell("SetWallpaper", {theme, value}, "wallpaper", QJsonObject{{"theme", theme}, {"value", value}});
}

QString ControlPanelApp::uninstall(const QString &desktopId)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()->isServiceRegistered("org.zirah.Shell"))
        return tr("Uninstalling needs the Zirah desktop, which isn't running here.");
    QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Shell", "/org/zirah/Shell", "org.zirah.Shell", "Uninstall");
    m.setArguments({desktopId});
    const QDBusMessage reply = bus.call(m, QDBus::Block, 3000);
    return reply.type() == QDBusMessage::ErrorMessage ? reply.errorMessage() : QString();
}

QVariantList ControlPanelApp::ownWallpapers() const
{
    QVariantList out;
    for (const QString &p : zirah::wallpapers::collection())
        out << QVariantMap{{"path", p}, {"name", QFileInfo(p).completeBaseName()}};
    return out;
}

QVariantMap ControlPanelApp::addWallpapers(const QVariantList &paths)
{
    QStringList added, errors;
    for (const QVariant &v : paths) {
        const QString in = v.toString();
        const QString path = in.startsWith("file:") ? QUrl(in).toLocalFile() : in;
        QString why;
        const QString copy = zirah::wallpapers::add(path, &why);
        if (copy.isEmpty()) errors << QFileInfo(path).fileName() + ": " + why;
        else added << copy;
    }
    if (!added.isEmpty()) { ++m_wallpapersRevision; emit wallpapersChanged(); }
    return {{"added", added}, {"error", errors.join('\n')}};
}

QString ControlPanelApp::removeWallpaper(const QString &path)
{
    if (!zirah::wallpapers::remove(path)) return tr("That picture couldn't be moved to the Trash.");
    ++m_wallpapersRevision;
    emit wallpapersChanged();
    return {};
}

QString ControlPanelApp::setPref(const QString &key, const QVariant &value)
{
    const QString text = value.typeId() == QMetaType::Bool ? (value.toBool() ? QStringLiteral("true") : QStringLiteral("false")) : value.toString();
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface()->isServiceRegistered("org.zirah.Shell")) {
        QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Shell", "/org/zirah/Shell", "org.zirah.Shell", "SetPref");
        m << key << text;
        const QDBusMessage r = bus.call(m, QDBus::Block, 3000);
        return r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty() ? r.arguments().first().toString() : QString();
    }
    // Without a shell (Control Panel on its own): straight into shell.json,
    // which the shell checks when it starts
    shell("SetPref", {key, text}, "pref", QJsonObject{{"key", key}, {"value", QJsonValue::fromVariant(value)}});
    return {};
}

void ControlPanelApp::setTopBar(const QString &key, const QString &value)
{
    shell("SetTopBar", {key, value}, "topBar", QJsonObject{{"key", key}, {"value", value}});
}

bool ControlPanelApp::arrangeTopBar()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()->isServiceRegistered("org.zirah.Shell")) return false;
    QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Shell", "/org/zirah/Shell", "org.zirah.Shell", "ArrangeTopBar");
    return bus.call(m, QDBus::Block, 3000).type() == QDBusMessage::ReplyMessage;
}

void ControlPanelApp::setSlideshow(const QString &interval, const QString &source)
{
    shell("SetSlideshow", {interval, source}, "slideshow", QJsonObject{{"interval", interval}, {"source", source}});
}

QVariantList ControlPanelApp::pictures() const
{
    QVariantList out;
    for (auto loc : {QStandardPaths::PicturesLocation, QStandardPaths::DownloadLocation, QStandardPaths::DesktopLocation}) {
        const QString dir = QStandardPaths::writableLocation(loc);
        if (dir.isEmpty() || dir == QDir::homePath()) continue;
        QDirIterator it(dir, {"*.jpg", "*.jpeg", "*.png", "*.webp", "*.JPG", "*.JPEG", "*.PNG"}, QDir::Files, QDirIterator::Subdirectories);
        int n = 0;
        while (it.hasNext() && n < 80) {
            const QString path = it.next();
            if (QDir(dir).relativeFilePath(path).count('/') > 2 || QFileInfo(path).size() > 60 * 1024 * 1024) continue;
            out << QVariantMap{{"path", path}, {"name", QFileInfo(path).fileName()},
                               {"folder", QDir(QDir::homePath()).relativeFilePath(QFileInfo(path).absolutePath())}};
            ++n;
        }
    }
    return out;
}

QString ControlPanelApp::nightLightStatus() const
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()->isServiceRegistered("org.zirah.Shell")) return {};
    const QDBusMessage reply = bus.call(QDBusMessage::createMethodCall("org.zirah.Shell", "/org/zirah/Shell", "org.zirah.Shell",
                                                                       "NightLightStatus"), QDBus::Block, 2000);
    return reply.arguments().value(0).toString();
}

QString ControlPanelApp::openApp(const QString &desktopId)
{
    if (zirah::launchApp(desktopId)) return {};
    return tr("%1 isn't installed on this computer.").arg(zirah::appName(desktopId));
}

QString ControlPanelApp::openAppWith(const QString &desktopId, const QStringList &args, const QString &program)
{
    if (zirah::launchApp(desktopId, args)) return {};
    const QString exe = program.isEmpty() ? QString() : QStandardPaths::findExecutable(program);
    if (!exe.isEmpty() && zirah::launchDetached(QStringList{exe} + args, desktopId)) return {};
    return tr("%1 isn't installed on this computer.").arg(zirah::appName(desktopId));
}

double ControlPanelApp::memoryInUse() const
{
    QFile f(QStringLiteral("/proc/meminfo"));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return 0;
    qint64 total = 0, available = 0;
    for (const QByteArray &line : f.readAll().split('\n')) {
        const qint64 kb = line.mid(line.indexOf(':') + 1).trimmed().split(' ').value(0).toLongLong();
        if (line.startsWith("MemTotal:")) total = kb;
        else if (line.startsWith("MemAvailable:")) available = kb;
    }
    return total > available ? double(total - available) / (1024.0 * 1024.0) : 0;
}

void ControlPanelApp::openFolder(const QString &path)
{
    if (!zirah::launchApp("org.zirah.Files", {path})) zirah::openDocument(path);
}

void ControlPanelApp::copyText(const QString &text)
{
    QGuiApplication::clipboard()->setText(text);
}

QString ControlPanelApp::saveText(const QString &fileName, const QString &text)
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (dir.isEmpty() || !QDir().mkpath(dir)) dir = QDir::homePath();
    const QFileInfo base(fileName);
    QString path = dir + "/" + base.fileName();
    for (int n = 2; QFileInfo::exists(path) && n < 100; ++n)
        path = dir + "/" + base.completeBaseName() + QString(" %1.").arg(n) + base.suffix();
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return {};
    f.write(text.toUtf8());
    return f.commit() ? path : QString();
}

QVariantList ControlPanelApp::dockApps() const
{
    QFile in(configDir() + "/shell.json");
    QStringList ids;
    if (in.open(QIODevice::ReadOnly))
        for (const auto &v : QJsonDocument::fromJson(in.read(64 * 1024)).object().value("pinned").toArray()) ids << v.toString();
    if (ids.isEmpty()) ids = {"org.zirah.Files", "firefox-esr", "org.zirah.Notes", "org.zirah.Terminal", "org.zirah.ControlPanel"};
    QVariantList out;
    for (const QString &id : std::as_const(ids)) {
        // The desktop file's Icon=, for apps without a Zirah drawing
        QString icon;
        for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation)) {
            QFile f(dir + "/" + id + ".desktop");
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
            while (!f.atEnd()) {
                const QString line = QString::fromUtf8(f.readLine()).trimmed();
                if (line.startsWith("Icon=")) { icon = line.mid(5); break; }
            }
            break;
        }
        out << QVariantMap{{"id", id}, {"icon", icon}};
    }
    return out;
}
