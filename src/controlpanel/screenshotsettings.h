#pragma once
// Control Panel › Screenshot & Recording (the canvas board "Screen
// recording", step Settings). The settings are the Screenshot app's own file,
// ~/.config/zirah/screenshot.json: the app reads it at every shot and changes
// some keys itself (its Options menu, the recent colours), so this page
// changes only the key you touched and keeps the rest. Which apps may see the
// screen without asking is the screen-sharing portal's file,
// ~/.config/zirah/screen-apps.json ({app id: "ask" | "allow"}).
#include <QFileSystemWatcher>
#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

class ScreenshotSettings : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Screenshots)
    QML_SINGLETON
    // Every setting, with the app's defaults for the ones never changed
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY changed)
    // Where pictures go, in words: "Pictures › Screenshots"
    Q_PROPERTY(QString saveFolderText READ saveFolderText NOTIFY changed)
    // The apps that asked to see the screen: [{id, name, icon, rule: ask|allow}]
    Q_PROPERTY(QVariantList apps READ apps NOTIFY changed)

public:
    explicit ScreenshotSettings(QObject *parent = nullptr);

    QVariantMap settings() const;
    QString saveFolderText() const;
    QVariantList apps() const { return m_apps; }

    /** Change one setting; "" or why it can't be. */
    Q_INVOKABLE QString set(const QString &key, const QVariant &value);
    /** Folders to save pictures in: [{value: "~/Pictures/Screenshots", label, sub}] */
    Q_INVOKABLE QVariantList folders() const;
    /** An app's rule: "ask", "allow", or "forget" (it asks next time and leaves the list). */
    Q_INVOKABLE QString setRule(const QString &appId, const QString &rule);

    static QVariantMap defaults();

signals:
    void changed();

private:
    void load();
    QString write(const QString &path, const QJsonObject &o);

    QJsonObject m_file;        // screenshot.json as it is on disk
    QJsonObject m_rules;       // screen-apps.json
    QVariantList m_apps;
    QFileSystemWatcher m_watch;
};
