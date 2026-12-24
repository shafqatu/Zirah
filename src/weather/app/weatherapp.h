#pragma once
// Zirah Weather's window model: your places with their weather, the chosen
// place's now, next 24 hours, nine days, rain and wind, warnings, the sun,
// the settings. It reads what zirah-weather-fetch keeps in the cache and
// starts that fetcher when the window opens, every few minutes while it is
// open, and on Refresh; the app itself never goes online.
#include "wxcore.h"
#include "wxforecast.h"
#include "wxwarn.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

class WeatherApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Weather)
    QML_SINGLETON
    // The sidebar: [{name, line, temp, hi, lo, kind, warn, here, loaded}]
    Q_PROPERTY(QVariantList places READ places NOTIFY changed)
    Q_PROPERTY(int current READ current NOTIFY changed)
    Q_PROPERTY(QVariantMap place READ place NOTIFY changed)
    // The chosen place
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    Q_PROPERTY(QVariantMap now READ now NOTIFY changed)
    Q_PROPERTY(QVariantList hours READ hours NOTIFY changed)     // 24, from the hour that has begun
    Q_PROPERTY(QVariantList days READ days NOTIFY changed)       // up to 9
    Q_PROPERTY(QVariantList wind48 READ wind48 NOTIFY changed)   // 48 hours of wind and gusts (the warning's chart)
    Q_PROPERTY(QVariantMap sun READ sun NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QVariantMap nowcast READ nowcast NOTIFY changed)
    Q_PROPERTY(QVariantList warnings READ warnings NOTIFY changed)
    Q_PROPERTY(QVariantMap status READ status NOTIFY changed)
    Q_PROPERTY(bool fetching READ fetching NOTIFY fetchingChanged)
    // Settings
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY changed)
    Q_PROPERTY(QVariantMap units READ units NOTIFY changed)
    Q_PROPERTY(bool topBar READ topBar NOTIFY changed)
    Q_PROPERTY(bool h24 READ h24 NOTIFY changed)
    Q_PROPERTY(bool placesAvailable READ placesAvailable CONSTANT)
    Q_PROPERTY(QString placesDate READ placesDate CONSTANT)
    Q_PROPERTY(QString userAgent READ userAgentText CONSTANT)

  public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit WeatherApp(QObject *parent);
    ~WeatherApp() override;
    static WeatherApp *instance();
    static WeatherApp *create(QQmlEngine *, QJSEngine *);

    QVariantList places() const { return m_sidebar; }
    int current() const { return m_current; }
    QVariantMap place() const;
    bool loaded() const { return m_forecast.loaded(); }
    QVariantMap now() const { return m_now; }
    QVariantList hours() const { return m_hours; }
    QVariantList days() const { return m_days; }
    QVariantList wind48() const { return m_wind48; }
    QVariantMap sun() const { return m_sun; }
    QString summary() const { return m_summary; }
    QVariantMap nowcast() const { return m_nowcast; }
    QVariantList warnings() const { return m_warnings; }
    QVariantMap status() const { return m_status; }
    bool fetching() const { return m_fetch.state() != QProcess::NotRunning; }
    QVariantMap settings() const;
    QVariantMap units() const;
    bool topBar() const;
    bool h24() const { return m_h24; }
    bool placesAvailable() const;
    QString placesDate() const;
    QString userAgentText() const { return QString::fromLatin1(wx::userAgent()); }

    Q_INVOKABLE void select(int index);
    Q_INVOKABLE void refresh();
    /** Adds a place from the places list or typed coordinates; "" or why not. */
    Q_INVOKABLE QString addPlace(const QVariantMap &place);
    Q_INVOKABLE void removePlace(int index);
    Q_INVOKABLE void movePlace(int from, int to);
    Q_INVOKABLE void setHere(int index);
    Q_INVOKABLE void setSetting(const QString &key, const QVariant &value);
    Q_INVOKABLE void setTopBar(bool on);
    /** The offline list: towns starting with TEXT, with their time now and whether they're yours. */
    Q_INVOKABLE QVariantList search(const QString &text) const;
    Q_INVOKABLE QVariantMap typed(const QString &text) const;
    /** Exactly what Weather sends for a place: {lat, lon, elev} as text. */
    Q_INVOKABLE QVariantMap willSend(const QVariantMap &place) const;
    Q_INVOKABLE void openLink(const QString &url);

    // Numbers in your units
    Q_INVOKABLE QString temp(double celsius) const;               // "3°", "−1°"
    Q_INVOKABLE double tempValue(double celsius) const;
    Q_INVOKABLE QString wind(double ms) const;                    // "6"
    Q_INVOKABLE QString windUnit() const;                         // "m/s"
    Q_INVOKABLE QString rain(double mm) const;                    // "3.5"
    Q_INVOKABLE QString rainUnit() const;                         // "mm"
    Q_INVOKABLE QString clock(double msSinceEpoch) const;         // in the place's time zone
    Q_INVOKABLE QString dateText(double msSinceEpoch) const;      // "Monday 7 December 18:00"

  signals:
    void changed();
    void fetchingChanged();
    void message(const QString &text);

  private:
    void reload();
    void rebuild();
    void runFetch(const QString &why);

    QList<wx::Place> m_list;
    int m_current = 0;
    wx::Forecast m_forecast;
    wx::Settings m_settings;
    bool m_h24 = true;
    QVariantList m_sidebar, m_hours, m_days, m_wind48, m_warnings;
    QVariantMap m_now, m_sun, m_nowcast, m_status;
    QString m_summary;
    QProcess m_fetch;
    QString m_pendingWhy;
    QFileSystemWatcher m_watch;
    QTimer m_reloadSoon, m_tick, m_lookTimer;
};
