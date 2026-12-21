#include "updatesinfo.h"
#include "drivemounts.h"
#include "passwordwait.h"
#include "sysfacts.h"

#include <QDateTime>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStorageInfo>

#include <algorithm>

namespace {
const QString kService = QStringLiteral("org.zirah.Updates");
const QString kPath = QStringLiteral("/org/zirah/Updates");
const QString kInterface = QStringLiteral("org.zirah.Updates1");

// What this page remembers: ~/.local/state/zirah/updates-page.json
QString pageStatePath()
{
    return qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + QStringLiteral("/.local/state")) + QStringLiteral("/zirah/updates-page.json");
}

QJsonObject readPageState()
{
    QFile f(pageStatePath());
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

void writePageState(const QJsonObject &o)
{
    const QString path = pageStatePath();
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

// The service's errors, in plain words (its own messages already are)
QString plainError(const QDBusMessage &r)
{
    const QString name = r.errorName();
    if (name == QLatin1String("org.freedesktop.DBus.Error.AccessDenied") || name.startsWith(QLatin1String("org.freedesktop.PolicyKit1.Error")))
        return UpdatesInfo::tr("That needs an administrator’s password.");
    if (name == QLatin1String("org.freedesktop.DBus.Error.ServiceUnknown") || name == QLatin1String("org.freedesktop.DBus.Error.NameHasNoOwner"))
        return UpdatesInfo::tr("Zirah’s update service isn’t running.");
    if (name == QLatin1String("org.freedesktop.DBus.Error.NoReply") || name == QLatin1String("org.freedesktop.DBus.Error.Timeout"))
        return UpdatesInfo::tr("The update service didn’t answer.");
    const QString msg = r.errorMessage().trimmed();
    return msg.isEmpty() ? UpdatesInfo::tr("That didn’t work.") : msg;
}
}   // namespace

UpdatesInfo::UpdatesInfo(QObject *parent) : QObject(parent)
{
    m_dismissedWentBack = readPageState().value(QStringLiteral("dismissedWentBack")).toString();
    // Pictures of states a test computer can't easily reach (an update held
    // for its add-ons): ZIRAH_UPDATES_SAMPLE=<file.json>, Status() as JSON
    if (const QString sample = qEnvironmentVariable("ZIRAH_UPDATES_SAMPLE"); !sample.isEmpty()) {
        QFile f(sample);
        if (f.open(QIODevice::ReadOnly)) {
            m_status = QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
            m_service = m_loaded = true;
            return;
        }
    }
    m_soon.setSingleShot(true);
    m_soon.setInterval(150);
    connect(&m_soon, &QTimer::timeout, this, &UpdatesInfo::read);
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(kService, kPath, kInterface, QStringLiteral("Changed"), this, SLOT(serviceChanged()));
    // The service may come and go (it's started when asked): read it again when it's back
    auto *watcher = new QDBusServiceWatcher(kService, bus, QDBusServiceWatcher::WatchForRegistration, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, [this] { m_soon.start(); });
    read();
}

void UpdatesInfo::serviceChanged() { m_soon.start(); }

QString UpdatesInfo::built() const
{
    // scripts/build.sh writes it down in a release; a development build has
    // none (every file in an image has the same fixed time, so none can tell)
    const QDate day = zirah::osBuilt();
    return day.isValid() ? QLocale().toString(day, QStringLiteral("d MMMM yyyy")) : QString();
}

bool UpdatesInfo::encrypted() const
{
    // The device / is on, and whether it is a dm-crypt (LUKS) mapping
    QFile mounts(QStringLiteral("/proc/self/mountinfo"));
    if (!mounts.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
    QString majmin;
    // readAll, not atEnd(): /proc files report size 0, so QFile::atEnd() is true before anything is read
    for (const QByteArray &row : mounts.readAll().split('\n')) {
        const QStringList f = QString::fromUtf8(row).split(' ');
        if (f.size() > 4 && f[4] == QLatin1String("/")) { majmin = f[2]; break; }
    }
    if (majmin.isEmpty()) return false;
    const QString dev = QFileInfo(QStringLiteral("/sys/dev/block/") + majmin).canonicalFilePath();
    // A partition of a mapping, or the mapping itself
    for (QString d = dev; d.startsWith(QLatin1String("/sys/devices")); d = QFileInfo(d).path()) {
        QFile uuid(d + QStringLiteral("/dm/uuid"));
        if (uuid.open(QIODevice::ReadOnly)) return uuid.readAll().startsWith("CRYPT-");
        // Or what it's made from (slaves): a LUKS volume under it
        const QDir slaves(d + QStringLiteral("/slaves"));
        for (const QString &s : slaves.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            QFile su(QStringLiteral("/sys/class/block/") + s + QStringLiteral("/dm/uuid"));
            if (su.open(QIODevice::ReadOnly) && su.readAll().startsWith("CRYPT-")) return true;
        }
    }
    return false;
}

void UpdatesInfo::prepareRecovery()
{
    if (m_busy) return;
    m_busy = true;
    m_error.clear();
    emit changed();
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
        m_busy = false;
        if (st == QProcess::NormalExit && code == 0) {
            emit recoveryReady();
        } else if (code == 126 || code == 127) {
            m_error = tr("Recovery mode needs an administrator’s password.");
        } else {
            const QStringList lines = QString::fromUtf8(p->readAllStandardError()).trimmed().split('\n');
            m_error = lines.isEmpty() || lines.last().isEmpty() ? tr("Recovery mode couldn’t be set up.") : lines.last();
        }
        p->deleteLater();
        emit changed();
    });
    p->start(QStringLiteral("pkexec"), {QStringLiteral("/usr/libexec/zirah/zirah-settings-helper"), QStringLiteral("recovery")});
}

