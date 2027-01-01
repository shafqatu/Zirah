#include "installer.h"
#include "installedpackages.h"
#include "lendinfo.h"
#include "storematch.h"

#include "activation.h"
#include "launch.h"
#include "launchtoken.h"
#include "once.h"
#include "opener.h"
#include "packageinfo.h"
#include "packagekind.h"
#include "../printbox/paths.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusUnixFileDescriptor>
#include <QHash>
#include <QSysInfo>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <cstdio>

#include <pwd.h>
#include <sys/xattr.h>
#include <unistd.h>

namespace
{
const char *kAppsBox = "/usr/libexec/zirah/zirah-apps-box";
// Windows apps (src/windows/CONTRACT.md); its AppArmor rule is Ux, as the apps box's
const char *kWindows = "/usr/bin/zirah-windows";

// The installers Zirah knows by their engine (peinfo.h)
bool isInstallerEngine(const QString &installer)
{
    static const QStringList engines{QStringLiteral("inno"), QStringLiteral("nsis"), QStringLiteral("msi"), QStringLiteral("installshield"),
                                     QStringLiteral("squirrel"), QStringLiteral("wix")};
    return engines.contains(installer);
}

// zirah-windows' error codes, in the Installer's words
QString windowsWords(const QString &code, const QString &given)
{
    if (code == QLatin1String("runtime")) return QObject::tr("Windows apps aren’t included in this copy of Zirah.");
    if (code == QLatin1String("password")) return QObject::tr("Nothing was added: the administrator’s password wasn’t given.");
    if (code == QLatin1String("cancelled")) return QObject::tr("Its installer closed before it installed anything.");
    if (code == QLatin1String("checksum")) return QObject::tr("The file changed while it was being added, so nothing was kept. Try again.");
    return given.isEmpty() ? QObject::tr("Something went wrong, so nothing was added.") : given;
}

QString s_path;
bool s_askNow = false;
QString s_show;
QString s_part;   // --windows-part

QString niceSize(double b)
{
    if (b <= 0) return {};
    return zirah::packageSizeText(qint64(b));
}

// Starts an installed app (a desktop id) as Zirah's launcher does, a user
// service in app.slice, by asking systemd --user over the session bus itself
// (zirah-open's launch.cpp): the Installer is confined, and systemd-run,
// entered from its profile with a scrubbed environment, couldn't find the bus
bool startDesktopApp(const QString &id, const QStringList &args = {})
{
    QStringList argv = zirah::appCommand(id, QString());
    argv.removeAll(QString());
    if (argv.isEmpty()) return false;
    argv += args;
    if (!argv.first().startsWith(u'/')) argv[0] = QStandardPaths::findExecutable(argv.first());
    if (argv.first().isEmpty()) return false;
    // With a token for the person's click, so the app comes forward (src/common/activation.h)
    return zirahopen::startApp(argv, id, zirah::appName(id), QDir::homePath(), zirah::launchToken()).isEmpty();
}

// An app that may be running already (or that D-Bus starts): hand it a token
// for the person's click first (org.freedesktop.Application.Activate), so the
// window that the next call shows comes forward. Without it Wayfire leaves it
// behind this window.
void handTokenTo(const QString &service, const QString &path)
{
    QDBusMessage m = QDBusMessage::createMethodCall(service, path, QStringLiteral("org.freedesktop.Application"), QStringLiteral("Activate"));
    m << zirah::activationPlatformData(zirah::launchToken());
    QDBusConnection::sessionBus().call(m, QDBus::Block, 10000);
}

// "today", "yesterday", "on 2 Dec"
QString whenText(const QDateTime &utc)
{
    if (!utc.isValid()) return {};
    const QDate day = utc.toLocalTime().date(), today = QDate::currentDate();
    if (day == today) return QObject::tr("today");
    if (day == today.addDays(-1)) return QObject::tr("yesterday");
    return QObject::tr("on %1").arg(QLocale().toString(day, QStringLiteral("d MMM")));
}

// Who fetched it, from the mark Downloads leaves ("firefox", "you", an app's name)
QString byText(const QString &via)
{
    if (via == QLatin1String("firefox")) return QStringLiteral("Firefox");
    if (via == QLatin1String("you")) return QObject::tr("Zirah Downloads");
    return via;
}

QString downloadedLine(const QString &site, const QDateTime &when, const QString &by)
{
    QString line = QObject::tr("Downloaded from %1").arg(site);
    if (const QString w = whenText(when); !w.isEmpty()) line += u' ' + w;
    if (!by.isEmpty()) line += u' ' + QObject::tr("by %1").arg(by);
    return line;
}

// Where a download came from, as Downloads and browsers mark it
QVariantMap originOf(const QString &path)
{
    auto attr = [&](const char *name) {
        char buf[4096];
        const ssize_t n = ::getxattr(QFile::encodeName(path).constData(), name, buf, sizeof buf);
        return n > 0 ? QString::fromUtf8(buf, int(n)).trimmed() : QString();
    };
    const QString via = attr("user.zirah.via");
    const QDateTime when = QDateTime::fromString(attr("user.zirah.downloaded"), Qt::ISODate);
    const QString sum = attr("user.zirah.checksum");
    QVariantMap m{{"known", true}, {"locked", false}};
    if (sum.endsWith(QLatin1String(" match"))) {
        m.insert("check", QObject::tr("checksum matches"));
        m.insert("tone", "ok");
    } else if (sum.endsWith(QLatin1String(" kept"))) {
        m.insert("check", QObject::tr("checksum didn’t match, kept anyway"));
        m.insert("tone", "warn");
    }
    if (via == QLatin1String("nearby")) {
        const QString from = attr("user.zirah.from");
        QString line = from.isEmpty() ? QObject::tr("Received with Nearby Share") : QObject::tr("Received from %1 with Nearby Share").arg(from);
        if (const QString w = whenText(when); !w.isEmpty()) line += u' ' + w;
        m.insert("line", line);
        return m;
    }
    const QUrl origin(attr("user.xdg.origin.url"));
    QString site = origin.host();
    if (site.startsWith(QLatin1String("www."))) site = site.mid(4);
    if (site.isEmpty()) return {{"known", false}, {"line", QObject::tr("Where it came from isn’t recorded")}, {"locked", false}};
    m.insert("site", site);
    m.insert("line", downloadedLine(site, when, byText(via)));
    return m;
}

// The two boxes as people see them (the badge letter and colour are Lockers')
QVariantMap boxFor(const QString &system)
{
    if (system == QStringLiteral("fedora"))
        return {{"system", "fedora"}, {"title", QObject::tr("Fedora box")}, {"os", QStringLiteral("Fedora 45")}, {"letter", "F"}, {"hue", "#2563EB"}};
    return {{"system", "debian"}, {"title", QObject::tr("Debian apps box")}, {"os", QStringLiteral("Debian 13")}, {"letter", "D"}, {"hue", "#BE123C"}};
}
}   // namespace

void Installer::setStart(const QString &path, bool askNow, const QString &show)
{
    s_path = path;
    s_askNow = askNow;
    s_show = show;
}

void Installer::setPartStart(const QString &about) { s_part = about; }

Installer::Installer(QObject *parent) : QObject(parent)
{
    // Lent or given back (src/lend): noInstalls
    connect(LendInfo::create(nullptr, nullptr), &LendInfo::statusChanged, this, &Installer::changed);
    if (!s_part.isEmpty()) {
        startPart();
        return;
    }
    // A Windows program's installer open a minute: "if its window didn't open, stop it"
    m_slowInstaller.setSingleShot(true);
    m_slowInstaller.setInterval(60 * 1000);
    connect(&m_slowInstaller, &QTimer::timeout, this, [this] {
        m_installerSlow = m_state == QStringLiteral("busy") && m_windowsAction == QStringLiteral("install") && !m_windowsId.isEmpty();
        emit changed();
    });
    m_path = QFileInfo(s_path).absoluteFilePath();
    // What's known at once (the cache, or a guess from the file's name),
    // then the package read in full in the background
    m_info = zirah::cachedPackageInfo(m_path).toMap();
    m_info.insert(QStringLiteral("checked"), false);
    m_state = s_askNow ? QStringLiteral("ask") : QStringLiteral("package");
    const QString kind = m_info.value(QStringLiteral("kind")).toString();
    m_box = boxFor(kind == QStringLiteral("rpm") ? QStringLiteral("fedora") : QStringLiteral("debian"));
    // A Windows program's card has the choices: it is the question too
    if (kind == QStringLiteral("windows")) {
        m_state = QStringLiteral("package");
        m_box = {{"system", "windows"}};
        addWindowsChoices();
    }
    const bool isSample = !s_show.isEmpty() && qEnvironmentVariableIsSet("ZIRAH_INSTALLER_SAMPLE");
    m_onceOffered = zirah::once::canOpen(m_path) && (isSample || QFile::exists(QString::fromLatin1(zirah::once::kProgram)));
    m_onceSuggested = isSample ? zirah::once::originOf(m_path).known() : !s_askNow && zirah::once::whyAsk(m_path) == QLatin1String("program");   // (--install: the person already chose)
    addWindowsChoices();
    if (isSample) {
        sample(s_show);
        return;
    }
    // Locked by Downloads (no permissions at all: its checksum didn't match).
    // Nothing in it is read; Downloads says where it came from.
    const QFileInfo file(m_path);
    if (file.isFile() && file.permissions() == QFileDevice::Permissions() && file.ownerId() == ::getuid()) {
        m_state = QStringLiteral("locked");
        m_origin = {{"known", false}, {"locked", true}};
        askDownloads();
        return;
    }
    m_origin = originOf(m_path);
    checkForViruses();
    auto *watcher = new QFutureWatcher<zirah::PackageInfo>(this);
    connect(watcher, &QFutureWatcher<zirah::PackageInfo>::finished, this, [this, watcher] {
        watcher->deleteLater();
        const zirah::PackageInfo p = watcher->result();
        m_info = p.toMap();
        m_info.insert(QStringLiteral("checked"), true);
        m_info.insert(QStringLiteral("sha256"), p.sha256);
        m_checked = true;
        addWindowsChoices();
        const QString windowsKind = p.windows.value(QStringLiteral("kind")).toString();
        if (p.canInstall && windowsKind == QStringLiteral("lnk")) lookUpShortcut();
        // The store's copy (a .deb, an .rpm or a Windows program: a single-file app is its own thing)
        if (p.canInstall && (p.kind == QStringLiteral("deb") || p.kind == QStringLiteral("rpm")
                             || windowsKind == QStringLiteral("exe") || windowsKind == QStringLiteral("msi"))) {
            auto *w = new QFutureWatcher<QVariantMap>(this);
            connect(w, &QFutureWatcher<QVariantMap>::finished, this, [this, w] {
                w->deleteLater();
                m_store = w->result();
                m_storeLooked = true;
                afterChecked();
            });
            w->setFuture(QtConcurrent::run(storematch::find, p));
        } else {
            m_storeLooked = true;
            afterChecked();
        }
    });
    watcher->setFuture(QtConcurrent::run(zirah::checkPackage, m_path));
    if (kind == QStringLiteral("deb") || kind == QStringLiteral("rpm") || kind == QStringLiteral("appimage")) lookUpBox();
}

