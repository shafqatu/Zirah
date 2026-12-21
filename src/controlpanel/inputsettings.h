#pragma once
// Control Panel › Keyboard & Mouse and › Shortcuts. Each person's own
// settings live in ~/.config/zirah/session.json; the shell applies them to
// Wayfire at once (src/shell/sessionsettings.cpp). This reads them back, with
// Zirah's shipped values (/etc/zirah/wayfire.ini) for the rest.
#include <QFileSystemWatcher>
#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>

class InputSettings : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Input)
    QML_SINGLETON
    // [{code, name}] in the order they switch
    Q_PROPERTY(QVariantList layouts READ layouts NOTIFY changed)
    // Every layout the system knows, for the picker: [{value, label}]
    Q_PROPERTY(QVariantList allLayouts READ allLayouts CONSTANT)
    Q_PROPERTY(int repeatDelay READ repeatDelay NOTIFY changed)        // ms
    Q_PROPERTY(int repeatRate READ repeatRate NOTIFY changed)          // per second
    Q_PROPERTY(bool numLock READ numLock NOTIFY changed)
    Q_PROPERTY(double mouseSpeed READ mouseSpeed NOTIFY changed)       // -1..1
    Q_PROPERTY(bool mouseNatural READ mouseNatural NOTIFY changed)
    Q_PROPERTY(bool leftHanded READ leftHanded NOTIFY changed)
    Q_PROPERTY(int cursorSize READ cursorSize NOTIFY changed)          // 24, 32, 48
    // Devices plugged in or paired now (rescanned as they come and go)
    Q_PROPERTY(bool touchpad READ touchpad NOTIFY changed)             // one is there
    Q_PROPERTY(bool magicTrackpad READ magicTrackpad NOTIFY changed)   // an Apple one is there
    // Mac keyboards: Apple's (found by their ids) and any named in
    // zirah-input/mac_keyboards: [{name, model, apple, hasFnKey}]
    Q_PROPERTY(QVariantList macKeyboards READ macKeyboards NOTIFY changed)
    // Other keyboards plugged in (USB or Bluetooth) that could be marked as Mac keyboards: [{name, mac}]
    Q_PROPERTY(QVariantList otherKeyboards READ otherKeyboards NOTIFY changed)
    // Wayfire's zirah-input section: ⌘ works as on a Mac; the top row gives
    // F1–F12 first; trackpad gestures; dragging with three fingers (the
    // swipes then take four). What each gesture does is a shell pref
    // (gesture.up/down/pinch/spread), set from the page like the hot corners.
    Q_PROPERTY(bool macKeys READ macKeys NOTIFY changed)
    Q_PROPERTY(bool fnKeysFirst READ fnKeysFirst NOTIFY changed)
    Q_PROPERTY(bool gestures READ gestures NOTIFY changed)
    Q_PROPERTY(bool threeFingerDrag READ threeFingerDrag NOTIFY changed)
    Q_PROPERTY(bool tapToClick READ tapToClick NOTIFY changed)
    Q_PROPERTY(bool touchNatural READ touchNatural NOTIFY changed)
    Q_PROPERTY(bool typingOff READ typingOff NOTIFY changed)
    Q_PROPERTY(double touchSpeed READ touchSpeed NOTIFY changed)
    Q_PROPERTY(bool twoFingerRightClick READ twoFingerRightClick NOTIFY changed)
    // The keyboard at start-up (unlocking the disk) and on the login screen: the system's,
    // localed's X11 layout ("us"), its name, and setting it (an administrator's password)
    Q_PROPERTY(QString startupLayout READ startupLayout NOTIFY changed)
    Q_PROPERTY(QString startupLayoutName READ startupLayoutName NOTIFY changed)
    Q_PROPERTY(bool startupBusy READ startupBusy NOTIFY changed)
    Q_PROPERTY(QString startupError READ startupError NOTIFY changed)
    // [{title, items: [{id, what, keys: [labels], also, binding, editable, changed}]}]
    Q_PROPERTY(QVariantList shortcutGroups READ shortcutGroups NOTIFY changed)
    Q_PROPERTY(bool anyShortcutChanged READ anyShortcutChanged NOTIFY changed)

