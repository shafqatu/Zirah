#pragma once
// Control Panel › Power & Battery. The battery's facts come from the battery
// itself (/sys/class/power_supply); power modes, the 80% charge limit, the lid
// and the power button go through zirah-power-helper (root, through pkexec;
// no password for the person at the computer); when the screen goes off and
// the computer sleeps is each person's own, kept by the shell (session.json).
// ZIRAH_POWER_TEST_ROOT, in development only, reads /sys from another folder
// so the laptop parts can be seen in a virtual machine.
#include <QFileSystemWatcher>
#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantMap>

class PowerSettings : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Power)
    QML_SINGLETON
    // {present, percent, state (charging|discharging|full|not-charging), time, health, cycles, limitSupported, limitOn}
    Q_PROPERTY(QVariantMap battery READ battery NOTIFY changed)
    // Modes this computer offers ([] if none): power-saver, balanced, performance
    Q_PROPERTY(QStringList modes READ modes NOTIFY changed)
    Q_PROPERTY(QString mode READ mode NOTIFY changed)                 // plugged in (or a desktop's)
    Q_PROPERTY(QString modeBattery READ modeBattery NOTIFY changed)   // on battery
    // In force now, and why: chosen | low (Power saver came on at saverAt) | asked (the low-battery card)
    Q_PROPERTY(QString modeNow READ modeNow NOTIFY changed)
    Q_PROPERTY(QString modeWhy READ modeWhy NOTIFY changed)
    // Power saver by itself at this percentage, 0 never
    Q_PROPERTY(int saverAt READ saverAt NOTIFY changed)
    // Backups and Store updates wait for the charger
    Q_PROPERTY(bool backgroundWaits READ backgroundWaits NOTIFY changed)
    // On battery what can sleep does (zirah-power-helper's "deep"; on unless switched off)
    Q_PROPERTY(bool deepSaving READ deepSaving NOTIFY changed)
    Q_PROPERTY(int brightness READ brightness NOTIFY changed)         // percent, -1 when the screen has none to set
    Q_PROPERTY(bool hasLid READ hasLid CONSTANT)
    Q_PROPERTY(QString lid READ lid NOTIFY changed)                   // sleep | lock | nothing
    Q_PROPERTY(QString powerButton READ powerButton NOTIFY changed)   // menu | sleep | shutdown
    // Seconds (0 = never): screenOffBattery, screenOffAC, sleepBattery, sleepAC; and 1 or 0:
    // batteryHz, batteryDim, batteryPlain (src/shell/onbattery.h)
    Q_PROPERTY(QVariantMap idle READ idle NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    // The page is open: the battery is read again every 10 s
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)

public:
    explicit PowerSettings(QObject *parent = nullptr);

    QVariantMap battery() const { return m_battery; }
    QStringList modes() const { return m_modes; }
    QString mode() const { return m_mode; }
    QString modeBattery() const { return m_modeBattery; }
    QString modeNow() const { return m_modeNow; }
    QString modeWhy() const { return m_modeWhy; }
    int saverAt() const { return m_saverAt; }
    bool backgroundWaits() const { return m_backgroundWaits; }
    bool deepSaving() const { return m_deepSaving; }
    int brightness() const { return m_brightness; }
    bool hasLid() const { return m_hasLid; }
    QString lid() const { return m_lid; }
    QString powerButton() const { return m_powerButton; }
    QVariantMap idle() const;
    QString error() const { return m_error; }
    bool busy() const { return m_busy; }
    bool watching() const { return m_tick.isActive(); }
    void setWatching(bool on);

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setMode(const QString &mode);
    Q_INVOKABLE void setModeBattery(const QString &mode);
    Q_INVOKABLE void setSaverAt(int percent);
    Q_INVOKABLE void setBackgroundWaits(bool on);
    Q_INVOKABLE void setDeepSaving(bool on);
    Q_INVOKABLE void setChargeLimit(bool on);
    Q_INVOKABLE void setLid(const QString &what);
    Q_INVOKABLE void setPowerButton(const QString &what);
    Q_INVOKABLE void setIdle(const QString &key, int seconds);

signals:
    void changed();
    void watchingChanged();

private:
    QString sys(const QString &path) const;
    void readBattery();
    void batteryTick();
    void readModes();
    void readBrightness();
    void readButtons();
    void helper(const QStringList &args);

    QVariantMap m_battery;
    QStringList m_modes;
    QString m_modeBattery, m_modeNow, m_modeWhy;
    int m_saverAt = 20, m_brightness = -1;
    bool m_backgroundWaits = true;
    bool m_deepSaving = true;
    QString m_mode, m_lid = QStringLiteral("sleep"), m_powerButton = QStringLiteral("menu"), m_error;
    QJsonObject m_idle;
    bool m_hasLid = false, m_busy = false;
    QTimer m_tick;
};
