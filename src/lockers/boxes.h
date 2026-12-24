#pragma once
// Linux boxes (the singleton "Boxes"): another Linux, for apps made for it,
// with their windows on Zirah's desktop. Like Distrobox in what it does,
// but walled: a box gets its own home folder (~/Linux files/NAME, mounted as
// its home) and only the folders the person ticks, never the rest of the
// home or the system's files, and runs without extra privileges.
//
// A box is a rootless Podman container (label org.zirah.box=1) made from a
// toolbox image, with the session's Wayland and sound sockets passed in as
// chosen, the person's own user ID inside (--userns keep-id), and sudo inside
// the box only. Its apps go into search and onto the dock as ordinary
// .desktop files (~/.local/share/applications/zirah-box-BOX-APP.desktop,
// X-Zirah-Box=BOX) that start them through zirah-box; its commands as small
// scripts in ~/.local/bin.
//
// USB and serial devices (debug probes, JTAG cables, programmers, logic
// analysers, USB serial ports) go into the boxes whose switch is on, while
// they're plugged in: the switch is a list in
// ~/.config/zirah/lockers/box-devices.json that the agent zirah-box-devices
// follows (boxdevices.cpp), and the computer-wide hardware access is
// /etc/zirah/devboards (zirah-vm-usb's SetBoxDevices). The Electronics
// box is a Debian 13 box with the tools for FPGA, microcontroller and circuit
// work installed inside when it's made, and its switch on.
//
// "Stop when I'm not using it" (off unless turned on, per box): the agent
// zirah-box-idle stops the box once nothing of the person's has run in it for
// the minutes chosen (boxidle.cpp); the boxes and their minutes are in
// ~/.config/zirah/lockers/box-idle.json.
#include "boxfind.h"
#include "rowsmodel.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <functional>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantMap>

