// zirah-windows: Windows apps on Zirah (src/windows/CONTRACT.md).
//
// People never meet this command: the Installer, the shell, Control Panel and
// the apps' own entries in Applications call it. It keeps one small Windows
// drive per app (its changes over the account's one empty drive), starts the
// app's programs behind its walls (zirah-windows-wall), and writes the
// desktop entries that make them ordinary Zirah apps.
#include "parts.h"
#include "unpack.h"
#include "peglue.h"
#include "regfile.h"
#include "screens.h"
#include "winrules.h"
#include "../common/diarytell.h"
#include "windowsdrive.h"
#include "../common/peinfo.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMimeDatabase>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThread>
#include <QUrl>

#include <algorithm>
#include <cerrno>
#include <functional>
#include <cmath>
#include <cstdio>
#include <cstring>

#include <fcntl.h>
#include <pwd.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <unistd.h>


using namespace zirahwindows;

namespace
{
const QString kRuntime = QStringLiteral("/usr/lib/zirah/windows");
const QString kWine = kRuntime + QStringLiteral("/bin/wine");
const QString kWall = QStringLiteral("/usr/libexec/zirah-windows-wall");
const QString kLink = QStringLiteral("/usr/libexec/zirah-windows-link");
const QStringList kFolderKeys{"Desktop", "Documents", "Downloads", "Music", "Pictures", "Videos"};

QString tr(const char *s) { return QCoreApplication::translate("zirah::Windows", s); }

// ---- Output --------------------------------------------------------------------------

void say(const QJsonObject &o)
{
    const QByteArray line = QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
    std::fwrite(line.constData(), 1, size_t(line.size()), stdout);
    std::fflush(stdout);
}

[[noreturn]] void quit(const QString &error, const QString &code)
{
    say({{"error", error}, {"code", code}});
    std::exit(1);
}

// ---- Places ----------------------------------------------------------------------------

const passwd *me()
{
    static const passwd *pw = ::getpwuid(::getuid());
    return pw;
}

QString home() { return me() && me()->pw_dir ? QFile::decodeName(me()->pw_dir) : QDir::homePath(); }
QString userName() { return me() && me()->pw_name ? QFile::decodeName(me()->pw_name) : qEnvironmentVariable("USER"); }
QString winDir() { return home() + QStringLiteral("/.local/share/zirah/windows"); }
QString appsDir() { return winDir() + QStringLiteral("/apps"); }
QString appDir(const QString &id) { return appsDir() + u'/' + id; }
QString baseDir(const QString &version) { return winDir() + QStringLiteral("/bases/") + version; }
QString insideDrive() { return home() + QStringLiteral("/.windows"); }
QString runDir() { return QStringLiteral("/run/user/%1").arg(::getuid()); }
QString doorPath(const QString &id) { return runDir() + QStringLiteral("/zirah-windows/") + id + QStringLiteral(".door"); }
QString entriesDir() { return home() + QStringLiteral("/.local/share/applications"); }

// The Windows runtime's version (its package's, "11.16-0zirah6"), which names the empty
// drive made with it (bases/), or "" when this copy of Zirah has none
QString runtimeVersion() { return windowsDriveName(); }

QString arch()
{
#if defined(__aarch64__)
    return QStringLiteral("arm64");
#else
    return QStringLiteral("x86_64");
#endif
}

bool validId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[a-z0-9-]{1,40}$"));
    return re.match(id).hasMatch() && !id.startsWith(u'-');
}

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.read(4 * 1024 * 1024)).object();
}

bool writeJson(const QString &path, const QJsonObject &o)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    return f.commit();
}

// A folder made by the walls can hold folders without write rights (overlay's
// work folder): those are opened up before it goes
void removeTree(const QString &path)
{
    if (path.isEmpty() || !path.startsWith(winDir() + u'/')) return;
    QDirIterator it(path, QDir::Dirs | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDirIterator::Subdirectories);
    ::chmod(QFile::encodeName(path).constData(), 0700);
    while (it.hasNext()) ::chmod(QFile::encodeName(it.next()).constData(), 0700);
    QDir(path).removeRecursively();
}

// The account's visible folders, as the person's folder settings name them
QHash<QString, QString> visibleFolders()
{
    static const QHash<QString, QString> keys{{"XDG_DESKTOP_DIR", "Desktop"},   {"XDG_DOCUMENTS_DIR", "Documents"},
                                              {"XDG_DOWNLOAD_DIR", "Downloads"}, {"XDG_MUSIC_DIR", "Music"},
                                              {"XDG_PICTURES_DIR", "Pictures"},  {"XDG_VIDEOS_DIR", "Videos"}};
    QHash<QString, QString> out;
    for (const QString &k : kFolderKeys) out.insert(k, k);
    QFile f(home() + QStringLiteral("/.config/user-dirs.dirs"));
    if (f.open(QIODevice::ReadOnly))
        for (const QByteArray &raw : f.readAll().split('\n')) {
            const QString line = QString::fromUtf8(raw).trimmed();
            const int eq = line.indexOf(u'=');
            if (eq < 0 || !keys.contains(line.left(eq))) continue;
            QString v = line.mid(eq + 1).remove(u'"');
            if (!v.startsWith(QLatin1String("$HOME/"))) continue;
            v = v.mid(6);
            if (v.isEmpty() || v.contains(u'/') || v.contains(u':') || v.startsWith(u'.')) continue;
            out.insert(keys.value(line.left(eq)), v);
        }
    return out;
}

// ---- Apps ------------------------------------------------------------------------------

QJsonObject defaultSettings()
{
    return {{"frame", true},
            {"scale", "sharp"},
            {"graphics", "auto"},
            {"windows", "10"},
            {"network", true},
            {"folders", QJsonArray::fromStringList(kFolderKeys)},
            {"drives", true}};
}

QJsonObject loadApp(const QString &id)
{
    if (!validId(id)) quit(tr("That isn't a Windows app here."), "unknown");
    QJsonObject app = readJson(appDir(id) + QStringLiteral("/app.json"));
    if (app.isEmpty()) quit(tr("That isn't a Windows app here."), "unknown");
    QJsonObject s = defaultSettings();
    const QJsonObject own = app.value("settings").toObject();
    for (auto it = own.begin(); it != own.end(); ++it) s.insert(it.key(), it.value());
    app.insert("settings", s);
    return app;
}

bool saveApp(const QJsonObject &app) { return writeJson(appDir(app.value("id").toString()) + QStringLiteral("/app.json"), app); }

QString slug(const QString &name)
{
    QString s = name.normalized(QString::NormalizationForm_KD).toLower();
    s.replace(u'+', QStringLiteral("-plus"));
    QString out;
    for (const QChar c : s) {
        if ((c >= u'a' && c <= u'z') || (c >= u'0' && c <= u'9')) out += c;
        else if (!out.endsWith(u'-')) out += u'-';
    }
    while (out.startsWith(u'-')) out.remove(0, 1);
    while (out.endsWith(u'-')) out.chop(1);
    out = out.left(30);
    while (out.endsWith(u'-')) out.chop(1);
    return out.isEmpty() ? QStringLiteral("app") : out;
}

QString newId(const QString &name)
{
    for (;;) {
        const QString id = slug(name) + u'-' + QString::number(QRandomGenerator::global()->bounded(0x1000, 0xffff), 16);
        if (!QFileInfo::exists(appDir(id))) return id;
    }
}

qint64 treeSize(const QString &path)
{
    qint64 total = 0;
    QDirIterator it(path, QDir::Files | QDir::Hidden | QDir::System | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
    }
    return total;
}

// ---- The door to an app's running walls -------------------------------------------

int doorConnect(const QString &id)
{
    const QByteArray path = QFile::encodeName(doorPath(id));
    const int fd = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (size_t(path.size()) >= sizeof addr.sun_path) { ::close(fd); return -1; }
    std::memcpy(addr.sun_path, path.constData(), size_t(path.size()) + 1);
    if (::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) != 0) { ::close(fd); return -1; }
    return fd;
}

QByteArray joinFields(const QStringList &f)
{
    QByteArray out;
    for (int i = 0; i < f.size(); ++i) {
        if (i) out.append('\0');
        out.append(f[i].toUtf8());
    }
    return out;
}

QStringList recvFields(int fd)
{
    char buf[65536];
    const ssize_t n = ::recv(fd, buf, sizeof buf, 0);
    if (n <= 0) return {};
    QStringList out;
    for (const QByteArray &b : QByteArray(buf, n).split('\0')) out << QString::fromUtf8(b);
    return out;
}

bool running(const QString &id)
{
    const int fd = doorConnect(id);
    if (fd < 0) return false;
    const QByteArray ping("P");
    ::send(fd, ping.constData(), size_t(ping.size()), MSG_NOSIGNAL);
    ::close(fd);
    return true;
}

// Starts a program in the app's running walls. Returns the program's end code
// when `report`, 0 when it started, -1 (and `why`) when it didn't.
int doorStart(const QString &id, const QString &cwd, const QStringList &files, const QStringList &args, bool report, QString *why)
{
    const int fd = doorConnect(id);
    if (fd < 0) {
        *why = QStringLiteral("gone");
        return -1;
    }
    QStringList f{"S", report ? "1" : "0", cwd, QString::number(files.size())};
    f << files << args;
    const QByteArray msg = joinFields(f);
    if (::send(fd, msg.constData(), size_t(msg.size()), MSG_NOSIGNAL) != msg.size()) {
        ::close(fd);
        *why = QStringLiteral("gone");
        return -1;
    }
    for (;;) {
        const QStringList a = recvFields(fd);
        if (a.isEmpty()) {
            ::close(fd);
            *why = QStringLiteral("gone");
            return -1;
        }
        if (a[0] == u'N') {
            ::close(fd);
            *why = a.value(1);
            return -1;
        }
        if (a[0] == u'O' && !report) {
            ::close(fd);
            return 0;
        }
        if (a[0] == u'X') {
            ::close(fd);
            return a.value(1).toInt();
        }
    }
}

bool waitForDoor(const QString &id, int ms)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) {
        if (running(id)) return true;
        QThread::msleep(100);
    }
    return false;
}

// ---- Settings that become the drive's registry --------------------------------------

QJsonObject shellPrefs() { return readJson(home() + QStringLiteral("/.config/zirah/shell.json")); }

