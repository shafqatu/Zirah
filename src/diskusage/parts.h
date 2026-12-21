#pragma once
// Disks' Parts tab: every disk drawn as its parts, to scale, from
// zirah-parts-helper's look (src/admin/parts-helper.cpp, through pkexec; no
// password to look), with each part's name, what it holds and why Disks may
// or may not change it; and the changes themselves (shrinking Windows, a new
// place for files, setting up or erasing a disk, growing Your files, restarting
// into the USB stick), run by the helper after an administrator's password,
// kept awake (systemd-inhibit), one at a time, with their steps as they go.
// Drives you plugged in are erased through udisks2, as Files formats them, so
// they stay yours to open and eject.
#include <QDateTime>
#include <QObject>
#include <QProcess>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>

class PartsModel : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Parts)
    QML_SINGLETON
    Q_PROPERTY(QVariantList disks READ disks NOTIFY disksChanged)
    Q_PROPERTY(bool looking READ looking NOTIFY lookingChanged)
    Q_PROPERTY(bool looked READ looked NOTIFY disksChanged)          // a look has come back at least once
    Q_PROPERTY(QString lookError READ lookError NOTIFY disksChanged)
    Q_PROPERTY(QString lookedAt READ lookedAt NOTIFY disksChanged)
    Q_PROPERTY(QVariantMap job READ job NOTIFY jobChanged)           // the change running or just done
    Q_PROPERTY(bool onBattery READ onBattery NOTIFY powerChanged)

  public:
    explicit PartsModel(QObject *parent = nullptr);
    QVariantList disks() const { return m_disks; }
    bool looking() const { return m_looking; }
    bool looked() const { return m_looked; }
    QString lookError() const { return m_lookError; }
    QString lookedAt() const { return m_lookedAt; }
    QVariantMap job() const;
    bool onBattery() const { return m_onBattery; }

    Q_INVOKABLE void look();
    Q_INVOKABLE void shrinkWindows(const QString &disk, const QString &part, double bytes);
    Q_INVOKABLE void makePlace(const QString &disk, double start, double bytes, const QString &kind, const QString &name);
    Q_INVOKABLE void setUp(const QString &disk, const QString &kind, const QString &name, double firstBytes, const QString &name2);
    Q_INVOKABLE void erase(const QString &disk, const QString &kind, const QString &name, const QString &password);
    Q_INVOKABLE void growFiles();
    Q_INVOKABLE void swapSize(double bytes);
    Q_INVOKABLE void restartToStick(const QString &disk);
    Q_INVOKABLE void clearJob();
    /** Windows' part opened read-only (udisks2), then shown in Files */
    Q_INVOKABLE void openReadOnly(const QString &part);
    Q_INVOKABLE void openSecurity() const;
    Q_INVOKABLE void backUpNow() const;
    Q_INVOKABLE bool backupSetUp() const;
    /** Sizes as Files shows them (powers of 1000) */
    Q_INVOKABLE QString size(double bytes) const;

  private slots:
    void udisksChanged();

  signals:
    void disksChanged();
    void lookingChanged();
    void jobChanged();
    void powerChanged();
    void opened(const QString &path, const QString &error);

  private:
    void startJob(const QString &kind, const QStringList &args, const QByteArray &input = {});
    void readJob();
    void jobDone(int exitCode);
    void build(const QByteArray &json);
    void readPower();
    void eraseRemovable(const QString &disk, const QString &kind, const QString &name, const QString &password);
    void finishJob(const QString &error, const QVariantMap &result = {});

    QVariantList m_disks;
    bool m_looking = false, m_looked = false, m_lookAgain = false, m_onBattery = false;
    QString m_lookError, m_lookedAt;
    QProcess *m_look = nullptr;
    QByteArray m_lookOut;

    // The change
    QProcess *m_proc = nullptr;
    QByteArray m_buffer;
    QString m_kind, m_stage, m_message, m_error, m_disk;
    int m_pct = 0;
    bool m_running = false, m_done = false;
    QDateTime m_started;
    QVariantMap m_result;
    QTimer m_soon, m_power;
};
