#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// What the desktop does by itself while a laptop runs on its battery
// (Control Panel › Power & Battery › On battery; the choices are each
// person's own, in session.json beside the screen-off times):
//   - batteryDim: the screen a little darker. The brightness from before
//     comes back with the charger, unless you changed it meanwhile.
//   - batteryHz: the built-in screen at 60 pictures a second instead of 120
//     or 144 (ShellController::applyDisplays asks calm()).
//   - batteryPlain: windows without blur, when the effects are on Auto
//     (ShellController::level asks plain()).
// It also asks zirah-power-helper to work out the power mode again when what
// that says is in force (/run/zirah/power) doesn't fit the battery any more:
// at 20% the kernel says nothing, so no udev rule can start it.
// And it tells the helper when a window is full screen on battery, so that a
// game or a film keeps the whole graphics chip in Power saver (0.9.10; the
// helper keeps it in /run/zirah/power-full-screen until "off" or the charger).
#include <QObject>
#include <QTimer>
#include <QVariantMap>

class SessionSettings;
class ShellController;

// Asks zirah-power-helper (no password). Not detached: pkexec refuses a
// program whose parent is gone ("dead parents"), so the low-battery card's
// "Save power" did nothing until 18 December 2026
void powerHelper(const QStringList &args);

class OnBattery : public QObject
{
    Q_OBJECT
public:
    OnBattery(ShellController *shell, SessionSettings *session);

    // Each reading of the battery (ShellController::refreshFacts)
    void read(const QVariantMap &battery);
    bool on() const { return m_on; }
    bool present() const { return m_present; }
    bool plain() const;
    bool calm() const;
    // Whether a window is full screen now (ShellController, as its windows change)
    void setFullScreen(bool any);

    // The brightness that goes with `percent` on battery: four fifths of it,
    // never below a quarter, and a screen that's dark already stays as it is
    static int dimmed(int percent) { return percent <= 30 ? percent : qMax(25, qRound(percent * 0.8)); }

signals:
    // On or off battery, or a choice changed: the screen's rate and the look follow
    void changed();

private:
    void settle();
    void choiceChanged(const QString &key);
    void dim(bool on);
    void checkMode(int percent);
    void checkFullScreen();

    ShellController *m_shell;
    SessionSettings *m_session;
    QTimer m_settle;                 // a plug that wobbles isn't two changes
    bool m_present = false, m_on = false, m_want = false, m_known = false;
    qint64 m_wrongSince = 0, m_askedAt = 0;
    int m_asks = 0;
    bool m_fullScreen = false, m_fullAskedFor = false;
    qint64 m_fullAskedAt = 0;
    int m_fullAsks = 0;
};
