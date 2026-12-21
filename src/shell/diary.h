#pragma once
// The locker diary, from the desktop's side (src/diary/CONTRACT.md; canvas
// boards LockerDiary and LockerRewind). Only the desktop sees when an app's
// window is open, whether it used the camera or the microphone, when it asked
// for your password and when it closed by itself: it says so to the diary's
// service, for apps in lockers only. When the last window of one closes, a way
// back of that day is made, with low priority and by itself (zirah-diary settle).
//
// The dock's menu shows what an app did today (look(), today), and one that
// closed by itself three times since an update is offered the day before it,
// once (offer, DiaryOffer.qml). "Not now" holds until another update.
#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <functional>

class QJSEngine;
class QJsonObject;
class QQmlEngine;

class LockerDiary : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Diary)
    QML_SINGLETON
    // What one app did today, for the dock's menu: {key, files, sites, mic, camera, passwords}, or {}
    Q_PROPERTY(QVariantMap today READ today NOTIFY todayChanged)
    // The card, or {}: {key, name, icon, appId, n, way, day, from, to, days: [{day, used, crashes}]}
    Q_PROPERTY(QVariantMap offer READ offer NOTIFY offerChanged)
    // Pictures only (ZIRAH_DIARY_SAMPLE_OPEN)
    Q_PROPERTY(QString picture READ picture CONSTANT)

public:
    explicit LockerDiary(QObject *parent = nullptr);
    static LockerDiary *instance();
    static LockerDiary *create(QQmlEngine *, QJSEngine *);

    QVariantMap today() const { return m_today; }
    QVariantMap offer() const { return m_offer; }
    QString picture() const;

    /** Its name in the diary, or "" for an app without one: Zirah's own, web apps. */
    Q_INVOKABLE QString keyFor(const QString &appId) const;
    Q_INVOKABLE void look(const QString &appId);
    /** Its page in Security Center: `part` is "" or "back". */
    Q_INVOKABLE void openPage(const QString &appId, const QString &part = QString());
    /** Where what it may use is decided: Software, Zirah Store or Lockers. */
    Q_INVOKABLE void openMayUse(const QString &appId);
    Q_INVOKABLE void answerOffer(bool yes);

    // From the rest of the shell
    void used(const QString &what, const QString &appName, const QDateTime &from, const QDateTime &to);
    void asked(qint64 pid, const QString &action, const QString &words, bool said);
    void stopped(const QString &appId);
    /** A Windows app did: its walls have told the diary (src/windows/wall.cpp). */
    void fellOver(const QString &key);

signals:
    void todayChanged();
    void offerChanged();

private:
    void windowsMoved();
    void settleSoon(const QString &key);
    void say(const QJsonObject &what) const;
    void askTool(const QStringList &args, std::function<void(const QJsonObject &)> then);
    void lookForOffer(const QString &key, const QString &appId);

    mutable QHash<QString, QString> m_keys;   // app id → key, until the apps change
    QHash<QString, QString> m_open;           // key → app id, with a window open now
    QSet<QString> m_waiting;                  // lockers about to get their way back
    QVariantMap m_today, m_offer;
    QString m_looking;
};
