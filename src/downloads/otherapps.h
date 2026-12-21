#pragma once
// Other apps' big downloads. An app in a Linux box (the Debian apps box, the
// Fedora box, a box made in Lockers) or a store app (Flatpak) that saves a
// file bigger than the Firefox hand-over size into Downloads is seen by
// Zirah's security service (src/securityd/downloadwatch.*), which knows the
// writer from its cgroup and leaves small notes in /run/zirah-downloads/<uid>/
// (a folder only this person can read). The user unit
// zirah-downloads-others.path starts Downloads when a note is there; this
// reads and deletes the notes, names the app from its entry in Apps (box apps:
// ~/.local/share/applications/zirah-box-BOX-*.desktop; store apps: their
// exported entry and icon), and hands each to the engine (Engine::otherApp).
//
// The app does its own transfer: no taking over, no pieces, no carrying on
// after a restart. Nothing is opened into the box or the app.
#include <QFileSystemWatcher>
#include <QJsonObject>
#include <QObject>
#include <QTimer>

class Engine;

class OtherApps : public QObject
{
    Q_OBJECT

  public:
    explicit OtherApps(Engine *engine, QObject *parent = nullptr);
    /** Where the notes are: /run/zirah-downloads/<uid> (ZIRAH_DOWNLOADS_NOTES for tests). */
    static QString folder();
    /** Reads (and deletes) the notes waiting there. */
    void readNotes();

  private:
    struct Look
    {
        QString name, icon, home, badge, hue, kind;
    };
    Look lookOf(const QJsonObject &note);
    void watchFolder();

    Engine *m_engine;
    QFileSystemWatcher m_watcher;
    QTimer m_soon;
};
