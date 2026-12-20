#pragma once
// Control Panel › Software: everything installed, wherever it lives (Ferrix
// Store's apps, the Debian apps box and the Fedora box, the person's own Linux
// boxes, signed add-ons, Ferrix's own apps), with sizes; which app opens what
// (~/.config/mimeapps.list) and what starts when you log in (XDG autostart,
// which the shell runs).
//
// Where each comes from:
//   Ferrix Store   flatpak list --system/--user (sizes, origin flathub = checked,
//                  flathub-community = Community), metainfo for the publisher and
//                  a proprietary licence
//   boxes          the Installer's two: /usr/libexec/ferrix/ferrix-apps-box list
//                  (src/lockers/appsbox.cpp); the person's own, made in Lockers:
//                  their apps' entries (ferrix-box-BOX-APP.desktop, X-Ferrix-Box*)
//                  and podman ps, which starts none of them
//   add-ons        ferrix-updated's Addons() on the system bus (Stage C), else
//                  /run/ferrix/addons.json
//   Ferrix's own   the app entries the image came with
//   Windows apps   ferrix-windows list (WindowsApps, below; src/windows/CONTRACT.md)
// Removing goes through the shell's dialog (the same as dragging to the Trash);
// Windows apps are removed here, after asking (no password: they're the person's own).
#include <QObject>
#include <QQmlEngine>
#include <QStringList>
#include <QVariantList>

class SoftwareCatalog : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Software)
    QML_SINGLETON
    Q_PROPERTY(QVariantList apps READ apps NOTIFY appsChanged)
    Q_PROPERTY(QVariantList defaults READ defaults NOTIFY defaultsChanged)
    Q_PROPERTY(QVariantList startup READ startup NOTIFY startupChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY appsChanged)
    // Where software lives: [{ key, name, where, bytes, count, countText, hue, letter }];
    // a box of the person's own has key "box:NAME", own: true and ring: its bytes
    // without the Linux another box here shares with it
    Q_PROPERTY(QVariantList homes READ homes NOTIFY installedChanged)
    // Everything, one row each: [{ key, home, name, sub, appId, icon, bytes, badge, hue, label,
    //                              part, why, action (remove, drivers, none), removeId }]
    Q_PROPERTY(QVariantList installed READ installed NOTIFY installedChanged)
    // The boxes, by home key: { os, title, letter, hue, made, updated, folders, repos, home, mic };
    // the person's own: { own, os, title, letter, hue, made, folders, home, exists, known (Podman said so) }
    Q_PROPERTY(QVariantMap boxes READ boxes NOTIFY installedChanged)
    Q_PROPERTY(bool installedReady READ installedReady NOTIFY installedChanged)
    // For pictures: the filter and order to start with (FERRIX_SOFTWARE_FILTER, FERRIX_SOFTWARE_SORT)
    Q_PROPERTY(QString startFilter READ startFilter CONSTANT)
    Q_PROPERTY(QString startSort READ startSort CONSTANT)

  public:
    explicit SoftwareCatalog(QObject *parent = nullptr);
    QVariantList apps() const { return m_apps; }
    QVariantList defaults() const { return m_defaults; }
    QVariantList startup() const { return m_startup; }
    bool ready() const { return m_ready; }
    QVariantList homes() const { return m_homes; }
    QVariantList installed() const { return m_installed; }
    QVariantMap boxes() const { return m_boxes; }
    bool installedReady() const { return m_installedReady; }
    QString startFilter() const { return qEnvironmentVariable("FERRIX_SOFTWARE_FILTER"); }
    QString startSort() const { return qEnvironmentVariable("FERRIX_SOFTWARE_SORT"); }

    Q_INVOKABLE void refreshInstalled();
    /** A box package with no window of its own (pkg:BOX:PACKAGE): taken out by ferrix-apps-box; removed() says how it went */
    Q_INVOKABLE void removePackage(const QString &removeId);
    Q_INVOKABLE QString openStore();
    Q_INVOKABLE QString openInLockers(const QString &box);

    Q_INVOKABLE void refresh();
    Q_INVOKABLE QString setDefault(const QString &category, const QString &appId);
    Q_INVOKABLE QString setStartup(const QString &file, bool on);
    Q_INVOKABLE QString addStartup(const QString &appId);
    Q_INVOKABLE QString removeStartup(const QString &file);
    /** Apps that can start with the session and aren't listed yet: [{ id, name }] */
    Q_INVOKABLE QVariantList startupCandidates() const;

  signals:
    void appsChanged();
    void defaultsChanged();
    void startupChanged();
    void installedChanged();
    void removed(bool ok, const QString &message);

  private:
    void loadDefaults();
    void loadStartup();
    QVariantList m_apps, m_defaults, m_startup, m_homes, m_installed;
    QVariantMap m_boxes;
    bool m_ready = false, m_installedReady = false, m_collecting = false, m_again = false;
};

class QProcess;

// Control Panel › Software › Windows apps (src/windows/CONTRACT.md): what
// `ferrix-windows list` says (each app's app.json with its size and whether
// it's open), and its page's changes through `set`, `reset` and `remove`,
// one command at a time and never waited for. The words never name the
// runtime. FERRIX_WINDOWS_SAMPLE (src/windows/sample.json) gives pictures
// without it: the list comes from the file and changes stay in memory.
class WindowsAppsCatalog : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(WindowsApps)
    QML_SINGLETON
    // The list was read once
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    // Windows apps are part of this copy of Ferrix (list's "runtime" isn't null)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    // app.json + {size, running, sizeText, addedText, iconPath, dir}; each program + {iconPath}
    Q_PROPERTY(QVariantList apps READ apps NOTIFY changed)
    // The app being reset or removed, and which ("reset", "remove")
    Q_PROPERTY(QString busyId READ busyId NOTIFY changed)
    Q_PROPERTY(QString busyWhat READ busyWhat NOTIFY changed)

  public:
    explicit WindowsAppsCatalog(QObject *parent = nullptr);
    bool ready() const { return m_ready; }
    bool available() const { return m_available; }
    QVariantList apps() const { return m_apps; }
    QString busyId() const { return m_busyId; }
    QString busyWhat() const { return m_busyWhat; }

    Q_INVOKABLE void refresh();
    /** One of its settings (frame, scale, graphics, windows, network, folders, drives); shown at once */
    Q_INVOKABLE void setSetting(const QString &id, const QString &key, const QVariant &value);
    /** Forget its settings (ferrix-windows reset); finished() says how it went */
    Q_INVOKABLE void reset(const QString &id);
    /** Remove the app, its programs and its drive: no password, it's the person's own */
    Q_INVOKABLE void remove(const QString &id);
    /** Start one of its programs; "" or why not */
    Q_INVOKABLE QString open(const QString &id, int program);
    /** Its C: drive (WIN/apps/<id>/upper/drive_c) in Files; "" or why not */
    Q_INVOKABLE QString showDrive(const QString &id);

  signals:
    void changed();
    void finished(const QString &what, const QString &id, bool ok, const QString &message);

  private:
    struct Job { QString what, id; QStringList args; };
    void runNext();
    void listed(const QByteArray &json);
    QVariantMap appById(const QString &id) const;
    QVariantList m_apps;
    QList<Job> m_jobs;
    QProcess *m_job = nullptr, *m_list = nullptr;
    QString m_busyId, m_busyWhat;
    bool m_ready = false, m_available = false, m_listAgain = false;
};
