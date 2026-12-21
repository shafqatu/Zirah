#pragma once
// Control Panel › Privacy: the camera off for every app (zirah-settings-helper
// camera, which keeps the camera driver from loading), the microphone off
// (the shell mutes every microphone: shell.json prefs "privacy.mic"), which
// apps used the camera, microphone and screen and when (the shell's usage
// log, ~/.local/state/zirah/privacy-log.json, kept on this computer only),
// and the recent-files list some apps keep (recently-used.xbel, switched by
// GTK's own setting, which those apps follow).
#include <QFileSystemWatcher>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>

class PrivacyCenter : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(PrivacyCenter)
    QML_SINGLETON
    Q_PROPERTY(bool cameraOn READ cameraOn NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // Today: [{what: camera|mic|screen, app, from, to: fraction of the day (0..1), minutes, now: still going}]
    Q_PROPERTY(QVariantList today READ today NOTIFY changed)
    // The last 7 days, per app and what: [{what, app, minutes, times, last: "Today 14:02"}]
    Q_PROPERTY(QVariantList week READ week NOTIFY changed)
    // The last use of each: {camera: "Firefox, today 14:02", mic: …, screen: …}
    Q_PROPERTY(QVariantMap lastUse READ lastUse NOTIFY changed)
    Q_PROPERTY(bool rememberRecent READ rememberRecent NOTIFY changed)
    Q_PROPERTY(int recentCount READ recentCount NOTIFY changed)
    // The page is open: what's still going is read again every minute
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)

public:
    explicit PrivacyCenter(QObject *parent = nullptr);
    bool cameraOn() const;
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }
    QVariantList today() const { return m_today; }
    QVariantList week() const { return m_week; }
    QVariantMap lastUse() const { return m_last; }
    bool rememberRecent() const;
    int recentCount() const;
    bool watching() const { return m_tick.isActive(); }
    void setWatching(bool on);

    Q_INVOKABLE void setCamera(bool on);
    Q_INVOKABLE void setRememberRecent(bool on);
    Q_INVOKABLE void clearRecent();
    Q_INVOKABLE void refresh();

signals:
    void changed();
    void watchingChanged();

private:
    bool m_busy = false;
    QString m_error;
    QVariantList m_today, m_week;
    QVariantMap m_last;
    QFileSystemWatcher m_watcher;
    QTimer m_tick;
    bool m_stale = false;   // the page was closed for a while
};
