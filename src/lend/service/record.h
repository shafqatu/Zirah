#pragma once
// What happened while the computer was lent (../CONTRACT.md, "The note"):
// the apps the borrower used (their app units), the devices plugged in
// (USBGuard's signals), the internet (the firewall's counters), what the
// walls stopped (the kernel's and polkit's lines in the journal) and every
// file of another person's that a lent account opened (fanotify). Written
// down every minute, so a restart keeps it.
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>

class QSocketNotifier;
struct sd_journal;

namespace lend
{
class Recorder : public QObject
{
    Q_OBJECT
public:
    explicit Recorder(QObject *parent = nullptr);
    ~Recorder() override;
    // Watching @uid (whose home is @home; the Partner's shared folder at
    // @share) from now on, adding to what @file has from before
    void start(uint uid, const QString &home, const QString &share, const QString &file);
    void stop();   // the last readings; nothing more after this
    bool running() const { return m_uid != 0; }
    bool used() const { return m_used; }   // started at least once since this service started
    QJsonObject result() const;
    int stopped() const { return int(m_walls.size()); }
    // Present at the start: USBGuard's device ids now (for "nothing new left plugged in")
    static QList<uint> devicesPresent(const QString &target = QStringLiteral("match"));

private slots:
    void scanApps();
    void readCounters();
    void readJournal();
    void readOpens();
    void onUsbPresence(uint id, uint event, uint target, const QString &rule, const QMap<QString, QString> &attributes);
    void onUsbPolicy(uint id, uint targetOld, uint targetNew, const QString &rule, uint ruleId, const QMap<QString, QString> &attributes);

private:
    void load();
    void save() const;
    uint uidOfPid(int pid);

    uint m_uid = 0;
    bool m_used = false;
    QString m_home, m_share, m_file;
    QTimer m_apps, m_counters, m_save;
    // apps: id → {app, name, from, to}
    QMap<QString, QJsonObject> m_appSeen;
    // devices: USBGuard's id → {name, kind, from, to, allowed, stillIn}
    QMap<uint, QJsonObject> m_devices;
    qint64 m_bytes = 0, m_lastBytes = -1;
    QJsonArray m_spans;
    QJsonArray m_walls;
    QHash<QString, qint64> m_lastWall;   // (one line per address a minute)
    int m_opened = 0, m_looked = 0;
    QStringList m_openedPaths;
    QStringList m_homes;   // other people's homes
    // fanotify and the journal
    int m_fan = -1;
    QSocketNotifier *m_fanNote = nullptr;
    sd_journal *m_journal = nullptr;
    QSocketNotifier *m_journalNote = nullptr;
    QTimer m_journalPoll;
    QHash<int, uint> m_pidUid;
    QTimer m_pidForget;
};
}