// Whether the box is here already, and if not how big it is to get
void Installer::lookUpBox()
{
    const QString system = m_box.value(QStringLiteral("system")).toString();
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, system] {
        p->deleteLater();
        // (a maker's printer driver turns out to go into the printer box: this box's answer, often
        // later, isn't for the window any more; it overwrote the printer box's title and size)
        if (m_box.value(QStringLiteral("system")).toString() != system) return;
        const QJsonObject o = QJsonDocument::fromJson(p->readAllStandardOutput().split('\n').value(0)).object();
        if (o.isEmpty()) return;
        for (auto it = o.begin(); it != o.end(); ++it) m_box.insert(it.key(), it.value().toVariant());
        m_box.insert(QStringLiteral("sizeText"), niceSize(o.value(QStringLiteral("size")).toDouble()));
        const QString made = o.value(QStringLiteral("made")).toString();
        if (!made.isEmpty()) m_box.insert(QStringLiteral("madeText"), QLocale().toString(QDateTime::fromString(made.left(19), Qt::ISODate).date(), QStringLiteral("d MMM")));
        emit changed();
    });
    p->start(QString::fromLatin1(kAppsBox), {QStringLiteral("size"), system});
    // An .rpm's question shows the Debian apps box beside the Fedora box
    if (system != QStringLiteral("fedora")) return;
    auto *d = new QProcess(this);
    connect(d, &QProcess::finished, this, [this, d] {
        d->deleteLater();
        if (m_box.value(QStringLiteral("system")).toString() != QLatin1String("fedora")) return;
        const QJsonObject o = QJsonDocument::fromJson(d->readAllStandardOutput().split('\n').value(0)).object();
        m_box.insert(QStringLiteral("debianHere"), o.value(QStringLiteral("here")).toBool());
        m_box.insert(QStringLiteral("debianApps"), o.value(QStringLiteral("apps")).toInt());
        const QString made = o.value(QStringLiteral("made")).toString();
        if (!made.isEmpty()) m_box.insert(QStringLiteral("debianMade"), QLocale().toString(QDateTime::fromString(made.left(19), Qt::ISODate).date(), QStringLiteral("d MMM")));
        emit changed();
    });
    d->start(QString::fromLatin1(kAppsBox), {QStringLiteral("size"), QStringLiteral("debian")});
}

void Installer::afterChecked()
{
    if (!m_checked || !m_storeLooked) return;
    const QString kind = m_info.value(QStringLiteral("kind")).toString();
    const bool boxKind = kind == QStringLiteral("deb") || kind == QStringLiteral("rpm") || kind == QStringLiteral("appimage")
                         || kind == QStringLiteral("windows");
    const bool printBox = m_info.value(QStringLiteral("box")).toString() == QStringLiteral("printer");
    if (printBox) lookUpPrintBox();
    if (boxKind && !m_info.value(QStringLiteral("canInstall")).toBool() && (m_state == QStringLiteral("package") || m_state == QStringLiteral("ask"))) {
        m_state = QStringLiteral("cant");
    } else if (printBox && (m_state == QStringLiteral("package") || m_state == QStringLiteral("ask") || m_state == QStringLiteral("store"))) {
        // A maker's driver: no store copy, no apps box; the printer box's question (the board's step 5)
        m_state = QStringLiteral("printbox");
    } else if (!m_store.isEmpty() && (m_state == QStringLiteral("package") || m_state == QStringLiteral("ask"))) {
        m_state = QStringLiteral("store");
    }
    emit changed();
}

bool Installer::startedAsking() const { return s_askNow; }

QString Installer::userName() const
{
    if (qEnvironmentVariableIsSet("ZIRAH_INSTALLER_SAMPLE")) return QStringLiteral("Alex");   // pictures show made-up people
    const passwd *pw = getpwuid(getuid());
    if (!pw) return {};
    const QString gecos = QString::fromUtf8(pw->pw_gecos).section(u',', 0, 0).trimmed();
    return gecos.isEmpty() ? QString::fromUtf8(pw->pw_name) : gecos;
}

bool Installer::noInstalls() const
{
    const LendInfo *l = LendInfo::create(nullptr, nullptr);
    return l->borrower() && (l->child() || !l->status().value(QStringLiteral("switches")).toMap().value(QStringLiteral("installs"), true).toBool());
}

QString Installer::lentOff() const
{
    if (noInstalls()) return QStringLiteral("noApps");
    const LendInfo *l = LendInfo::create(nullptr, nullptr);
    if (!l->borrower()) return {};
    // Every kind the window installs: into a box, Wine's walls or (a bundle or
    // a .flatpakref, from anywhere) Flatpak; none of them is checked
    const QString kind = m_info.value(QStringLiteral("kind")).toString();
    static const QStringList unchecked{QStringLiteral("deb"), QStringLiteral("rpm"), QStringLiteral("appimage"), QStringLiteral("windows"), QStringLiteral("flatpak")};
    return unchecked.contains(kind) ? QStringLiteral("unchecked") : QString();
}

void Installer::setState(const QString &s, const QString &error)
{
    m_state = s;
    m_error = error;
    emit changed();
}

void Installer::ask()
{
    // A Windows program's question is its card
    const bool windows = m_info.value(QStringLiteral("kind")).toString() == QStringLiteral("windows");
    if (m_state == QStringLiteral("package") || m_state == QStringLiteral("store")) setState(windows ? QStringLiteral("package") : QStringLiteral("ask"));
}

void Installer::back()
{
    // A Windows program that failed (not one refused): its card again, to try again
    if (m_state == QStringLiteral("cant") && !m_failCode.isEmpty() && m_failCode != QStringLiteral("runtime")) {
        m_failCode.clear();
        setState(QStringLiteral("package"));
        return;
    }
    if (m_state != QStringLiteral("ask")) return;
    if (s_askNow && m_store.isEmpty()) QCoreApplication::quit();   // the question was all this window was for
    else setState(m_store.isEmpty() ? QStringLiteral("package") : QStringLiteral("store"));
}

void Installer::setStage(const QString &key, const QString &state, const QString &sub)
{
    bool before = true;
    for (QVariant &v : m_stages) {
        QVariantMap s = v.toMap();
        if (s.value(QStringLiteral("key")).toString() == key) {
            s.insert(QStringLiteral("state"), state);
            if (!sub.isEmpty()) s.insert(QStringLiteral("sub"), sub);
            before = false;
        } else if (before && state != QStringLiteral("wait") && s.value(QStringLiteral("state")).toString() != QStringLiteral("done")) {
            s.insert(QStringLiteral("state"), QStringLiteral("done"));
        }
        v = s;
    }
}

void Installer::runBox(const QStringList &args)
{
    const QString name = m_info.value(QStringLiteral("name")).toString();
    const QString os = m_box.value(QStringLiteral("os")).toString();
    m_stages = {QVariantMap{{"key", "image"}, {"label", os}, {"sub", m_box.value(QStringLiteral("sizeText")).toString()}, {"state", "wait"}},
                QVariantMap{{"key", "walls"}, {"label", tr("The walls")}, {"sub", tr("Folders, windows, sound")}, {"state", "wait"}},
                QVariantMap{{"key", "package"}, {"label", name}, {"sub", QString()}, {"state", "wait"}},
                QVariantMap{{"key", "apps"}, {"label", tr("Into Apps")}, {"sub", tr("Search and the dock")}, {"state", "wait"}}};
    m_making = false;
    m_waitingForPassword = false;
    m_doneApps.clear();
    m_progress = tr("Starting…");
    m_fraction = -1;
    m_timeLeft.clear();
    m_output.clear();
    m_lastWords.clear();
    m_clock.start();
    setState(QStringLiteral("busy"));
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::SeparateChannels);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &Installer::readBoxOutput);
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        readBoxOutput();
        const QString err = QString::fromUtf8(m_process->readAllStandardError()).trimmed();
        m_process->deleteLater();
        m_process = nullptr;
        if (m_state != QStringLiteral("busy")) return;   // an event said how it ended
        if (status == QProcess::NormalExit && code == 0) finished(true, {});
        else finished(false, err.isEmpty() ? tr("Nothing was installed (error %1).").arg(code) : err.section(u'\n', -2));
    });
    if (!QFileInfo(QString::fromLatin1(kAppsBox)).isExecutable()) {
        m_process->deleteLater();
        m_process = nullptr;
        finished(false, tr("Zirah’s apps box tool is missing, so nothing was installed."));
        return;
    }
    m_process->start(QString::fromLatin1(kAppsBox), args);
}

