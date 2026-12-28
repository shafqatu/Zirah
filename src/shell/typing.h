#pragma once
// Typing (docs/design.md "Typing"; canvas boards TypingClipboardEmoji and
// TypingCJK): the shell's side of Fcitx 5, the typing service, and of the
// on-screen keyboard.
//
// FCITX 5 always runs, started here (never by an app, never by Wayfire):
//   - with a clean environment of the shell's choosing and a fixed list of
//     Fcitx add-ons (--disable=all --enable=…): no clipboard, kimpanel,
//     virtual-keyboard or D-Bus doors, never cloud pinyin;
//   - behind the AppArmor profile zirah.fcitx5 (no code from home folders);
//   - with one end of a private socket pair on fd 3 (ZIRAH_TYPING_FD): the
//     Zirah add-on inside Fcitx (src/typing-fcitx) talks to the shell on it
//     and on nothing else, so no other program can type through Fcitx or read
//     what it shows;
//   - the compositor's gate (src/capture/gate.cpp) gives Wayfire's
//     input-method-v1 globals to /usr/bin/fcitx5 only when its parent is a
//     trustworthy /usr/bin/zirah-shell.
//   If it stops, it's started again (at most five times a minute).
//
// THE VIRTUAL KEYBOARD: a Wayland connection of the shell's own
// (zwp_virtual_keyboard_v1, which the gate gives the shell): Ctrl+V to paste
// a copy back, and the on-screen keyboard's keys where no text box has the
// focus. Text boxes get the on-screen keyboard's keys through Fcitx, so
// Pinyin, Hangul and Mozc work from it as from a real keyboard.
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <QJSEngine>
#include <functional>

class QJSEngine;
class QProcess;
class QQmlEngine;
class QSocketNotifier;
class VirtualKeyboard;

class Typing : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Typing)
    QML_SINGLETON

    // Fcitx 5 runs and the Zirah add-on in it has said hello
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
    // The ways to type, in order (Language & Region › Typing):
    // [{id: "keyboard-gb", short: "EN", name: "English (UK)", sub: "Keyboard layout",
    //   lang: "en", addon: ""}, {id: "pinyin", short: "拼", name: "Chinese (Simplified)",
    //   sub: "Pinyin", lang: "zh_CN"}, …]
    Q_PROPERTY(QVariantList methods READ methods NOTIFY methodsChanged)
    // The one in use now (its id) and its short name for the top bar
    Q_PROPERTY(QString current READ current NOTIFY currentChanged)
    Q_PROPERTY(QString currentShort READ currentShort NOTIFY currentChanged)
    // A text box has the focus (Fcitx has a focused input context), and what
    // it's for: "normal", "password", "terminal", "url", "email", "number",
    // "pin", "phone", "name", "date", "time" (text-input's content purpose)
    Q_PROPERTY(bool textFocus READ textFocus NOTIFY focusChanged)
    Q_PROPERTY(QString purpose READ purpose NOTIFY focusChanged)
    // The on-screen keyboard: shown now; what's being composed and the
    // candidates for its strip (Fcitx's own list shows for real keyboards)
    Q_PROPERTY(bool keyboardShown READ keyboardShown WRITE setKeyboardShown NOTIFY keyboardChanged)
    Q_PROPERTY(QString preedit READ preedit NOTIFY candidatesChanged)
    Q_PROPERTY(QStringList candidates READ candidates NOTIFY candidatesChanged)
    Q_PROPERTY(bool hasPrev READ hasPrev NOTIFY candidatesChanged)
    Q_PROPERTY(bool hasNext READ hasNext NOTIFY candidatesChanged)
    // Every language way to type Fcitx has (keyboard layouts left out), for
    // Language & Region › Add a way to type; the same shape as methods
    Q_PROPERTY(QVariantList available READ available NOTIFY availableChanged)
    // Ctrl+Space was pressed a moment ago: the shell shows where it landed
    Q_PROPERTY(bool switching READ switching NOTIFY switchingChanged)
    // The computer has a touch screen (the on-screen keyboard's "touch" mode)
    Q_PROPERTY(bool touchScreen READ touchScreen NOTIFY touchScreenChanged)

