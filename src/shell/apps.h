#pragma once
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QVariantMap>

struct AppEntry {
    QString id;        // desktop file name without ".desktop", e.g. org.gnome.TextEditor
    QString name;
    QString comment;
    QStringList keywords;   // what else people call it, in their language and in English
    QString icon;
    QStringList exec;  // argv, field codes removed
    QString wmClass;
    QStringList categories;
    bool terminal = false;
    QString path;
    // An app from a Linux box (Lockers, X-Ferrix-Box*): the box, its letter and colour for the badge
    QString box, boxLetter, boxHue;
    // A Windows app's program (X-Ferrix-Windows, src/windows/CONTRACT.md): the app's id. Several
    // entries can share one (one app, several programs); no badge: it looks like any app
    QString windows;
    QVariantMap toMap() const;
};

// Reads the system's .desktop files and starts apps as transient user
// services, so they outlive the shell and are grouped for the service manager.
class Apps : public QObject
{
    Q_OBJECT
public:
    explicit Apps(QObject *parent = nullptr);
    void reload();
    const QList<AppEntry> &entries() const { return m_entries; }
    const AppEntry *byId(const QString &id) const;
    // Best match for a Wayland app-id reported by the compositor.
    const AppEntry *forAppId(const QString &appId) const;
    bool launch(const AppEntry &app, const QStringList &extraArgs = {}) const;
    bool launchCommand(const QStringList &argv, const QString &unitHint) const;

signals:
    void changed();

private:
    void readDir(const QString &dir, const QString &prefix = {});
    QList<AppEntry> m_entries;
    QHash<QString, int> m_byId;
};