void Installer::readBoxOutput()
{
    if (!m_process) return;
    m_output += m_process->readAllStandardOutput();
    int nl;
    while ((nl = m_output.indexOf('\n')) >= 0) {
        const QByteArray line = m_output.left(nl);
        m_output.remove(0, nl + 1);
        const QJsonObject o = QJsonDocument::fromJson(line).object();
        if (o.isEmpty()) continue;
        if (!m_windowsAction.isEmpty()) windowsEvent(o.toVariantMap());
        else boxEvent(o.toVariantMap());
    }
}

void Installer::boxEvent(const QVariantMap &e)
{
    const QString name = m_info.value(QStringLiteral("name")).toString();
    if (e.contains(QStringLiteral("error"))) {
        finished(false, e.value(QStringLiteral("error")).toString());
        return;
    }
    if (e.value(QStringLiteral("done")).toBool()) {
        m_doneApps = e.value(QStringLiteral("apps")).toList();
        m_doneCommands = e.value(QStringLiteral("commands")).toStringList();
        if (m_once) {   // it started; nothing more to show
            finished(true, {});
            return;
        }
        for (const char *k : {"image", "walls", "package", "apps"}) setStage(QLatin1String(k), QStringLiteral("done"));
        m_fraction = 1;
        finished(true, {});
        return;
    }
    const QString stage = e.value(QStringLiteral("stage")).toString();
    const double p = e.contains(QStringLiteral("progress")) ? e.value(QStringLiteral("progress")).toDouble() : -1;
    const QString text = e.value(QStringLiteral("text")).toString();
    m_waitingForPassword = stage == QStringLiteral("auth");
    // Where each step sits in the whole: the box's own steps only when it's being made
    auto span = [this](const QString &s) -> QPair<double, double> {
        if (!m_making) {
            if (s == QStringLiteral("package")) return {0.0, 0.92};
            if (s == QStringLiteral("apps")) return {0.92, 1.0};
            return {0.0, 0.0};
        }
        if (s == QStringLiteral("image")) return {0.0, 0.45};
        if (s == QStringLiteral("walls")) return {0.45, 0.58};
        if (s == QStringLiteral("package")) return {0.58, 0.95};
        return {0.95, 1.0};
    };
    if (stage == QStringLiteral("auth")) {
        m_progress = tr("Waiting for an administrator’s password…");
    } else if (stage == QStringLiteral("making")) {
        m_making = true;
    } else if (stage == QStringLiteral("image") || stage == QStringLiteral("walls") || stage == QStringLiteral("package") || stage == QStringLiteral("apps")) {
        QString sub;
        if (stage == QStringLiteral("image")) {
            const double total = e.value(QStringLiteral("total")).toDouble();
            if (total > 0) sub = tr("%1 of %2").arg(niceSize(e.value(QStringLiteral("bytes")).toDouble()), niceSize(total));
            if (p >= 1) sub = (m_box.value(QStringLiteral("sizeText")).toString().isEmpty() ? QString() : m_box.value(QStringLiteral("sizeText")).toString() + QStringLiteral(" · ")) + tr("done");
        } else if (stage == QStringLiteral("package") && e.contains(QStringLiteral("parts"))) {
            const int parts = e.value(QStringLiteral("parts")).toInt();
            sub = parts == 1 ? tr("And 1 part it needs") : parts > 1 ? tr("And %1 parts it needs").arg(parts) : tr("Nothing else needed");
        }
        setStage(stage, p >= 1 && stage != QStringLiteral("apps") ? QStringLiteral("done") : QStringLiteral("now"), sub);
        if (!text.isEmpty()) {
            m_progress = stage == QStringLiteral("walls") ? tr("Setting up the box: your visible folders, windows, sound")
                       : stage == QStringLiteral("package") ? (m_making ? tr("Installing %1: %2").arg(name, text) : text)
                       : text;
        }
        if (p >= 0) {
            const auto [a, b] = span(stage);
            m_fraction = a + (b - a) * p;
        }
        // Time left, once there's enough to go on
        if (m_fraction > 0.08 && m_clock.elapsed() > 8000) {
            const double left = m_clock.elapsed() * (1 - m_fraction) / m_fraction / 1000.0;
            const int minutes = qMax(1, int(left / 60 + 0.5));
            m_timeLeft = left < 50 ? tr("Less than a minute left.") : minutes == 1 ? tr("About a minute left.") : tr("About %1 minutes left.").arg(minutes);
        }
    } else if (!text.isEmpty()) {
        m_progress = text;
    }
    emit changed();
}

void Installer::install()
{
    if (!lentOff().isEmpty()) return;   // (lent: src/lend)
    if ((m_state != QStringLiteral("ask") && m_state != QStringLiteral("package") && m_state != QStringLiteral("store")
         && m_state != QStringLiteral("printbox"))
        || !m_info.value(QStringLiteral("checked")).toBool() || !m_info.value(QStringLiteral("canInstall")).toBool())
        return;
    const QString kind = m_info.value(QStringLiteral("kind")).toString();
    if (kind == QStringLiteral("windows")) {
        // "Install" means install, whatever the card suggests ("just this once", for a download)
        const QStringList choices = m_info.value(QStringLiteral("windows")).toMap().value(QStringLiteral("choices")).toStringList();
        for (const QString &way : {QStringLiteral("install"), QStringLiteral("keep")})
            if (choices.contains(way)) return runWindows(way);
        return;
    }
    if (waitForCheck(QStringLiteral("install"))) return;
    m_error.clear();
    m_once = false;
    m_windowsAction.clear();
    if (m_info.value(QStringLiteral("box")).toString() == QStringLiteral("printer")) {
        printBoxInstall();
        return;
    }
    if (kind == QStringLiteral("flatpak")) {
        m_process = new QProcess(this);
        m_process->setProcessChannelMode(QProcess::MergedChannels);
        connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
            const QString out = QString::fromUtf8(m_process->readAll()).trimmed();
            m_process->deleteLater();
            m_process = nullptr;
            if (status == QProcess::NormalExit && code == 0) finished(true, {});
            else finished(false, out.isEmpty() ? tr("Nothing was installed (error %1).").arg(code) : out.section(u'\n', -2));
        });
        m_progress = tr("Installing %1…").arg(m_info.value(QStringLiteral("name")).toString());
        m_fraction = -1;
        setState(QStringLiteral("busy"));
        QFile f(m_path);
        const bool ref = f.open(QIODevice::ReadOnly) && f.read(256).contains("[Flatpak Ref]");
        m_process->start(QStringLiteral("flatpak"), {QStringLiteral("install"), QStringLiteral("--user"), QStringLiteral("--noninteractive"),
                                                     ref ? QStringLiteral("--from") : QStringLiteral("--bundle"), m_path});
        return;
    }
    QStringList args{QStringLiteral("install"), m_path};
    const QString sha = m_info.value(QStringLiteral("sha256")).toString();
    if (!sha.isEmpty()) args << QStringLiteral("--sha256") << sha;
    if (kind == QStringLiteral("appimage")) args << QStringLiteral("--name") << m_info.value(QStringLiteral("name")).toString();
    runBox(args);
}

void Installer::openOnce()
{
    if (!m_onceOffered || m_process || noInstalls()) return;
    // Its own "Opening…" window takes over; --say: what goes wrong is a notification, not only a line
    const QString why = zirahopen::startApp({QString::fromLatin1(zirah::once::kProgram), QStringLiteral("open"), m_path, QStringLiteral("--from"), QStringLiteral("Installer"), QStringLiteral("--say")},
                                             QStringLiteral("org.zirah.Once"), m_info.value(QStringLiteral("name")).toString(), QDir::homePath(), zirah::launchToken());
    if (why.isEmpty()) QCoreApplication::quit();
    else setState(m_state, why);
}

bool Installer::getFromStore()
{
    const QString id = m_store.value(QStringLiteral("id")).toString();
    if (id.isEmpty()) return false;
    // Zirah Store (Stage A's interface): ShowApp on its D-Bus name, which starts it if needed
    handTokenTo(QStringLiteral("org.zirah.Store"), QStringLiteral("/org/zirah/Store"));
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Store"), QStringLiteral("/org/zirah/Store"),
                                                    QStringLiteral("org.zirah.Store"), QStringLiteral("ShowApp"));
    m.setArguments({id});
    const QDBusMessage reply = QDBusConnection::sessionBus().call(m, QDBus::Block, 8000);
    bool ok = reply.type() == QDBusMessage::ReplyMessage;
    if (!ok) ok = startDesktopApp(QStringLiteral("org.zirah.Store"), {QStringLiteral("--app"), id});
    if (ok) QCoreApplication::quit();
    else setState(m_state, tr("Zirah Store didn’t open."));
    return ok;
}