namespace lockers
{
class Boxes : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Boxes)
    QML_SINGLETON
    // The Linux systems on offer: [{ key, name, version, image, note, pm }]
    Q_PROPERTY(QVariantList systems READ systems CONSTANT)
    // A box being made: { name, step (1 image, 2 account, 3 apps, 4 ready), text, error, active }
    Q_PROPERTY(QVariantMap making READ making NOTIFY makingChanged)
    // The box whose apps are shown, and its apps (roles: key, name, comment, icon, dock, search, exported, terminal)
    Q_PROPERTY(QString current READ current WRITE setCurrent NOTIFY currentChanged)
    Q_PROPERTY(zirah::RowsModel *apps READ apps CONSTANT)
    Q_PROPERTY(bool scanning READ scanning NOTIFY appsChanged)
    Q_PROPERTY(QStringList commands READ commands NOTIFY appsChanged)
    Q_PROPERTY(QString packageManager READ packageManager NOTIFY appsChanged)
    // An apps box's walls being changed: { box, on, running }
    Q_PROPERTY(QVariantMap changingWalls READ changingWalls NOTIFY changingWallsChanged)
    // Software being added: { box, name, running, ok, log }
    Q_PROPERTY(QVariantMap installing READ installing NOTIFY installingChanged)
    // Packages found by findPackages (boxfind.h): all of them, however many, so
    // they are asked for one by one (foundAt). foundFor: what was looked for;
    // foundFilter: words that narrow them; foundShown: how many of foundCount
    // those leave, the first foundNamed of them by their name
    Q_PROPERTY(int foundCount READ foundCount NOTIFY foundChanged)
    Q_PROPERTY(int foundShown READ foundShown NOTIFY foundChanged)
    Q_PROPERTY(int foundNamed READ foundNamed NOTIFY foundChanged)
    Q_PROPERTY(QString foundFor READ foundFor NOTIFY foundChanged)
    Q_PROPERTY(QString foundFilter READ foundFilter WRITE setFoundFilter NOTIFY foundChanged)
    Q_PROPERTY(bool finding READ finding NOTIFY foundChanged)
    Q_PROPERTY(bool findFailed READ findFailed NOTIFY foundChanged)
    // USB and serial devices: { computer (hardware access on for this
    // computer), strict, switches: [box names with the switch on], running
    // (the agent is answering), devices: [{ id, name, maker, kind, usbId,
    // allowed, nodes, boxes, note }], asking (waiting for polkit) }
    Q_PROPERTY(QVariantMap hardware READ hardware NOTIFY hardwareChanged)
    // The boxes with "Apps that need X11" on (their own X server, zirah-box-x11)
    Q_PROPERTY(QStringList x11Boxes READ x11Boxes NOTIFY x11Changed)
    // This copy of Zirah has the X server for boxes (xwayland-satellite)
    Q_PROPERTY(bool x11Available READ x11Available CONSTANT)
    // A box's X11 being set up: { box, running }, or why it wasn't: { box, error }
    Q_PROPERTY(QVariantMap addingX11 READ addingX11 NOTIFY x11Changed)
    // Boxes that stop by themselves: { minutes: { box: minutes }, boxes: { box:
    // { programs (the person's, running in it), terminals (open ones),
    // minutesLeft } }, stopped: { box: when it last did (ms) } }
    Q_PROPERTY(QVariantMap idle READ idle NOTIFY idleChanged)
    // The Electronics box's tools: { size, installed, extras: [{ key, name, size }] }
    Q_PROPERTY(QVariantMap electronics READ electronics CONSTANT)
    // The current box's doors (0.9.7, boxesdoors.cpp; zirah-box-doors and the keyring say):
    // { box, running,
    //   links: { on, recent: [{ host, at, app, signIn }] },
    //   signins: { on, schemes: [], today: [{ from, to, port, app, why }], open: [{ port, until, app }], back: [{ scheme, at, app }] },
    //   keyring: { on, live, locked, items: [{ label, program, modified }] },
    //   leftOut: { app, count, bytes } (an apps box: what its last install left out) }
    Q_PROPERTY(QVariantMap doors READ doors NOTIFY doorsChanged)

  public:
    // Not default-constructible on purpose: QML would otherwise make a second
    // instance with it (Qt prefers a default constructor to create())
    explicit Boxes(QObject *parent);
    static Boxes *instance();
    static Boxes *create(QQmlEngine *, QJSEngine *) { return instance(); }

    QVariantList systems() const;
    QVariantMap making() const { return m_making; }
    QString current() const { return m_current; }
    void setCurrent(const QString &name);
    zirah::RowsModel *apps() const { return m_apps; }
    bool scanning() const { return m_scanning; }
    QStringList commands() const { return m_commands; }
    QString packageManager() const { return m_pm; }
    QVariantMap installing() const { return m_installing; }
    QVariantMap changingWalls() const { return m_changingWalls; }
    int foundCount() const { return int(m_found.size()); }
    int foundShown() const { return int(m_foundShown.size()); }
    int foundNamed() const { return m_foundNamed; }
    QString foundFor() const { return m_foundFor; }
    QString foundFilter() const { return m_foundFilter; }
    void setFoundFilter(const QString &text);
    bool findFailed() const { return m_findFailed; }
    /** The one at this place in the list shown: { name, summary }. */
    Q_INVOKABLE QVariantMap foundAt(int at) const;
    bool finding() const { return m_finding; }
    QVariantMap hardware() const { return m_hardware; }
    QStringList x11Boxes() const;
    bool x11Available() const;
    QVariantMap addingX11() const { return m_addingX11; }
    QVariantMap idle() const { return m_idle; }
    QVariantMap electronics() const;
    QVariantMap doors() const { return m_doors; }

    // spec = { system (key), image (for "other"), name, shares: [{ path, write }],
    //          windows, sound, gpu, network, usb, admin, licence (this computer's
    //          network ID and name inside: eth0 with its MAC, for FlexNet-style
    //          licences), extras (the Electronics box's optional tools) }
    Q_INVOKABLE QString problemWith(const QVariantMap &spec) const;
    Q_INVOKABLE void make(const QVariantMap &spec);
    Q_INVOKABLE QString homeOf(const QString &name) const;
    Q_INVOKABLE void scan();
    Q_INVOKABLE void setApp(const QString &appKey, bool dock, bool search);
    Q_INVOKABLE void findPackages(const QString &text);
    Q_INVOKABLE void install(const QString &package);
    Q_INVOKABLE void removeBox(const QString &name, bool withHome);
    // An apps box's microphone and cameras (zirah-apps-box walls): the box is
    // made again from a snapshot of itself, so what's installed stays
    Q_INVOKABLE void setMicAndCamera(const QString &name, bool on);
    Q_INVOKABLE QStringList terminalCommand(const QString &name) const;
    // What was done in it, and its ways back (Security Center › Diary, src/diary)
    Q_INVOKABLE void openDiary(const QString &name) const;
    Q_INVOKABLE QString defaultName(const QString &systemKey) const;
    // A box's "USB and serial devices" switch; the first one on also turns on
    // hardware access for this computer (polkit; an administrator at Strict)
    Q_INVOKABLE void setDevices(const QString &name, bool on);
    // Hardware access for this computer off (every box's devices go too)
    Q_INVOKABLE void turnOffHardware();
    // A box's "Apps that need X11": on adds Xwayland inside it (its own
    // Linux's package) and starts its X server; off stops it
    Q_INVOKABLE void setX11(const QString &name, bool on);
    // A box's "Stop when I'm not using it", after so many minutes (0: off)
    Q_INVOKABLE void setStopIdle(const QString &name, int minutes);
    // Asks its agent to look now (it looks by itself once a minute)
    Q_INVOKABLE void lookIdle();
    // This computer's network ID for licences: { iface, mac, hostname }
    Q_INVOKABLE QVariantMap licenceId() const;
    // Its doors: asked again; a switch ("links", "signins", "keyring"); "Empty…" on its keyring
    Q_INVOKABLE void lookAtDoors();
    Q_INVOKABLE void setDoor(const QString &door, bool on);
    Q_INVOKABLE void emptyKeyring();
    // The Calculator for AI tools (0.9.8, aiapps.h): Zirah's entry into the ticked AI apps'
    // settings in the box's home ({claude, codex, kiro}), out of the unticked ones
    Q_INVOKABLE void setAiApps(const QVariantMap &ticks);

  signals:
    void makingChanged();
    void currentChanged();
    void appsChanged();
    void installingChanged();
    void changingWallsChanged();
    void foundChanged();
    void hardwareChanged();
    void x11Changed();
    void idleChanged();
    void doorsChanged();
    void made(const QString &name);
    void message(const QString &text);

  private slots:
    // The security service's news (Standard or Strict may have changed)
    void securityChanged() { readLevel(); }
    // The doors' news, and the box keyrings' (only the box in front is asked again)
    void doorsNews();
    void boxKeyringNews(const QString &box);

  private:
    void setMaking(int step, const QString &text, const QString &error = {});
    void createContainer(const QVariantMap &spec, const QString &image);
    void setUp(const QVariantMap &spec);
    void installTools(const QVariantMap &spec);
    void finishMaking(const QString &name);
    void readHardware();
    void readIdle();
    void readLevel();
    QStringList switches() const;
    void writeSwitches(const QStringList &boxes);
    void askComputer(bool on, std::function<void(bool)> done);
    void readExported();
    void watchApps(const QString &box);
    void exportApp(const QVariantMap &app, bool dock, bool search);
    void setPinned(const QString &desktopId, bool on);
    QString appsDir() const;
    QString desktopIdFor(const QString &box, const QString &appKey) const;

    QVariantMap m_making;
    QString m_current, m_pm;
    zirah::RowsModel *m_apps;
    bool m_scanning = false;
    QStringList m_commands;
    QVariantMap m_installing, m_changingWalls;
    void clearFound();
    void narrowFound();
    QList<FoundPackage> m_found;
    QList<int> m_foundShown;      // places in m_found
    int m_foundNamed = 0;
    QString m_foundFor, m_foundFilter;
    bool m_finding = false, m_findFailed = false;
    int m_findSerial = 0;
    int m_scanSerial = 0;
    QVariantMap m_hardware;
    QVariantMap m_addingX11, m_idle;
    bool m_strict = false;
    QFileSystemWatcher m_hwWatch;
    // The current box's app folders, so that apps added from its terminal show
    // up, and when it was started (a box started again is looked at again)
    QFileSystemWatcher m_appsWatch;
    QTimer m_appsTimer;
    double m_startedAt = 0;
    void watchDoors();
    /** The box went: its doors' switches and record, and its keyring when its home went too. */
    void forgetDoors(const QString &name);
    QVariantMap m_doors;
    bool m_doorsWatched = false;
    int m_doorsAsked = 0;
    QHash<QString, QStringList> m_autoSearch;   // box → app names to put in search once it's scanned
};
}
