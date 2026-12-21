#include "settings.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTime>
#include <QUrl>

DownloadSettings::DownloadSettings(QObject *parent) : QObject(parent)
{
    load();
    // Another Downloads window (or the person editing the file) changes it: follow
    m_reload.setSingleShot(true);
    m_reload.setInterval(200);
    connect(&m_reload, &QTimer::timeout, this, [this] {
        load();
        emit changed();
    });
    QDir().mkpath(QFileInfo(path()).absolutePath());
    m_watcher.addPath(QFileInfo(path()).absolutePath());
    if (QFileInfo::exists(path())) m_watcher.addPath(path());
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { if (!m_saving) m_reload.start(); });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] {
        if (QFileInfo::exists(path()) && !m_watcher.files().contains(path())) {
            m_watcher.addPath(path());
            if (!m_saving) m_reload.start();
        }
    });
}

QString DownloadSettings::path()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/downloads.json");
}

QString DownloadSettings::folderPath() const
{
    if (!m_folder.isEmpty() && QFileInfo(m_folder).isDir()) return m_folder;
    QString d = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (d.isEmpty()) d = QDir::homePath() + QStringLiteral("/Downloads");
    return d;
}

QString DownloadSettings::folderName() const
{
    const QString p = folderPath();
    if (p == QDir::homePath()) return tr("Home");
    return QFileInfo(p).fileName();
}

static bool validTime(const QString &s) { return QTime::fromString(s, QStringLiteral("HH:mm")).isValid(); }

void DownloadSettings::load()
{
    QFile f(path());
    if (!f.open(QIODevice::ReadOnly) || f.size() > (1 << 20)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    m_auto = o.value("connections").toString("auto") != QLatin1String("custom");
    m_perFile = qBound(1, o.value("perFile").toInt(8), 16);
    m_filesAtOnce = qBound(1, o.value("filesAtOnce").toInt(3), 6);
    m_speedLimit = o.value("speedLimit").toBool(false);
    m_speedLimitMB = qBound(0.1, o.value("speedLimitMB").toDouble(5), 10000.0);
    m_schedule = o.value("schedule").toBool(false);
    const QString from = o.value("from").toString(), to = o.value("to").toString();
    if (validTime(from)) m_from = from;
    if (validTime(to)) m_to = to;
    m_pauseMetered = o.value("metered").toString("pause") != QLatin1String("go");
    m_batteryPause = o.value("batteryPause").toBool(true);
    m_batteryPercent = qBound(5, o.value("batteryPercent").toInt(20), 90);
    m_firefox = o.value("firefox").toBool(true);
    m_firefoxMinMB = qBound(1, o.value("firefoxMinMB").toInt(20), 100000);
    m_checksums = o.value("checksums").toBool(true);
    m_carryOn = o.value("carryOn").toBool(true);
    m_folder = o.value("folder").toString();
}

void DownloadSettings::save()
{
    QJsonObject o{
        {"connections", m_auto ? "auto" : "custom"}, {"perFile", m_perFile}, {"filesAtOnce", m_filesAtOnce},
        {"speedLimit", m_speedLimit}, {"speedLimitMB", m_speedLimitMB},
        {"schedule", m_schedule}, {"from", m_from}, {"to", m_to},
        {"metered", m_pauseMetered ? "pause" : "go"},
        {"batteryPause", m_batteryPause}, {"batteryPercent", m_batteryPercent},
        {"firefox", m_firefox}, {"firefoxMinMB", m_firefoxMinMB},
        {"checksums", m_checksums}, {"carryOn", m_carryOn}, {"folder", m_folder}};
    QDir().mkpath(QFileInfo(path()).absolutePath());
    m_saving = true;
    QSaveFile f(path());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(o).toJson());
        f.commit();
    }
    // QSaveFile replaces the file: watch the new one, and ignore our own change
    QTimer::singleShot(400, this, [this] {
        if (!m_watcher.files().contains(path()) && QFileInfo::exists(path())) m_watcher.addPath(path());
        m_saving = false;
    });
}

template <typename T> void DownloadSettings::set(T &field, const T &value)
{
    if (field == value) return;
    field = value;
    save();
    emit changed();
}

void DownloadSettings::setAutoConnections(bool v) { set(m_auto, v); }
void DownloadSettings::setPerFile(int v) { set(m_perFile, qBound(1, v, 16)); }
void DownloadSettings::setFilesAtOnce(int v) { set(m_filesAtOnce, qBound(1, v, 6)); }
void DownloadSettings::setSpeedLimit(bool v) { set(m_speedLimit, v); }
void DownloadSettings::setSpeedLimitMB(double v) { set(m_speedLimitMB, qBound(0.1, v, 10000.0)); }
void DownloadSettings::setSchedule(bool v) { set(m_schedule, v); }
void DownloadSettings::setScheduleFrom(const QString &v) { if (validTime(v)) set(m_from, v); }
void DownloadSettings::setScheduleTo(const QString &v) { if (validTime(v)) set(m_to, v); }
void DownloadSettings::setPauseOnMetered(bool v) { set(m_pauseMetered, v); }
void DownloadSettings::setBatteryPause(bool v) { set(m_batteryPause, v); }
void DownloadSettings::setBatteryPercent(int v) { set(m_batteryPercent, qBound(5, v, 90)); }
void DownloadSettings::setFirefox(bool v) { set(m_firefox, v); }
void DownloadSettings::setFirefoxMinMB(int v) { set(m_firefoxMinMB, qBound(1, v, 100000)); }
void DownloadSettings::setChecksums(bool v) { set(m_checksums, v); }
void DownloadSettings::setCarryOn(bool v) { set(m_carryOn, v); }
void DownloadSettings::setFolder(const QString &v)
{
    QString p = v.startsWith(QLatin1String("file:")) ? QUrl(v).toLocalFile() : v;
    if (!p.isEmpty() && !QFileInfo(p).isDir()) return;
    const QString def = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (QDir::cleanPath(p) == QDir::cleanPath(def)) p.clear();
    set(m_folder, p);
}