bool Installer::openOtherWay()
{
    const QString what = m_info.value(QStringLiteral("needsWhat")).toString();
    bool ok;
    const bool windows = m_info.value(QStringLiteral("kind")).toString() == QStringLiteral("windows");
    if (windows && what == QStringLiteral("drivers")) ok = startDesktopApp(QStringLiteral("org.zirah.ControlPanel"), {QStringLiteral("--page"), QStringLiteral("hardware")});
    else if (windows && what == QStringLiteral("store")) ok = startDesktopApp(QStringLiteral("org.zirah.Store"));
    else if (windows) ok = false;
    else if (what == QStringLiteral("vpn")) ok = startDesktopApp(QStringLiteral("org.zirah.ControlPanel"), {QStringLiteral("--page"), QStringLiteral("network/vpn")});
    else if (what == QStringLiteral("printer") || what == QStringLiteral("scanner"))
        ok = startDesktopApp(QStringLiteral("org.zirah.ControlPanel"), {QStringLiteral("--page"), QStringLiteral("printers")});
    else if (what == QStringLiteral("graphics") || what == QStringLiteral("drivers"))
        ok = startDesktopApp(QStringLiteral("org.zirah.ControlPanel"), {QStringLiteral("--page"), QStringLiteral("drivers")});
    else ok = startDesktopApp(QStringLiteral("org.zirah.Lockers"));
    if (ok) QCoreApplication::quit();
    return ok;
}

void Installer::carryOnHidden() { m_hidden = true; }

// Where a locked package came from: Downloads knows (the file's own marks
// can't be read while it's locked). Started by D-Bus if it isn't running.
void Installer::askDownloads()
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Downloads"), QStringLiteral("/org/zirah/Downloads"),
                                                    QStringLiteral("org.zirah.Downloads"), QStringLiteral("About"));
    m.setArguments({m_path});
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusPendingReply<QVariantMap> reply = *w;
        if (reply.isError()) return;
        const QVariantMap a = reply.value();
        const QString site = a.value(QStringLiteral("site")).toString();
        if (site.isEmpty()) return;
        const QString app = a.value(QStringLiteral("app")).toString();
        m_origin = {{"known", true}, {"locked", true}, {"site", site},
                    {"line", downloadedLine(site, QDateTime::fromString(a.value(QStringLiteral("downloaded")).toString(), Qt::ISODate),
                                            app.isEmpty() ? byText(a.value(QStringLiteral("via")).toString()) : app)}};
        emit changed();
    });
}

bool Installer::openDownloads()
{
    handTokenTo(QStringLiteral("org.zirah.Downloads"), QStringLiteral("/org/zirah/Downloads"));
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Downloads"), QStringLiteral("/org/zirah/Downloads"),
                                                    QStringLiteral("org.zirah.Downloads"), QStringLiteral("ShowFile"));
    m.setArguments({m_path});
    const QDBusMessage reply = QDBusConnection::sessionBus().call(m, QDBus::Block, 10000);
    const bool ok = reply.type() == QDBusMessage::ReplyMessage || startDesktopApp(QStringLiteral("org.zirah.Downloads"));
    if (ok) QCoreApplication::quit();
    else setState(m_state, tr("Downloads didn’t open."));
    return ok;
}

