#pragma once
// Control Panel's firmware updates (Updates & Recovery's firmware card,
// Hardware's firmware list and security ladder): fwupd on the system bus
// (src/firmware/fwupdbus.h), read without a password. Installing goes through
// Zirah's root helper (zirah-firmware-helper, pkexec: an administrator's
// password every time): this downloads the update from the LVFS as the person,
// checks it against fwupd's list, and hands it over on the helper's standard
// input, so the helper never goes online.
//
// parts: [{ id, name, vendor, version, kind (uefi | dbx | disk | dock |
//   fingerprint | other), needsRestart, state (upd | ok | ready | done | run |
//   fail), error, update: { version, size, summary, security (number of fixed
//   issues), urgency, needsRestart } or null }]
// history: [{ id, name, from, to, when (seconds), state (ok | fail | ready), error }]
// security: { level (fwupd's HSI 0–4, -1 unknown), runtime ("!": something
//   at run time lowers it), checks: [{ id, level, ok, words }] }
// job: what's under way: { id, kind: look | download | install | restart |
//   report | check, percent, status, error, done }
//
// Pictures without fwupd: ZIRAH_FIRMWARE_SAMPLE=<file.json> with service,
// check, listTime, parts, history, security, devices, noUpdates, power,
// windows and job as above (the sample's own words), read in place of fwupd.
#include <QByteArray>
#include <QNetworkAccessManager>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QVariantMap>

class QFileSystemWatcher;
class QProcess;

class Firmware : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Firmware)
    QML_SINGLETON
    Q_PROPERTY(bool service READ service NOTIFY changed)          // fwupd answered
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    Q_PROPERTY(QString check READ check NOTIFY changed)           // daily | manual | never | "" (not asked yet)
    Q_PROPERTY(QVariantList parts READ parts NOTIFY changed)
    Q_PROPERTY(QStringList noUpdates READ noUpdates NOTIFY changed)
    Q_PROPERTY(qlonglong listTime READ listTime NOTIFY changed)   // when fwupd's list last came (seconds), 0: never
    Q_PROPERTY(QVariantList history READ history NOTIFY changed)
    // Hardware's firmware list: every part fwupd knows with a firmware version, updatable or not:
    // [{ id, name, version, kind, source: lvfs | zirah | none, ready: the offered version or "" }]
    Q_PROPERTY(QVariantList devices READ devices NOTIFY changed)
    Q_PROPERTY(QVariantMap security READ security NOTIFY changed)
    Q_PROPERTY(QVariantMap job READ job NOTIFY jobChanged)
    Q_PROPERTY(QVariantMap power READ power NOTIFY changed)       // { battery: % or -1, charger: bool, hasBattery }
    Q_PROPERTY(bool windows READ windows CONSTANT)                // Windows starts from this computer too
    Q_PROPERTY(int updateCount READ updateCount NOTIFY changed)
    // Pictures: the restart sheet opened at once for this part (ZIRAH_FIRMWARE_SHEET)
    Q_PROPERTY(QString sampleSheet READ sampleSheet CONSTANT)

public:
    explicit Firmware(QObject *parent = nullptr);

    bool service() const { return m_service; }
    bool loaded() const { return m_loaded; }
    QString check() const { return m_check; }
    QVariantList parts() const { return m_parts; }
    QStringList noUpdates() const { return m_noUpdates; }
    qlonglong listTime() const { return m_listTime; }
    QVariantList history() const { return m_history; }
    QVariantList devices() const { return m_deviceList; }
    QVariantMap security() const { return m_security; }
    QVariantMap job() const { return m_job; }
    QVariantMap power() const;
    bool windows() const;
    int updateCount() const;
    QString sampleSheet() const { return qEnvironmentVariable("ZIRAH_FIRMWARE_SHEET"); }

    Q_INVOKABLE void refresh();
    // fwupd's list from the LVFS, now (as the person; "Look now")
    Q_INVOKABLE void lookNow();
    Q_INVOKABLE void setCheck(const QString &how);
    // A part that updates while Zirah runs
    Q_INVOKABLE void update(const QString &id);
    // A part that updates at a restart: the computer restarts once it's ready
    Q_INVOKABLE void restartUpdate(const QString &id, const QString &pin);
    // After an update that didn't go in
    Q_INVOKABLE QString reportText(const QString &id) const;
    Q_INVOKABLE void sendReport();
    Q_INVOKABLE void dismiss(const QString &id);
    Q_INVOKABLE void clearJob();
    // The update waits, but the disk couldn't be readied for it: restart anyway (the recovery key once)
    Q_INVOKABLE void restartNow();

signals:
    void changed();
    void jobChanged();

private:
    void readCheck();
    bool readSample();
    QVariantMap m_samplePower;
    int m_sampleWindows = -1;
    void setJob(const QVariantMap &job);
    void download(const QString &id, const std::function<void(const QByteArray &)> &then);
    void runHelper(const QStringList &args, const QByteArray &input, const QString &kind, const QString &id);

    bool m_service = false, m_loaded = false;
    QString m_check;
    QVariantList m_parts, m_history, m_deviceList;
    QStringList m_noUpdates;
    qlonglong m_listTime = 0;
    QVariantMap m_security, m_job;
    QHash<QString, QVariantMap> m_releases;   // the offered update of each part (fwupd's map)
    QHash<QString, QVariantMap> m_devices;
    QHash<QString, QVariantMap> m_remotes;    // fwupd's remotes by id (where a release's relative location points)
    QSet<QString> m_dismissed;
    QNetworkAccessManager m_net;
    QFileSystemWatcher *m_watch = nullptr;
};
