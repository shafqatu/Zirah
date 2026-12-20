#pragma once
// Uninstalling an app: from the dock's Trash (an app dropped on it), the dock
// and launcher menus, and Control Panel › Software (over D-Bus). One dialog
// asks once (with the administrator's password when the app came as a
// package) and the app is removed right away.
//
//   deb packages      the Software helper, through pkexec (see src/admin)
//   Flatpak apps      flatpak uninstall (Flatpak asks polkit itself if needed)
//   Windows apps      ferrix-windows remove ID (no password: the app and its C: drive
//                     are the person's own), the whole app with all its programs
//   apps in a Linux box the person made in Lockers: uninstalled in the box, by its own
//                     package manager (ferrix-apps-box look / remove; no password: the
//                     box is theirs)
//   your own entries  ~/.local/share/applications: the entry goes to the Trash,
//                     with the single-file app it starts when Ferrix's installer
//                     put it in ~/Applications (X-Ferrix-Installed=appimage)
//
// The dialog calls every kind just "App": never the package format.
//
// Apps that are part of Ferrix (its own, and everything the image came with)
// can't be uninstalled; the dialog says so and offers to take them off the dock.
#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QProcess;

class Uninstaller : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Uninstall)
    QML_SINGLETON
    // "", "loading", "ask", "busy", "builtin", "done"
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // {appId, name, icon, kind, kindText, package, version, sizeText, freedText, alsoRemoves, dataFolders,
    //  dataText, needsAdmin, admin, from, error, appFile}; Windows apps: windowsId, appIds, programs;
    //  kind "ownbox": box, boxSystem, letter, hue, boxState (boxremove.h, and "nobox", "down"), needsIt,
    //  otherApps, parts, why, blocked (nothing can be done from here)
    Q_PROPERTY(QVariantMap info READ info NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString doneText READ doneText NOTIFY changed)
  public:
    explicit Uninstaller(QObject *parent = nullptr);
    static Uninstaller *instance();

    QString state() const { return m_state; }
    QVariantMap info() const { return m_info; }
    QString error() const { return m_error; }
    QString doneText() const { return m_doneText; }

    /** Start: look the app up and open the dialog. from: "Trash", "dock", "launcher", "Software" */
    Q_INVOKABLE void ask(const QString &appId, const QString &from);
    Q_INVOKABLE void confirm(const QString &password, bool deleteData);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void dismiss();

  signals:
    void changed();
    /** ask() came while the app before is still being uninstalled: one at a time */
    void stillBusy();

  private:
    void setState(const QString &s, const QString &error = {});
    void runRemoval();
    void removed(bool ok, const QString &message);
    QString boxSaid(const QString &code, const QString &why) const;
    void letBoxRest(const QVariantMap &info);
    QString m_state;
    QVariantMap m_info;
    QString m_error, m_doneText;
    bool m_deleteData = false;
    QProcess *m_process = nullptr;
    int m_generation = 0;   // a newer ask() makes older lookups stale
};