public:
    explicit Typing(QObject *parent = nullptr);
    ~Typing() override;
    static Typing *instance();
    static Typing *create(QQmlEngine *, QJSEngine *);

    bool ready() const { return m_ready; }
    QVariantList methods() const { return m_methods; }
    QString current() const { return m_current; }
    QString currentShort() const;
    bool textFocus() const { return m_textFocus; }
    QString purpose() const { return m_purpose; }
    bool keyboardShown() const { return m_keyboardShown; }
    void setKeyboardShown(bool on);
    QString preedit() const { return m_preedit; }
    QStringList candidates() const { return m_candidates; }
    bool hasPrev() const { return m_hasPrev; }
    bool hasNext() const { return m_hasNext; }
    QVariantList available() const { return m_available; }
    bool switching() const { return m_switching; }
    bool touchScreen() const;
    /** Everything Control Panel shows, as JSON (org.zirah.Shell.Typing.State) */
    QString stateJson() const;
    /** Ask Fcitx again what it has (an add-on with an input method came). */
    void refresh();
    /** This desktop is ending for good (a lending being taken back, logging
        out): Fcitx quits the clean way, as when the shell restarts, and isn't
        started again. */
    void finish();
    /** finish(), then @p done once Fcitx has quit, or after @p ms all the
        same if it doesn't (logging out never waits longer for it) */
    void finish(int ms, std::function<void()> done);
    /** The desktop stays after all (logging out was refused): Fcitx again */
    void resume();

    /** Put text where the cursor is, as if typed: through Fcitx into the text
        box that has the focus. A shell panel (Super+V, the emoji picker) that
        had the keyboard is closing, so this waits a moment (up to 600 ms) for
        the app's text box to have the focus again. When no text box gets it
        (an app without text-input, Fcitx not running), @otherwise runs
        instead: the caller puts the text on the clipboard and calls
        pasteKeys(). Never use this for a password field's text: a copy
        marked secret is never kept or offered (clipboard history). */
    void insert(const QString &text, std::function<void()> otherwise);
    Q_INVOKABLE void insertText(const QString &text) { insert(text, {}); }
    /** Press Ctrl+V for the app in front, or Ctrl+Shift+V when that's a
        terminal (Zirah Terminal), through the shell's virtual keyboard, once
        the keyboard is back with the app (after @delayMs). */
    Q_INVOKABLE void pasteKeys(int delayMs = 120);
    /** Keys as if typed, through the virtual keyboard: "ctrl+v", "Return",
        "BackSpace", "Left"… (xkb key names, modifiers ctrl/shift/alt/super). */
    Q_INVOKABLE bool pressKeys(const QString &combo);
    /** The session is locked (the lock screen runs): the shell never types then */
    static bool locked();

    /** Switch to a way of typing (its id), or the next one (Ctrl+Space). */
    Q_INVOKABLE void switchTo(const QString &id);
    Q_INVOKABLE void next();
    /** Language & Region › Typing: the list, in order (ids); its first is
        the one new windows start with. */
    Q_INVOKABLE void setMethods(const QStringList &ids);

    // The on-screen keyboard's keys (OnScreenKeyboard.qml): into the text box
    // through Fcitx (so engines compose), elsewhere through the virtual keyboard
    Q_INVOKABLE void key(const QString &name, const QStringList &mods = {});
    // A screen-keyboard key's letter in the chosen layout (KeyFaces, 0.9.6),
    // straight into the text box: Urdu, Arabic, Pashto and every other layout.
    // The person pressed the key, so it types into password boxes too.
    Q_INVOKABLE void keyText(const QString &text);
    // Text into the text box that has the focus, now; never into a password box
    Q_INVOKABLE void commit(const QString &text);
    // Voice typing's first words of a round: as commit, with a space in front
    // when the box says the cursor is right after a word (spacedFirst() then)
    void commitSpaced(const QString &text);

    // Voice typing (voicetyping.cpp): the words being said shown in the text
    // box (Fcitx's preedit; "" takes them away). False when they can't be
    // shown there: no text box in an app, a password box, Fcitx not running.
    bool showSpoken(const QString &text);
    // Its Undo: take @text out from just before the cursor. Fcitx does it when
    // the box says what it holds and that is what's there; otherwise, when
    // @keysToo, the shell presses Backspace once for each character. @done
    // says whether it was taken out.
    void takeBack(const QString &text, bool keysToo, std::function<void(bool)> done);
    // What the text box with the focus can do: "preedit", "surrounding"
    QStringList focusCan() const { return m_can; }
    // The program Fcitx names for it ("" when it says nothing)
    QString focusProgram() const { return m_program; }
    Q_INVOKABLE void pick(int index);           // a candidate on the strip
    Q_INVOKABLE void page(int dir);             // the strip's previous/next page

    /** The desktop's look for Fcitx's candidate list (TypingLook.qml):
        {bg, border, text, muted, accent, accentText, radius, borderWidth,
        font, fontPx, vertical}. Written as Fcitx's theme "zirah". */
    Q_INVOKABLE void setLook(const QVariantMap &look);

