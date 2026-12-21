#pragma once
// Disk Usage's data: the drives, what fills them (a scan of your home folder,
// or of a removable drive, on a worker thread) and ways to free space. Each
// drive carries its health as Zirah's disk watcher found it ("health": the
// words of src/diskhealth/healthwords.h, and "weeks": its bad blocks or read
// errors week by week), read again whenever the watcher writes.
#include <QObject>
#include <QQmlEngine>
#include <QSharedPointer>
#include <QVariantList>

struct DirNode;

class DiskScanner : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Disk)
    QML_SINGLETON
    Q_PROPERTY(QVariantList drives READ drives NOTIFY drivesChanged)
    Q_PROPERTY(QString drive READ drive WRITE setDrive NOTIFY driveChanged)       // a mount point
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
    Q_PROPERTY(int scanned READ scanned NOTIFY progress)
    Q_PROPERTY(QVariantList overall READ overall NOTIFY scanned_)
    Q_PROPERTY(QVariantList tips READ tips NOTIFY scanned_)
    Q_PROPERTY(QString rootName READ rootName NOTIFY scanned_)
    Q_PROPERTY(QString lastScan READ lastScan NOTIFY scanned_)
    Q_PROPERTY(int revision READ revision NOTIFY scanned_)   // grows with each finished scan

  public:
    explicit DiskScanner(QObject *parent = nullptr);
    ~DiskScanner() override;
    QVariantList drives() const { return m_drives; }
    QString drive() const { return m_drive; }
    void setDrive(const QString &mount);
    bool scanning() const { return m_scanning; }
    int scanned() const;
    QVariantList overall() const { return m_overall; }
    QVariantList tips() const { return m_tips; }
    QString rootName() const;
    QString lastScan() const { return m_lastScan; }
    int revision() const { return m_revision; }

    Q_INVOKABLE void rescan();
    // Control Panel › Hardware › Storage at that disk; Zirah Backup at once, most important first
    Q_INVOKABLE void healthDetails(const QString &key) const;
    Q_INVOKABLE void backUpNow() const;
    /** What's inside a folder of the scan: path is a list of names from the top. */
    Q_INVOKABLE QVariantList children(const QStringList &path, int limit = 24) const;
    Q_INVOKABLE QString fullPath(const QStringList &path) const;
    Q_INVOKABLE void showInFiles(const QString &path) const;
    Q_INVOKABLE QString emptyTrash();
    Q_INVOKABLE QString clearThumbnails();

  signals:
    void drivesChanged();
    void driveChanged();
    void scanningChanged();
    void progress();
    void scanned_();

  private:
    void loadDrives();
    void finish(QSharedPointer<DirNode> root, const QVariantMap &extra);
    QVariantList m_drives, m_overall, m_tips;
    QString m_drive = "/", m_scanRoot, m_lastScan;
    bool m_scanning = false;
    int m_revision = 0;
    QSharedPointer<DirNode> m_root;
    QSharedPointer<QAtomicInt> m_counter, m_cancel;
};
