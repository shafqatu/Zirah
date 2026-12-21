#pragma once
// Lockers' virtual machines, for the QML pages (the singleton "Machines").
// See vmconfig.h for what a VM is on disk and how QEMU is started.
//
// Each VM runs in the user unit zirah-vm@NAME.service (systemctl --user);
// while it runs Lockers talks to it over QMP (qmp-app.sock): its state,
// pictures of its screen for the cards (screendump), snapshots (QMP jobs),
// folders shared and devices given while it runs. Its window is a second
// start of Lockers (zirah-lockers --vm NAME, vmscreen.h) with a QMP socket
// of its own.
//
// QEMU itself comes as a system add-on, "vm", fetched the first time someone
// makes a VM: Install goes to zirah-updated (org.zirah.Updates on the
// system bus, an administrator's password as for drivers), which merges it
// into /usr at once (Live=yes in its catalog entry).
#include "rowsmodel.h"

#include <QHash>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

class QFileSystemWatcher;
class QNetworkReply;

namespace lockers
{
class Qmp;

class Machines : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Machines)
    QML_SINGLETON
    // One map per VM (see row() in vms.cpp for the keys)
    Q_PROPERTY(QVariantList list READ list NOTIFY listChanged)
    // The VMs' names, in the list's order (changes only when one comes or goes),
    // and a number that changes with every update: pages bind to these and
    // read a VM with machine(name), which a list of maps can't be relied on for
    Q_PROPERTY(QStringList names READ names NOTIFY namesChanged)
    Q_PROPERTY(int revision READ revision NOTIFY listChanged)
    // { running, stopped, count, coresGiven, memGiven (bytes), cpuHistory, busiest, memParts: [{name, bytes}], diskUsed }
    Q_PROPERTY(QVariantMap totals READ totals NOTIFY listChanged)
    // QEMU is on this computer (the add-on is merged)
    Q_PROPERTY(bool qemu READ qemu NOTIFY addonChanged)
    Q_PROPERTY(QString qemuVersion READ qemuVersion NOTIFY addonChanged)
    // The add-on, as zirah-updated sees it: { service (bool: add-ons work
    // here), state, progress, downloadSize, installedSize, published, error, asking }
    Q_PROPERTY(QVariantMap addon READ addon NOTIFY addonChanged)
    Q_PROPERTY(QString hostArch READ hostArch CONSTANT)
    Q_PROPERTY(QString hostArchWords READ hostArchWords CONSTANT)
    Q_PROPERTY(bool kvm READ kvm CONSTANT)
    Q_PROPERTY(int hostCores READ hostCores CONSTANT)
    Q_PROPERTY(double hostMemory READ hostMemory CONSTANT)
    Q_PROPERTY(double freeDisk READ freeDisk NOTIFY listChanged)
    // A VM being made: { name, step, text, progress (0–1, or -1), error }
    Q_PROPERTY(QVariantMap making READ making NOTIFY makingChanged)
    // Disc images found in the usual folders: [{ path, name, size, os, kind, arch, fits, folder, usedBy }]
    Q_PROPERTY(QVariantList discs READ discs NOTIFY discsChanged)
    // Ready-made Linux systems: [{ key, name, version, size, hue, letter }]
    Q_PROPERTY(QVariantList readyMade READ readyMade CONSTANT)
    // While false (the window minimised) screens and numbers pause
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)
    Q_PROPERTY(bool sample READ sample CONSTANT)

