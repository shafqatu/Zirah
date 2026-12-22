#pragma once
// Typing help and visual alerts (Control Panel › Accessibility › Typing help
// and › Hearing), the shell's side:
//
//   - sticky, slow and bounce keys live in the compositor (src/a11y-plugin,
//     Wayfire plugin "zirah-a11y"); this applies each person's settings to
//     it (shell.json prefs a11y.sticky, a11y.slow, a11y.slowDelay,
//     a11y.bounce, a11y.bounceDelay, a11y.keysShortcut) and follows what it
//     says: the latched and locked modifiers (the top bar's amber lights,
//     KeysLight.qml) and "Shift five times / held 8 s" (a question, never a
//     change by itself);
//   - visual alerts (pref a11y.alert: none, window, screen): a flash of the
//     window that rang or of the whole screen (AlertFlash.qml), for Zirah
//     apps that call org.zirah.Shell.Alert (Terminal's bell), and for
//     notifications that ask for a sound (Zirah plays none itself).
#include <QElapsedTimer>
#include <QObject>
#include <QRect>
#include <QStringList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;
class WayfireIpc;

class A11yKeys : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(A11yKeys)
    QML_SINGLETON
    // Modifiers sticky keys holds for the next key, and those locked on
    // ("Shift", "Ctrl", "Alt", "Super", "AltGr")
    Q_PROPERTY(QStringList latched READ latched NOTIFY modsChanged)
    Q_PROPERTY(QStringList locked READ locked NOTIFY modsChanged)
    // Pictures of the shell (ZIRAH_SHELL_PICTURE): a flash stays on screen
    Q_PROPERTY(bool holdFlash READ holdFlash CONSTANT)

public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit A11yKeys(QObject *parent);
    static A11yKeys *instance();
    static A11yKeys *create(QQmlEngine *, QJSEngine *);

    QStringList latched() const { return m_latched; }
    QStringList locked() const { return m_locked; }
    bool holdFlash() const;

    /** Something rang: flash its window or the screen, as the person chose.
        appId: the app's id ("org.zirah.Terminal"), its Wayland app id, or ""
        for the window in front; pid: the caller's process, when known. */
    Q_INVOKABLE void alert(const QString &appId, int pid = 0);
    /** A flash to show what each choice looks like (Control Panel › Hearing). */
    Q_INVOKABLE void tryAlert(const QString &kind);
    /** The app window with the keyboard loses it for a moment and gets it back
        (the plugin's zirah-a11y/refocus): its text box meets Fcitx afresh. */
    void refocus();

signals:
    void modsChanged();
    // kind "window" (rect: where the window is, on the main screen) or "screen"
    void flash(const QString &kind, const QRect &rect);

private:
    void connected();
    void onEvent(const QString &name, const QVariantMap &data);
    void applyPrefs(bool force);
    void ask(const QString &what, bool on);

    WayfireIpc *m_ipc;
    QStringList m_latched, m_locked;
    QVariantMap m_applied;          // [zirah-a11y] options as last sent
    QElapsedTimer m_lastFlash;
    uint m_askNote = 0;             // the open question's notification
    QString m_askWhat;
    bool m_askOn = false;
};