void Installer::notify(const QString &title, const QString &body)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                    QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    m.setArguments({QStringLiteral("Installer"), 0u, QStringLiteral("org.zirah.Installer"), title, body, QStringList(),
                    QVariantMap{{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.Installer")}}, 8000});
    QDBusConnection::sessionBus().call(m, QDBus::Block, 3000);
}

void Installer::finished(bool ok, const QString &message)
{
    const QString name = m_info.value(QStringLiteral("name")).toString();
    m_waitingForPassword = false;
    if (ok && m_once) {
        QCoreApplication::quit();   // it opens in its own window
        return;
    }
    if (ok) {
        m_progress.clear();
        // Remembered, so Files shows the package as installed and Zirah later
        // offers to move it to the Trash
        const QString appId = m_doneApps.isEmpty() ? QString() : m_doneApps.first().toMap().value(QStringLiteral("id")).toString();
        zirah::rememberInstalled(m_path, name, appId);
        const QString icon = m_doneApps.isEmpty() ? QString() : m_doneApps.first().toMap().value(QStringLiteral("icon")).toString();
        if (!icon.isEmpty() && QFileInfo(icon).isFile()) m_info.insert(QStringLiteral("icon"), QStringLiteral("file://") + icon);
        setState(QStringLiteral("done"));
        if (m_hidden && !m_printDone.isEmpty()) {
            notify(tr("%1 is in the printer box").arg(name), tr("Its printers are in Control Panel › Printers & Scanners."));
            QCoreApplication::quit();
        } else if (m_hidden) {
            notify(tr("%1 is ready").arg(name), tr("In Apps, search and the dock."));
            QCoreApplication::quit();
        }
    } else {
        if (m_hidden) {
            notify(tr("%1 wasn’t installed").arg(name), message);
            m_hidden = false;
            emit raiseRequested();
        }
        const QString kind = m_info.value(QStringLiteral("kind")).toString();
        if (kind == QStringLiteral("windows")) {
            // Not given the password, or its installer closed: the card again, to try again;
            // anything else: what went wrong, in zirah-windows' words
            if (m_failCode == QStringLiteral("password") || m_failCode == QStringLiteral("cancelled")) {
                m_failCode.clear();
                setState(QStringLiteral("package"), message);
            } else {
                if (m_failCode.isEmpty()) m_failCode = QStringLiteral("failed");
                setState(QStringLiteral("cant"), message);
            }
            return;
        }
        if (m_info.value(QStringLiteral("box")).toString() == QStringLiteral("printer")) {
            setState(QStringLiteral("printbox"), message);
            return;
        }
        setState(kind == QStringLiteral("appimage") ? QStringLiteral("package") : QStringLiteral("ask"), message);
    }
}

// ---- The printer box (src/printbox; docs/design.md, "The printer box") ----------------------
// A maker's printer or scanner driver goes into the computer's printer box, not into the
// person's apps box: its service (org.zirah.PrintBox, root) asks polkit for an administrator's
// password, makes the box the first time and says each step as a line (src/printbox/work.h)
namespace
{
QString printBoxWords(const QString &code, const QString &detail, const QString &name)
{
    if (code == QLatin1String("denied")) return Installer::tr("It wasn’t put in the printer box: an administrator’s password is needed.");
    if (code == QLatin1String("notdriver")) return Installer::tr("%1 has no printer or scanner driver in it, so the printer box can’t take it.").arg(name);
    if (code == QLatin1String("damaged")) return Installer::tr("This software package is damaged, so it can’t be installed.");
    if (code == QLatin1String("kernel")) return Installer::tr("%1 adds its own driver for the system’s core, which no box can hold.").arg(name);
    if (code == QLatin1String("chip")) return Installer::tr("%1 is made for another kind of computer, so it can’t work here, even in the printer box.").arg(name);
    if (code == QLatin1String("space")) return Installer::tr("There isn’t enough room on this computer’s disk for the printer box.");
    if (code == QLatin1String("download")) return Installer::tr("Debian’s printing service couldn’t be downloaded for the box. Check the internet connection and try again.");
    if (code == QLatin1String("driver")) return Installer::tr("%1 didn’t install in the printer box: %2").arg(name, detail);
    if (code == QLatin1String("busy")) return Installer::tr("The printer box is busy with something else. Try again in a minute.");
    if (code == QLatin1String("missing")) return Installer::tr("The printer box isn’t part of this copy of Zirah.");
    return Installer::tr("The printer box couldn’t be made ready: %1").arg(detail.isEmpty() ? code : detail);
}
}   // namespace

void Installer::lookUpPrintBox()
{
    QFile f(QString::fromLatin1(printbox::kRecord));
    const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.read(4 * 1024 * 1024)).object() : QJsonObject();
    const bool here = o.contains(QStringLiteral("made"));
    // Not here yet: the plain Debian 13 image and its printing service, measured 28 Dec 2026 (MB)
    const bool arm = QSysInfo::currentCpuArchitecture() == QLatin1String("arm64");
    const bool scanner = m_info.value(QStringLiteral("needs")).toStringList().contains(QStringLiteral("scanner"));
    const double getting = here ? 0 : (arm ? (scanner ? 153 : 124) : (scanner ? 158 : 127)) * 1e6;
    m_box = {{"system", "printer"}, {"title", tr("printer box")}, {"os", tr("Debian 13")}, {"letter", "P"}, {"hue", "#0F766E"},
             {"here", here}, {"size", getting}, {"sizeText", here ? QString() : niceSize(getting)},
             {"drivers", o.value(QStringLiteral("drivers")).toArray().size()}, {"printers", o.value(QStringLiteral("printers")).toArray().size()},
             {"chip", arm ? tr("ARM") : tr("Intel/AMD")}};
    const QString made = o.value(QStringLiteral("made")).toString();
    if (!made.isEmpty()) m_box.insert(QStringLiteral("madeText"), QLocale().toString(QDateTime::fromString(made.left(19), Qt::ISODate).date(), QStringLiteral("d MMM")));
    if (o.contains(QStringLiteral("sizeBytes"))) m_box.insert(QStringLiteral("boxSizeText"), niceSize(o.value(QStringLiteral("sizeBytes")).toDouble()));
    emit changed();
}

void Installer::printBoxInstall()
{
    const QString name = m_info.value(QStringLiteral("name")).toString();
    const bool making = !m_box.value(QStringLiteral("here")).toBool();
    m_making = making;
    m_waitingForPassword = true;
    m_printDone.clear();
    m_doneApps.clear();
    m_doneCommands.clear();
    m_stages = {QVariantMap{{"key", "image"}, {"label", tr("Debian 13")}, {"sub", m_box.value(QStringLiteral("sizeText")).toString()}, {"state", "wait"}},
                QVariantMap{{"key", "walls"}, {"label", tr("Printing service")}, {"sub", tr("Its own CUPS")}, {"state", "wait"}},
                QVariantMap{{"key", "package"}, {"label", name}, {"sub", QString()}, {"state", "wait"}},
                QVariantMap{{"key", "apps"}, {"label", tr("Your printers")}, {"sub", tr("Printers & Scanners")}, {"state", "wait"}}};
    m_progress = tr("Waiting for an administrator’s password…");
    m_fraction = -1;
    m_timeLeft.clear();
    m_clock.start();
    setState(QStringLiteral("busy"));
    QFile *file = new QFile(m_path, this);
    if (!file->open(QIODevice::ReadOnly)) {
        delete file;
        finished(false, printBoxWords(QStringLiteral("damaged"), {}, name));
        return;
    }
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(QString::fromLatin1(printbox::kService), QString::fromLatin1(printbox::kPath), QString::fromLatin1(printbox::kInterface),
                QStringLiteral("Progress"), this, SLOT(printBoxProgress(QString,QString)));
    QDBusMessage call = QDBusMessage::createMethodCall(QString::fromLatin1(printbox::kService), QString::fromLatin1(printbox::kPath),
                                                       QString::fromLatin1(printbox::kInterface), QStringLiteral("Install"));
    call << QVariant::fromValue(QDBusUnixFileDescriptor(file->handle())) << name;
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(call, 60000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, file, name] {
        w->deleteLater();
        file->deleteLater();
        const QDBusPendingReply<QString> r = *w;
        if (r.isError()) {
            const bool missing = r.error().type() == QDBusError::ServiceUnknown;
            finished(false, missing ? printBoxWords(QStringLiteral("missing"), {}, name)
                         : r.error().type() == QDBusError::LimitsExceeded ? printBoxWords(QStringLiteral("busy"), {}, name)
                                                                           : printBoxWords(QStringLiteral("box"), r.error().message(), name));
            return;
        }
        m_printJob = r.value();
    });
}

void Installer::printBoxProgress(const QString &job, const QString &line)
{
    if (job.isEmpty() || job != m_printJob || m_state != QStringLiteral("busy")) return;
    const QVariantMap e = QJsonDocument::fromJson(line.toUtf8()).object().toVariantMap();
    const QString name = m_info.value(QStringLiteral("name")).toString();
    m_waitingForPassword = false;
    if (e.contains(QStringLiteral("error"))) {
        m_printJob.clear();
        finished(false, printBoxWords(e.value(QStringLiteral("error")).toString(), e.value(QStringLiteral("detail")).toString(), name));
        return;
    }
    if (e.value(QStringLiteral("done")).toBool()) {
        m_printJob.clear();
        m_printDone = e;
        for (const char *k : {"image", "walls", "package", "apps"}) setStage(QLatin1String(k), QStringLiteral("done"));
        m_fraction = 1;
        finished(true, {});
        return;
    }
    // The worker's stages, as the window's four steps
    const QString stage = e.value(QStringLiteral("stage")).toString();
    const double p = e.value(QStringLiteral("progress"), -1).toDouble();
    static const QHash<QString, QString> step{{"check", "image"}, {"image", "image"}, {"box", "image"}, {"lists", "walls"}, {"fetch", "walls"},
                                              {"install", "walls"}, {"driver", "package"}, {"models", "package"}, {"printers", "apps"}};
    const QString key = step.value(stage);
    if (key.isEmpty()) return;
    setStage(key, QStringLiteral("now"));
    m_progress = stage == QLatin1String("check") ? tr("Looking at %1…").arg(name)
               : stage == QLatin1String("image") ? tr("Downloading Debian 13 for the printer box…")
               : stage == QLatin1String("box") ? (m_making ? tr("Making the printer box…") : tr("Starting the printer box…"))
               : stage == QLatin1String("lists") ? tr("Looking for Debian’s newest packages…")
               : stage == QLatin1String("fetch") ? tr("Downloading the printing service and what %1 needs…").arg(name)
               : stage == QLatin1String("install") ? tr("Setting up the printing service in the box…")
               : stage == QLatin1String("driver") ? tr("Installing %1 in the box…").arg(name)
               : stage == QLatin1String("models") ? tr("Finding the printers it knows…")
               : tr("Adding the printers that are plugged in…");
    static const QHash<QString, QPair<double, double>> making{{"check", {0, 0.02}}, {"image", {0.02, 0.4}}, {"box", {0.4, 0.45}}, {"lists", {0.45, 0.5}},
                                                              {"fetch", {0.5, 0.72}}, {"install", {0.72, 0.85}}, {"driver", {0.85, 0.95}},
                                                              {"models", {0.95, 0.97}}, {"printers", {0.97, 1}}};
    static const QHash<QString, QPair<double, double>> here{{"check", {0, 0.05}}, {"box", {0.05, 0.1}}, {"lists", {0.1, 0.25}}, {"fetch", {0.25, 0.5}},
                                                            {"install", {0.5, 0.6}}, {"driver", {0.6, 0.9}}, {"models", {0.9, 0.95}}, {"printers", {0.95, 1}}};
    const auto span = (m_making ? making : here).value(stage, {0, 0});
    if (p >= 0) m_fraction = qMax(m_fraction, span.first + (span.second - span.first) * p);
    if (m_fraction > 0.08 && m_clock.elapsed() > 8000) {
        const double left = m_clock.elapsed() * (1 - m_fraction) / m_fraction / 1000.0;
        const int minutes = qMax(1, int(left / 60 + 0.5));
        m_timeLeft = left < 50 ? tr("Less than a minute left.") : minutes == 1 ? tr("About a minute left.") : tr("About %1 minutes left.").arg(minutes);
    }
    emit changed();
}

bool Installer::openApp()
{
    if (!m_windowsId.isEmpty()) return openWindowsApp(0);
    if (m_info.value(QStringLiteral("box")).toString() == QStringLiteral("printer")) {
        const bool ok = startDesktopApp(QStringLiteral("org.zirah.ControlPanel"), {QStringLiteral("--page"), QStringLiteral("printers")});
        if (ok) QCoreApplication::quit();
        return ok;
    }
    const QString id = m_doneApps.isEmpty() ? QString() : m_doneApps.first().toMap().value(QStringLiteral("id")).toString();
    if (id.isEmpty()) return false;
    return startDesktopApp(id);
}

// ---- "Check for viruses" (src/viruscheck/CONTRACT.md) --------------------------------------
// A program that came from the internet is compared with the list of known viruses while its
// window is already there: the list first (at most a day old; without the internet the one
// that's here), then the file, in the sealed checker. What can be chosen stays open meanwhile,
// but installing it waits for the answer. Nothing here when the checker isn't on this computer,
// or Security Center › Viruses says not to.
void Installer::checkForViruses()
{
    namespace v = zirah::viruses;
    if (!v::engineHere() || !v::Settings::load().programs || !zirah::once::originOf(m_path).known()) return;
    m_virus = {{"state", "checking"}, {"title", tr("Checking it for viruses…")}, {"text", tr("On this computer only")}};
    m_viruses = new v::Service(this);
    m_checker = new v::Checker(this);
    connect(m_checker, &v::Checker::finished, this, &Installer::virusChecked);
    const auto go = [this, begun = std::make_shared<bool>(false)] {
        if (std::exchange(*begun, true)) return;      // once: whichever of the three below comes first
        m_checker->start({m_path});
    };
    connect(m_viruses, &v::Service::changed, this, [this, go] {
        if (m_virus.value("asked").toBool() && !m_viruses->info().value("fetching").toBool()) go();
    });
    m_viruses->fetch(false, [this, go](const QString &answer) {
        if (answer == QLatin1String("started") || answer == QLatin1String("busy")) m_virus.insert("asked", true);
        else go();
    });
    QTimer::singleShot(15000, this, go);          // a slow connection: the list that's here
}

void Installer::virusChecked()
{
    const zirah::viruses::Progress p = m_checker->progress();
    const QString waiting = std::exchange(m_waitingFor, QString());
    if (!p.known.isEmpty()) {
        m_known = p.known.first();
        const zirah::viruses::Threat t = zirah::viruses::threat(m_known.virus);
        m_virus = {{"state", "found"}, {"name", m_known.virus}, {"system", t.system}, {"does", t.does}, {"test", t.test}, {"file", m_known.name()}};
    } else if (p.letThrough > 0) {
        m_virus = {{"state", "none"}, {"title", tr("On the list of known viruses, but let through")}, {"text", tr("You put it back yourself.")}};
    } else if (p.phase == QLatin1String("done") && p.skippedCount == 0) {
        m_virus = {{"state", "none"}, {"title", tr("Checked just now: no known virus")}, {"text", tr("A brand-new one wouldn’t be on the list yet.")}};
    } else {
        m_virus = {{"state", "not"}, {"title", tr("Not checked for viruses")},
                   {"text", p.error == QLatin1String("memory") ? tr("There isn’t enough memory for it right now.") : p.error == QLatin1String("busy") ? tr("Other checks are still going on.")
                            : p.skippedCount > 0 ? tr("The checker couldn’t look into it.") : tr("The checker didn’t answer.")}};
    }
    if (p.filesDone > 0) {
        zirah::viruses::Check c;
        c.what = QStringLiteral("program");
        c.name = QFileInfo(m_path).fileName();
        c.path = m_path;
        c.when = QDateTime::currentSecsSinceEpoch() - p.seconds;
        c.files = p.filesDone;
        c.bytes = p.bytesDone;
        c.seconds = p.seconds;
        c.known = int(p.known.size());
        c.skipped = int(p.skippedCount);
        c.through = int(p.letThrough);
        zirah::viruses::remember(c);
        m_virus.insert("when", c.when);
    }
    const bool asking = m_state == QStringLiteral("package") || m_state == QStringLiteral("store") || m_state == QStringLiteral("ask") || m_state == QStringLiteral("cant");
    if (!p.known.isEmpty() && asking) {
        setState(QStringLiteral("virus"));
        return;
    }
    emit changed();
    // What the person picked goes on, not what the card suggests
    if (waiting.isEmpty()) return;
    if (m_info.value(QStringLiteral("kind")).toString() == QStringLiteral("windows")) runWindows(waiting);
    else install();
}

bool Installer::waitForCheck(const QString &what)
{
    if (m_virus.value("state").toString() != QLatin1String("checking")) return false;
    m_waitingFor = what;
    m_virus.insert("waiting", true);
    emit changed();
    return true;
}

void Installer::lockAway()
{
    if (m_state != QStringLiteral("virus") || m_virus.value("busy").toBool()) return;
    if (!m_viruses) {                          // (pictures)
        setState(QStringLiteral("away"));
        return;
    }
    m_virus.insert("busy", true);
    m_error.clear();
    emit changed();
    m_viruses->lockAway({m_known}, [this](int done, const QString &why) {
        m_virus.insert("busy", false);
        if (done < 1) {
            setState(QStringLiteral("virus"), why);
            return;
        }
        for (zirah::viruses::Check c : zirah::viruses::lastChecks())
            if (c.when == m_virus.value("when").toLongLong() && c.path == m_path) {
                c.away = 1;
                zirah::viruses::remember(c);
                break;
            }
        setState(QStringLiteral("away"));
    });
}

void Installer::openVirusOnce()
{
    if (m_state == QStringLiteral("virus") && !m_virus.value("busy").toBool()) openOnce();
}

// ---- Windows programs ------------------------------------------------------------------
// What the card offers, and which first: installers install, portable programs
// are kept, batch files run once (what came from the internet: just this once first,
// when Security Center says to ask); a shortcut opens the program it points to
// when that's installed here (or next to it)
void Installer::addWindowsChoices()
{
    if (m_info.value(QStringLiteral("kind")).toString() != QStringLiteral("windows")) return;
    QVariantMap w = m_info.value(QStringLiteral("windows")).toMap();
    const QString kind = w.value(QStringLiteral("kind")).toString(), installer = w.value(QStringLiteral("installer")).toString();
    QStringList choices;
    QString choice;
    if (kind == QStringLiteral("lnk")) {
        if (!m_shortcutApp.isEmpty()) choices = {QStringLiteral("run")};
        else if (!m_runPath.isEmpty()) choices = {QStringLiteral("start")};   // (it needs the files beside it)
        w.insert(QStringLiteral("shortcutApp"), m_shortcutApp);
        w.insert(QStringLiteral("shortcutLocal"), m_runPath);
    } else if (kind == QStringLiteral("bat")) {
        choices = {QStringLiteral("once")};
    } else if (isInstallerEngine(installer)) {
        choices = {QStringLiteral("install"), QStringLiteral("once")};
    } else if (installer == QStringLiteral("7zip")) {
        choices = {QStringLiteral("install"), QStringLiteral("once")};
    } else if (installer == QStringLiteral("portable")) {
        choices = {QStringLiteral("keep"), QStringLiteral("once")};
    } else if (kind == QStringLiteral("exe")) {
        choices = {QStringLiteral("install"), QStringLiteral("keep"), QStringLiteral("once")};
        choice = w.value(QStringLiteral("setupLike")).toBool() ? QStringLiteral("install") : QStringLiteral("keep");
    }
    if (!m_onceOffered) choices.removeAll(QStringLiteral("once"));
    if (m_onceSuggested && choices.contains(QStringLiteral("once"))) choice = QStringLiteral("once");
    if (choice.isEmpty() && !choices.isEmpty()) choice = choices.first();
    w.insert(QStringLiteral("choices"), choices);
    w.insert(QStringLiteral("choice"), choice);
    m_info.insert(QStringLiteral("windows"), w);
}

// A shortcut from a Windows computer: is its program here? Installed as a Windows app
// (zirah-windows list, by the program's path), or beside it (a relative target)
void Installer::lookUpShortcut()
{
    const QVariantMap sc = m_info.value(QStringLiteral("windows")).toMap().value(QStringLiteral("shortcut")).toMap();
    const QString target = sc.value(QStringLiteral("target")).toString();
    // Beside it: "..\Game\Game.exe" on the same drive or stick
    QString rel = sc.value(QStringLiteral("relativePath")).toString();
    if (rel.isEmpty() || rel.contains(u':') || rel.startsWith(QStringLiteral("\\\\"))) rel.clear();
    QString local = rel.isEmpty() ? QString() : QDir::cleanPath(QFileInfo(m_path).absolutePath() + u'/' + QString(rel).replace(u'\\', u'/'));
    if (!local.isEmpty() && (!QFileInfo(local).isFile() || zirah::windowsProgramKind(local) != QStringLiteral("exe"))) local.clear();
    m_runPath = local;
    m_runArgs = QProcess::splitCommand(sc.value(QStringLiteral("arguments")).toString());
    addWindowsChoices();
    if (target.isEmpty() || !QFileInfo(QString::fromLatin1(kWindows)).isExecutable()) return;
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, target] {
        p->deleteLater();
        const QJsonArray apps = QJsonDocument::fromJson(p->readAllStandardOutput()).object().value(QStringLiteral("apps")).toArray();
        auto norm = [](QString s) { return s.replace(u'/', u'\\').toLower().trimmed(); };
        for (const QJsonValue &a : apps) {
            const QJsonObject app = a.toObject();
            for (const QJsonValue &pr : app.value(QStringLiteral("programs")).toArray()) {
                const QJsonObject program = pr.toObject();
                if (norm(program.value(QStringLiteral("exe")).toString()) != norm(target)) continue;
                m_shortcutApp = {{QStringLiteral("id"), app.value(QStringLiteral("id")).toString()},
                                 {QStringLiteral("n"), program.value(QStringLiteral("n")).toInt()},
                                 {QStringLiteral("name"), program.value(QStringLiteral("name")).toString()}};
                addWindowsChoices();
                emit changed();
                return;
            }
        }
    });
    p->start(QString::fromLatin1(kWindows), {QStringLiteral("list")});
}

