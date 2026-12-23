#pragma once
// Zirah Terminal as a whole: its windows and the settings they share (zoom,
// the colour scheme, type, cursor, scrollback and bell), the saved commands
// and the computers in ~/.ssh/config for the Commands button.
#include <QElapsedTimer>
#include <QObject>
#include <QQmlEngine>
#include <QSettings>
#include <QHash>
#include <QVariantList>
#include <QVariantMap>

class QQmlApplicationEngine;

class TerminalApp : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int zoom READ zoom WRITE setZoom NOTIFY settingsChanged)   // percent
    // Colours (Looks.js SCHEMES): "" matches the desktop. With the day and
    // night pair on, dayScheme shows while the desktop is light and
    // nightScheme while it is dark ("" in either: the desktop's own)
    Q_PROPERTY(QString scheme READ scheme WRITE setScheme NOTIFY settingsChanged)
    Q_PROPERTY(bool pairOn READ pairOn WRITE setPairOn NOTIFY settingsChanged)
    Q_PROPERTY(QString dayScheme READ dayScheme WRITE setDayScheme NOTIFY settingsChanged)
    Q_PROPERTY(QString nightScheme READ nightScheme WRITE setNightScheme NOTIFY settingsChanged)
    // Settings: "" / 0 keep the desktop's monospace font and the theme's size and cursor
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY settingsChanged)
    Q_PROPERTY(int fontSize READ fontSize WRITE setFontSize NOTIFY settingsChanged)
    Q_PROPERTY(QString cursorShape READ cursorShape WRITE setCursorShape NOTIFY settingsChanged)   // "", block, beam, underline
    Q_PROPERTY(bool cursorBlink READ cursorBlink WRITE setCursorBlink NOTIFY settingsChanged)
    Q_PROPERTY(int scrollbackLines READ scrollbackLines WRITE setScrollbackLines NOTIFY settingsChanged)
    Q_PROPERTY(QString bell READ bell WRITE setBell NOTIFY settingsChanged)   // flash, sound, off
    Q_PROPERTY(QVariantList commands READ commands NOTIFY commandsChanged)    // [{ name, command }]
    // ---- 0.9.6: Looks › Background (L1). "" while unset: see-through on the
    // Full and Balanced effects, plain on Basic (as before)
    Q_PROPERTY(QString background READ background WRITE setBackground NOTIFY settingsChanged)   // plain, see-through, wallpaper, picture, gradient
    Q_PROPERTY(QString picture READ picture WRITE setPicture NOTIFY settingsChanged)            // a picture's path, for "picture"
    Q_PROPERTY(int pictureFade READ pictureFade WRITE setPictureFade NOTIFY settingsChanged)    // percent, 0..90
    Q_PROPERTY(int pictureSoften READ pictureSoften WRITE setPictureSoften NOTIFY settingsChanged)   // blur, px, 0..20
    Q_PROPERTY(QString pictureFit READ pictureFit WRITE setPictureFit NOTIFY settingsChanged)   // fill, fit, centre, tile
    // Your own colour schemes (L2), from the wallpaper (L4) and from files (L3):
    // [{ name, kind: dark|light, from: own|wallpaper|file, bg, fg, cursor, selection, selectionText, palette: [16] }]
    Q_PROPERTY(QVariantList ownSchemes READ ownSchemes NOTIFY ownSchemesChanged)
    // Type and cursor (L5, L6)
    Q_PROPERTY(int fontWeight READ fontWeight WRITE setFontWeight NOTIFY settingsChanged)        // 300..700 (400 regular)
    Q_PROPERTY(qreal lineSpacing READ lineSpacing WRITE setLineSpacing NOTIFY settingsChanged)   // 1.0..1.6; 0: the theme's
    Q_PROPERTY(qreal letterSpacing READ letterSpacing WRITE setLetterSpacing NOTIFY settingsChanged)   // px, -1..3
    Q_PROPERTY(bool ligatures READ ligatures WRITE setLigatures NOTIFY settingsChanged)          // joined symbols (=> != as one sign)
    Q_PROPERTY(bool boldBright READ boldBright WRITE setBoldBright NOTIFY settingsChanged)        // bold text in the bright colours
    Q_PROPERTY(bool cursorGlide READ cursorGlide WRITE setCursorGlide NOTIFY settingsChanged)
    Q_PROPERTY(QString cursorColour READ cursorColour WRITE setCursorColour NOTIFY settingsChanged)   // "": the scheme's
    // Behaviour (Settings › Behaviour)
    Q_PROPERTY(bool dimSides READ dimSides WRITE setDimSides NOTIFY settingsChanged)            // L7
    Q_PROPERTY(bool clickMoves READ clickMoves WRITE setClickMoves NOTIFY settingsChanged)      // F13
    Q_PROPERTY(bool pasteAsk READ pasteAsk WRITE setPasteAsk NOTIFY settingsChanged)            // F10
    Q_PROPERTY(bool notifyLong READ notifyLong WRITE setNotifyLong NOTIFY settingsChanged)      // F2
    Q_PROPERTY(bool showProgress READ showProgress WRITE setShowProgress NOTIFY settingsChanged) // F2
    Q_PROPERTY(bool rootTint READ rootTint WRITE setRootTint NOTIFY settingsChanged)            // F5
    Q_PROPERTY(bool copyOnSelect READ copyOnSelect WRITE setCopyOnSelect NOTIFY settingsChanged)
    Q_PROPERTY(bool restoreTabs READ restoreTabs WRITE setRestoreTabs NOTIFY settingsChanged)   // F9
    // Your own profiles (F4), besides Zirah, the Lockers boxes and ~/.ssh/config's servers:
    // [{ name, command, folder, scheme, background, picture }] ("" in any: as usual)
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY profilesChanged)
    // Keys you changed (F12): { actionId: ["Ctrl+Shift+T", …] }; [] takes an action's keys away
    Q_PROPERTY(QVariantMap keyOverrides READ keyOverrides NOTIFY keysChanged)
    // A repair shop's account (Lend it safely, shopbox.h): new sides open in the shop's own
    // box, as root inside it only, with shopCommand
    Q_PROPERTY(bool shopBox READ shopBox CONSTANT)
    Q_PROPERTY(QStringList shopCommand READ shopCommand CONSTANT)

  public:
    static TerminalApp *instance();
    static TerminalApp *create(QQmlEngine *, QJSEngine *);
    static void setEngine(QQmlApplicationEngine *engine);

    int zoom() const;
    void setZoom(int percent);
    QString scheme() const;
    void setScheme(const QString &name);
    bool pairOn() const;
    void setPairOn(bool on);
    QString dayScheme() const;
    void setDayScheme(const QString &name);
    QString nightScheme() const;
    void setNightScheme(const QString &name);
    QString fontFamily() const;
    void setFontFamily(const QString &family);
    int fontSize() const;
    void setFontSize(int px);
    QString cursorShape() const;
    void setCursorShape(const QString &shape);
    bool cursorBlink() const;
    void setCursorBlink(bool on);
    int scrollbackLines() const;
    void setScrollbackLines(int lines);
    QString bell() const;
    void setBell(const QString &mode);
    QVariantList commands() const;
    QString background() const;
    void setBackground(const QString &mode);
    QString picture() const;
    void setPicture(const QString &path);
    int pictureFade() const;
    void setPictureFade(int percent);
    int pictureSoften() const;
    void setPictureSoften(int px);
    QString pictureFit() const;
    void setPictureFit(const QString &fit);
    QVariantList ownSchemes() const;
    int fontWeight() const;
    void setFontWeight(int w);
    qreal lineSpacing() const;
    void setLineSpacing(qreal s);
    qreal letterSpacing() const;
    void setLetterSpacing(qreal px);
    bool ligatures() const;
    void setLigatures(bool on);
    bool boldBright() const;
    void setBoldBright(bool on);
    bool cursorGlide() const;
    void setCursorGlide(bool on);
    QString cursorColour() const;
    void setCursorColour(const QString &c);
    bool dimSides() const;
    void setDimSides(bool on);
    bool clickMoves() const;
    void setClickMoves(bool on);
    bool pasteAsk() const;
    void setPasteAsk(bool on);
    bool notifyLong() const;
    void setNotifyLong(bool on);
    bool showProgress() const;
    void setShowProgress(bool on);
    bool rootTint() const;
    void setRootTint(bool on);
    bool copyOnSelect() const;
    void setCopyOnSelect(bool on);
    bool restoreTabs() const;
    void setRestoreTabs(bool on);
    QVariantList profiles() const;
    QVariantMap keyOverrides() const;
    bool shopBox() const;
    QStringList shopCommand() const;

    /** Monospaced font families installed, for Settings › Font. */
    Q_INVOKABLE QStringList monoFonts() const;
    /** Save a command for the Commands button (a new name, or an existing one replaced). */
    Q_INVOKABLE void saveCommand(const QString &name, const QString &command);
    Q_INVOKABLE void removeCommand(int index);
    /** The newest line of the shell's history (zsh or bash), for "Save a command…". */
    Q_INVOKABLE QString lastCommand() const;
    /** The computers named in ~/.ssh/config (and the files it includes): [{ name, detail }]. */
    Q_INVOKABLE QVariantList sshHosts() const;
    /** Open a folder in Zirah Files. */
    Q_INVOKABLE void openInFiles(const QString &folder) const;
    /** The bell's sound (Settings › Bell › Sound), at most a few times a second. */
    Q_INVOKABLE void ringBell();

    /** A new window in `directory`, running the shell or `command`. */
    // restore: a window from last time ({tabs, current}, takeSession)
    Q_INVOKABLE void newWindow(const QString &directory = QString(), const QStringList &command = {}, const QVariantMap &restore = {});
    Q_INVOKABLE QString displayPath(const QString &path) const;
    Q_INVOKABLE QString homePath() const;
    // Right-click › Look Up “word” (lookupword.h): the word, or "" when the selection isn't one
    Q_INVOKABLE QString lookUpWord(const QString &selection) const;
    Q_INVOKABLE void lookUp(const QString &selection) const;

    // ---- 0.9.6 -------------------------------------------------------------------------
    /** Keep a scheme of your own (a new name, or `oldName` renamed and replaced). */
    Q_INVOKABLE void saveScheme(const QVariantMap &scheme, const QString &oldName = QString());
    Q_INVOKABLE void removeScheme(const QString &name);
    /** Keep a profile of your own (a new name, or `oldName` replaced). */
    Q_INVOKABLE void saveProfile(const QVariantMap &profile, const QString &oldName = QString());
    Q_INVOKABLE void removeProfile(const QString &name);
    /** New keys for an action (as QKeySequence's portable text); resetKeys gives back its own. */
    Q_INVOKABLE void setKeys(const QString &action, const QStringList &keys);
    Q_INVOKABLE void resetKeys(const QString &action);
    Q_INVOKABLE void resetAllKeys();
    /** The newest commands of the shell's history: [{ command, when (epoch s, 0 if unknown) }], newest first, no repeats. */
    Q_INVOKABLE QVariantList recentCommands(int max = 20) const;
    /** Zirah's file picker (the desktop portal) → fileChosen(purpose, path). `save`: a file to write, named `name`. */
    Q_INVOKABLE void chooseFile(const QString &purpose, const QString &title, bool save = false, const QString &name = QString());
    /** A desktop notification with one button ("" for none) → notificationClicked(tag) when it or its button is pressed. */
    Q_INVOKABLE void notify(const QString &tag, const QString &title, const QString &body, const QString &button);
    /** The Dock's progress for Terminal: 0..1, or below 0 for none (every window's, the furthest behind). */
    Q_INVOKABLE void setProgress(const QString &window, qreal value);
    /** Open a web address in the browser, or a file (at a line, in Notes; a folder in Files; others with their app). */
    Q_INVOKABLE void openLink(const QString &url) const;
    Q_INVOKABLE bool openFile(const QString &path, int line = 0) const;
    Q_INVOKABLE QString resolvePath(const QString &path, const QString &folder) const;   // "" when there is no such file
    Q_INVOKABLE void copyText(const QString &text) const;
    Q_INVOKABLE QString clipboardText() const;
    /** The tabs of every window, for next time (F9): [{ tabs: [{ profile, layout }], current }] */
    Q_INVOKABLE void saveSession(const QString &window, const QVariantMap &state);
    Q_INVOKABLE void forgetSession(const QString &window);
    /** What saveSession kept last time, once (the first window of a Terminal started without a command). */
    Q_INVOKABLE QVariantList takeSession();
    Q_INVOKABLE QString hostName() const;

  signals:
    void settingsChanged();
    void commandsChanged();
    void ownSchemesChanged();
    void profilesChanged();
    void keysChanged();
    void fileChosen(const QString &purpose, const QString &path);
    void notificationClicked(const QString &tag);

  private slots:
    void onPortalResponse(uint response, const QVariantMap &results);
    void onNotificationAction(uint id, const QString &key);

  private:
    explicit TerminalApp(QObject *parent = nullptr);
    void setValue(const QString &key, const QVariant &value);
    void writeSession();
    QSettings m_settings;
    QElapsedTimer m_lastBell;
    QString m_choosing;
    QHash<uint, QString> m_notes;          // notification id → tag
    QHash<QString, qreal> m_progress;      // window → its progress
    QVariantMap m_session;                 // window → its tabs
    bool m_sessionTaken = false;
};