// ---- "Save a report" ------------------------------------------------------------------------

QVariantList UpdatesInfo::reportPlaces() const
{
    QVariantList out;
    const QList<QPair<QStandardPaths::StandardLocation, QString>> homes{
        {QStandardPaths::DocumentsLocation, tr("Documents")}, {QStandardPaths::DesktopLocation, tr("Desktop")},
        {QStandardPaths::DownloadLocation, tr("Downloads")}};
    for (const auto &[where, name] : homes) {
        const QString path = QStandardPaths::writableLocation(where);
        if (!path.isEmpty() && path != QDir::homePath() && QFileInfo(path).isDir() && QFileInfo(path).isWritable())
            out << QVariantMap{{"name", name}, {"path", path}, {"drive", false}};
    }
    // Drives plugged in (udisks2 mounts them under /run/media/<you>/ or /media/<you>/)
    for (const QStorageInfo &v : zirah::drivesBelow(zirah::driveFolders(qEnvironmentVariable("USER")))) {
        const QString root = v.rootPath();
        if (v.isReadOnly() || !QFileInfo(root).isWritable()) continue;
        out << QVariantMap{{"name", v.name().isEmpty() ? QFileInfo(root).fileName() : v.name()}, {"path", root}, {"drive", true}};
    }
    return out;
}

void UpdatesInfo::clearReport()
{
    m_reportError.clear();
    m_reportSaved.clear();
    emit changed();
}

void UpdatesInfo::saveReport(const QString &folder)
{
    if (m_reportBusy) return;
    bool known = false;
    for (const QVariant &v : reportPlaces()) known = known || v.toMap().value("path").toString() == folder;
    if (!known) { m_reportError = tr("That place can’t be written to."); emit changed(); return; }
    m_reportBusy = true;
    m_reportError.clear();
    m_reportSaved.clear();
    emit changed();
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, folder](int code, QProcess::ExitStatus st) {
        m_reportBusy = false;
        const QByteArray text = p->readAllStandardOutput();
        if (st == QProcess::NormalExit && code == 0 && !text.isEmpty()) {
            const QString name = QStringLiteral("zirah-report-%1.txt").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd-HHmm")));
            const QString path = QDir(folder).filePath(name);
            QSaveFile f(path);
            if (f.open(QIODevice::WriteOnly) && f.write(text) == text.size() && f.commit()) m_reportSaved = path;
            else m_reportError = tr("The report couldn’t be saved there: %1").arg(f.errorString());
        } else if (code == 126 || code == 127) {
            m_reportError = tr("A report needs an administrator’s password.");
        } else {
            const QStringList lines = QString::fromUtf8(p->readAllStandardError()).trimmed().split('\n');
            m_reportError = lines.isEmpty() || lines.last().isEmpty() ? tr("The report couldn’t be made.") : lines.last();
        }
        p->deleteLater();
        emit changed();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        m_reportBusy = false;
        m_reportError = tr("The report couldn’t be made: pkexec isn’t there.");
        p->deleteLater();
        emit changed();
    });
    p->start(QStringLiteral("pkexec"), {QStringLiteral("/usr/libexec/zirah/zirah-settings-helper"), QStringLiteral("report")});
}

void UpdatesInfo::restart()
{
    QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("reboot"), QStringLiteral("--no-wall")});
}

// ---- the update service --------------------------------------------------------------------

void UpdatesInfo::refresh() { m_soon.start(); }