public:
    // Not default-constructible on purpose: QML would make an instance of its
    // own with the default constructor (Qt prefers it to create()), a second
    // Machines with its own control connections
    explicit Machines(QObject *parent);
    static Machines *instance();
    static Machines *create(QQmlEngine *, QJSEngine *) { return instance(); }

    QVariantList list() const { return m_list; }
    QStringList names() const { return m_names; }
    int revision() const { return m_revision; }
    QVariantMap totals() const { return m_totals; }
    bool qemu() const;
    QString qemuVersion() const;
    QVariantMap addon() const { return m_addon; }
    QString hostArch() const;
    QString hostArchWords() const;
    bool kvm() const;
    int hostCores() const;
    double hostMemory() const;
    double freeDisk() const;
    QVariantMap making() const { return m_making; }
    QVariantList discs() const { return m_discs; }
    QVariantList readyMade() const;
    bool watching() const { return m_watching; }
    void setWatching(bool on);
    bool sample() const { return m_sample; }

    Q_INVOKABLE QVariantMap machine(const QString &name) const;
    Q_INVOKABLE QVariantMap probe(const QString &path) const;
    Q_INVOKABLE QString suggestName(const QString &os, const QString &kind) const;
    // spec: { source: disc|windows|zirah|ready, name, os, kind, disc, image,
    //   ready (a readyMade key), cores, memoryMB, diskGB, network, startNow,
    //   user, password (ready-made only) }
    Q_INVOKABLE QString problemWith(const QVariantMap &spec) const;
    Q_INVOKABLE void create(const QVariantMap &spec);
    Q_INVOKABLE void dismissMaking();
    Q_INVOKABLE void getQemu();
    Q_INVOKABLE void refreshAddon();

    Q_INVOKABLE void start(const QString &name);
    Q_INVOKABLE void shutDown(const QString &name);
    Q_INVOKABLE void forceStop(const QString &name);
    Q_INVOKABLE void pause(const QString &name);
    Q_INVOKABLE void resume(const QString &name);
    Q_INVOKABLE void remove(const QString &name);
    Q_INVOKABLE void openWindow(const QString &name);
    Q_INVOKABLE void openFolder(const QString &name) const;
    Q_INVOKABLE void setResources(const QString &name, int cores, int memoryMB);
    Q_INVOKABLE void setAtLogin(const QString &name, bool on);
    Q_INVOKABLE void setNetwork(const QString &name, const QString &network);
    Q_INVOKABLE void setDisc(const QString &name, const QString &path);

    // Snapshots: [{ tag, label, when, memory, size, screen }], oldest first
    Q_INVOKABLE QVariantList snapshots(const QString &name) const;
    Q_INVOKABLE void takeSnapshot(const QString &name, const QString &label);
    Q_INVOKABLE void goBack(const QString &name, const QString &tag);
    Q_INVOKABLE void deleteSnapshot(const QString &name, const QString &tag);

    // Shared folders (virtio-fs), also while it runs
    Q_INVOKABLE void addShare(const QString &name, const QString &path, bool readOnly);
    Q_INVOKABLE void removeShare(const QString &name, const QString &tag);
    Q_INVOKABLE QStringList homeFolders() const;
    Q_INVOKABLE QString homePath() const;

    // USB devices on this computer: [{ path, name, sub, kind (key|storage|keyboard|mouse|other), busy, givenTo }]
    Q_INVOKABLE QVariantList usbDevices() const;
    Q_INVOKABLE void giveUsb(const QString &name, const QString &path);
    Q_INVOKABLE void takeUsb(const QString &name, const QString &path);

    Q_INVOKABLE void refreshDiscs();
    // A VM's window (zirah-lockers --vm): QEMU's control socket for Lockers
    // belongs to Lockers' main window, so the window's own actions (folders,
    // devices, snapshots, pause) go over the connection its screen opened
    void useConnectionOf(const QString &name, Qmp *qmp);
    void setOwnConnections(bool on) { m_ownConnections = on; }
    Q_INVOKABLE QString niceSize(double bytes) const;
    Q_INVOKABLE QString since(double secs) const;

signals:
    void listChanged();
    void namesChanged();
    void addonChanged();
    void makingChanged();
    void discsChanged();
    void watchingChanged();
    void snapshotsChanged(const QString &name);
    void usbChanged();
    /** A change finished: ok, and a sentence for the person. */
    void done(const QString &what, bool ok, const QString &message);
    void made(const QString &name);

private slots:
    void onUpdatesChanged();

private:
    struct Live {
        int pid = 0;
        QPointer<Qmp> qmp;
        bool paused = false;
        bool connecting = false;
        QVariantList cpu;            // processor use, % of its cores, last minute
        quint64 ticks = 0;
        qint64 ticksAt = 0;
        double rss = 0;
        qint64 started = 0;
        int shot = 0;                // screen pictures taken (for the cards' URLs)
        bool shooting = false;
        QHash<QString, int> usb;     // device path → fdset
        QString job;                 // a snapshot job running
        std::function<void(const QString &)> jobDone;
    };
    void loadSample();
    void scan();
    void tick();
    void rebuild();
    QVariantMap row(const QString &name, const QJsonObject &cfg) const;
    void connectQmp(const QString &name);
    void onEvent(const QString &name, const QString &event, const QJsonObject &data);
    void screenshot(const QString &name, const QString &to = QString());
    void runJob(const QString &name, const QString &command, const QJsonObject &args, std::function<void(const QString &)> done);
    void run(const QString &program, const QStringList &args, std::function<void(int, QByteArray, QByteArray)> done);
    void systemctl(const QStringList &args, std::function<void(int, QString)> done = {});
    void setMaking(const QString &name, const QString &step, const QString &text, double progress, const QString &error = QString());
    void makeDisk(const QVariantMap &spec, const QString &name);
    void finishMaking(const QVariantMap &spec, const QString &name);
    void download(const QString &url, const QString &to, std::function<void(const QString &)> done);
    bool running(const QString &name) const;
    void restoreStopped(const QString &name, const QString &tag);
    void tryPlug(const QString &name, const QString &tag, const QString &path, const QString &inside, int slot);
    void readAddon();
    qint64 folderSize(const QString &dir) const;
    QHash<QString, qint64> m_starting;   // name → when Start was pressed
    QHash<QString, qint64> m_cfgTime;    // name → vm.json's time (its window changes it too)

    QVariantList m_list;
    QStringList m_names;
    int m_revision = 0;
    QVariantMap m_totals;
    QVariantMap m_addon;
    QVariantMap m_making;
    QVariantList m_discs;
    QHash<QString, QJsonObject> m_cfg;
    QHash<QString, Live> m_live;
    QHash<QString, qint64> m_sizes;
    qint64 m_sizesAt = 0;
    QVariantList m_totalCpu;
    QTimer m_timer;
    QFileSystemWatcher *m_watcher = nullptr;
    QNetworkAccessManager m_net;
    QPointer<QNetworkReply> m_download;
    bool m_watching = true;
    bool m_sample = false;
    bool m_asking = false;
    bool m_ownConnections = true;
    int m_tick = 0;
};
}
