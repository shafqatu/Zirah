#pragma once
// The desktop's side of Zirah Weather (src/weather): the weather picture and
// temperature in the top bar (Control Panel › Desktop & Dock, "bar.weather",
// on once a place is picked), the clock panel's weather block, and official
// warnings as notifications: yellow in the list only, orange as a banner even
// in Do Not Disturb, red as a banner that stays; never a sound.
//
// It reads the cache zirah-weather-fetch keeps (~/.cache/zirah/weather) for
// your first place; nothing here goes online. It starts the fetcher itself:
// while the computer is in use (every 10 minutes it asks the fetcher, which
// asks MET Norway only once an answer has expired; not while the screen has
// been locked for an hour), or only when the clock panel opens, as Weather's
// settings say.
#include "wxforecast.h"
#include "wxwarn.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

class ShellWeather : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Weather)
    QML_SINGLETON
    // {show, kind, temp, warn ("", yellow, orange, red), tip}
    Q_PROPERTY(QVariantMap bar READ bar NOTIFY changed)
    // {has (a place is set), loaded, name, temp, words, kind, hi, lo, sentence,
    //  hours: [{label, temp, mm, kind}] (12), warning: {level, short} or {}, age, offline}
    Q_PROPERTY(QVariantMap panel READ panel NOTIFY changed)

  public:
    explicit ShellWeather(QObject *parent = nullptr);
    ~ShellWeather() override;
    static ShellWeather *instance();
    static ShellWeather *create(QQmlEngine *, QJSEngine *);

    QVariantMap bar() const { return m_bar; }
    QVariantMap panel() const { return m_panel; }

    /** The clock panel opened: ask the fetcher (it asks MET only when an answer has expired). */
    Q_INVOKABLE void looked();
    /** Zirah Weather, on a page (today, week, rain, warning, add). */
    Q_INVOKABLE void openApp(const QString &page = QString());

  signals:
    void changed();

  private:
    void rebuild();
    void runFetch(const QString &why);
    void tick();
    void notifyWarnings(const QList<wx::Place> &places, qint64 now);
    bool screenLocked() const;

    QVariantMap m_bar, m_panel;
    QProcess m_fetch;
    QFileSystemWatcher m_watch;
    QTimer m_soon, m_minute;
    qint64 m_lastFetch = 0, m_lockedSince = 0;
    QSet<QString> m_seen;          // warnings already told (kept in ~/.local/state/zirah/weather-told.json)
    QSet<uint> m_ours;             // our notifications' ids
};