// Status(), without waiting for it. Asking starts the service if it's
// installed (D-Bus activation); on a build without it the call fails at once.
void UpdatesInfo::read()
{
    if (m_reading) { m_readAgain = true; return; }
    m_reading = true;
    const QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("Status"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        m_reading = false;
        const QDBusMessage r = w->reply();
        if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(r.arguments().first().toString().toUtf8());
            if (doc.isObject()) {
                m_status = doc.object().toVariantMap();
                m_service = true;
            }
        } else {
            const QString name = r.errorName();
            // Gone (or never there): the page says updates come with the sealed
            // Zirah. A slow answer keeps what was shown.
            if (!m_service || name == QLatin1String("org.freedesktop.DBus.Error.ServiceUnknown")
                || name == QLatin1String("org.freedesktop.DBus.Error.NameHasNoOwner")
                || name == QLatin1String("org.freedesktop.DBus.Error.UnknownObject")
                || name == QLatin1String("org.freedesktop.DBus.Error.UnknownMethod")
                || name == QLatin1String("org.freedesktop.DBus.Error.UnknownInterface")) {
                m_service = false;
                m_status.clear();
            }
        }
        m_loaded = true;
        emit statusChanged();
        if (m_readAgain) {
            m_readAgain = false;
            read();
        }
    });
}

// A method of the service, without waiting for it: the ones that ask for an
// administrator's password wait for the shell's prompt (passwordwait.h: the
// service gives up first, so its answer always comes)
void UpdatesInfo::call(const QString &method, const QVariantList &args, const QString &what)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    m.setArguments(args);
    m.setInteractiveAuthorizationAllowed(true);
    m_pending = what;
    m_error.clear();
    emit changed();
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, what](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (m_pending == what) m_pending.clear();
        if (r.type() == QDBusMessage::ErrorMessage) m_error = plainError(r);
        emit changed();
        read();
    });
}

void UpdatesInfo::check() { call(QStringLiteral("Check"), {}, QStringLiteral("check")); }
void UpdatesInfo::download() { call(QStringLiteral("Download"), {}, QStringLiteral("download")); }
void UpdatesInfo::pause() { call(QStringLiteral("Pause"), {}, QStringLiteral("pause")); }
void UpdatesInfo::restartToUpdate() { call(QStringLiteral("RestartToUpdate"), {}, QStringLiteral("restart")); }
void UpdatesInfo::goBack() { call(QStringLiteral("GoBack"), {}, QStringLiteral("goback")); }
void UpdatesInfo::tryAgain(const QString &version) { call(QStringLiteral("TryAgain"), {version}, QStringLiteral("tryagain")); }
void UpdatesInfo::skip(const QString &version) { call(QStringLiteral("Skip"), {version}, QStringLiteral("skip")); }
void UpdatesInfo::setChannel(const QString &channel) { call(QStringLiteral("SetChannel"), {channel}, QStringLiteral("channel")); }
void UpdatesInfo::setAutoDownload(bool on) { call(QStringLiteral("SetAutoDownload"), {on}, QStringLiteral("auto")); }
void UpdatesInfo::setMode(const QString &how) { call(QStringLiteral("SetMode"), {how}, QStringLiteral("mode:") + how); }
void UpdatesInfo::unskip(const QString &version) { call(QStringLiteral("Unskip"), {version}, QStringLiteral("unskip")); }
void UpdatesInfo::setWaitOnMetered(bool on) { call(QStringLiteral("SetWaitOnMetered"), {on}, QStringLiteral("metered")); }

void UpdatesInfo::dismissWentBack(const QString &version)
{
    if (m_dismissedWentBack == version) return;
    m_dismissedWentBack = version;
    QJsonObject o = readPageState();
    o.insert(QStringLiteral("dismissedWentBack"), version);
    writePageState(o);
    emit changed();
}

void UpdatesInfo::clearError()
{
    if (m_error.isEmpty()) return;
    m_error.clear();
    emit changed();
}

QString UpdatesInfo::bytes(double n) const
{
    const QLocale locale;
    if (n < 1000) return tr("%1 bytes").arg(locale.toString(qint64(std::max(0.0, n))));
    static const char *const units[] = {"KB", "MB", "GB", "TB", "PB"};
    int u = -1;
    while (n >= 1000 && u < 4) {
        n /= 1000;
        ++u;
    }
    // "1.4 GB", "620 MB": one decimal under ten, none above
    QString number = locale.toString(n, 'f', n < 9.95 ? 1 : 0);
    const QString zero = locale.decimalPoint() + locale.zeroDigit();
    if (number.endsWith(zero)) number.chop(zero.size());
    return number + u' ' + QLatin1String(units[u]);
}