// Starts zirah-windows as Zirah's launcher starts apps (a user service in app.slice,
// src/open/launch.cpp), so the program outlives this window
bool Installer::launchWindows(const QStringList &args, const QString &unitHint)
{
    const QString name = m_info.value(QStringLiteral("name")).toString();
    const QString why = zirahopen::startApp(QStringList{QString::fromLatin1(kWindows)} + args, unitHint, name, QDir::homePath(), zirah::launchToken());
    return why.isEmpty();
}

void Installer::runWindows(const QString &action)
{
    if (m_info.value(QStringLiteral("kind")).toString() != QStringLiteral("windows") || m_process || !lentOff().isEmpty()) return;
    if (m_state != QStringLiteral("package") && m_state != QStringLiteral("store")) return;
    if (!m_info.value(QStringLiteral("checked")).toBool() || !m_info.value(QStringLiteral("canInstall")).toBool()) return;
    const QVariantMap w = m_info.value(QStringLiteral("windows")).toMap();
    if (!w.value(QStringLiteral("choices")).toStringList().contains(action)) return;
    const QString name = m_info.value(QStringLiteral("name")).toString();
    m_error.clear();
    m_failCode.clear();
    if (action == QStringLiteral("once")) return openOnce();
    if (action == QStringLiteral("run")) {   // a shortcut to an app installed here
        const QString id = m_shortcutApp.value(QStringLiteral("id")).toString();
        static const QRegularExpression valid(QStringLiteral("^[a-z0-9-]{1,40}$"));
        if (!valid.match(id).hasMatch()) return;
        const QString n = QString::number(m_shortcutApp.value(QStringLiteral("n")).toInt());
        if (launchWindows({QStringLiteral("run"), id, QStringLiteral("--program"), n}, QStringLiteral("zirah-windows-%1-%2").arg(id, n)))
            QCoreApplication::quit();
        else setState(m_state, tr("%1 didn’t start.").arg(m_shortcutApp.value(QStringLiteral("name")).toString()));
        return;
    }
    if (!QFileInfo(QString::fromLatin1(kWindows)).isExecutable()) {
        m_failCode = QStringLiteral("runtime");
        setState(QStringLiteral("cant"), windowsWords(m_failCode, {}));
        return;
    }
    if (waitForCheck(action)) return;
    m_windowsAction = action;
    m_once = action == QStringLiteral("start");
    m_windowsReady = false;
    m_hidden = false;
    m_making = false;
    m_waitingForPassword = false;
    m_doneApps.clear();
    m_windowsId.clear();
    m_progress = tr("Starting…");
    m_fraction = -1;
    m_timeLeft.clear();
    m_output.clear();
    m_clock.start();
    m_stages = {QVariantMap{{"key", "first"}, {"label", tr("Windows apps")}, {"sub", tr("Only the first time")}, {"state", "wait"}}};
    if (!m_once)
        m_stages += QVariantList{QVariantMap{{"key", "drive"}, {"label", tr("Its drive")}, {"sub", tr("Its own C: drive")}, {"state", "wait"}},
                                 QVariantMap{{"key", "running"}, {"label", action == QStringLiteral("install") ? tr("Its installer") : name},
                                             {"sub", action == QStringLiteral("install") ? tr("Finish it in its window") : tr("Copied to its drive")}, {"state", "wait"}},
                                 QVariantMap{{"key", "apps"}, {"label", tr("Into Apps")}, {"sub", tr("Search and the dock")}, {"state", "wait"}}};
    setState(QStringLiteral("busy"));
    // Install and keep ask for the password themselves (polkit); a shortcut's program first makes
    // sure the account's Windows drive is ready (the first time), then starts it apart
    QStringList args;
    if (m_once) {
        args = {QStringLiteral("prepare")};
    } else {
        const QString sha = m_info.value(QStringLiteral("sha256")).toString();
        args = {action, m_path, QStringLiteral("--sha256"), sha};
    }
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::SeparateChannels);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &Installer::readBoxOutput);
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        readBoxOutput();
        const QString err = QString::fromUtf8(m_process->readAllStandardError()).trimmed();
        m_process->deleteLater();
        m_process = nullptr;
        if (m_state != QStringLiteral("busy")) return;   // a line said how it ended
        if (status == QProcess::NormalExit && code == 0 && m_once && m_windowsReady) return;
        windowsFailed(QStringLiteral("failed"), err.isEmpty() ? tr("Nothing was added (error %1).").arg(code) : err.section(u'\n', -1));
    });
    m_process->start(QString::fromLatin1(kWindows), args);
}

