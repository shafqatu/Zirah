#pragma once
// Downloads' settings (~/.config/zirah/downloads.json), as on the design's
// Settings sheet. The defaults are the ones the user chose: automatic
// connections (8 per file, 3 files at once), no speed limit, any time, pause
// on metered networks, pause below 20% on battery, Firefox hands over files
// bigger than 20 MB, checksums checked, carry on after a restart.
#include <QFileSystemWatcher>
#include <QObject>
#include <QString>
#include <QTimer>

class DownloadSettings : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool autoConnections READ autoConnections WRITE setAutoConnections NOTIFY changed)
    Q_PROPERTY(int perFile READ perFile WRITE setPerFile NOTIFY changed)            // custom: 1–16
    Q_PROPERTY(int filesAtOnce READ filesAtOnce WRITE setFilesAtOnce NOTIFY changed) // custom: 1–6
    Q_PROPERTY(bool speedLimit READ speedLimit WRITE setSpeedLimit NOTIFY changed)
    Q_PROPERTY(double speedLimitMB READ speedLimitMB WRITE setSpeedLimitMB NOTIFY changed)   // MB/s
    Q_PROPERTY(bool schedule READ schedule WRITE setSchedule NOTIFY changed)
    Q_PROPERTY(QString scheduleFrom READ scheduleFrom WRITE setScheduleFrom NOTIFY changed)   // "HH:mm"
    Q_PROPERTY(QString scheduleTo READ scheduleTo WRITE setScheduleTo NOTIFY changed)
    Q_PROPERTY(bool pauseOnMetered READ pauseOnMetered WRITE setPauseOnMetered NOTIFY changed)
    Q_PROPERTY(bool batteryPause READ batteryPause WRITE setBatteryPause NOTIFY changed)
    Q_PROPERTY(int batteryPercent READ batteryPercent WRITE setBatteryPercent NOTIFY changed)
    Q_PROPERTY(bool firefox READ firefox WRITE setFirefox NOTIFY changed)
    Q_PROPERTY(int firefoxMinMB READ firefoxMinMB WRITE setFirefoxMinMB NOTIFY changed)
    Q_PROPERTY(bool checksums READ checksums WRITE setChecksums NOTIFY changed)
    Q_PROPERTY(bool carryOn READ carryOn WRITE setCarryOn NOTIFY changed)
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY changed)          // "" = Downloads
    Q_PROPERTY(QString folderPath READ folderPath NOTIFY changed)
    Q_PROPERTY(QString folderName READ folderName NOTIFY changed)

  public:
    explicit DownloadSettings(QObject *parent = nullptr);

    bool autoConnections() const { return m_auto; }
    int perFile() const { return m_perFile; }
    int filesAtOnce() const { return m_filesAtOnce; }
    bool speedLimit() const { return m_speedLimit; }
    double speedLimitMB() const { return m_speedLimitMB; }
    bool schedule() const { return m_schedule; }
    QString scheduleFrom() const { return m_from; }
    QString scheduleTo() const { return m_to; }
    bool pauseOnMetered() const { return m_pauseMetered; }
    bool batteryPause() const { return m_batteryPause; }
    int batteryPercent() const { return m_batteryPercent; }
    bool firefox() const { return m_firefox; }
    int firefoxMinMB() const { return m_firefoxMinMB; }
    bool checksums() const { return m_checksums; }
    bool carryOn() const { return m_carryOn; }
    QString folder() const { return m_folder; }
    QString folderPath() const;
    QString folderName() const;

    // What the engine uses: automatic is 8 per file and 3 files at once
    int connectionsPerFile() const { return m_auto ? 8 : m_perFile; }
    int maxFiles() const { return m_auto ? 3 : m_filesAtOnce; }
    int maxConnections() const { return m_auto ? 16 : qMax(m_perFile, m_perFile * m_filesAtOnce); }
    qint64 speedLimitBytes() const { return m_speedLimit ? qint64(m_speedLimitMB * 1000 * 1000) : 0; }
    qint64 firefoxMinBytes() const { return qint64(m_firefoxMinMB) * 1000 * 1000; }

    void setAutoConnections(bool v);
    void setPerFile(int v);
    void setFilesAtOnce(int v);
    void setSpeedLimit(bool v);
    void setSpeedLimitMB(double v);
    void setSchedule(bool v);
    void setScheduleFrom(const QString &v);
    void setScheduleTo(const QString &v);
    void setPauseOnMetered(bool v);
    void setBatteryPause(bool v);
    void setBatteryPercent(int v);
    void setFirefox(bool v);
    void setFirefoxMinMB(int v);
    void setChecksums(bool v);
    void setCarryOn(bool v);
    void setFolder(const QString &v);

    static QString path();

  signals:
    void changed();

  private:
    template <typename T> void set(T &field, const T &value);
    void load();
    void save();

    bool m_auto = true;
    int m_perFile = 8, m_filesAtOnce = 3;
    bool m_speedLimit = false;
    double m_speedLimitMB = 5;
    bool m_schedule = false;
    QString m_from = QStringLiteral("01:00"), m_to = QStringLiteral("07:00");
    bool m_pauseMetered = true;
    bool m_batteryPause = true;
    int m_batteryPercent = 20;
    bool m_firefox = true;
    int m_firefoxMinMB = 20;
    bool m_checksums = true;
    bool m_carryOn = true;
    QString m_folder;
    QFileSystemWatcher m_watcher;
    QTimer m_reload;
    bool m_saving = false;
};