signals:
    void readyChanged();
    void methodsChanged();
    void currentChanged();
    void focusChanged();
    void spacedFirst();     // commitSpaced() put a space in front
    void keyboardChanged();
    void candidatesChanged();
    void availableChanged();
    void switchingChanged();
    void touchScreenChanged();

private:
    void start();
    void stopFcitx();
    void linkGone();
    void writeConfig();
    bool shiftLatin() const;
    void writeLook();
    void readLink();
    void send(const QStringList &fields);
    void heard(const QStringList &fields);
    void setCurrent(const QString &id, bool announce);
    void flushWaiting(bool focused);
    // An add-on joined the running system (zirah-updated's Changed, or
    // Control Panel's Refresh): the CJK fonts, or an input method for Fcitx
    void checkSystem();
    void fontsArrived();
    void restartFcitx();
    static QStringList inputMethodFiles();
    QString focusedAppId() const;

    QProcess *m_fcitx = nullptr;
    int m_link = -1;                           // our end of the socket pair
    QSocketNotifier *m_linkNotifier = nullptr;
    QList<qint64> m_starts;                    // when Fcitx was started, for the limit
    VirtualKeyboard *m_vk = nullptr;
    bool m_quitting = false;
    bool m_hadFcitx = false;                   // Fcitx said hello before: the next hello is a restart
    QStringList m_imFiles;                     // Fcitx's input methods and add-ons when it started
    bool m_cjkSeen = false;                    // the CJK fonts were here (at start, or since they came)
    QString m_restore;                         // the way to type in use before Fcitx started again
    QTimer m_systemTimer;                      // zirah-updated's Changed, a moment later
    bool m_shiftLatin = true;

    bool m_ready = false;
    QVariantList m_methods, m_available;
    QString m_current;
    bool m_textFocus = false;
    QString m_purpose = QStringLiteral("normal");
    bool m_keyboardShown = false;
    QString m_preedit;
    QStringList m_candidates;
    bool m_hasPrev = false, m_hasNext = false;
    bool m_switching = false;
    QTimer m_switchTimer;
    QVariantMap m_look;

    // Text waiting for a text box to have the focus again (insert())
    QString m_waiting;
    std::function<void()> m_otherwise;
    QTimer m_waitTimer;

    QStringList m_can;
    QString m_program;
    // Voice typing's Undo waiting for Fcitx's answer
    QString m_takeBack;
    bool m_takeBackKeys = false;
    std::function<void(bool)> m_takeBackDone;
    QTimer m_takeBackTimer;
};
