#pragma once
// What can make downloads wait, besides the person pausing them: a metered
// network, a low battery, or the set hours. Checked every 10 seconds.
//
// Metered: Zirah's security service says what the network in use is in
// /run/zirah-net/network.json (Control Panel › Network: metered, not metered,
// or guessed for phone hotspots). $XDG_RUNTIME_DIR/zirah/metered, if it
// exists, marks it metered too (for tests).
#include <QObject>
#include <QTimer>

class DownloadSettings;

class Conditions : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool metered READ metered NOTIFY changed)
    Q_PROPERTY(QString networkName READ networkName NOTIFY changed)
    Q_PROPERTY(bool hasBattery READ hasBattery NOTIFY changed)
    Q_PROPERTY(bool onBattery READ onBattery NOTIFY changed)
    Q_PROPERTY(int batteryPercent READ batteryPercent NOTIFY changed)
    Q_PROPERTY(bool batteryLow READ batteryLow NOTIFY changed)      // on battery and below the setting
    Q_PROPERTY(bool outsideHours READ outsideHours NOTIFY changed)  // the schedule is on and now isn't in it

  public:
    explicit Conditions(DownloadSettings *settings, QObject *parent = nullptr);
    bool metered() const { return m_metered; }
    QString networkName() const { return m_network; }
    bool hasBattery() const { return m_hasBattery; }
    bool onBattery() const { return m_onBattery; }
    int batteryPercent() const { return m_percent; }
    bool batteryLow() const;
    bool outsideHours() const;
    /** Seconds until the set hours start (0 when inside them or no schedule). */
    int secondsUntilOpen() const;
    Q_INVOKABLE void refresh();

  signals:
    void changed();

  private:
    DownloadSettings *m_settings;
    QTimer m_timer;
    bool m_metered = false, m_hasBattery = false, m_onBattery = false;
    int m_percent = 100;
    QString m_network;
    bool m_lastOutside = false;
};
