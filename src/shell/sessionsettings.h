#pragma once
// A person's own settings for the session, kept in
// ~/.config/zirah/session.json and applied to Wayfire over its IPC socket,
// which takes them at once (Control Panel › Keyboard & Mouse, › Shortcuts,
// › Power & Battery):
//   - "options": Wayfire options that differ from /etc/zirah/wayfire.ini
//     (keyboard layouts and repeat, mouse, touchpad, window shortcuts)
//   - "shortcuts": the app shortcuts' keys (Apps, Terminal, Files, Lock),
//     which the shell registers itself (command/register-binding)
//   - "power": when the screen goes off and the computer sleeps, on battery
//     and plugged in, and what the desktop does by itself on battery
//     (batteryHz, batteryDim, batteryPlain: 1 or 0; onbattery.h does it).
//     The screen goes off through Wayfire's idle plugin;
//     sleep through a swayidle the shell runs, so apps that keep the screen
//     on (a video playing) keep it awake too.
// The power button shows the power menu while a session is open: the shell
// holds logind's handle-power-key lock and binds the key itself, unless the
// person chose Sleep or Shut down for it.
#include <QDBusUnixFileDescriptor>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QTimer>

class QProcess;
class WayfireIpc;

class SessionSettings : public QObject
{
    Q_OBJECT
public:
    SessionSettings(WayfireIpc *ipc, QObject *parent = nullptr);
    ~SessionSettings() override;

    // When the compositor (re)connects: everything again
    void applyAll();
    // From Control Panel ("" puts back Zirah's own)
    QString setOption(const QString &key, const QString &value);
    QString setShortcut(const QString &id, const QString &keys);
    void suspendShortcuts(bool on);
    void setPower(const QString &key, int value);
    int power(const QString &key) const { return powerValue(key); }
    // From the shell's battery facts
    void setBattery(bool present, bool onBattery);

    static QString path();
    // An option as it is now: this person's own, or Zirah's (wayfire.ini)
    QString option(const QString &key) const { return effective(key); }
    // One of shortcuts.h's as this person has it ("" when it has no keys)
    QString keysOf(const QString &id) const;

signals:
    // A key registered as "zirah-shell --input-action NAME" was pressed: the
    // shell does it itself (ShellController::inputAction), no program started
    void inputAction(const QString &name);
    void powerChanged(const QString &key);

private:
    void load();
    void save();
    QString effective(const QString &key) const;
    void applyOption(const QString &key, const QString &value);
    void registerApps();
    void registerOne(const QString &id, const QString &keys, const QString &command, quint64 round);
    void unregisterApps();
    void unregisterId(qint64 bindingId);
    void retryLater();
    void applyIdle();
    void applyPowerButton();
    int powerValue(const QString &key) const;

    WayfireIpc *m_ipc;
    QJsonObject m_options, m_shortcuts, m_power;
    QHash<QString, qint64> m_bindingIds;   // app shortcut → Wayfire's binding id
    quint64 m_round = 0;                   // the registrations' round (a reply from an older one is dropped)
    qint64 m_powerId = 0;                  // the power button's binding
    quint64 m_powerRound = 0;
    bool m_powerPending = false;
    bool m_suspended = false;
    QTimer m_suspendGuard;
    QProcess *m_sleeper = nullptr;
    int m_sleepAfter = 0;                  // seconds, as the sleeper runs now
    bool m_hasBattery = false, m_onBattery = false;
    QHash<QString, QString> m_sent;        // option → the value Wayfire was last given
    QDBusUnixFileDescriptor m_powerKeyLock;
    bool m_retryPending = false;
    int m_retries = 0;
};
