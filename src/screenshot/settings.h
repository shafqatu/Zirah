#pragma once
// Screenshot & Recording settings, ~/.config/zirah/screenshot.json. Control
// Panel's "Screenshot & Recording" page edits the same file, so changes made
// there are picked up live, and saving here keeps keys this build doesn't know.
//
// { "saveFolder": "~/Pictures/Screenshots", "format": "png"|"jpeg"|"webp", "copyToo": true,
//   "thumbnail": true, "shutterSound": false, "pointer": false, "windowShadow": true, "timer": 0,
//   "recordFormat": "mp4"|"webm", "fps": 30|60, "showClicks": true, "microphone": true,
//   "appSound": true, "recentColours": ["#3B82F6", …] }
#include <QFileSystemWatcher>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

class ShotSettings : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString saveFolder READ saveFolder NOTIFY changed)          // as stored ("~/Pictures/Screenshots")
    Q_PROPERTY(QString saveFolderPath READ saveFolderPath NOTIFY changed)  // the real path
    Q_PROPERTY(QString saveFolderLabel READ saveFolderLabel NOTIFY changed) // "Pictures › Screenshots"
    Q_PROPERTY(QString format READ format NOTIFY changed)
    Q_PROPERTY(bool copyToo READ copyToo NOTIFY changed)
    Q_PROPERTY(bool thumbnail READ thumbnail NOTIFY changed)
    Q_PROPERTY(bool shutterSound READ shutterSound NOTIFY changed)
    Q_PROPERTY(bool pointer READ pointer NOTIFY changed)
    Q_PROPERTY(bool windowShadow READ windowShadow NOTIFY changed)
    Q_PROPERTY(int timer READ timer NOTIFY changed)
    Q_PROPERTY(QString recordFormat READ recordFormat NOTIFY changed)
    Q_PROPERTY(int fps READ fps NOTIFY changed)
    Q_PROPERTY(bool showClicks READ showClicks NOTIFY changed)
    Q_PROPERTY(bool microphone READ microphone NOTIFY changed)
    Q_PROPERTY(bool appSound READ appSound NOTIFY changed)
    Q_PROPERTY(QStringList recentColours READ recentColours NOTIFY changed)

  public:
    /** path: the settings file; empty = ~/.config/zirah/screenshot.json. */
    // (no default: QML would make a default-constructible singleton itself, not through create(),
    // and edit a second copy instead of main.cpp's)
    explicit ShotSettings(const QString &path, QObject *parent = nullptr);
    static ShotSettings *instance();
    static ShotSettings *create(QQmlEngine *, QJSEngine *);

    QString saveFolder() const { return m_saveFolder; }
    QString saveFolderPath() const;
    QString saveFolderLabel() const;
    /** "screenshots" (the default), "desktop" or "documents", as stored: "~/Bilder/Screenshots" */
    Q_INVOKABLE static QString standardFolder(const QString &which);
    QString format() const { return m_format; }
    bool copyToo() const { return m_copyToo; }
    bool thumbnail() const { return m_thumbnail; }
    bool shutterSound() const { return m_shutterSound; }
    bool pointer() const { return m_pointer; }
    bool windowShadow() const { return m_windowShadow; }
    int timer() const { return m_timer; }
    QString recordFormat() const { return m_recordFormat; }
    int fps() const { return m_fps; }
    bool showClicks() const { return m_showClicks; }
    bool microphone() const { return m_microphone; }
    bool appSound() const { return m_appSound; }
    QStringList recentColours() const { return m_recent; }

    /** Change one setting and save. Returns false for an unknown key or a value it can't take. */
    Q_INVOKABLE bool set(const QString &key, const QVariant &value);
    /** Put a colour first in the recent list (at most 12 kept). */
    Q_INVOKABLE void addRecentColour(const QString &hex);
    /** Read the file again (Control Panel may have changed it). */
    void reload();

    /** "~/x" or "x" (home-relative) or "/abs" → the real folder. */
    static QString expandFolder(const QString &stored);
    /** The folder as people read it: "Pictures › Screenshots", or the full path outside home. */
    static QString folderLabel(const QString &path);

  signals:
    void changed();

  private:
    void apply(const QJsonObject &o);
    bool save();
    void watch();

    QString m_path;
    QString m_saveFolder = QStringLiteral("~/Pictures/Screenshots");
    QString m_format = QStringLiteral("png");
    bool m_copyToo = true, m_thumbnail = true, m_shutterSound = false, m_pointer = false, m_windowShadow = true;
    int m_timer = 0;
    QString m_recordFormat = QStringLiteral("mp4");
    int m_fps = 30;
    bool m_showClicks = true, m_microphone = true, m_appSound = true;
    QStringList m_recent;
    QFileSystemWatcher m_watcher;
    QTimer m_reload;
    qint64 m_ownWrite = 0;     // when we last wrote the file ourselves (ms), to skip our own change
};