public:
    explicit InputSettings(QObject *parent = nullptr);

    QVariantList layouts() const;
    QVariantList allLayouts() const;
    int repeatDelay() const { return value("input/kb_repeat_delay").toInt(); }
    int repeatRate() const { return value("input/kb_repeat_rate").toInt(); }
    bool numLock() const { return flag("input/kb_numlock_default_state"); }
    double mouseSpeed() const { return value("input/mouse_cursor_speed").toDouble(); }
    bool mouseNatural() const { return flag("input/mouse_natural_scroll"); }
    bool leftHanded() const { return flag("input/left_handed_mode"); }
    int cursorSize() const { return value("input/cursor_size").toInt(); }
    bool touchpad() const;
    bool magicTrackpad() const;
    QVariantList macKeyboards() const;
    QVariantList otherKeyboards() const;
    bool macKeys() const { return flag("zirah-input/mac_keys"); }
    bool fnKeysFirst() const { return flag("zirah-input/fkeys_first"); }
    bool gestures() const { return flag("zirah-input/gestures"); }
    bool threeFingerDrag() const { return flag("zirah-input/three_finger_drag"); }
    bool tapToClick() const { return flag("input/tap_to_click"); }
    bool touchNatural() const { return flag("input/natural_scroll"); }
    bool typingOff() const { return flag("input/disable_touchpad_while_typing"); }
    double touchSpeed() const { return value("input/touchpad_cursor_speed").toDouble(); }
    bool twoFingerRightClick() const { return value("input/click_method") != QLatin1String("button-areas"); }
    QVariantList shortcutGroups() const;
    bool anyShortcutChanged() const;
    QString startupLayout() const { return m_startupLayout; }
    QString startupLayoutName() const;
    bool startupBusy() const { return m_startupBusy; }
    QString startupError() const { return m_startupError; }

    // Simple settings by name: repeatDelay, repeatRate, numLock, mouseSpeed,
    // mouseNatural, leftHanded, cursorSize, tapToClick, touchNatural,
    // typingOff, touchSpeed, twoFingerRightClick, macKeys, fnKeysFirst,
    // gestures, threeFingerDrag (which also moves the desktop swipe, vswipe, to four fingers)
    Q_INVOKABLE void set(const QString &name, const QVariant &value);
    /** Treat a keyboard (by its device name) as a Mac keyboard, or not (zirah-input/mac_keyboards) */
    Q_INVOKABLE void setMacKeyboard(const QString &name, bool on);
    Q_INVOKABLE void addLayout(const QString &code);
    Q_INVOKABLE void removeLayout(const QString &code);
    /** This layout at start-up and on the login screen too (zirah-settings-helper keyboard) */
    Q_INVOKABLE void useAtStartup(const QString &code);

    // Shortcuts. A key press while waiting for new keys, as Wayfire writes
    // them ("<super> KEY_T"), or "" for a modifier on its own.
    Q_INVOKABLE QString bindingFor(int nativeScanCode, int modifiers) const;
    Q_INVOKABLE QStringList labelsFor(const QString &binding) const;
    // "" if it was set, else why not (what already uses those keys)
    Q_INVOKABLE QString setShortcut(const QString &id, const QString &binding);
    Q_INVOKABLE void resetShortcuts();
    // While the page waits for keys, the desktop's shortcuts are off
    Q_INVOKABLE void waitForKeys(bool on);
    /** The shell's shortcut sheet, kept open (Super+/). */
    Q_INVOKABLE void showSheet() { callShell(QStringLiteral("InputAction"), {QStringLiteral("shortcuts")}); }

signals:
    void changed();

private:
    void load();
    QString value(const QString &key) const;
    bool flag(const QString &key) const { return value(key) == QLatin1String("true"); }
    QString setOption(const QString &key, const QString &value);
    QString callShell(const QString &method, const QVariantList &args);
    QString shortcutValue(const QString &id) const;
    static QString normalized(const QString &binding);

    void readStartupLayout();
    QJsonObject m_options, m_shortcuts;

    // An input device, as /sys/class/input and udev describe it
    struct Device {
        QString name, vendor, product, bus;     // ids as sysfs writes them ("05ac", "0003")
        bool keyboard = false, touchpad = false, mouse = false;
        bool operator==(const Device &) const = default;
    };
    static QList<Device> scanDevices();
    void rescanDevices();
    bool isMacKeyboard(const Device &d) const;
    QList<Device> m_devices;
    QFileSystemWatcher m_devWatch;          // /dev/input: devices coming and going
    QTimer m_rescan;
    QString m_startupLayout, m_startupVariant, m_startupError;
    bool m_startupBusy = false;
    QFileSystemWatcher m_watch;
};