// The largest size the screens are shown at now (2 = twice). Wine draws Windows apps in
// the screen's own pixels, so they are only as large as their DPI makes them. As
// wlr-randr says: a screen nobody chose a size for has the shell's Default, which
// displays.json doesn't hold. The file only without a session (no Wayland to ask)
double largestScale()
{
    double best = 0;
    if (qEnvironmentVariableIsSet("WAYLAND_DISPLAY")) {
        QProcess p;
        p.start(QStringLiteral("wlr-randr"), {QStringLiteral("--json")});
        if (p.waitForFinished(3000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0)
            for (const zirah::screens::Output &o : zirah::screens::parse(p.readAllStandardOutput()))
                if (o.enabled) best = std::max(best, o.scale);
    }
    if (best <= 0) {
        const QJsonObject screens = readJson(home() + QStringLiteral("/.config/zirah/displays.json")).value("screens").toObject();
        for (auto it = screens.begin(); it != screens.end(); ++it) best = std::max(best, it.value().toObject().value("scale").toDouble(1));
    }
    return std::clamp(best, 1.0, 4.0);
}

QString rgb(const QString &hex)
{
    const QString h = hex.startsWith(u'#') ? hex.mid(1) : hex;
    bool ok = false;
    const uint v = h.left(6).toUInt(&ok, 16);
    if (!ok || h.size() < 6) return QStringLiteral("37 99 235");
    return QStringLiteral("%1 %2 %3").arg((v >> 16) & 0xff).arg((v >> 8) & 0xff).arg(v & 0xff);
}

// A real graphics card with a Vulkan driver that runs Direct3D well
bool fastGraphics()
{
#if defined(__x86_64__)
    const QString driver = QFileInfo(QStringLiteral("/sys/class/drm/renderD128/device/driver")).symLinkTarget().section(u'/', -1);
    return driver == QLatin1String("amdgpu") || driver == QLatin1String("i915") || driver == QLatin1String("xe")
        || driver == QLatin1String("nvidia");
#else
    return false;   // the Direct3D-to-Vulkan layer is built for x86 PCs only
#endif
}

bool wantsDxvk(const QJsonObject &app)
{
    if (!QFileInfo::exists(kRuntime + QStringLiteral("/share/dxvk/x64/d3d11.dll"))) return false;   // a runtime without it
    const QString g = app.value("settings").toObject().value("graphics").toString();
    return g == QLatin1String("fast") || (g == QLatin1String("auto") && fastGraphics());
}

const QStringList kDxvkDlls{"d3d9", "d3d10core", "d3d11", "dxgi"};

void colours(RegFile &reg, bool dark, const QString &accent)
{
    const QString key = QStringLiteral("Control Panel\\Colors");
    const QString hi = rgb(accent);
    const QList<QPair<const char *, const char *>> light{
        {"ActiveBorder", "180 180 180"},   {"AppWorkSpace", "171 171 171"},    {"ButtonAlternateFace", "0 0 0"},
        {"ButtonDkShadow", "105 105 105"}, {"ButtonFace", "240 240 240"},      {"ButtonHilight", "255 255 255"},
        {"ButtonLight", "227 227 227"},    {"ButtonShadow", "160 160 160"},    {"ButtonText", "0 0 0"},
        {"GrayText", "109 109 109"},       {"HilightText", "255 255 255"},     {"InactiveBorder", "244 247 252"},
        {"InactiveTitle", "191 205 219"},  {"InactiveTitleText", "0 0 0"},     {"InfoText", "0 0 0"},
        {"InfoWindow", "255 255 225"},     {"Menu", "240 240 240"},            {"MenuBar", "240 240 240"},
        {"MenuText", "0 0 0"},             {"Scrollbar", "200 200 200"},       {"TitleText", "255 255 255"},
        {"Window", "255 255 255"},         {"WindowFrame", "100 100 100"},     {"WindowText", "0 0 0"},
        {"GradientInactiveTitle", "215 228 242"}};
    const QList<QPair<const char *, const char *>> night{
        {"ActiveBorder", "60 60 64"},      {"AppWorkSpace", "40 40 42"},       {"ButtonAlternateFace", "0 0 0"},
        {"ButtonDkShadow", "20 20 20"},    {"ButtonFace", "45 45 48"},         {"ButtonHilight", "70 70 74"},
        {"ButtonLight", "60 60 64"},       {"ButtonShadow", "30 30 32"},       {"ButtonText", "240 240 240"},
        {"GrayText", "140 140 140"},       {"HilightText", "255 255 255"},     {"InactiveBorder", "50 50 52"},
        {"InactiveTitle", "50 50 52"},     {"InactiveTitleText", "170 170 170"}, {"InfoText", "240 240 240"},
        {"InfoWindow", "50 50 52"},        {"Menu", "43 43 46"},               {"MenuBar", "43 43 46"},
        {"MenuText", "240 240 240"},       {"Scrollbar", "60 60 64"},          {"TitleText", "255 255 255"},
        {"Window", "30 30 32"},            {"WindowFrame", "20 20 20"},        {"WindowText", "240 240 240"},
        {"GradientInactiveTitle", "50 50 52"}};
    for (const auto &[name, value] : dark ? night : light) reg.set(key, QString::fromLatin1(name), RegFile::str(QString::fromLatin1(value)));
    for (const char *name : {"Hilight", "HotTrackingColor", "MenuHilight", "ActiveTitle", "GradientActiveTitle"})
        reg.set(key, QString::fromLatin1(name), RegFile::str(hi));
}

QString drivePath(const QJsonObject &app) { return appDir(app.value("id").toString()) + QStringLiteral("/upper"); }
QString lowerPath(const QJsonObject &app) { return baseDir(app.value("base").toString()); }

// A file of the app's drive (upper over lower), for changing it: copied up first
QString upFile(const QJsonObject &app, const QString &rel)
{
    const QString up = drivePath(app) + u'/' + rel;
    if (!QFileInfo::exists(up)) {
        const QString low = lowerPath(app) + u'/' + rel;
        QDir().mkpath(QFileInfo(up).path());
        if (QFileInfo::exists(low)) QFile::copy(low, up);
        QFile(up).setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
    return up;
}

// The person's settings into the app's registry (while it doesn't run)
void applySettings(QJsonObject &app)
{
    const QJsonObject s = app.value("settings").toObject();
    const QJsonObject prefs = shellPrefs();
    const QString theme = prefs.value("theme").toString(QStringLiteral("Frosted"));
    const bool dark = prefs.value("dark").toBool(false) || theme == QLatin1String("Glass");
    static const QHash<QString, QString> accents{{"Frosted", "#2563EB"}, {"Glass", "#60A5FA"},      {"Gel", "#1E6FE0"},
                                                 {"Unix Classic", "#5D6F99"}, {"Gray Classic", "#4A4AC4"}, {"Mono", "#000000"}};
    const QString accent = prefs.value("accent").toString(accents.value(theme, QStringLiteral("#2563EB")));

    RegFile reg;
    if (!reg.load(upFile(app, QStringLiteral("user.reg")))) return;
    const QString arch = app.value("arch").toString();
    const QString win = s.value("windows").toString();
    reg.set(QStringLiteral("Software\\Wine"), QStringLiteral("Version"),
            RegFile::str(win == QLatin1String("7") ? QStringLiteral("win7")
                         : win == QLatin1String("xp") ? (arch == QLatin1String("i386") ? QStringLiteral("winxp") : QStringLiteral("winxp64"))
                                                      : QStringLiteral("win10")));
    // Sharp: the app draws itself at the screen's size (DPI 96 × scale). Scaled: the same
    // DPI, but Wine draws it at 96 and stretches it (Windows' "DPIUNAWARE" layer, for
    // every program on this drive): softer, for apps that lay out badly when large
    reg.set(QStringLiteral("Control Panel\\Desktop"), QStringLiteral("LogPixels"),
            RegFile::dword(quint32(std::lround(96 * largestScale()))));
    const QString layers = QStringLiteral("Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\Layers");
    if (s.value("scale").toString() == QLatin1String("scaled")) reg.set(layers, QString(), RegFile::str(QStringLiteral("~ DPIUNAWARE")));
    else reg.remove(layers, QString());
    colours(reg, dark, accent);
    const QString personalize = QStringLiteral("Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize");
    reg.set(personalize, QStringLiteral("AppsUseLightTheme"), RegFile::dword(dark ? 0 : 1));
    reg.set(personalize, QStringLiteral("SystemUsesLightTheme"), RegFile::dword(dark ? 0 : 1));
    // The light visual style where it reads well; the plain colours when dark
    const QString manager = QStringLiteral("Software\\Microsoft\\Windows\\CurrentVersion\\ThemeManager");
    const bool style = !dark && QFileInfo::exists(lowerPath(app) + QStringLiteral("/drive_c/windows/resources/themes/light/light.msstyles"));
    reg.set(manager, QStringLiteral("ThemeActive"), RegFile::str(style ? QStringLiteral("1") : QStringLiteral("0")));
    if (style) {
        reg.set(manager, QStringLiteral("DllName"), RegFile::expandStr(QStringLiteral("%SystemRoot%\\resources\\themes\\light\\light.msstyles")));
        reg.set(manager, QStringLiteral("ColorName"), RegFile::str(QStringLiteral("Blue")));
        reg.set(manager, QStringLiteral("SizeName"), RegFile::str(QStringLiteral("NormalSize")));
    }
    // Direct3D: DXVK where the runtime has it and the card does it well (x86 PCs);
    // else Wine's own, through Vulkan for "Fast", OpenGL for "Most compatible"
    const bool dxvk = wantsDxvk(app);
    const QString d3d = QStringLiteral("Software\\Wine\\Direct3D");
    const QString graphics = s.value("graphics").toString();
    if (graphics == QLatin1String("compatible")) reg.set(d3d, QStringLiteral("renderer"), RegFile::str(QStringLiteral("gl")));
    else if (graphics == QLatin1String("fast") && !dxvk) reg.set(d3d, QStringLiteral("renderer"), RegFile::str(QStringLiteral("vulkan")));
    else reg.remove(d3d, QStringLiteral("renderer"));
    reg.save();

    const QString up = drivePath(app) + QStringLiteral("/drive_c/windows/");
    const QList<QPair<QString, QString>> dirs{{QStringLiteral("x64"), QStringLiteral("system32")}, {QStringLiteral("x32"), QStringLiteral("syswow64")}};
    for (const auto &[from, to] : dirs) {
        QDir().mkpath(up + to);
        for (const QString &dll : kDxvkDlls) {
            const QString dst = up + to + u'/' + dll + QStringLiteral(".dll");
            const QString src = kRuntime + QStringLiteral("/share/dxvk/") + from + u'/' + dll + QStringLiteral(".dll");
            if (!dxvk) {
                // Only Zirah's own copy goes (the runtime's own DLLs are below it, on the empty drive)
                if (app.value("dxvk").toBool()) QFile::remove(dst);
                continue;
            }
            if (QFileInfo(dst).size() == QFileInfo(src).size() && QFileInfo(dst).size() > 0) continue;
            QFile::remove(dst);
            QFile::copy(src, dst);
        }
    }
    app.insert("dxvk", dxvk);
}

// ---- Starting the walls -------------------------------------------------------------------

QStringList wallFolders(const QJsonObject &app, const QString &ownDir)
{
    const QHash<QString, QString> names = visibleFolders();
    QStringList seen;
    for (const QJsonValue &v : app.value("settings").toObject().value("folders").toArray()) seen << v.toString();
    QStringList out;
    for (const QString &key : kFolderKeys) {
        const QString rel = names.value(key, key);
        if (seen.contains(key)) {
            QDir().mkpath(home() + u'/' + rel);
            out << QStringLiteral("--folder") << rel + QStringLiteral(":see");
        } else {
            QDir().mkpath(ownDir + u'/' + key);
            out << QStringLiteral("--folder") << rel + QStringLiteral(":own:") + ownDir + u'/' + key;
        }
    }
    return out;
}

QStringList wallArgs(const QJsonObject &app, const QString &id)
{
    const QString dir = appDir(app.value("id").toString());
    QDir().mkpath(dir + QStringLiteral("/upper"));
    QDir().mkpath(dir + QStringLiteral("/work"));
    QStringList a{"--id", id, "--drive", lowerPath(app) + u':' + dir + QStringLiteral("/upper:") + dir + QStringLiteral("/work")};
    a << wallFolders(app, dir + QStringLiteral("/own"));
    const QJsonObject s = app.value("settings").toObject();
    if (!s.value("network").toBool(true)) a << QStringLiteral("--no-network");
    if (!s.value("drives").toBool(true)) a << QStringLiteral("--no-drives");
    return a;
}

QHash<QString, QString> wineEnv(const QJsonObject &app)
{
    QHash<QString, QString> env;
    env.insert("WINEPREFIX", insideDrive());
    // Quiet, but for Wine's own diagnoses ("no display driver could be loaded"), which
    // go to the journal with the walls' unit
    env.insert("WINEDEBUG", "-all,err+winediag");
    // For finding faults: ZIRAH_WINDOWS_DEBUG=<channels> (Wine's WINEDEBUG) on the
    // command that starts an app's walls
    if (qEnvironmentVariableIsSet("ZIRAH_WINDOWS_DEBUG")) env.insert("WINEDEBUG", qEnvironmentVariable("ZIRAH_WINDOWS_DEBUG"));
    QString overrides = QStringLiteral("winemenubuilder.exe=d");
    if (app.value("dxvk").toBool()) overrides += u';' + kDxvkDlls.join(u',') + QStringLiteral("=n,b");
    env.insert("WINEDLLOVERRIDES", overrides);
    env.insert("ZIRAH_WINDOWS_FRAME", app.value("settings").toObject().value("frame").toBool(true) ? "1" : "0");
    // On the walls' own processes too (Task Manager and the firewall group them by it)
    env.insert("ZIRAH_WINDOWS_APP", app.value("id").toString());
#ifdef __aarch64__
    // Hangover's own choice is FEX for 64-bit programs and Box64 for 32-bit ones. Zirah
    // takes FEX for both: under Box64 a memory fault never comes back to the program, so
    // one that crashes hangs, and so does a .NET app that trips over an empty value
    env.insert("HODLL", "libwow64fex.dll");
#endif
    return env;
}

void putEnv(const QHash<QString, QString> &env)
{
    for (auto it = env.begin(); it != env.end(); ++it) qputenv(it.key().toLatin1().constData(), it.value().toUtf8());
    for (const char *drop : {"LD_PRELOAD", "LD_LIBRARY_PATH", "DISPLAY", "WINESERVER", "WINELOADER", "WINEDLLPATH"}) qunsetenv(drop);
}

// Runs the walls as a child and waits for them; the first program's end code.
// ended: told the first program's end code as soon as the walls say it (--report)
int runWalls(const QStringList &wall, const QHash<QString, QString> &env, const std::function<void()> &tick = {},
             const std::function<void(int)> &ended = {})
{
    QProcess p;
    QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
    for (auto it = env.begin(); it != env.end(); ++it) e.insert(it.key(), it.value());
    for (const char *drop : {"LD_PRELOAD", "LD_LIBRARY_PATH", "DISPLAY"}) e.remove(QString::fromLatin1(drop));
    p.setProcessEnvironment(e);
    p.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    p.start(kWall, wall);
    if (!p.waitForStarted(5000)) return -1;
    int code = -1;
    QByteArray out;
    const auto lines = [&](bool last) {
        out += p.readAllStandardOutput();
        if (last) out += '\n';
        int nl;
        while ((nl = out.indexOf('\n')) >= 0) {
            const QByteArray line = out.left(nl);
            out.remove(0, nl + 1);
            if (!line.startsWith("ended ")) continue;
            code = line.mid(6).toInt();
            if (ended) ended(code);
        }
    };
    while (p.state() != QProcess::NotRunning) {
        p.waitForReadyRead(500);
        lines(false);
        if (tick) tick();
    }
    lines(true);
    if (p.exitStatus() != QProcess::NormalExit || (p.exitCode() != 0 && code < 0)) return -1;
    return code < 0 ? 0 : code;
}

// ---- The account's empty Windows drive ------------------------------------------------

int lockFile(const QString &path)
{
    QDir().mkpath(QFileInfo(path).path());
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd >= 0) ::flock(fd, LOCK_EX);
    return fd;
}

// .NET (Wine Mono) and web views (Wine Gecko) come with the runtime, one copy for every
// drive. Wine takes them only from a Windows path, and the walls give no drive a Z: (the
// whole computer): so a drive has links to them where Wine looks, C:\windows\mono\mono-2.0
// and C:\windows\<system folder>\gecko\<version>\wine_gecko with its registry entry.
// Without them a program that needs .NET or shows a web page would get Wine's own offer
// to download them. Gecko has no ARM build: on arm64 only 32-bit programs (x86) get one.
struct SharedPart
{
    QString target;  // the runtime's copy
    QString at;      // the link, from the drive's top
    QString key;     // its registry key in system.reg (Gecko), or ""
    QString winPath; // the link as Windows sees it
};

QList<SharedPart> sharedParts()
{
    QList<SharedPart> parts;
    const QString share = kRuntime + QStringLiteral("/share/wine");
    const QStringList monos = QDir(share + QStringLiteral("/mono")).entryList({QStringLiteral("wine-mono-*")}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    if (!monos.isEmpty())
        parts.append({share + QStringLiteral("/mono/") + monos.last(), QStringLiteral("drive_c/windows/mono/mono-2.0"), {}, {}});
    static const QRegularExpression geckoName(QStringLiteral("^wine-gecko-([0-9][0-9.]*)-(x86|x86_64)$"));
    const QDir gecko(share + QStringLiteral("/gecko"));
    for (const QString &name : gecko.entryList({QStringLiteral("wine-gecko-*")}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QRegularExpressionMatch m = geckoName.match(name);
        if (!m.hasMatch()) continue;
        const bool wide = m.captured(2) == QLatin1String("x86_64");
        if (wide && arch() != QLatin1String("x86_64")) continue;
        const QString sys = wide ? QStringLiteral("system32") : QStringLiteral("syswow64");
        const QString v = m.captured(1);
        parts.append({gecko.filePath(name), QStringLiteral("drive_c/windows/%1/gecko/%2/wine_gecko").arg(sys, v),
                      (wide ? QStringLiteral("Software\\Wine\\MSHTML\\") : QStringLiteral("Software\\Wow6432Node\\Wine\\MSHTML\\")) + v,
                      QStringLiteral("C:\\windows\\%1\\gecko\\%2\\wine_gecko").arg(sys, v)});
    }
    return parts;
}

// The links in a drive (a base, under every app on it), pointing at today's runtime
void linkShared(const QString &dir)
{
    for (const SharedPart &p : sharedParts()) {
        const QString at = dir + u'/' + p.at;
        const QFileInfo fi(at);
        if (fi.isSymLink() ? fi.symLinkTarget() == p.target : fi.exists()) continue; // right, or a copy of its own
        QFile::remove(at);
        QDir().mkpath(fi.path());
        QFile::link(p.target, at);
    }
}

// Their registry entries, in a drive's system.reg
void sharedKeys(const QString &systemReg)
{
    RegFile reg;
    if (!reg.load(systemReg)) return;
    bool changed = false;
    for (const SharedPart &p : sharedParts()) {
        if (p.key.isEmpty()) continue;
        const QString want = RegFile::str(p.winPath);
        if (reg.value(p.key, QStringLiteral("GeckoPath")) == want) continue;
        reg.set(p.key, QStringLiteral("GeckoPath"), want);
        changed = true;
    }
    if (changed) reg.save();
}

void baseSettings(const QString &dir)
{
    linkShared(dir);
    sharedKeys(dir + QStringLiteral("/system.reg"));
    RegFile reg;
    if (!reg.load(dir + QStringLiteral("/user.reg"))) return;
    reg.set(QStringLiteral("Software\\Wine\\Drivers"), QStringLiteral("Graphics"), RegFile::str(QStringLiteral("wayland")));
    reg.set(QStringLiteral("Software\\Wine\\Drivers"), QStringLiteral("Audio"), RegFile::str(QStringLiteral("pulse")));
    reg.set(QStringLiteral("Software\\Wine\\WineDbg"), QStringLiteral("ShowCrashDialog"), RegFile::dword(0));
    reg.set(QStringLiteral("Software\\Wine\\DllOverrides"), QStringLiteral("winemenubuilder.exe"), RegFile::str(QString()));
    // Links the app opens go to the person's browser, through its walls' link socket
    reg.set(QStringLiteral("Software\\Wine\\WineBrowser"), QStringLiteral("Browsers"), RegFile::str(kLink));
    reg.set(QStringLiteral("Software\\Wine\\WineBrowser"), QStringLiteral("Mailers"), RegFile::str(kLink));
    // Windows' fonts by the metric-compatible ones Zirah has
    const QString fonts = QStringLiteral("Software\\Wine\\Fonts\\Replacements");
    for (const auto &[from, to] : QList<QPair<QString, QString>>{{"Arial", "Liberation Sans"},
                                                                 {"Helvetica", "Liberation Sans"},
                                                                 {"Times New Roman", "Liberation Serif"},
                                                                 {"Times", "Liberation Serif"},
                                                                 {"Courier New", "Liberation Mono"},
                                                                 {"Calibri", "Carlito"},
                                                                 {"Cambria", "Caladea"}})
        reg.set(fonts, from, RegFile::str(to));
    const QString desk = QStringLiteral("Control Panel\\Desktop");
    reg.set(desk, QStringLiteral("FontSmoothing"), RegFile::str(QStringLiteral("2")));
    reg.set(desk, QStringLiteral("FontSmoothingType"), RegFile::dword(2));
    reg.set(desk, QStringLiteral("FontSmoothingGamma"), RegFile::dword(1400));
    reg.set(desk, QStringLiteral("FontSmoothingOrientation"), RegFile::dword(1));
    reg.save();

    // Its own Desktop (installers put shortcuts there, not on the person's)
    const QString desktop = dir + QStringLiteral("/drive_c/users/") + userName() + QStringLiteral("/Desktop");
    if (QFileInfo(desktop).isSymLink()) QFile::remove(desktop);
    QDir().mkpath(desktop);
    // Drives: no Z: (the whole computer); H: the home folder as the walls show it,
    // E: removable drives
    const QString dev = dir + QStringLiteral("/dosdevices/");
    QFile::remove(dev + QStringLiteral("z:"));
    QFile::remove(dev + QStringLiteral("h:"));
    QFile::remove(dev + QStringLiteral("e:"));
    QFile::link(home(), dev + QStringLiteral("h:"));
    QFile::link(QStringLiteral("/media/") + userName(), dev + QStringLiteral("e:"));
}

// Empty drives of older runtimes that no app is made on any more go: each is most of
// a gigabyte (Wine copies its Windows libraries into every drive it makes). With
// bases/.lock held.
void tidyBases()
{
    QSet<QString> used{runtimeVersion()};
    for (const QString &id : QDir(appsDir()).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        used.insert(readJson(appDir(id) + QStringLiteral("/app.json")).value("base").toString());
    for (const QString &v : QDir(winDir() + QStringLiteral("/bases")).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (!v.startsWith(u'.') && !used.contains(v)) removeTree(baseDir(v));
}

// Makes the account's empty drive for this runtime once; true when it's there
bool prepare(const QString &version, bool loud)
{
    const QString dir = baseDir(version);
    const int lock = lockFile(winDir() + QStringLiteral("/bases/.lock"));
    auto unlock = qScopeGuard([lock] { if (lock >= 0) ::close(lock); });
    if (QFileInfo::exists(dir + QStringLiteral("/.zirah-base.json"))) {
        linkShared(dir);
        return true;
    }

    const QString making = winDir() + QStringLiteral("/bases/.making-") + version;
    const QString scratch = winDir() + QStringLiteral("/bases/.making-own");
    removeTree(making);
    removeTree(scratch);
    QDir().mkpath(making);
    QStringList wall{"--id", "base", "--plain-drive", making, "--no-network", "--no-screen", "--report"};
    const QHash<QString, QString> names = visibleFolders();
    for (const QString &key : kFolderKeys) {
        QDir().mkpath(scratch + u'/' + key);
        wall << QStringLiteral("--folder") << names.value(key, key) + QStringLiteral(":own:") + scratch + u'/' + key;
    }
    wall << QStringLiteral("--") << kWine << QStringLiteral("wineboot") << QStringLiteral("--init");
    QHash<QString, QString> env{{"WINEPREFIX", insideDrive()}, {"WINEDEBUG", "-all,err+winediag"}, {"WINEDLLOVERRIDES", "winemenubuilder.exe=d"}};
#ifdef __aarch64__
    env.insert("HODLL", "libwow64fex.dll");   // as in wineEnv()
#endif
    QElapsedTimer t;
    t.start();
    double last = -1;
    const int code = runWalls(wall, env, [&] {
        if (!loud) return;
        const double p = std::round(100 * 0.95 * (1 - std::exp(-t.elapsed() / 30000.0))) / 100;
        if (p != last) say({{"step", "first"}, {"progress", p}});
        last = p;
    });
    removeTree(scratch);
    // Both halves must be there: Wine says all is well when only its 32-bit part fell over
    const QString windows = making + QStringLiteral("/drive_c/windows/");
    const bool half64 = QFileInfo::exists(windows + QStringLiteral("system32/kernel32.dll"));
    const bool half32 = QFileInfo::exists(windows + QStringLiteral("syswow64/kernel32.dll"));
    if (code != 0 || !QFileInfo::exists(making + QStringLiteral("/system.reg")) || !half64 || !half32) {
        qWarning("zirah-windows: the empty drive wasn't made (code %d, 64-bit half %s, 32-bit half %s)", code,
                 half64 ? "there" : "missing", half32 ? "there" : "missing");
        removeTree(making);
        return false;
    }
    baseSettings(making);
    writeJson(making + QStringLiteral("/.zirah-base.json"),
              {{"runtime", version}, {"made", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}, {"arch", arch()}});
    removeTree(dir);
    if (!QDir().rename(making, dir)) return false;
    tidyBases();
    if (loud) say({{"step", "first"}, {"progress", 1.0}});
    return true;
}

// The current runtime's empty drive, made now if needed (or a stop with the reason)
QString needBase(bool loud)
{
    const QString version = runtimeVersion();
    if (version.isEmpty()) quit(tr("Windows apps aren’t included in this copy of Zirah."), "runtime");
    if (!prepare(version, loud)) quit(tr("Windows apps couldn’t be made ready on this computer."), "failed");
    return version;
}

// ---- Windows paths -----------------------------------------------------------------------

// A path on the app's drive by Windows' rules (any case), upper over lower:
// "C:\Program Files\X\x.exe" → the file's place on this computer, or ""
QString findOnDrive(const QJsonObject &app, const QString &winPath, QString *inside = nullptr)
{
    QString p = winPath.trimmed();
    p.remove(u'"');
    if (p.size() < 3 || p[1] != u':' || p[0].toLower() != u'c') return {};
    const QStringList parts = p.mid(3).split(u'\\', Qt::SkipEmptyParts);
    QString rel = QStringLiteral("drive_c");
    for (const QString &part : parts) {
        if (part == QLatin1String("..") || part == QLatin1String(".")) return {};
        QString found;
        for (const QString &root : {drivePath(app), lowerPath(app)}) {
            const QDir d(root + u'/' + rel);
            if (!d.exists()) continue;
            if (QFileInfo::exists(d.filePath(part))) { found = part; break; }
            for (const QString &e : d.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
                if (e.compare(part, Qt::CaseInsensitive) == 0) { found = e; break; }
            if (!found.isEmpty()) break;
        }
        if (found.isEmpty()) return {};
        rel += u'/' + found;
    }
    if (inside) *inside = insideDrive() + u'/' + rel;
    for (const QString &root : {drivePath(app), lowerPath(app)})
        if (QFileInfo::exists(root + u'/' + rel)) return root + u'/' + rel;
    return {};
}

// A file the person opens with the app, as the app sees it: "H:\Documents\a.txt",
// or a slot the walls show it in ("SLOT\t/path" in `handed`)
QString windowsPathFor(const QJsonObject &app, const QString &path, QStringList *handed)
{
    const QString abs = QFileInfo(path).absoluteFilePath();
    const QHash<QString, QString> names = visibleFolders();
    QStringList seen;
    for (const QJsonValue &v : app.value("settings").toObject().value("folders").toArray()) seen << names.value(v.toString(), v.toString());
    for (const QString &rel : seen) {
        const QString root = home() + u'/' + rel;
        if (abs == root || abs.startsWith(root + u'/')) return QStringLiteral("H:\\") + abs.mid(home().size() + 1).replace(u'/', u'\\');
    }
    const QString media = QStringLiteral("/media/") + userName() + u'/';
    if (app.value("settings").toObject().value("drives").toBool(true) && abs.startsWith(media))
        return QStringLiteral("E:\\") + abs.mid(media.size()).replace(u'/', u'\\');
    const QString slot = QString::number(QRandomGenerator::global()->generate64(), 16).left(10);
    handed->append(slot + u'\t' + abs);
    return QStringLiteral("H:\\.opened\\") + slot + u'\\' + QFileInfo(abs).fileName();
}

// ---- Entries in Applications -------------------------------------------------------------

QString entryText(const QJsonObject &app, const QJsonObject &prog)
{
    const QString id = app.value("id").toString();
    const QString n = QString::number(prog.value("n").toInt());
    QString icon = appDir(id) + u'/' + prog.value("icon").toString();
    if (prog.value("icon").toString().isEmpty() || !QFileInfo::exists(icon)) icon = QStringLiteral("application-x-ms-dos-executable");
    auto clean = [](QString s) { return s.replace(u'\n', u' ').replace(u'\r', u' ').trimmed(); };
    QString t = QStringLiteral("[Desktop Entry]\nType=Application\n");
    t += QStringLiteral("Name=") + clean(prog.value("name").toString()) + u'\n';
    if (const QString c = clean(prog.value("comment").toString()); !c.isEmpty()) t += QStringLiteral("Comment=") + c + u'\n';
    t += QStringLiteral("Exec=/usr/bin/zirah-windows run %1 --program %2 %F\n").arg(id, n);
    t += QStringLiteral("Icon=") + icon + u'\n';
    t += QStringLiteral("StartupWMClass=") + prog.value("wmclass").toString() + u'\n';
    t += QStringLiteral("Categories=") + (prog.value("categories").toString().isEmpty() ? QStringLiteral("Utility;") : prog.value("categories").toString()) + u'\n';
    QStringList mime;
    for (const QJsonValue &m : prog.value("mime").toArray()) mime << m.toString();
    if (!mime.isEmpty()) t += QStringLiteral("MimeType=") + mime.join(u';') + QStringLiteral(";\n");
    t += QStringLiteral("X-Zirah-Windows=") + id + u'\n';
    t += QStringLiteral("X-Zirah-Installed=windows\n");
    return t;
}

void removeEntries(const QString &id)
{
    const QDir d(entriesDir());
    for (const QString &f : d.entryList({QStringLiteral("zirah-windows-") + id + QStringLiteral("-*.desktop")}, QDir::Files)) QFile::remove(d.filePath(f));
}

void writeEntries(const QJsonObject &app)
{
    const QString id = app.value("id").toString();
    QDir().mkpath(entriesDir());
    removeEntries(id);
    for (const QJsonValue &v : app.value("programs").toArray()) {
        const QJsonObject p = v.toObject();
        QSaveFile f(entriesDir() + u'/' + p.value("desktop").toString() + QStringLiteral(".desktop"));
        if (!f.open(QIODevice::WriteOnly)) continue;
        f.write(entryText(app, p).toUtf8());
        f.commit();
    }
}

bool saveIcon(const QImage &img, const QString &path)
{
    if (img.isNull()) return false;
    QImage out = img.width() > 256 || img.height() > 256 ? img.scaled(256, 256, Qt::KeepAspectRatio, Qt::SmoothTransformation) : img;
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    QImageWriter w(&f, "png");
    w.setQuality(50);
    return w.write(out) && f.commit();
}

QImage iconFrom(const QString &file, int index)
{
    if (file.endsWith(QLatin1String(".ico"), Qt::CaseInsensitive)) {
        QImageReader r(file);
        QImage best;
        for (int i = 0; i < std::max(1, r.imageCount()); ++i) {
            r.jumpToImage(i);
            const QImage img = r.read();
            if (img.width() > best.width()) best = img;
        }
        return best;
    }
    return programIcon(file, index);
}

QJsonObject program(const QJsonObject &app, int n, const QString &name, const QString &winExe, const QString &args,
                    const QString &workdir, const QString &iconFile, int iconIndex, const QString &comment)
{
    const QString id = app.value("id").toString();
    const QString exe = findOnDrive(app, winExe);
    const QString iconRel = QStringLiteral("icons/%1.png").arg(n);
    QImage icon = iconFile.isEmpty() ? QImage() : iconFrom(iconFile, iconIndex);
    if (icon.isNull() && !exe.isEmpty()) icon = programIcon(exe);
    const bool hasIcon = saveIcon(icon, appDir(id) + u'/' + iconRel);
    QString description = comment;
    if (description.isEmpty() && !exe.isEmpty()) description = versionOf(exe).description;
    return {{"n", n},
            {"name", name},
            {"exe", winExe},
            {"args", args},
            {"workdir", workdir},
            {"icon", hasIcon ? iconRel : QString()},
            {"comment", description == name ? QString() : description},
            {"desktop", QStringLiteral("zirah-windows-%1-%2").arg(id).arg(n)},
            {"wmclass", QStringLiteral("zirah.windows.%1.%2").arg(id, winExe.section(u'\\', -1).toLower())},
            {"mime", QJsonArray()},
            {"extensions", QJsonArray()}};
}

// The programs an installer added: its Start menu shortcuts (and its desktop ones)
QJsonArray scanPrograms(const QJsonObject &app)
{
    const QString c = drivePath(app) + QStringLiteral("/drive_c/");
    const QString user = QStringLiteral("users/") + userName() + u'/';
    const QStringList roots{c + QStringLiteral("ProgramData/Microsoft/Windows/Start Menu/Programs"),
                            c + user + QStringLiteral("AppData/Roaming/Microsoft/Windows/Start Menu/Programs"),
                            c + QStringLiteral("users/Public/Desktop"), c + user + QStringLiteral("Desktop")};
    static const QRegularExpression skip(QStringLiteral("uninstall|deinstall|remove|website|web site|homepage|help|readme|read me|manual|"
                                                        "documentation|licen[cs]e|release notes|changelog|what's new|support|register"),
                                         QRegularExpression::CaseInsensitiveOption);
    QJsonArray out;
    QSet<QString> seen;
    for (const QString &root : roots) {
        QDirIterator it(root, {QStringLiteral("*.lnk"), QStringLiteral("*.LNK")}, QDir::Files, QDirIterator::Subdirectories);
        QStringList found;
        while (it.hasNext()) found << it.next();
        std::sort(found.begin(), found.end());
        for (const QString &lnk : found) {
            const QString name = QFileInfo(lnk).completeBaseName();
            if (skip.match(name).hasMatch()) continue;
            LinkFacts l;
            if (!readLink(lnk, &l) || !l.target.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive)) continue;
            if (skip.match(l.target.section(u'\\', -1)).hasMatch()) continue;
            const QString key = l.target.toLower() + u'\x1f' + l.args;
            if (seen.contains(key) || findOnDrive(app, l.target).isEmpty()) continue;
            seen.insert(key);
            const QString iconFile = l.iconPath.isEmpty() ? QString() : findOnDrive(app, l.iconPath);
            out.append(program(app, int(out.size()), name, l.target, l.args, l.workdir, iconFile, l.iconIndex, l.description));
        }
    }
    if (!out.isEmpty()) return out;
    // No shortcuts: the windowed programs it put in Program Files
    QStringList exes;
    for (const QString &pf : {QStringLiteral("Program Files"), QStringLiteral("Program Files (x86)")}) {
        QDirIterator it(c + pf, {QStringLiteral("*.exe"), QStringLiteral("*.EXE")}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString f = it.next();
            if (!skip.match(QFileInfo(f).fileName()).hasMatch() && !f.contains(QLatin1String("/unins"), Qt::CaseInsensitive)) exes << f;
        }
    }
    // The biggest is usually the app itself
    std::sort(exes.begin(), exes.end(), [](const QString &a, const QString &b) { return QFileInfo(a).size() > QFileInfo(b).size(); });
    for (const QString &f : exes.mid(0, 1)) {
        const QString win = QStringLiteral("C:\\") + f.mid(c.size()).replace(u'/', u'\\');
        const VersionFacts v = versionOf(f);
        const QString name = !v.product.isEmpty() ? v.product : !v.description.isEmpty() ? v.description : QFileInfo(f).completeBaseName();
        out.append(program(app, 0, name, win, {}, {}, {}, 0, {}));
    }
    return out;
}

// ---- File types the programs registered ------------------------------------------------

// Every key's default value in a registry file: key (lower case, single backslashes) → text
QHash<QString, QString> regDefaults(const QString &file)
{
    QHash<QString, QString> out;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return out;
    QString key;
    for (const QByteArray &raw : f.readAll().split('\n')) {
        const QString line = QString::fromUtf8(raw);
        if (line.startsWith(u'[')) {
            const int end = line.lastIndexOf(u']');
            key = end > 0 ? regUnescape(line.mid(1, end - 1)).toLower() : QString();
        } else if (!key.isEmpty() && line.startsWith(QLatin1String("@=\"")) && line.endsWith(u'"')) {
            out.insert(key, regUnescape(line.mid(3, line.size() - 4)));
        }
    }
    return out;
}

// Adds to each program the file types its installer told Windows it opens
void addFileTypes(const QJsonObject &app, QJsonArray &progs)
{
    QHash<QString, QString> classes;
    for (const QString &file : {drivePath(app) + QStringLiteral("/system.reg"), drivePath(app) + QStringLiteral("/user.reg")}) {
        const QHash<QString, QString> d = regDefaults(file);
        for (auto it = d.begin(); it != d.end(); ++it)
            if (it.key().startsWith(QLatin1String("software\\classes\\"))) classes.insert(it.key().mid(17), it.value());
    }
    const QMimeDatabase mimes;
    static const QSet<QString> never{"application/octet-stream", "application/x-msdownload", "application/x-ms-dos-executable",
                                     "application/x-msi", "application/x-ms-shortcut", "application/x-bat", "inode/directory"};
    for (int i = 0; i < progs.size(); ++i) {
        QJsonObject p = progs[i].toObject();
        const QString exe = p.value("exe").toString();
        QStringList exts, types;
        for (auto it = classes.begin(); it != classes.end(); ++it) {
            const QString &ext = it.key();
            if (!ext.startsWith(u'.') || ext.contains(u'\\') || ext.size() > 12) continue;
            const QString progid = it.value().toLower();
            const QString cmd = classes.value(progid + QStringLiteral("\\shell\\open\\command"));
            if (cmd.isEmpty() || commandProgram(cmd).compare(exe, Qt::CaseInsensitive) != 0) continue;
            const QString type = mimes.mimeTypeForFile(QStringLiteral("file") + ext, QMimeDatabase::MatchExtension).name();
            exts << ext;
            if (!never.contains(type) && !types.contains(type)) types << type;
        }
        std::sort(exts.begin(), exts.end());
        std::sort(types.begin(), types.end());
        p.insert("extensions", QJsonArray::fromStringList(exts.mid(0, 64)));
        p.insert("mime", QJsonArray::fromStringList(types.mid(0, 64)));
        progs[i] = p;
    }
}

// ---- "As it was when it was added" ---------------------------------------------------------

// Copies a folder (folders, files, links; nothing else) and says whether all of it went
bool copyTree(const QString &from, const QString &to)
{
    bool ok = QDir().mkpath(to);
    QDirIterator it(from, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString f = it.next();
        const QFileInfo fi = it.fileInfo();
        const QString dst = to + f.mid(from.size());
        if (fi.isSymLink()) ok = QFile::link(fi.symLinkTarget(), dst) && ok;
        else if (fi.isDir()) ok = QDir().mkpath(dst) && ok;
        else if (fi.isFile()) ok = QFile::copy(f, dst) && ok;
    }
    return ok;
}

QString userFolderOnDrive(const QJsonObject &app) { return drivePath(app) + QStringLiteral("/drive_c/users/") + userName(); }

// Keeps its settings as they are now (just added): its registry and its own user folder
void snapshotAsAdded(const QJsonObject &app)
{
    const QString keep = appDir(app.value("id").toString()) + QStringLiteral("/as-added");
    removeTree(keep);
    QDir().mkpath(keep);
    for (const char *reg : {"user.reg", "system.reg", "userdef.reg"})
        QFile::copy(drivePath(app) + u'/' + QLatin1String(reg), keep + u'/' + QLatin1String(reg));
    const QString user = userFolderOnDrive(app);
    if (QFileInfo::exists(user) && treeSize(user) < qint64(256) * 1024 * 1024) copyTree(user, keep + QStringLiteral("/user"));
    else writeJson(keep + QStringLiteral("/.no-user-folder"), {{"why", "too big or none"}});
}

int cmdResetDrive(const QJsonObject &app)
{
    const QString id = app.value("id").toString();
    if (running(id)) quit(tr("Close %1 first, then reset it.").arg(app.value("name").toString()), "running");
    const QString keep = appDir(id) + QStringLiteral("/as-added");
    if (!QFileInfo::exists(keep)) quit(tr("Zirah has no copy of how it was when it was added."), "failed");
    for (const char *reg : {"user.reg", "system.reg", "userdef.reg"}) {
        const QString now = drivePath(app) + u'/' + QLatin1String(reg);
        QFile::remove(now);
        QFile::copy(keep + u'/' + QLatin1String(reg), now);   // none kept: the empty drive's shows again
    }
    if (QFileInfo::exists(keep + QStringLiteral("/user"))) {
        removeTree(userFolderOnDrive(app));
        copyTree(keep + QStringLiteral("/user"), userFolderOnDrive(app));
    }
    return 0;
}

// ---- Commands ------------------------------------------------------------------------------

QString sha256Of(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    h.addData(&f);
    return QString::fromLatin1(h.result().toHex());
}

bool askPassword()
{
    say({{"step", "password"}});
    QProcess p;
    p.start(QStringLiteral("pkcheck"), {"--action-id", "org.zirah.software.windows", "--process", QString::number(::getpid()),
                                         "--allow-user-interaction"});
    if (!p.waitForStarted(5000)) return false;
    p.waitForFinished(10 * 60 * 1000);
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

QString downloadedFrom(const QString &path)
{
    char buf[2048];
    const ssize_t n = ::getxattr(QFile::encodeName(path).constData(), "user.xdg.origin.url", buf, sizeof buf - 1);
    if (n <= 0) return {};
    const QString url = QString::fromUtf8(buf, int(n));
    return url.startsWith(QLatin1String("https://")) || url.startsWith(QLatin1String("http://")) ? url : QString();
}

// Starts an app's walls in a unit of its own (they outlive the caller), with no program yet
bool startWallsAside(const QJsonObject &app)
{
    const QString id = app.value("id").toString();
    const QStringList wall = wallArgs(app, id);
    const QHash<QString, QString> env = wineEnv(app);
    QStringList run{"--user", "--quiet", "--collect", "--slice=app.slice",
                    // Named as the shell names its entries' units (Task Manager reads it)
                    QStringLiteral("--unit=app-zirah-zirah-windows-%1-0-%2").arg(id).arg(QRandomGenerator::global()->bounded(100000, 999999))};
    for (const char *keep : {"WAYLAND_DISPLAY", "LANG", "LC_ALL", "LC_MESSAGES", "XDG_ACTIVATION_TOKEN"})
        if (qEnvironmentVariableIsSet(keep)) run << QStringLiteral("--setenv=%1=%2").arg(QString::fromLatin1(keep), qEnvironmentVariable(keep));
    for (auto it = env.begin(); it != env.end(); ++it) run << QStringLiteral("--setenv=%1=%2").arg(it.key(), it.value());
    run << QStringLiteral("--") << kWall << wall;
    QProcess p;
    p.start(QStringLiteral("systemd-run"), run);
    if (p.waitForFinished(15000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) return waitForDoor(id, 20000);
    // Without the user's service manager: on their own
    QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
    for (auto it = env.begin(); it != env.end(); ++it) e.insert(it.key(), it.value());
    QProcess aside;
    aside.setProgram(kWall);
    aside.setArguments(wall);
    aside.setProcessEnvironment(e);
    aside.setStandardOutputFile(QProcess::nullDevice());
    if (!aside.startDetached()) return false;
    return waitForDoor(id, 20000);
}

QJsonObject newApp(const QString &id, const QString &file, const QString &sha, const QJsonObject &facts, const QString &name,
                   const QString &kind, const QString &version)
{
    QJsonObject signedBy = facts.value("signed").toObject();
    if (signedBy.isEmpty()) signedBy = {{"state", "unknown"}};
    QString archName = facts.value("arch").toString();
    if (archName.isEmpty()) archName = QStringLiteral("x86_64");
    QJsonObject source{{"file", QFileInfo(file).fileName()}, {"sha256", sha}};
    if (const QString from = downloadedFrom(file); !from.isEmpty()) source.insert("from", from);
    return {{"id", id},
            {"name", name},
            {"publisher", facts.value("publisher").toString(facts.value("company").toString())},
            {"version", facts.value("version").toString()},
            {"kind", kind},
            {"made", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
            {"arch", archName},
            {"base", version},
            {"runtime", version},
            {"source", source},
            {"signed", signedBy},
            {"programs", QJsonArray()},
            {"settings", defaultSettings()},
            {"size", 0}};
}

QString displayName(const QJsonObject &facts, const QString &file, const QString &given)
{
    if (!given.trimmed().isEmpty()) return given.trimmed().left(80);
    // "Notepad++ Installer", "7-Zip Setup": the app's own name
    static const QRegularExpression tail(QStringLiteral("\\s*(setup|installer|install|installation|self-extracting.*)$"),
                                         QRegularExpression::CaseInsensitiveOption);
    const QString desc = facts.value("description").toString().trimmed();
    for (const char *k : {"name", "product", "description"}) {
        QString v = facts.value(QLatin1String(k)).toString().trimmed();
        // …but "Inno Setup", whose installer calls itself "Inno Setup Setup", is the name
        const bool whole = qstrcmp(k, "description") != 0 && !desc.isEmpty() && QString(desc).remove(tail).compare(v, Qt::CaseInsensitive) == 0
                           && desc.compare(v, Qt::CaseInsensitive) != 0;
        if (!whole) v.remove(tail);
        if (!v.isEmpty()) return v.left(80);
    }
    QString base = QFileInfo(file).completeBaseName();
    static const QRegularExpression noise(QStringLiteral("[._ -]*(setup|installer|install|x64|x86|win64|win32|amd64|[0-9][0-9.]*)+$"),
                                          QRegularExpression::CaseInsensitiveOption);
    base.remove(noise);
    return base.isEmpty() ? QFileInfo(file).completeBaseName() : base;
}

// Asks an app's walls to stop (every program in them) and waits for them to come
// down; true when they're down
bool stopWalls(const QString &id, int ms = 8000)
{
    if (!running(id)) return true;
    const int fd = doorConnect(id);
    if (fd >= 0) {
        const QByteArray stop = joinFields({"K"});
        ::send(fd, stop.constData(), size_t(stop.size()), MSG_NOSIGNAL);
        recvFields(fd);
        ::close(fd);
    }
    QElapsedTimer t;
    t.start();
    while (running(id) && t.elapsed() < ms) QThread::msleep(200);
    return !running(id);
}

// The diary of apps in lockers (src/diary), told without a word of its own: what
// this program prints is read by whoever started it
void tellDiary(const QStringList &args)
{
    QProcess p;
    p.setStandardInputFile(QProcess::nullDevice());
    p.setStandardOutputFile(QProcess::nullDevice());
    p.start(QStringLiteral("/usr/bin/zirah-diary"), args);
    p.waitForFinished(60 * 60 * 1000);   // (a big box's copy takes a while; cut short is safe)
}

// A putting back to an earlier day that was left in the middle is finished before
// anything is done with the app. When it can't be, it stays closed: what's done in
// it now would be thrown away when it's finished later. zirah-diary says why
void finishPutBack(const QString &id)
{
    if (qEnvironmentVariableIsSet("ZIRAH_DIARY_CHECKING") || !zirah::putBackLeft(QStringLiteral("windows_") + id, home())) return;
    QProcess p;
    p.setStandardInputFile(QProcess::nullDevice());
    p.setStandardOutputFile(QProcess::nullDevice());
    p.start(QStringLiteral("/usr/bin/zirah-diary"), {QStringLiteral("ready"), QStringLiteral("windows:") + id});
    p.waitForFinished(60 * 60 * 1000);
    if (!zirah::putBackLeft(QStringLiteral("windows_") + id, home())) return;
    const QString why = QString::fromUtf8(p.readAllStandardError()).trimmed().section(u'\n', -1);
    quit(why.isEmpty() ? tr("The app couldn’t be started.") : why, "unfinished");
}

// ---- Parts of Windows from Microsoft (parts.h) ------------------------------------------
//
// A program that needs a library the runtime hasn't got (msvbvm60.dll: every program
// made with Visual Basic 6) quits at once without a word. So before a program starts
// its import table is read (and those of its own libraries beside it): a part Zirah
// can fetch is put on its drive, fetched from Microsoft first, after the person says
// yes on its card, when the account hasn't got it yet; any other library that isn't
// anywhere is named if the program then quits at once.

// What the person reads of it (the card's problems, the notification) is in their language:
// QCoreApplication::translate written out, so that lupdate finds it (windows.json)
QString partsDir() { return winDir() + QStringLiteral("/parts"); }
QString partFile(const Part &p) { return partsDir() + u'/' + p.key + u'/' + p.dll; }

bool havePart(const Part &p)
{
    const QString f = partFile(p);
    return QFileInfo(f).size() == p.dllSize && sha256Of(f) == p.dllSha256;
}

// The names in a folder of a drive (its own layer over the empty drive under it), in
// lower case, as Windows compares them
class DriveNames
{
  public:
    explicit DriveNames(QStringList roots) : m_roots(std::move(roots)) {}
    // rel: "drive_c/windows/syswow64", as on the disk
    bool has(const QString &rel, const QString &lowerName) { return names(rel).contains(lowerName); }
    // Where one is, the upper layer first ("" when it isn't)
    QString path(const QString &rel, const QString &lowerName) const
    {
        for (const QString &root : m_roots) {
            const QDir d(root + u'/' + rel);
            for (const QString &e : d.entryList(QDir::Files | QDir::Hidden))
                if (e.toLower() == lowerName) return d.filePath(e);
        }
        return {};
    }
    // In any folder one down (side-by-side libraries: C:\windows\winsxs\<assembly>\)
    bool hasBelow(const QString &rel, const QString &lowerName)
    {
        if (!m_below.contains(rel)) {
            QSet<QString> all;
            for (const QString &root : m_roots) {
                const QDir d(root + u'/' + rel);
                for (const QString &sub : d.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                    for (const QString &e : QDir(d.filePath(sub)).entryList(QDir::Files | QDir::Hidden)) all.insert(e.toLower());
            }
            m_below.insert(rel, all);
        }
        return m_below.value(rel).contains(lowerName);
    }

  private:
    const QSet<QString> &names(const QString &rel)
    {
        auto it = m_names.find(rel);
        if (it == m_names.end()) {
            QSet<QString> all;
            for (const QString &root : m_roots)
                for (const QString &e : QDir(root + u'/' + rel).entryList(QDir::Files | QDir::Hidden)) all.insert(e.toLower());
            it = m_names.insert(rel, all);
        }
        return *it;
    }
    QStringList m_roots;
    QHash<QString, QSet<QString>> m_names, m_below;
};

struct Needs
{
    QList<Part> parts;     // parts of Windows Zirah fetches from Microsoft
    QStringList missing;   // other libraries that aren't anywhere, as the program names them
};

// What a program needs that its drive hasn't got. roots: the drive's layers, its own
// first; exe: the program's file; folder: the program's folder on the drive
// ("drive_c/Program Files/X"), or "" when it isn't on it (Open once)
Needs needsOf(const QStringList &roots, const QString &exe, const QString &folder)
{
    Needs out;
    DriveNames names(roots);
    QList<QPair<QString, int>> todo{{exe, 0}};   // the program, then its own libraries beside it
    QSet<QString> seen;
    for (int i = 0; i < todo.size() && i < 48; ++i) {
        const peinfo::Imports im = peinfo::readImports(todo[i].first);
        if (!im.ok) continue;
        const QString sys = im.bits == 64 ? QStringLiteral("drive_c/windows/system32") : QStringLiteral("drive_c/windows/syswow64");
        const QStringList builtin = im.bits == 64 ? QStringList{"x86_64-windows", "aarch64-windows"} : QStringList{"i386-windows"};
        for (const QString &dll : im.dlls) {
            const QString n = dll.toLower();
            if (seen.contains(n)) continue;
            seen.insert(n);
            // API sets (api-ms-win-…): the runtime answers for them
            if (n.startsWith(QLatin1String("api-ms-")) || n.startsWith(QLatin1String("ext-ms-"))) continue;
            if (!folder.isEmpty() && names.has(folder, n)) {
                if (todo[i].second < 2) todo.append({names.path(folder, n), todo[i].second + 1});
                continue;
            }
            if (names.has(sys, n) || names.has(QStringLiteral("drive_c/windows"), n)
                || names.hasBelow(QStringLiteral("drive_c/windows/winsxs"), n))
                continue;
            bool inRuntime = false;
            for (const QString &b : builtin) inRuntime = inRuntime || QFileInfo::exists(kRuntime + QStringLiteral("/lib/wine/") + b + u'/' + n);
            if (inRuntime) continue;
            const Part p = partFor(n);
            if (p.key.isEmpty()) out.missing << dll;
            else if (std::none_of(out.parts.cbegin(), out.parts.cend(), [&](const Part &x) { return x.key == p.key; })) out.parts << p;
        }
    }
    return out;
}

// A part the account has, onto a drive's own layer (upper), where Windows looks for it.
// Only while the drive isn't in use: a running app's goes through its walls (placePart)
bool putPart(const QString &upper, const Part &p)
{
    const QString dir = upper + QStringLiteral("/drive_c/windows/") + p.system;
    QDir().mkpath(dir);
    const QString to = dir + u'/' + p.dll;
    QFile::remove(to);
    return QFile::copy(partFile(p), to);
}

bool placePart(const QJsonObject &app, const Part &p)
{
    const QString id = app.value("id").toString();
    if (!running(id)) return putPart(drivePath(app), p);
    // In use: copied in from inside its walls (an overlay's layer mustn't change under it)
    const QString slot = QString::number(QRandomGenerator::global()->generate64(), 16).left(10);
    const QString from = QStringLiteral("H:\\.opened\\") + slot + u'\\' + p.dll;
    const QString to = QStringLiteral("C:\\windows\\") + p.system + u'\\';
    QString why;
    const int code = doorStart(id, {}, {slot + u'\t' + partFile(p)}, {kWine, "cmd", "/c", "copy", "/y", from, to}, true, &why);
    return code == 0;
}

// Its file's size in plain words ("332 MB")
QString sizeWords(qint64 bytes)
{
    if (bytes >= 1000 * 1000 * 1000) return QCoreApplication::translate("zirah::Windows", "%1 GB").arg(QLocale().toString(double(bytes) / 1e9, 'f', 1));
    if (bytes >= 10 * 1000 * 1000) return QCoreApplication::translate("zirah::Windows", "%1 MB").arg(QLocale().toString(qRound64(double(bytes) / 1e6)));
    return QCoreApplication::translate("zirah::Windows", "%1 MB").arg(QLocale().toString(double(bytes) / 1e6, 'f', 1));
}

QString beside(const QString &name, const QString &installed)
{
    if (partsFromBuildFolder()) {
        const QString here = QCoreApplication::applicationDirPath() + u'/' + name;
        if (QFileInfo(here).isExecutable()) return here;
    }
    return installed;
}

// Fetches a part's file from Microsoft (zirah-windows-fetch, walled; the firewall lets it
// reach Microsoft Update's server only), checks it, takes the library out and keeps only
// that. tell() gets the lines `part get` prints; stopped() is asked now and then
bool getPart(const Part &p, const std::function<void(const QJsonObject &)> &tell, const std::function<bool()> &stopped)
{
    const auto fail = [&](const QString &why, const QString &code) {
        tell({{"error", why}, {"code", code}});
        return false;
    };
    const QString dir = partsDir() + u'/' + p.key;
    QDir().mkpath(dir);
    const int lock = lockFile(partsDir() + QStringLiteral("/.lock"));
    auto unlock = qScopeGuard([lock] { if (lock >= 0) ::close(lock); });
    if (havePart(p)) return true;   // (got meanwhile, by another program of the person's)
    const QStorageInfo disk(dir);
    if (disk.isValid() && disk.bytesAvailable() < p.size + 64 * 1024 * 1024)
        return fail(QCoreApplication::translate("zirah::Windows", "There isn’t room for it: it needs %1 free for a moment.").arg(sizeWords(p.size + 64 * 1024 * 1024)), "space");

    const QString getting = dir + QStringLiteral("/.getting");
    QFile out(getting);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) return fail(QCoreApplication::translate("zirah::Windows", "It couldn’t be saved."), "failed");
    auto tidy = qScopeGuard([&] { out.close(); QFile::remove(getting); });
    QProcess fetch;
    fetch.setStandardInputFile(QProcess::nullDevice());
    fetch.start(beside(QStringLiteral("zirah-windows-fetch"), QStringLiteral("/usr/libexec/zirah-windows-fetch")), {p.key});
    if (!fetch.waitForStarted(5000)) return fail(QCoreApplication::translate("zirah::Windows", "Zirah couldn’t start fetching it."), "failed");
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 got = 0;
    QElapsedTimer since;
    since.start();
    tell({{"step", "download"}, {"got", 0}, {"size", double(p.size)}});
    for (;;) {
        if (fetch.state() != QProcess::NotRunning) fetch.waitForReadyRead(250);
        const QByteArray bytes = fetch.readAllStandardOutput();
        if (!bytes.isEmpty()) {
            hash.addData(bytes);
            got += bytes.size();
            if (out.write(bytes) != bytes.size()) {
                fetch.kill();
                fetch.waitForFinished(3000);
                return fail(QCoreApplication::translate("zirah::Windows", "It couldn’t be saved."), "failed");
            }
        }
        if (since.elapsed() >= 250) {
            tell({{"step", "download"}, {"got", double(got)}, {"size", double(p.size)}});
            since.restart();
        }
        if (stopped()) {
            fetch.kill();
            fetch.waitForFinished(3000);
            return fail(QCoreApplication::translate("zirah::Windows", "Stopped: nothing was kept."), "stopped");
        }
        if (fetch.state() == QProcess::NotRunning && bytes.isEmpty() && fetch.bytesAvailable() == 0) break;
    }
    out.close();
    const QString err = QString::fromUtf8(fetch.readAllStandardError()).trimmed().section(u'\n', -1);
    if (fetch.exitStatus() != QProcess::NormalExit || fetch.exitCode() != 0) {
        if (err.startsWith(QLatin1String("offline:")))
            return fail(QCoreApplication::translate("zirah::Windows", "Zirah couldn’t reach Microsoft’s website. Connect to the internet and try again."), "offline");
        return fail(QCoreApplication::translate("zirah::Windows", "Microsoft’s website didn’t hand it over. Try again later."), "failed");
    }
    if (got != p.size || QString::fromLatin1(hash.result().toHex()) != p.sha256)
        return fail(QCoreApplication::translate("zirah::Windows", "What came isn’t the file Zirah knows from Microsoft, so Zirah didn’t use it."), "changed");
    tell({{"step", "unpack"}});
    const QByteArray dll = unpackPart(getting, p);
    if (dll.size() != p.dllSize || QString::fromLatin1(QCryptographicHash::hash(dll, QCryptographicHash::Sha256).toHex()) != p.dllSha256)
        return fail(QCoreApplication::translate("zirah::Windows", "Its part wasn’t in Microsoft’s file as it should be, so Zirah didn’t use it."), "changed");
    QSaveFile keep(partFile(p));
    if (!keep.open(QIODevice::WriteOnly) || keep.write(dll) != dll.size() || !keep.commit()) return fail(QCoreApplication::translate("zirah::Windows", "It couldn’t be saved."), "failed");
    writeJson(dir + QStringLiteral("/part.json"), {{"key", p.key}, {"dll", p.dll}, {"version", p.version}, {"sha256", p.dllSha256},
                                                   {"from", p.url}, {"got", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
                                                   {"terms", "accepted"}});
    return true;
}

// The card on which the person says yes to a part (the Installer's "part" step, a
// window of its own), which shows how far the fetching is. The card only asks and
// shows: it says "get" (or "stop") on its output, and hears the lines of getPart on
// its input. True when the account has the part now.
bool askForPart(const Part &p, const QString &appName, const QString &icon)
{
    QProcess card;
    card.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    const QJsonObject about{{"key", p.key},           {"title", tr(p.title.toUtf8().constData())}, {"maker", p.maker}, {"size", double(p.size)},
                            {"keep", double(p.dllSize)}, {"version", p.version}, {"page", p.page}, {"package", p.package},
                            {"for", appName}, {"icon", icon}};
    card.start(QStringLiteral("/usr/bin/zirah-installer"),
               {QStringLiteral("--windows-part"), QString::fromUtf8(QJsonDocument(about).toJson(QJsonDocument::Compact))});
    if (!card.waitForStarted(10000)) return false;
    QByteArray heard;
    bool stop = false;
    const auto listen = [&](int ms) {
        if (card.state() != QProcess::NotRunning) card.waitForReadyRead(ms);
        heard += card.readAllStandardOutput();
        QStringList words;
        int nl;
        while ((nl = heard.indexOf('\n')) >= 0) {
            words << QString::fromUtf8(heard.left(nl)).trimmed();
            heard.remove(0, nl + 1);
        }
        return words;
    };
    const auto tell = [&](const QJsonObject &o) {
        if (card.state() == QProcess::NotRunning) return;
        card.write(QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n');
        card.waitForBytesWritten(1000);
    };
    while (card.state() != QProcess::NotRunning) {
        if (!listen(500).contains(QStringLiteral("get"))) continue;
        stop = false;
        const bool ok = getPart(p, tell, [&] {
            if (listen(0).contains(QStringLiteral("stop"))) stop = true;
            return stop || card.state() == QProcess::NotRunning;
        });
        if (ok) {
            tell({{"done", true}});
            card.waitForFinished(15000);
            break;
        }
    }
    if (card.state() != QProcess::NotRunning) card.kill();
    card.waitForFinished(3000);
    return havePart(p);
}

// A program that quit at once, with the libraries it needs that aren't anywhere
void tellMissing(const QString &appName, const QString &icon, const QString &entry, const QStringList &missing)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                    QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    QStringList names = missing.mid(0, 5);
    if (missing.size() > 5) names.last() += QStringLiteral("…");
    m.setArguments({QCoreApplication::translate("zirah::Windows", "Windows apps"), 0u, icon.isEmpty() ? QString() : QUrl::fromLocalFile(icon).toString(),
                    QCoreApplication::translate("zirah::Windows", "%1 couldn’t start").arg(appName),
                    QCoreApplication::translate("zirah::Windows", "It needs a part of Windows that Zirah doesn’t have: %1.").arg(QLocale().createSeparatedList(names)), QStringList(),
                    QVariantMap{{QStringLiteral("desktop-entry"), entry}}, 15000});
    QDBusConnection::sessionBus().call(m, QDBus::Block, 3000);
}

// Before a program starts: its parts on its drive (the card first, when the account
// hasn't got one). False when the person said Not now (it doesn't start).
bool readyParts(const QJsonObject &app, const Needs &needs, const QString &name, const QString &icon, const QString &upper = {})
{
    for (const Part &p : needs.parts) {
        if (!havePart(p) && !askForPart(p, name, icon)) return false;
        if (!(upper.isEmpty() ? placePart(app, p) : putPart(upper, p))) quit(tr("%1 couldn’t be put on its drive.").arg(tr(p.title.toUtf8().constData())), "failed");
    }
    return true;
}

int cmdPart(const QStringList &args)
{
    const QString what = args.value(0);
    const Part p = partNamed(args.value(1));
    if (p.key.isEmpty()) quit(tr("Zirah doesn’t know that part of Windows."), "unknown");
    if (what == QLatin1String("info")) {
        say({{"key", p.key}, {"title", tr(p.title.toUtf8().constData())}, {"maker", p.maker}, {"dll", p.dll}, {"version", p.version}, {"size", double(p.size)},
             {"keep", double(p.dllSize)}, {"page", p.page}, {"have", havePart(p)}});
        return 0;
    }
    if (what == QLatin1String("get")) {
        if (!getPart(p, [](const QJsonObject &o) { say(o); }, [] { return false; })) return 1;
        say({{"done", true}});
        return 0;
    }
    quit(tr("part info KEY or part get KEY"), "usage");
}

// What a program needs that its drive hasn't got: `needs ID [--program N]`
int cmdNeeds(const QStringList &args)
{
    if (args.isEmpty()) quit(tr("No app was named."), "usage");
    const QJsonObject app = loadApp(args[0]);
    const int n = args.indexOf(QStringLiteral("--program")) >= 0 ? args.value(args.indexOf(QStringLiteral("--program")) + 1).toInt() : 0;
    QJsonObject prog;
    for (const QJsonValue &v : app.value("programs").toArray())
        if (v.toObject().value("n").toInt() == n) prog = v.toObject();
    QString inside;
    const QString exe = findOnDrive(app, prog.value("exe").toString(), &inside);
    if (exe.isEmpty()) quit(tr("The program isn’t on its drive any more."), "failed");
    const Needs needs = needsOf({drivePath(app), lowerPath(app)}, exe, QFileInfo(inside).path().mid(insideDrive().size() + 1));
    QJsonArray parts;
    for (const Part &p : needs.parts) parts.append(QJsonObject{{"key", p.key}, {"title", tr(p.title.toUtf8().constData())}, {"have", havePart(p)}});
    say({{"parts", parts}, {"missing", QJsonArray::fromStringList(needs.missing)}});
    return 0;
}

int cmdInstall(const QStringList &args, bool keep)
{
    QString file, sha, into, name;
    for (int i = 0; i < args.size(); ++i) {
        if (args[i] == QLatin1String("--sha256") && i + 1 < args.size()) sha = args[++i].toLower();
        else if (args[i] == QLatin1String("--into") && i + 1 < args.size()) into = args[++i];
        else if (args[i] == QLatin1String("--name") && i + 1 < args.size()) name = args[++i];
        else if (file.isEmpty()) file = args[i];
    }
    if (file.isEmpty() || sha.isEmpty()) quit(tr("Nothing to install was named."), "usage");
    if (runtimeVersion().isEmpty()) quit(tr("Windows apps aren’t included in this copy of Zirah."), "runtime");
    file = QFileInfo(file).absoluteFilePath();
    if (!QFileInfo(file).isFile()) quit(tr("The file isn’t there any more."), "failed");
    if (sha256Of(file) != sha) quit(tr("The file changed since it was opened. Open it again."), "checksum");
    const QJsonObject facts = zirahwindows::facts(file);
    if (facts.value("verdict").toString() == QLatin1String("refused")) quit(facts.value("why").toString(), "refused");
    if (!into.isEmpty()) finishPutBack(loadApp(into).value("id").toString());
    if (!askPassword()) quit(tr("Nothing was added: the password wasn’t given."), "password");

    const QString version = needBase(true);
    QJsonObject app;
    if (!into.isEmpty()) {
        app = loadApp(into);
    } else {
        const QString appName = displayName(facts, file, name);
        const QString id = newId(appName);
        QDir().mkpath(appDir(id) + QStringLiteral("/upper"));
        QDir().mkpath(appDir(id) + QStringLiteral("/work"));
        app = newApp(id, file, sha, facts, appName, keep ? QStringLiteral("kept") : QStringLiteral("installed"), version);
        saveApp(app);
    }
    const QString id = app.value("id").toString();
    say({{"step", "drive"}});

    auto giveUp = [&](const QString &why, const QString &code) {
        // Nothing stays of a new app that didn't install: its walls (still winding
        // down after its installer) first
        if (into.isEmpty() && stopWalls(id)) {
            removeEntries(id);
            removeTree(appDir(id));
        }
        quit(why, code);
    };

    if (keep) {
        // The program (with its folder, when it's a program's own folder) on its drive
        const QFileInfo fi(file);
        const QString appName = app.value("name").toString();
        QString folderName = appName;
        folderName.remove(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")));
        const QString target = drivePath(app) + QStringLiteral("/drive_c/Program Files/") + folderName;
        QDir().mkpath(target);
        const QDir src = fi.dir();
        const QHash<QString, QString> names = visibleFolders();
        bool ownFolder = src.absolutePath() != home();
        for (const QString &rel : names) ownFolder = ownFolder && src.absolutePath() != home() + u'/' + rel;
        ownFolder = ownFolder && !src.entryList({QStringLiteral("*.dll"), QStringLiteral("*.DLL")}, QDir::Files).isEmpty();
        if (ownFolder && treeSize(src.absolutePath()) < qint64(4) * 1024 * 1024 * 1024) {
            QDirIterator it(src.absolutePath(), QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString f = it.next();
                const QString to = target + f.mid(src.absolutePath().size());
                QDir().mkpath(QFileInfo(to).path());
                QFile::copy(f, to);
            }
        } else if (!QFile::copy(file, target + u'/' + fi.fileName()) && !QFileInfo::exists(target + u'/' + fi.fileName())) {
            giveUp(tr("The program couldn’t be copied."), "failed");
        }
        const QString win = QStringLiteral("C:\\Program Files\\") + folderName + u'\\' + fi.fileName();
        QJsonArray progs{program(app, 0, appName, win, {}, {}, {}, 0, facts.value("description").toString())};
        app.insert("programs", progs);
    } else {
        if (!running(id)) {
            // Its installer at the screen's size, in the person's colours, like the app
            applySettings(app);
            saveApp(app);
            if (!startWallsAside(app)) giveUp(tr("Its Windows drive couldn’t be started."), "failed");
        }
        QStringList handed;
        const QString slot = QString::number(QRandomGenerator::global()->generate64(), 16).left(10);
        handed << slot + u'\t' + file;
        const QString winFile = QStringLiteral("H:\\.opened\\") + slot + u'\\' + QFileInfo(file).fileName();
        QStringList prog{kWine};
        if (facts.value("kind").toString() == QLatin1String("msi")) prog << QStringLiteral("msiexec") << QStringLiteral("/i") << winFile;
        else prog << winFile;
        // Stopped by the person (`stop ID`: an installer that showed no window): what it
        // installed by then is kept, if it's anything
        const QString stoppedMark = appDir(id) + QStringLiteral("/.stopped");
        QFile::remove(stoppedMark);
        say({{"step", "running"}, {"id", id}});
        QString why;
        int code = doorStart(id, {}, handed, prog, true, &why);
        bool stopped = QFileInfo::exists(stoppedMark);
        if (code < 0 && why == QLatin1String("gone") && !stopped) {
            // The walls came down as we knocked: once more
            if (!startWallsAside(app)) giveUp(tr("Its Windows drive couldn’t be started."), "failed");
            code = doorStart(id, {}, handed, prog, true, &why);
            stopped = QFileInfo::exists(stoppedMark);
        }
        QFile::remove(stoppedMark);
        if (code < 0 && !stopped) giveUp(tr("Its installer didn’t start."), "failed");
        // Installers often finish in a helper that outlives them for a moment
        if (!stopped) QThread::msleep(2500);
        say({{"step", "apps"}});
        QJsonArray progs = scanPrograms(app);
        if (progs.isEmpty()) {
            if (stopped) giveUp(tr("Its installer was stopped. Nothing was added."), "cancelled");
            if (code != 0) giveUp(tr("Its installer was closed before it finished. Nothing was added."), "cancelled");
            giveUp(tr("It installed nothing that can be opened."), "failed");
        }
        addFileTypes(app, progs);
        app.insert("programs", progs);
    }
    // The parts of Windows its programs need that the account has already (parts.h): on
    // its drive now. One it hasn't got yet is asked for when the program first opens
    for (const QJsonValue &v : app.value("programs").toArray()) {
        QString inside;
        const QString exe = findOnDrive(app, v.toObject().value("exe").toString(), &inside);
        if (exe.isEmpty()) continue;
        for (const Part &p : needsOf({drivePath(app), lowerPath(app)}, exe, QFileInfo(inside).path().mid(insideDrive().size() + 1)).parts)
            if (havePart(p)) placePart(app, p);
    }
    const QJsonObject vf = app.value("programs").toArray().first().toObject();
    if (app.value("publisher").toString().isEmpty()) {
        if (const QString exe = findOnDrive(app, vf.value("exe").toString()); !exe.isEmpty()) app.insert("publisher", versionOf(exe).company);
    }
    app.insert("size", treeSize(drivePath(app)));
    saveApp(app);
    writeEntries(app);
    snapshotAsAdded(app);
    if (!into.isEmpty()) tellDiary({QStringLiteral("noticed"), QStringLiteral("windows:") + id});
    QJsonArray apps;
    for (const QJsonValue &v : app.value("programs").toArray()) {
        const QJsonObject p = v.toObject();
        apps.append(QJsonObject{{"id", p.value("desktop").toString()},
                                {"name", p.value("name").toString()},
                                {"icon", p.value("icon").toString().isEmpty() ? QString() : appDir(id) + u'/' + p.value("icon").toString()}});
    }
    say({{"done", true}, {"id", id}, {"name", app.value("name").toString()}, {"apps", apps}});
    return 0;
}

// Brings an app's drive up to the runtime it starts with (once after a Zirah update)
void updateDrive(QJsonObject &app, const QString &version)
{
    {
        // Its base's links to .NET and web views, at today's runtime (an older base's
        // may point at the copies an older runtime had)
        const int lock = lockFile(winDir() + QStringLiteral("/bases/.lock"));
        linkShared(lowerPath(app));
        if (lock >= 0) ::close(lock);
    }
    if (app.value("runtime").toString() == version) return;
    const QString id = app.value("id").toString();
    // It moves onto today's empty drive first (made by now: needBase), so the update
    // finds Wine's libraries already there and leaves them be (Zirah's Wine writes
    // only what changed): the app's own layer keeps only its own files and settings,
    // not a gigabyte of copies, and the old empty drive can go
    const QString was = app.value("base").toString();
    app.insert("base", version);
    QStringList wall = wallArgs(app, id);
    wall << QStringLiteral("--no-screen") << QStringLiteral("--report") << QStringLiteral("--") << kWine << QStringLiteral("wineboot")
         << QStringLiteral("--update");
    if (runWalls(wall, wineEnv(app)) == 0) {
        const QString own = appDir(id) + QStringLiteral("/upper/system.reg");
        sharedKeys(QFileInfo::exists(own) ? own : lowerPath(app) + QStringLiteral("/system.reg"));
        app.insert("runtime", version);
        saveApp(app);
        const int lock = lockFile(winDir() + QStringLiteral("/bases/.lock"));
        tidyBases();
        if (lock >= 0) ::close(lock);
    } else if (was != version && QFileInfo::exists(baseDir(was) + QStringLiteral("/.zirah-base.json"))) {
        app.insert("base", was);   // tried again next start, from where it was
    }
}

[[noreturn]] void execWalls(const QStringList &wall, const QHash<QString, QString> &env)
{
    putEnv(env);
    QList<QByteArray> store;
    store << QFile::encodeName(kWall);
    for (const QString &a : wall) store << a.toUtf8();
    std::vector<char *> argv;
    for (QByteArray &b : store) argv.push_back(b.data());
    argv.push_back(nullptr);
    ::execv(argv[0], argv.data());
    quit(tr("The app couldn’t be started."), "failed");
}

int cmdRun(const QStringList &args)
{
    if (args.isEmpty()) quit(tr("No app was named."), "usage");
    QJsonObject app = loadApp(args[0]);
    int n = 0;
    QStringList files;
    for (int i = 1; i < args.size(); ++i) {
        if (args[i] == QLatin1String("--program") && i + 1 < args.size()) n = args[++i].toInt();
        else files << args[i];
    }
    const QString id = app.value("id").toString();
    QJsonObject prog;
    for (const QJsonValue &v : app.value("programs").toArray())
        if (v.toObject().value("n").toInt() == n) prog = v.toObject();
    if (prog.isEmpty()) quit(tr("That program isn’t part of the app any more."), "unknown");

    const bool up = running(id);
    if (!up) {
        // A putting back that was left in the middle is finished first (src/diary)
        finishPutBack(id);
        app = loadApp(id);
        const QString version = needBase(false);
        if (!QFileInfo::exists(lowerPath(app) + QStringLiteral("/.zirah-base.json"))) {
            // Its empty drive went (an older Zirah's): today's, brought up to date below
            app.insert("base", version);
        }
        applySettings(app);
        saveApp(app);
        updateDrive(app, version);
    }
    QString inside;
    const QString exeFile = findOnDrive(app, prog.value("exe").toString(), &inside);
    if (exeFile.isEmpty()) quit(tr("The program isn’t on its drive any more."), "failed");
    // The parts of Windows it needs (parts.h) on its drive before it starts: after a yes
    // on their card when the account hasn't got them; Not now, and it doesn't start
    const QString progName = prog.value("name").toString(app.value("name").toString());
    const QString icon = prog.value("icon").toString().isEmpty() ? QString() : appDir(id) + u'/' + prog.value("icon").toString();
    const Needs needs = needsOf({drivePath(app), lowerPath(app)}, exeFile, QFileInfo(inside).path().mid(insideDrive().size() + 1));
    if (!readyParts(app, needs, progName, icon)) return 1;
    QString cwd = QFileInfo(inside).path();
    if (const QString wd = prog.value("workdir").toString(); !wd.isEmpty()) {
        QString wdInside;
        if (!findOnDrive(app, wd, &wdInside).isEmpty()) cwd = wdInside;
    }
    QStringList handed;
    QStringList argv{kWine, prog.value("exe").toString()};
    argv << splitArgs(prog.value("args").toString());
    for (const QString &f : files) argv << windowsPathFor(app, f, &handed);

    if (up) {
        QString why;
        if (doorStart(id, cwd, handed, argv, false, &why) == 0) return 0;
        if (why != QLatin1String("gone")) quit(tr("The app didn’t start."), "failed");
    }
    QStringList wall = wallArgs(app, id);
    for (const QString &s : handed) wall << QStringLiteral("--file") << s;
    if (needs.missing.isEmpty()) {
        wall << QStringLiteral("--cwd") << cwd << QStringLiteral("--") << argv;
        execWalls(wall, wineEnv(app));
    }
    // A library it needs isn't anywhere: the walls as a child instead, to see whether it
    // quits at once (then the person is told which), as it would without a word
    wall << QStringLiteral("--report") << QStringLiteral("--cwd") << cwd << QStringLiteral("--") << argv;
    QElapsedTimer t;
    t.start();
    const int code = runWalls(wall, wineEnv(app), {}, [&](int ended) {
        if (ended != 0 && t.elapsed() < 30000) tellMissing(progName, icon, prog.value("desktop").toString(), needs.missing);
    });
    return code < 0 ? 1 : 0;
}

int cmdOpen(const QStringList &args)
{
    // Already a service of its own (the Installer and Files start it as one): run here
    bool here = qEnvironmentVariableIsSet("INVOCATION_ID");
    QStringList rest;
    for (const QString &a : args) {
        if (a == QLatin1String("--here")) here = true;
        else rest << a;
    }
    if (rest.isEmpty()) quit(tr("Nothing to open was named."), "usage");
    const QString file = QFileInfo(rest[0]).absoluteFilePath();
    if (!QFileInfo(file).isFile()) quit(tr("The file isn’t there any more."), "failed");
    const QJsonObject facts = zirahwindows::facts(file);
    if (facts.value("verdict").toString() == QLatin1String("refused")) quit(facts.value("why").toString(), "refused");
    const QString version = needBase(!here);

    if (!here) {
        // On its own, so it outlives the window that asked
        QStringList run{"--user", "--quiet", "--collect", "--slice=app.slice",
                        QStringLiteral("--unit=app-zirah-windows-once-%1").arg(QRandomGenerator::global()->generate(), 8, 16, QLatin1Char('0'))};
        for (const char *keep : {"WAYLAND_DISPLAY", "LANG", "LC_ALL", "LC_MESSAGES", "XDG_ACTIVATION_TOKEN"})
            if (qEnvironmentVariableIsSet(keep)) run << QStringLiteral("--setenv=%1=%2").arg(QString::fromLatin1(keep), qEnvironmentVariable(keep));
        run << QStringLiteral("--") << QStringLiteral("/usr/bin/zirah-windows") << QStringLiteral("open") << QStringLiteral("--here") << rest;
        QProcess p;
        p.start(QStringLiteral("systemd-run"), run);
        if (!p.waitForFinished(15000) || p.exitCode() != 0) {
            if (!QProcess::startDetached(QStringLiteral("/usr/bin/zirah-windows"), QStringList{"open", "--here"} + rest))
                quit(tr("It couldn’t be opened."), "failed");
        }
        say({{"done", true}});
        return 0;
    }

    // A scratch drive, gone when the program ends
    const QString id = QStringLiteral("once-") + QString::number(QRandomGenerator::global()->generate(), 16);
    QJsonObject app{{"id", id}, {"base", version}, {"runtime", version}, {"arch", facts.value("arch").toString()}, {"settings", defaultSettings()}};
    const QString dir = winDir() + QStringLiteral("/once/") + id;
    QDir().mkpath(dir + QStringLiteral("/upper"));
    QDir().mkpath(dir + QStringLiteral("/work"));
    QStringList wall{"--id", id, "--drive", baseDir(version) + u':' + dir + QStringLiteral("/upper:") + dir + QStringLiteral("/work")};
    wall << wallFolders(app, dir + QStringLiteral("/own"));
    QStringList handed;
    const QString slot = QString::number(QRandomGenerator::global()->generate64(), 16).left(10);
    handed << slot + u'\t' + file;
    const QString winFile = QStringLiteral("H:\\.opened\\") + slot + u'\\' + QFileInfo(file).fileName();
    QStringList argv{kWine};
    const QString kind = facts.value("kind").toString();
    if (kind == QLatin1String("msi")) argv << QStringLiteral("msiexec") << QStringLiteral("/i") << winFile;
    else if (kind == QLatin1String("bat")) argv << QStringLiteral("cmd") << QStringLiteral("/c") << winFile;
    else argv << winFile;
    for (const QString &f : rest.mid(1)) argv << windowsPathFor(app, f, &handed);
    for (const QString &s : handed) wall << QStringLiteral("--file") << s;
    wall << QStringLiteral("--report") << QStringLiteral("--") << argv;
    // Its settings in its scratch drive's registry
    const QString userReg = dir + QStringLiteral("/upper/user.reg");
    QFile::copy(baseDir(version) + QStringLiteral("/user.reg"), userReg);
    QFile(userReg).setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    RegFile reg;
    if (reg.load(userReg)) {
        const QJsonObject prefs = shellPrefs();
        const QString theme = prefs.value("theme").toString(QStringLiteral("Frosted"));
        colours(reg, prefs.value("dark").toBool(false) || theme == QLatin1String("Glass"), prefs.value("accent").toString(QStringLiteral("#2563EB")));
        reg.set(QStringLiteral("Control Panel\\Desktop"), QStringLiteral("LogPixels"), RegFile::dword(quint32(std::lround(96 * largestScale()))));
        reg.save();
    }
    // The parts of Windows it needs (parts.h), on its scratch drive
    const QString name = displayName(facts, file, {});
    const Needs needs = needsOf({dir + QStringLiteral("/upper"), baseDir(version)}, file, {});
    if (!readyParts(app, needs, name, {}, dir + QStringLiteral("/upper"))) {
        removeTree(dir);
        return 1;
    }
    QElapsedTimer t;
    t.start();
    const int code = runWalls(wall, wineEnv(app), {}, [&](int ended) {
        if (!needs.missing.isEmpty() && ended != 0 && t.elapsed() < 30000) tellMissing(name, {}, QStringLiteral("org.zirah.Installer"), needs.missing);
    });
    removeTree(dir);
    return code < 0 ? 1 : 0;
}

int cmdRemove(const QStringList &args)
{
    if (args.isEmpty()) quit(tr("No app was named."), "usage");
    const QJsonObject app = loadApp(args[0]);
    const QString id = app.value("id").toString();
    const bool keepSettings = args.contains(QStringLiteral("--keep-settings"));
    if (!stopWalls(id)) quit(tr("The app is still running. Close it and try again."), "running");
    removeEntries(id);
    if (keepSettings) {
        // Its settings and saved files stay; the program goes
        QJsonObject a = app;
        a.insert("programs", QJsonArray());
        a.insert("removed", QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        saveApp(a);
    } else {
        removeTree(appDir(id));
        const int lock = lockFile(winDir() + QStringLiteral("/bases/.lock"));
        tidyBases();
        if (lock >= 0) ::close(lock);
    }
    QDir(runDir() + QStringLiteral("/zirah-apps/windows-") + id).removeRecursively();
    say({{"done", true}});
    return 0;
}

int cmdList()
{
    const QString version = runtimeVersion();
    if (const QString sample = qEnvironmentVariable("ZIRAH_WINDOWS_SAMPLE"); !sample.isEmpty()) {
        QFile f(sample);
        if (f.open(QIODevice::ReadOnly)) {
            std::fwrite(f.readAll().constData(), 1, size_t(f.size()), stdout);
            return 0;
        }
    }
    QJsonArray apps;
    const QDir d(appsDir());
    for (const QString &id : d.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (!validId(id)) continue;
        QJsonObject app = readJson(appDir(id) + QStringLiteral("/app.json"));
        if (app.isEmpty() || app.contains("removed")) continue;
        QJsonObject s = defaultSettings();
        const QJsonObject own = app.value("settings").toObject();
        for (auto it = own.begin(); it != own.end(); ++it) s.insert(it.key(), it.value());
        app.insert("settings", s);
        const bool up = running(id);
        app.insert("running", up);
        // An install whose window was closed before it finished: its programs now
        if (!up && app.value("programs").toArray().isEmpty() && app.value("kind").toString() == QLatin1String("installed")) {
            QJsonArray progs = scanPrograms(app);
            addFileTypes(app, progs);
            if (!progs.isEmpty()) {
                app.insert("programs", progs);
                app.insert("size", treeSize(drivePath(app)));
                QJsonObject stored = app;
                stored.remove("running");
                saveApp(stored);
                writeEntries(stored);
            }
        }
        apps.append(app);
    }
    QJsonObject out{{"runtime", version.isEmpty() ? QJsonValue() : QJsonValue(version)},
                    {"base", !version.isEmpty() && QFileInfo::exists(baseDir(version) + QStringLiteral("/.zirah-base.json"))},
                    {"apps", apps}};
    std::fputs(QJsonDocument(out).toJson(QJsonDocument::Indented).constData(), stdout);
    return 0;
}

int cmdSet(const QStringList &args)
{
    if (args.size() < 3) quit(tr("usage: zirah-windows set ID KEY VALUE"), "usage");
    QJsonObject app = loadApp(args[0]);
    QJsonObject s = app.value("settings").toObject();
    const QString key = args[1], value = args[2];
    auto boolean = [&](bool *ok) {
        *ok = QStringList{"true", "false", "on", "off", "1", "0"}.contains(value);
        return value == QLatin1String("true") || value == QLatin1String("on") || value == QLatin1String("1");
    };
    bool ok = false;
    if (key == QLatin1String("frame") || key == QLatin1String("network") || key == QLatin1String("drives")) s.insert(key, boolean(&ok));
    else if (key == QLatin1String("scale")) ok = QStringList{"sharp", "scaled"}.contains(value), s.insert(key, value);
    else if (key == QLatin1String("graphics")) ok = QStringList{"auto", "fast", "compatible"}.contains(value), s.insert(key, value);
    else if (key == QLatin1String("windows")) ok = QStringList{"10", "7", "xp"}.contains(value), s.insert(key, value);
    else if (key == QLatin1String("folders")) {
        QJsonArray list;
        ok = true;
        for (const QString &f : value.split(u',', Qt::SkipEmptyParts)) {
            if (!kFolderKeys.contains(f)) ok = false;
            else list.append(f);
        }
        s.insert(key, list);
    }
    if (!ok) quit(tr("That setting isn’t known."), "usage");
    app.insert("settings", s);
    saveApp(app);
    say({{"done", true}, {"restart", running(app.value("id").toString())}});
    return 0;
}

// Its settings on its C: drive go back to as they were when it was added; the
// choices on its Control Panel page (folders, look) stay
int cmdReset(const QStringList &args)
{
    if (args.isEmpty()) quit(tr("No app was named."), "usage");
    const QJsonObject app = loadApp(args[0]);
    finishPutBack(app.value("id").toString());
    cmdResetDrive(app);
    say({{"done", true}});
    return 0;
}

// ---- For the diary's ways back (src/diary) ----------------------------------------------

// What's the app's own, and its version as its first program says it now
int cmdState(const QStringList &args)
{
    if (args.isEmpty()) quit(tr("No app was named."), "usage");
    const QJsonObject app = loadApp(args[0]);
    const QString id = app.value("id").toString();
    QString version, icon;
    if (const QJsonObject prog = app.value("programs").toArray().first().toObject(); !prog.isEmpty()) {
        if (const QString exe = findOnDrive(app, prog.value("exe").toString()); !exe.isEmpty()) version = versionOf(exe).version;
        if (!prog.value("icon").toString().isEmpty()) icon = appDir(id) + u'/' + prog.value("icon").toString();
    }
    QJsonObject kept = app;
    kept.remove("settings");   // what the person allowed it stays as it is
    say({{"done", true}, {"id", id}, {"name", app.value("name").toString()}, {"icon", icon}, {"version", version.isEmpty() ? app.value("version").toString() : version},
         {"made", app.value("made").toString()}, {"drive", drivePath(app)}, {"lock", runDir() + QStringLiteral("/zirah-windows/") + id + QStringLiteral(".lock")},
         {"running", running(id)}, {"app", kept}});
    return 0;
}

int cmdStop(const QStringList &args)
{
    if (args.isEmpty()) quit(tr("No app was named."), "usage");
    const QString id = loadApp(args[0]).value("id").toString();
    // (an install waiting on its installer then knows it was stopped, not gone)
    if (QFile mark(appDir(id) + QStringLiteral("/.stopped")); mark.open(QIODevice::WriteOnly)) mark.close();
    if (!stopWalls(id, 15000)) quit(tr("The app is still running. Close it and try again."), "running");
    say({{"done", true}});
    return 0;
}

// Its programs and their entries as they were then (cmdState's "app", on standard
// input); its drive was put in its place by zirah-diary, its settings are today's
int cmdRestored(const QStringList &args)
{
    if (args.isEmpty()) quit(tr("No app was named."), "usage");
    const QJsonObject now = loadApp(args[0]);
    QFile in;
    if (!in.open(stdin, QIODevice::ReadOnly)) quit(tr("That isn't a Windows app here."), "failed");
    QJsonObject app = QJsonDocument::fromJson(in.read(4 << 20)).object();
    if (app.value("id").toString() != now.value("id").toString()) quit(tr("That isn't a Windows app here."), "unknown");
    app.insert("settings", now.value("settings"));
    saveApp(app);
    writeEntries(app);
    say({{"done", true}});
    return 0;
}

int cmdPrepare()
{
    needBase(true);
    say({{"done", true}});
    return 0;
}

int cmdInfo(const QStringList &args)
{
    if (args.isEmpty()) quit(tr("No file was named."), "usage");
    std::fputs(QJsonDocument(zirahwindows::facts(QFileInfo(args[0]).absoluteFilePath())).toJson(QJsonDocument::Indented).constData(), stdout);
    return 0;
}

int usage()
{
    std::fputs("usage: zirah-windows info FILE | install FILE --sha256 HEX [--into ID] [--name NAME] | keep FILE --sha256 HEX [--name NAME]\n"
               "                     | open FILE [FILES…] | run ID [--program N] [FILES…] | remove ID [--keep-settings] | list\n"
               "                     | set ID KEY VALUE | reset ID | prepare | state ID | stop ID | restored ID\n"
               "                     | needs ID [--program N] | part info KEY | part get KEY\n",
               stderr);
    return 2;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("zirah-windows"));
    ::umask(077);
    QStringList args = app.arguments().mid(1);
    if (args.isEmpty()) return usage();
    const QString cmd = args.takeFirst();
    if (cmd == QLatin1String("info")) return cmdInfo(args);
    if (cmd == QLatin1String("install")) return cmdInstall(args, false);
    if (cmd == QLatin1String("keep")) return cmdInstall(args, true);
    if (cmd == QLatin1String("open")) return cmdOpen(args);
    if (cmd == QLatin1String("run")) return cmdRun(args);
    if (cmd == QLatin1String("remove")) return cmdRemove(args);
    if (cmd == QLatin1String("list")) return cmdList();
    if (cmd == QLatin1String("set")) return cmdSet(args);
    if (cmd == QLatin1String("reset")) return cmdReset(args);
    if (cmd == QLatin1String("prepare")) return cmdPrepare();
    if (cmd == QLatin1String("state")) return cmdState(args);
    if (cmd == QLatin1String("stop")) return cmdStop(args);
    if (cmd == QLatin1String("restored")) return cmdRestored(args);
    if (cmd == QLatin1String("part")) return cmdPart(args);
    if (cmd == QLatin1String("needs")) return cmdNeeds(args);
    return usage();
}
