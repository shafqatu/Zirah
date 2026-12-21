#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Travel mode for windows (../CONTRACT.md): the same eyes and hands for
// zirah-travel's window, Control Panel › Travel and the top bar's suitcase.
// What's away comes from the state file, watched; everything else from
// zirah-travel-engine, which is asked only while a window wants it (follow).
#include "travelstate.h"

#include <QDBusMessage>
#include <QFileSystemWatcher>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

class TravelInfo : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Travel)
    QML_SINGLETON
    // The state file (travelstate.h), with its dates also in words: {phase, place, folders, bytes, left, leftText, back, backText, …}
    Q_PROPERTY(QVariantMap trip READ trip NOTIFY tripChanged)
    Q_PROPERTY(bool away READ away NOTIFY tripChanged)
    // The engine's State(), while followed
    Q_PROPERTY(QVariantMap live READ live NOTIFY liveChanged)
    Q_PROPERTY(bool follow READ follow WRITE setFollow NOTIFY followChanged)
    // What can be packed, how big it is, the saved passwords
    Q_PROPERTY(QVariantMap look READ look NOTIFY lookChanged)
    Q_PROPERTY(QVariantMap sizes READ sizes NOTIFY sizesChanged)
    Q_PROPERTY(QVariantList passwords READ passwords NOTIFY passwordsChanged)
    Q_PROPERTY(QString passwordsProblem READ passwordsProblem NOTIFY passwordsChanged)
    Q_PROPERTY(bool passwordsRead READ passwordsRead NOTIFY passwordsChanged)
    Q_PROPERTY(QVariantList drives READ drives NOTIFY drivesChanged)
    Q_PROPERTY(QVariantList found READ found NOTIFY drivesChanged)          // copies of trips on the drives here
    // The stricter locks: {away, usb, finger, idle, vpn, hidden, vpns, openWifi, level}, and the disk's: {encrypted, chip, hasPin, hasPassword}
    Q_PROPERTY(QVariantMap locks READ locks NOTIFY locksChanged)
    Q_PROPERTY(QVariantMap disk READ disk NOTIFY locksChanged)
    // The start-up PIN was added for this trip only (remembered by this account): offered away again at home
    Q_PROPERTY(bool pinForTrip READ pinForTrip WRITE setPinForTrip NOTIFY locksChanged)
    Q_PROPERTY(QVariantMap made READ made NOTIFY madeChanged)              // {photos, documents, other}
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)          // the last thing that couldn't be done, in words

  public:
    explicit TravelInfo(QObject *parent = nullptr);
    static TravelInfo *create(QQmlEngine *, QJSEngine *);
    static TravelInfo *instance();

    QVariantMap trip() const { return m_trip; }
    bool away() const { return m_state.gone(); }
    const zirah::travel::State &state() const { return m_state; }
    QVariantMap live() const { return m_live; }
    bool follow() const { return m_follow; }
    void setFollow(bool on);
    QVariantMap look() const { return m_look; }
    QVariantMap sizes() const { return m_sizes; }
    QVariantList passwords() const { return m_passwords; }
    QString passwordsProblem() const { return m_passwordsProblem; }
    bool passwordsRead() const { return m_passwordsRead; }
    QVariantList drives() const { return m_drives; }
    QVariantList found() const { return m_found; }
    QVariantMap locks() const { return m_locks; }
    QVariantMap disk() const { return m_disk; }
    QString problem() const { return m_problem; }
    bool pinForTrip() const;
    void setPinForTrip(bool on);
    QVariantMap made() const { return m_made; }

    Q_INVOKABLE void lookAround();                 // folders, accounts, places
    Q_INVOKABLE void readPasswords();              // asks for the login password
    Q_INVOKABLE void lookForDrives();
    Q_INVOKABLE void openDrives();                 // ones that were in before signing in: the desktop opens only what's plugged in later
    Q_INVOKABLE void readLocks();
    Q_INVOKABLE void setLock(const QString &name, bool on);
    Q_INVOKABLE void pack(const QVariantMap &plan, const QString &password);
    Q_INVOKABLE void unpack(const QVariantMap &place, const QString &password);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void giveUp();
    Q_INVOKABLE void goOn();
    Q_INVOKABLE void empty();
    Q_INVOKABLE void eject();
    Q_INVOKABLE void listInside(const QString &password);
    Q_INVOKABLE void fetch(const QString &path, const QString &password);
    Q_INVOKABLE void setHidden(bool hidden);
    Q_INVOKABLE void clearProblem();

    Q_INVOKABLE void openWindow(const QStringList &args = {});
    Q_INVOKABLE void openPage(const QString &page);        // Control Panel's
    Q_INVOKABLE void turnOff();

    Q_INVOKABLE QString newPassword() const;
    /** 0…4, for the bars under the field. */
    Q_INVOKABLE int strength(const QString &password) const;
    Q_INVOKABLE QString sizeText(double bytes) const;
    Q_INVOKABLE QString timeText(double seconds) const;
    Q_INVOKABLE QString dayText(const QDate &day) const;       // "14 January"
    Q_INVOKABLE QString monthTrip(const QDate &day) const;     // "January trip"
    Q_INVOKABLE QString weekdayText(const QDate &day) const;   // "Saturday 2 January"
    /** What was made here since the trip began: counted beside, told by madeChanged. */
    Q_INVOKABLE void countMade();

  signals:
    void tripChanged();
    void liveChanged();
    void followChanged();
    void lookChanged();
    void sizesChanged();
    void passwordsChanged();
    void drivesChanged();
    void locksChanged();
    void problemChanged();
    void madeChanged();
    void ejected();
    void inside(const QVariantList &files);
    void fetched(const QString &made);

  private slots:
    void onChanged(const QString &state);
    void onSizes(const QString &sizes);
    void onFetched(const QString &answer);
    void onSecurity();

  private:
    void readTrip();
    void watch();
    void ask(const QString &method, const QVariantList &args, const std::function<void(const QString &)> &then, int timeout = 60000);
    void askWith(const QString &method, const QVariantList &args, const QString &password, const std::function<void(const QString &)> &then);
    void setProblem(const QString &words);
    void sample(const QString &name);
    bool m_sample = false;

    zirah::travel::State m_state;
    QVariantMap m_trip, m_live, m_look, m_sizes, m_locks, m_disk, m_made;
    QVariantList m_passwords, m_drives, m_found;
    QString m_passwordsProblem, m_problem;
    bool m_passwordsRead = false, m_follow = false;
    QFileSystemWatcher m_watcher;
    QTimer m_reread;
};
