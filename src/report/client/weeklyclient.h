// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The weekly report for QML: Monday's card and the professor in the shell, the
// report's own windows (zirah-report) and his Mondays in Control Panel. Reads
// the same files in each (../core/store.h) and sees at once when another of them
// marks a week read or a thing fine.
//
// For pictures: ZIRAH_WEEKLY_HOME is another home folder with made-up weeks in
// it, and ZIRAH_WEEKLY_NOW ("2026-12-28T09:05:00") another now; with
// ZIRAH_LEND_SAMPLE=DIR/lend.json, DIR/lend-history.json are the lendings.
#include "store.h"

#include <QDateTime>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <qqmlintegration.h>

class QQmlEngine;
class QJSEngine;

class WeeklyClient : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Weekly)
    QML_SINGLETON
    // "every" | "new" | "never", and the parts switched on
    Q_PROPERTY(QString when READ when WRITE setWhen NOTIFY changed)
    Q_PROPERTY(QStringList parts READ parts NOTIFY changed)
    // Last week's report: its key while it waits to be read ("" otherwise), and
    // whether its card hasn't been up yet
    Q_PROPERTY(QString waiting READ waiting NOTIFY changed)
    Q_PROPERTY(bool cardDue READ cardDue NOTIFY changed)
    // Every week kept, newest first: [{key, number, dates, name, bytes, marked…}]
    Q_PROPERTY(QVariantList weeks READ weeks NOTIFY changed)
    Q_PROPERTY(QString latest READ latest NOTIFY changed)
    // The day the first report can come, while there's none ("Monday 4 January")
    Q_PROPERTY(QString firstDay READ firstDay NOTIFY changed)
    // What was called fine: [{id, name}]
    Q_PROPERTY(QVariantList fine READ fine NOTIFY changed)
    // "key|host" of the places blocked by the person, as the firewall has them now
    Q_PROPERTY(QStringList blocked READ blocked NOTIFY blockedChanged)
public:
    explicit WeeklyClient(QObject *parent);      // (no default: QML would make one of its own)
    static WeeklyClient *create(QQmlEngine *, QJSEngine *);
    static WeeklyClient *instance();

    QString when() const { return m_settings.when; }
    void setWhen(const QString &when);
    QStringList parts() const { return m_settings.parts(); }
    QString waiting() const;
    bool cardDue() const;
    QVariantList weeks() const;
    QString latest() const;
    QString firstDay() const;
    QVariantList fine() const;
    QStringList blocked() const { return m_blocked; }

    Q_INVOKABLE void setPart(const QString &part, bool on);
    /** What the pages draw (../core/words.h). */
    Q_INVOKABLE QVariantMap card(const QString &key) const;
    Q_INVOKABLE QVariantMap report(const QString &key) const;
    Q_INVOKABLE QVariantMap look(const QString &key, const QString &id) const;
    Q_INVOKABLE QVariantList facts(const QString &key) const;
    Q_INVOKABLE QString weekBefore(const QString &key) const;
    Q_INVOKABLE QString weekAfter(const QString &key) const;
    /** The professor's side (src/shell/ProfessorPanel.qml): what the AI may know of this
     *  week, what it may do about it, three questions to start with, and an app's days. */
    Q_INVOKABLE QVariantMap forProfessor(const QString &key) const;
    Q_INVOKABLE QVariantMap daysOf(const QString &key, const QString &question) const;

    Q_INVOKABLE void markShown(const QString &key);
    Q_INVOKABLE void markRead(const QString &key);
    /** "It's fine, don't bring it up again", and the other way round. */
    Q_INVOKABLE void setFine(const QString &id, const QString &name, bool fine);
    Q_INVOKABLE void remove(const QString &key);
    /** Counts what isn't counted yet (zirah-weekly.service), then counted(). */
    Q_INVOKABLE void count();
    /** Blocks one place for one app in Zirah's firewall, or takes that back; done(). */
    Q_INVOKABLE void block(const QString &key, const QString &host, bool block);
    Q_INVOKABLE void readBlocked();
    /** Now, in milliseconds (ZIRAH_WEEKLY_NOW in pictures). */
    Q_INVOKABLE double clock() const { return double(now().toMSecsSinceEpoch()); }
    /** Whether the screen is locked: nobody would see a card. */
    Q_INVOKABLE bool locked() const;
    /** "app:org.zirah.Backup", "page:hardware/storage": a strip's button. */
    Q_INVOKABLE void open(const QString &what);
    /** The locker diary's page for this app, if it has one ("" if not): src/diary/CONTRACT.md. */
    Q_INVOKABLE QString diaryPage(const QString &key) const;
    /** Asks the diary for the last way back before this day; wayBack(key, way, dayName). */
    Q_INVOKABLE void findWayBack(const QString &key, const QString &day);

    QDateTime now() const;
    /** The same as block(), answered to a function. */
    void block(const QString &key, const QString &host, bool block, std::function<void(bool ok, const QString &why)> then);

signals:
    void changed();
    void blockedChanged();
    void counted();
    void done(const QString &key, const QString &host, bool blocked, bool ok, const QString &why);
    void wayBack(const QString &key, const QString &way, const QString &day);

private Q_SLOTS:
    /** This computer's lendings of the last year (zirah-lendd's History(), src/lend): each
     *  week's are put into that week as "lent", for the card's line and the report's. */
    void readLent();

private:
    void setLent(const QJsonArray &lent);
    QJsonArray lentIn(const weekly::Week &w) const;
    void load();
    void watch();
    QString fileStamp() const;
    QJsonObject week(const QString &key) const;
    QString due() const;

    weekly::Store m_store;
    weekly::Settings m_settings;
    QJsonObject m_seen, m_counter;
    QList<weekly::Week> m_weeks;
    mutable QHash<QString, QJsonObject> m_read;
    QStringList m_blocked;
    QString m_stamp;                  // the files' sizes and times as last read
    QFileSystemWatcher m_watch;
    QTimer m_soon;
    QJsonArray m_lent;                // the heads of the lendings' notes, newest first
    QTimer m_lentSoon;
};
