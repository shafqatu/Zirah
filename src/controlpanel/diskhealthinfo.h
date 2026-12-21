#pragma once
// Control Panel › Hardware › Storage: every disk's health as Zirah's disk
// watcher found it (zirah-disk-health every 10 minutes, through udisks2:
// /run/zirah/disk-health.json, in words by src/diskhealth/healthwords.h),
// each disk's history for the charts (/var/lib/zirah/disk-health), and the
// disk's own self-tests (udisks2; a quick one of about two minutes, a full
// one that reads every block).
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QVariantMap>

class QFileSystemWatcher;
class QTimer;

class DiskHealthInfo : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(DiskHealth)
    QML_SINGLETON
    Q_PROPERTY(QVariantList drives READ drives NOTIFY changed)
    Q_PROPERTY(qlonglong checked READ checked NOTIFY changed)       // when the watcher last looked (seconds)
    Q_PROPERTY(QString worst READ worst NOTIFY changed)             // ok | warn | bad | unknown | "" (no disks)
    Q_PROPERTY(QString testError READ testError NOTIFY changed)

public:
    explicit DiskHealthInfo(QObject *parent = nullptr);
    QVariantList drives() const { return m_drives; }
    qlonglong checked() const { return m_checked; }
    QString worst() const;
    QString testError() const { return m_testError; }

    Q_INVOKABLE void reload();
    // {days: [{d, used, spare, media, bad, temp, hours}], temps: [[seconds, °C]]}
    Q_INVOKABLE QVariantMap history(const QString &key) const;
    // The disk's own self-test: "short" (about two minutes) or "extended" (every block)
    Q_INVOKABLE void selftest(const QString &key, const QString &type);
    Q_INVOKABLE void stopSelftest(const QString &key);
    Q_INVOKABLE QString reportText(const QString &key) const;

signals:
    void changed();

private:
    QVariantMap byKey(const QString &key) const;
    void call(const QString &key, const QString &method, const QVariantList &args);
    void pollTests();
    void followTests();   // the self-tests' clock on while one is under way, off otherwise
    QSet<QString> m_asked;   // self-tests started here, until udisks2 says they're over

    QVariantList m_drives;
    qlonglong m_checked = 0;
    QString m_testError;
    QFileSystemWatcher *m_watch = nullptr;
    QTimer *m_testPoll = nullptr;
};
