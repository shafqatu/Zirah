#pragma once
// org.zirah.Diary1 on the system bus (../CONTRACT.md, "The service"): keeps
// each person's diary and gives it to them only. What apps did comes from
// where it can't be made up: files from the kernel (opens.h), sites from the
// app firewall (zirah-securityd, the kernel's counts), the rest from the
// desktop's shell, which the kernel keeps other programs out of.
#include "../core/book.h"
#include "opens.h"
#include "who.h"

#include <QDBusContext>
#include <QDBusServiceWatcher>
#include <QFileSystemWatcher>
#include <QObject>
#include <QSet>
#include <QTimer>

#include <functional>
#include <map>
#include <memory>

namespace zirah
{
struct BusCaller;
}

namespace diary
{
class Service : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Diary1")
  public:
    explicit Service(const QString &folder, QObject *parent = nullptr);
    bool start();
    void stop();   // everything written down

  public slots:
    Q_SCRIPTABLE QString Week(int days);
    Q_SCRIPTABLE QString Day(const QString &key, const QString &day);
    Q_SCRIPTABLE QString Settings();
    Q_SCRIPTABLE void Set(const QString &settings);
    Q_SCRIPTABLE void Clear(const QString &key);
    Q_SCRIPTABLE void Report(const QString &json);
    // Travel mode's engine only: what names files in folders that are packed away
    Q_SCRIPTABLE QString TakeOut(const QStringList &folders);
    Q_SCRIPTABLE void Forget(const QStringList &folders);
    Q_SCRIPTABLE void PutBack(const QString &json);
  signals:
    Q_SCRIPTABLE void Changed(uint uid);

  private:
    struct Open { QDateTime since, until; QString name, icon, by; };   // by: the reporter's name on the bus
    struct Person
    {
        std::unique_ptr<Book> book;
        QHash<QString, Open> open;                 // apps with a window now
        QHash<QString, qint64> closed;             // when the last window of one went (ms)
        QHash<QString, QSet<QString>> chosen;      // a file handed to store apps → which (the document portal opens it for them)
        QJsonObject cleared;                       // key or "" → when: sites from before don't come back
        qint64 sitesAt = 0;
    };
    /** A person of this computer, not in walls; @who: the bus's answer, with its pidfd, for the checks that follow */
    bool caller(uint *uid, zirah::BusCaller *who = nullptr);
    bool travels(uint *uid);
    /** The walls of that Windows app say so, through zirah-diary: nobody else's child can. */
    static bool fromWalls(uint pid, const QString &id);
    Person *person(uint uid);
    void people();
    void opened(const Who &who, const QString &path, bool changed, const QDateTime &at);
    void portalOpened(uint uid, const QString &path, bool changed, const QDateTime &at);
    /** What the app firewall counted today (and what's left of yesterday). */
    void sites(uint uid, bool now);
    void takeSites(uint uid, const QDate &day, const QByteArray &json);
    void storeUpdates(uint uid);
    void minute();
    void close(uint uid, const QString &key);
    void tell(uint uid);
    void authorize(const QString &action, const std::function<void()> &then);
    void saveCleared(uint uid);

    QString m_folder;
    WhoIs m_who;
    Opens m_opens;
    std::map<uint, Person> m_people;
    QFileSystemWatcher m_signedIn;
    QDBusServiceWatcher m_reporters;
    QTimer m_minute, m_tell;
    QSet<uint> m_changed;
    qint64 m_lastMinute = 0;
    QDate m_tidied;
};
}
