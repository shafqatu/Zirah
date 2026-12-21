#pragma once
// Zirah Terminal as a whole: its windows and the settings they share (zoom,
// the colour scheme, type, cursor, scrollback and bell), the saved commands
// and the computers in ~/.ssh/config for the Commands button.
#include <QElapsedTimer>
#include <QObject>
#include <QQmlEngine>
#include <QSettings>
#include <QVariantList>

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
    Q_INVOKABLE void newWindow(const QString &directory = QString(), const QStringList &command = {});
    Q_INVOKABLE QString displayPath(const QString &path) const;
    Q_INVOKABLE QString homePath() const;
    // Right-click › Look Up “word” (lookupword.h): the word, or "" when the selection isn't one
    Q_INVOKABLE QString lookUpWord(const QString &selection) const;
    Q_INVOKABLE void lookUp(const QString &selection) const;

  signals:
    void settingsChanged();
    void commandsChanged();

  private:
    explicit TerminalApp(QObject *parent = nullptr);
    void setValue(const QString &key, const QVariant &value);
    QSettings m_settings;
    QElapsedTimer m_lastBell;
};