void Installer::windowsFailed(const QString &code, const QString &message)
{
    m_slowInstaller.stop();
    m_installerSlow = false;
    // Stopped here: nothing was added, and that's all there is to say
    if (m_installerStopped && code == QStringLiteral("cancelled")) {
        m_installerStopped = false;
        m_failCode = code;
        m_windowsAction.clear();
        m_once = false;
        finished(false, tr("Its installer was stopped. Nothing was added."));
        return;
    }
    m_failCode = code;
    m_windowsAction.clear();
    m_once = false;
    finished(false, windowsWords(code, message));
}

void Installer::windowsEvent(const QVariantMap &e)
{
    const QString name = m_info.value(QStringLiteral("name")).toString();
    const bool install = m_windowsAction == QStringLiteral("install");
    if (e.contains(QStringLiteral("error"))) {
        windowsFailed(e.value(QStringLiteral("code")).toString(), e.value(QStringLiteral("error")).toString());
        return;
    }
    if (e.value(QStringLiteral("done")).toBool()) {
        if (m_once) {
            // The drive is ready: the program starts apart from this window, which goes
            m_windowsReady = true;
            QStringList args{QStringLiteral("open"), m_runPath.isEmpty() ? m_path : m_runPath};
            if (!m_runPath.isEmpty()) args += m_runArgs;
            if (launchWindows(args, QStringLiteral("zirah-windows-once"))) {
                m_windowsAction.clear();
                QCoreApplication::quit();
            } else {
                windowsFailed(QStringLiteral("failed"), tr("%1 didn’t start.").arg(name));
            }
            return;
        }
        static const QRegularExpression valid(QStringLiteral("^[a-z0-9-]{1,40}$"));
        const QString id = e.value(QStringLiteral("id")).toString();
        m_windowsId = valid.match(id).hasMatch() ? id : QString();
        m_doneApps = e.value(QStringLiteral("apps")).toList();
        if (const QString n = e.value(QStringLiteral("name")).toString(); !n.isEmpty()) m_info.insert(QStringLiteral("name"), n);
        for (const char *k : {"first", "drive", "running", "apps"}) setStage(QLatin1String(k), QStringLiteral("done"));
        m_fraction = 1;
        finished(true, {});   // (windowsAction stays: the note says "installed" or "kept")
        return;
    }
    const QString step = e.value(QStringLiteral("step")).toString();
    const double p = e.contains(QStringLiteral("progress")) ? e.value(QStringLiteral("progress")).toDouble() : -1;
    m_waitingForPassword = step == QStringLiteral("password");
    if (step == QStringLiteral("password")) {
        m_progress = tr("Waiting for an administrator’s password…");
        m_fraction = -1;
    } else if (step == QStringLiteral("first")) {
        m_making = true;
        setStage(QStringLiteral("first"), p >= 1 ? QStringLiteral("done") : QStringLiteral("now"));
        m_progress = tr("Getting Windows apps ready (only the first time)");
        m_fraction = p < 0 ? -1 : (m_once ? p : 0.6 * p);
    } else if (step == QStringLiteral("drive")) {
        setStage(QStringLiteral("drive"), QStringLiteral("now"));
        m_progress = tr("Making its drive");
        m_fraction = m_making ? 0.62 : 0.05;
    } else if (step == QStringLiteral("running")) {
        setStage(QStringLiteral("running"), QStringLiteral("now"));
        // (its app's id, for Stop: the drive is its own until it's done)
        static const QRegularExpression validId(QStringLiteral("^[a-z0-9-]{1,40}$"));
        if (const QString id = e.value(QStringLiteral("id")).toString(); install && validId.match(id).hasMatch()) {
            m_windowsId = id;
            m_installerSlow = false;
            m_slowInstaller.start();
        }
        m_progress = install ? tr("Its installer is open: finish it there") : tr("Copying %1 to its drive").arg(name);
        m_fraction = install ? -1 : (m_making ? 0.7 : 0.3);
    } else if (step == QStringLiteral("apps")) {
        m_slowInstaller.stop();
        m_installerSlow = false;
        setStage(QStringLiteral("apps"), QStringLiteral("now"));
        m_progress = tr("Adding it to Applications");
        m_fraction = 0.95;
    }
    emit changed();
}

bool Installer::openWindowsApp(int index)
{
    const QVariantMap app = m_doneApps.value(index).toMap();
    const QString desktop = app.value(QStringLiteral("id")).toString();
    // zirah-windows-<id>-<n>: the app's program number is the last part
    static const QRegularExpression entry(QStringLiteral("^zirah-windows-([a-z0-9-]{1,40})-(\\d{1,3})(\\.desktop)?$"));
    const auto m = entry.match(desktop);
    if (m_windowsId.isEmpty() || !m.hasMatch()) return false;
    const QString n = m.captured(2);
    const QString name = app.value(QStringLiteral("name")).toString();
    return zirahopen::startApp({QString::fromLatin1(kWindows), QStringLiteral("run"), m_windowsId, QStringLiteral("--program"), n},
                                desktop, name.isEmpty() ? m_info.value(QStringLiteral("name")).toString() : name, QDir::homePath(),
                                zirah::launchToken())
        .isEmpty();
}

void Installer::stopInstaller()
{
    static const QRegularExpression validId(QStringLiteral("^[a-z0-9-]{1,40}$"));
    if (!m_installerSlow || !validId.match(m_windowsId).hasMatch()) return;
    m_installerStopped = true;
    m_installerSlow = false;
    m_progress = tr("Stopping its installer…");
    emit changed();
    // Its walls come down; the install then ends with "cancelled" and leaves nothing
    QProcess::startDetached(QString::fromLatin1(kWindows), {QStringLiteral("stop"), m_windowsId});
}

// ---- A part of Windows (zirah-windows' card) ---------------------------------------------
// zirah-windows starts this window with the part's facts when a Windows program needs a
// part the account hasn't got (src/windows/parts.h). The window only asks and shows: it
// says "get" or "stop" on its output, and hears how far the fetching is on its input
// (zirah-windows' `part get` lines). It ends with 0 once the part is there, 3 for Not now.

void Installer::startPart()
{
    m_part = QJsonDocument::fromJson(s_part.toUtf8()).object().toVariantMap();
    m_state = QStringLiteral("part");
    m_partStage = QStringLiteral("ask");
    const QString icon = m_part.value(QStringLiteral("icon")).toString();
    m_info = {{"name", m_part.value(QStringLiteral("for")).toString()},
              {"kind", "windows"},
              {"checked", true},
              {"icon", icon.startsWith(u'/') && QFileInfo(icon).isFile() ? QUrl::fromLocalFile(icon).toString() : QString()}};
    auto *in = new QSocketNotifier(STDIN_FILENO, QSocketNotifier::Read, this);
    connect(in, &QSocketNotifier::activated, this, [this, in] {
        char buf[4096];
        const ssize_t n = ::read(STDIN_FILENO, buf, sizeof buf);
        if (n <= 0) {
            in->setEnabled(false);
            if (m_partStage != QStringLiteral("done")) QCoreApplication::exit(1);   // zirah-windows went
            return;
        }
        m_partIn.append(buf, n);
        int nl;
        while ((nl = m_partIn.indexOf('\n')) >= 0) {
            const QByteArray line = m_partIn.left(nl);
            m_partIn.remove(0, nl + 1);
            partLine(QJsonDocument::fromJson(line).object());
        }
    });
}

void Installer::partLine(const QJsonObject &o)
{
    if (o.isEmpty()) return;
    if (o.contains(QStringLiteral("error"))) {
        // Stopped by the person: back to the question, with nothing to say
        const bool stopped = o.value(QStringLiteral("code")).toString() == QStringLiteral("stopped");
        m_error = stopped ? QString() : o.value(QStringLiteral("error")).toString();
        m_partStage = stopped ? QStringLiteral("ask") : QStringLiteral("error");
        m_fraction = -1;
        m_timeLeft.clear();
    } else if (o.value(QStringLiteral("done")).toBool()) {
        m_partStage = QStringLiteral("done");
        m_fraction = 1;
        m_timeLeft.clear();
        m_progress = tr("Ready. %1 opens now.").arg(m_info.value(QStringLiteral("name")).toString());
        QTimer::singleShot(1500, qApp, [] { QCoreApplication::exit(0); });
    } else if (o.value(QStringLiteral("step")).toString() == QStringLiteral("download")) {
        m_partStage = QStringLiteral("getting");
        const double got = o.value(QStringLiteral("got")).toDouble(), size = o.value(QStringLiteral("size")).toDouble();
        m_fraction = size > 0 ? std::clamp(got / size, 0.0, 1.0) : -1;
        m_progress = got > 0 ? tr("%1 of %2").arg(niceSize(got), niceSize(size)) : tr("Asking Microsoft’s website…");
        if (m_fraction > 0.03 && m_clock.elapsed() > 6000) {
            const double left = m_clock.elapsed() * (1 - m_fraction) / m_fraction / 1000.0;
            const int minutes = qMax(1, int(left / 60 + 0.5));
            m_timeLeft = left < 50 ? tr("Less than a minute left.") : minutes == 1 ? tr("About a minute left.") : tr("About %1 minutes left.").arg(minutes);
        }
    } else if (o.value(QStringLiteral("step")).toString() == QStringLiteral("unpack")) {
        m_partStage = QStringLiteral("unpack");
        m_fraction = -1;
        m_timeLeft.clear();
        m_progress = tr("Keeping the part, throwing the rest away");
    }
    emit changed();
}

void Installer::getPart()
{
    if (m_state != QStringLiteral("part") || (m_partStage != QStringLiteral("ask") && m_partStage != QStringLiteral("error"))) return;
    m_error.clear();
    m_partStage = QStringLiteral("getting");
    m_fraction = 0;
    m_progress = tr("Asking Microsoft’s website…");
    m_timeLeft.clear();
    m_clock.start();
    std::fputs("get\n", stdout);
    std::fflush(stdout);
    emit changed();
}

void Installer::stopPart()
{
    if (m_partStage != QStringLiteral("getting")) return;
    std::fputs("stop\n", stdout);
    std::fflush(stdout);
}

void Installer::closePart()
{
    if (m_partStage == QStringLiteral("done")) {
        QCoreApplication::exit(0);
        return;
    }
    if (m_partStage == QStringLiteral("getting") || m_partStage == QStringLiteral("unpack")) {
        std::fputs("stop\n", stdout);
        std::fflush(stdout);
    }
    QCoreApplication::exit(3);
}

bool Installer::openPartPage()
{
    const QUrl page(m_part.value(QStringLiteral("page")).toString());
    if (page.scheme() != QLatin1String("https") || !page.host().endsWith(QLatin1String(".microsoft.com"))) return false;
    // In the person's browser, as Zirah's launcher starts things (the Installer is confined)
    return zirahopen::startApp({QStringLiteral("/usr/bin/zirah-open"), QStringLiteral("url"), page.toString()}, QStringLiteral("zirah-open"),
                               tr("Browser"), QDir::homePath(), zirah::launchToken())
        .isEmpty();
}

// Pictures of each step without boxes (ZIRAH_INSTALLER_SAMPLE=1 --show STEP)
void Installer::sample(const QString &show)
{
    // The made-up package itself, read for its name and icon
    QVariantMap i = zirah::readPackageInfo(m_path).toMap();
    i.insert(QStringLiteral("checked"), true);
    i.insert(QStringLiteral("canInstall"), show != QStringLiteral("cant"));
    i.insert(QStringLiteral("forMe"), true);
    const QString kind = i.value(QStringLiteral("kind")).toString();
    if (show == QStringLiteral("cant")) {
        i.insert(QStringLiteral("needs"), QStringList{QStringLiteral("kernel"), QStringLiteral("service")});
        i.insert(QStringLiteral("needsWhat"), QStringLiteral("vpn"));
        i.insert(QStringLiteral("reason"), tr("It adds its own driver for the system’s core, and a service that runs as the administrator. "
                                               "Zirah’s system is sealed, so nothing can be added to it, and a Linux box can’t hold a driver."));
    }
    m_info = i;
    m_checked = m_storeLooked = true;
    // Where it came from: the file's own marks, or (locked, or none) a made-up one
    m_origin = originOf(m_path);
    if (show == QStringLiteral("locked"))
        m_origin = {{"known", true}, {"locked", true}, {"site", "example.com"},
                    {"line", downloadedLine(QStringLiteral("example.com"), QDateTime::currentDateTimeUtc(), QStringLiteral("Orbit Browser"))}};
    if (show == QStringLiteral("store"))
        m_store = {{"id", "com.example.OrbitBrowser"}, {"name", i.value(QStringLiteral("name"))}, {"developer", "Orbit Software"}, {"summary", ""}, {"icon", ""}};
    if (show == QStringLiteral("virus") || show == QStringLiteral("away"))
        m_virus = {{"state", "found"}, {"name", "Win.Trojan.MadeUp-2"}, {"system", zirah::viruses::threat(QStringLiteral("Win.Trojan.MadeUp-2")).system},
                   {"does", zirah::viruses::threat(QStringLiteral("Win.Trojan.MadeUp-2")).does}, {"file", QFileInfo(m_path).fileName()}};
    else if (qEnvironmentVariable("ZIRAH_INSTALLER_SAMPLE") == QLatin1String("checked"))
        m_virus = {{"state", "none"}, {"title", tr("Checked just now: no known virus")}, {"text", tr("A brand-new one wouldn’t be on the list yet.")}};
    m_box = boxFor(kind == QStringLiteral("rpm") ? QStringLiteral("fedora") : QStringLiteral("debian"));
    const bool fedoraNew = kind == QStringLiteral("rpm") && show == QStringLiteral("ask");
    m_box.insert(QStringLiteral("here"), !fedoraNew);
    m_box.insert(QStringLiteral("sizeText"), fedoraNew ? QStringLiteral("312 MB") : QStringLiteral("121 MB"));
    m_box.insert(QStringLiteral("madeText"), QStringLiteral("3 Dec"));
    m_box.insert(QStringLiteral("apps"), 3);
    m_box.insert(QStringLiteral("debianApps"), 3);
    m_box.insert(QStringLiteral("debianHere"), true);
    m_box.insert(QStringLiteral("debianMade"), QStringLiteral("3 Dec"));
    m_state = show == QStringLiteral("making") || show == QStringLiteral("busy") ? QStringLiteral("busy") : show;
    if (m_state == QStringLiteral("busy")) {
        const QString os = m_box.value(QStringLiteral("os")).toString();
        m_making = show == QStringLiteral("making");
        m_stages = {QVariantMap{{"key", "image"}, {"label", os}, {"sub", tr("121 MB · done")}, {"state", "done"}},
                    QVariantMap{{"key", "walls"}, {"label", tr("The walls")}, {"sub", tr("Folders, windows, sound")}, {"state", m_making ? "now" : "done"}},
                    QVariantMap{{"key", "package"}, {"label", i.value(QStringLiteral("name"))}, {"sub", tr("And %1 parts it needs").arg(31)}, {"state", m_making ? "wait" : "now"}},
                    QVariantMap{{"key", "apps"}, {"label", tr("Into Apps")}, {"sub", tr("Search and the dock")}, {"state", "wait"}}};
        m_progress = m_making ? tr("Setting up the box: your visible folders, windows, sound") : tr("Installing libfoo3");
        m_fraction = m_making ? 0.46 : 0.62;
        m_timeLeft = tr("About %1 minutes left.").arg(2);
    }
    if (m_state == QStringLiteral("done"))
        m_doneApps = {QVariantMap{{"id", "zirah-box-debian-apps-sample"}, {"name", i.value(QStringLiteral("name"))}}};
    if (kind == QStringLiteral("windows")) sampleWindows(show);
}

// The same for a Windows program (any .exe or .msi: its own name and icon, made-up steps)
void Installer::sampleWindows(const QString &show)
{
    const QString name = m_info.value(QStringLiteral("name")).toString();
    m_box = {{"system", "windows"}};
    if (m_state == QStringLiteral("ask")) m_state = QStringLiteral("package");   // its card is the question
    QVariantMap w = m_info.value(QStringLiteral("windows")).toMap();
    QVariantMap sig = w.value(QStringLiteral("signed")).toMap();
    if (sig.value(QStringLiteral("state")).toString() == QStringLiteral("unknown")) {
        sig.insert(QStringLiteral("state"), QStringLiteral("good"));
        sig.insert(QStringLiteral("signer"), m_info.value(QStringLiteral("publisher")).toString());
    }
    w.insert(QStringLiteral("signed"), sig);
    m_info.insert(QStringLiteral("windows"), w);
    if (show == QStringLiteral("cant")) {
        m_info.insert(QStringLiteral("reason"), tr("This is a driver for Windows itself. Windows apps on Zirah run programs, not drivers. "
                                                   "Zirah may already support this hardware: see Control Panel › Hardware."));
        m_info.insert(QStringLiteral("needsWhat"), QStringLiteral("drivers"));
        w.insert(QStringLiteral("refusal"), QStringLiteral("driver"));
        m_info.insert(QStringLiteral("windows"), w);
    }
    addWindowsChoices();
    const QString choice = m_info.value(QStringLiteral("windows")).toMap().value(QStringLiteral("choice")).toString();
    if (m_state == QStringLiteral("busy")) {
        m_windowsAction = choice.isEmpty() ? QStringLiteral("install") : choice;
        m_once = m_windowsAction == QStringLiteral("start");
        const bool install = m_windowsAction == QStringLiteral("install");
        m_stages = {QVariantMap{{"key", "first"}, {"label", tr("Windows apps")}, {"sub", tr("Only the first time")}, {"state", m_making ? "now" : "done"}},
                    QVariantMap{{"key", "drive"}, {"label", tr("Its drive")}, {"sub", tr("Its own C: drive")}, {"state", m_making ? "wait" : "done"}},
                    QVariantMap{{"key", "running"}, {"label", install ? tr("Its installer") : name},
                                {"sub", install ? tr("Finish it in its window") : tr("Copied to its drive")}, {"state", m_making ? "wait" : "now"}},
                    QVariantMap{{"key", "apps"}, {"label", tr("Into Apps")}, {"sub", tr("Search and the dock")}, {"state", "wait"}}};
        m_progress = m_making ? tr("Getting Windows apps ready (only the first time)")
                   : install ? tr("Its installer is open: finish it there") : tr("Copying %1 to its drive").arg(name);
        m_fraction = m_making ? 0.36 : install ? -1 : 0.4;
        m_timeLeft.clear();
    }
    if (m_state == QStringLiteral("done")) {
        m_windowsId = QStringLiteral("sample-3f9a");
        m_doneApps = {QVariantMap{{"id", "zirah-windows-sample-3f9a-0"}, {"name", name}, {"icon", QString()}}};
    }
}
