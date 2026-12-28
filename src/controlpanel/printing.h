#pragma once
// Control Panel › Printers & Scanners: the printers CUPS knows (their state,
// toner or ink, what's printing), each person's own default printer
// (~/.cups/lpoptions, as `lpoptions -d` keeps it: no root), and printers and
// scanners found on the network (Avahi over the system bus, which here only
// listens and starts when asked) or plugged in by USB (ipp-usb serves those on
// localhost:60000–60009 but can't announce them, so the ports are asked).
// Printers that need a driver: older USB ones (CUPS's own usb backend, asked
// through CUPS-Get-Devices: administrators only) and network ones that
// announce raw printing (_pdl-datastream) or LPD (_printer), or IPP without
// driverless printing, are matched by maker and model against the list of
// printers the Printer drivers add-on's free drivers know
// (/usr/share/zirah/printers/free-drivers.tsv: in the image, and the add-on's
// own copy over it once merged), and added with that driver's description.
// Adding and removing run lpadmin: CUPS lets administrators (the lpadmin
// group) do that over its local socket without a password. Everything that
// waits on CUPS, a printer or Avahi runs off the UI thread; while the page is
// open (`active`) the lists refresh by themselves.
#include <QHash>
#include <QList>
#include <QObject>
#include <QPair>
#include <QQmlEngine>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

namespace printing {
// One supply (a toner or ink cartridge), as the printer reports it
struct Marker
{
    QString name, type, color;
    int level = -1, low = -1;
};
// A queue as CUPS keeps it
struct Queue
{
    QString name, info, model, location, deviceUri, stateMessage;
    int state = 3;                         // idle, processing (4), stopped (5)
    QStringList reasons;
    bool accepting = true;
    QList<Marker> markers;
};
// What a network or USB printer says about itself when asked directly: CUPS
// only learns about paper and toner while it prints
struct Device
{
    bool answered = false;
    QStringList reasons;
    QList<Marker> markers;
    QString moreInfo;
};
struct Job
{
    int id = 0;
    QString printer, title, user, app;
    int state = 3, done = 0, total = 0;    // pending (3), held, processing, stopped
};
struct UsbPrinter
{
    int port = 0;
    QString model;
    bool color = false;
};
// A USB printer CUPS's usb backend sees (one that needs a driver, or prints
// over IPP too and is then also on an ipp-usb port)
struct ClassicPrinter
{
    QString uri, makeModel, deviceId;
};
// One refresh, made off the UI thread
struct Snapshot
{
    bool cups = false;
    QList<Queue> queues;
    QList<Job> jobs;
    QString defaultName;
    bool devicesAsked = false, usbAsked = false, classicAsked = false;
    QHash<QString, Device> devices;        // by the queue's device-uri
    QList<UsbPrinter> usb;
    QList<ClassicPrinter> classic;
};
// A printer or scanner Avahi heard of (one DNS-SD service)
struct Service
{
    QString name, type, domain, host, address;
    QList<QPair<int, int>> seen;           // (interface, protocol) it was heard on
    quint16 port = 0;
    QHash<QString, QString> txt;           // keys in lower case
    bool resolving = false, resolved = false, retried = false;
};
}   // namespace printing

class Printing : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Printing)
    QML_SINGLETON
    // The page is open: refresh while it is, and look for printers
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)             // CUPS was asked at least once
    Q_PROPERTY(bool cups READ cups NOTIFY changed)                 // and answered, the last time
    // [{name, title, model, line (model · where), connection (network|usb|other), isDefault, state, stateWords,
    //   kind (ok|warn|bad|busy), note, supplyLabel, supplyNote, supplies [{label, level (-1 unknown), color, low}],
    //   waiting, queueWords, paused, accepting, adminUrl, paperIn, paperOut}]
    Q_PROPERTY(QVariantList printers READ printers NOTIFY changed)
    // [{id, printer, printerTitle, title, sub, state (printing|waiting|held|stopped), percent (-1 not known), stateWords, canCancel}]
    Q_PROPERTY(QVariantList jobs READ jobs NOTIFY changed)
    // Not added yet, or scanners: [{key, name, sub, canPrint, canScan, driverless, usb, scanName,
    //   driver ("": none needed | "free": the Printer drivers know it | "box": a maker's driver in the printer box
    //   knows it | "none": no driver here does), driverName, maker (the maker's name, for "none" and "box")}]
    Q_PROPERTY(QVariantList found READ found NOTIFY foundChanged)
    Q_PROPERTY(bool looking READ looking NOTIFY foundChanged)      // Avahi is listening
    Q_PROPERTY(bool canLook READ canLook NOTIFY foundChanged)      // false once Avahi couldn't be started
    Q_PROPERTY(bool admin READ admin CONSTANT)                     // in the lpadmin group: may add and remove
    // The Printer drivers add-on is in the running system (merged)
    Q_PROPERTY(bool driversHere READ driversHere NOTIFY changed)
    // Adding by an address found a printer the Printer drivers know, but they
    // aren't here: the driver's name ("brlaser"), else ""
    Q_PROPERTY(QString addressNeeds READ addressNeeds NOTIFY changed)
    // What's being done: "test:<name>", "cancel:<id>", "pause:<name>", "add:<key>", "add:address", "remove:<name>"; "" for nothing
    Q_PROPERTY(QString working READ working NOTIFY changed)
    // The printer box (src/printbox): makers' own drivers in one walled box of the computer's.
    // {here, os, drivers: [{package, maker, name, models}], printers, sizeText, updatedText}; {} without one
    Q_PROPERTY(QVariantMap printBox READ printBox NOTIFY changed)
    // This computer is ARM (many makers' drivers are only for Intel and AMD PCs)
    Q_PROPERTY(bool arm READ arm CONSTANT)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    explicit Printing(QObject *parent = nullptr);
    ~Printing() override;

    bool active() const { return m_active; }
    void setActive(bool on);
    bool loaded() const { return m_loaded; }
    bool cups() const { return m_cups; }
    QVariantList printers() const { return m_printers; }
    QVariantList jobs() const { return m_jobs; }
    QVariantList found() const { return m_found; }
    bool looking() const { return m_looking; }
    bool canLook() const { return m_canLook; }
    bool admin() const { return m_admin; }
    bool driversHere() const { return m_driversHere; }
    QString addressNeeds() const { return m_addressNeeds; }
    QString working() const { return m_working; }
    QString error() const { return m_error; }
    QVariantMap printBox() const { return m_printBox; }
    bool arm() const;

    Q_INVOKABLE void refresh();
    // This person's default printer; "" or why not
    Q_INVOKABLE QString setDefault(const QString &name);
    Q_INVOKABLE void printTestPage(const QString &name);
    Q_INVOKABLE void cancelJob(int id, const QString &printer);
    // Pause or resume a printer (administrators)
    Q_INVOKABLE void pause(const QString &name, bool on);
    // Add a printer from `found`
    Q_INVOKABLE void add(const QString &key);
    // An address typed in (192.168.1.20, printer.local, ipp://…): "" if it can be used, else why not
    Q_INVOKABLE QString checkAddress(const QString &text) const;
    Q_INVOKABLE void addAddress(const QString &text);
    Q_INVOKABLE void remove(const QString &name);
    // A printer's own web page, in the web browser; "" or why not
    Q_INVOKABLE QString openUrl(const QString &url) const;
    Q_INVOKABLE void clearError();
    // The maker's own page for Linux drivers ("" when Zirah doesn't know the maker); opened in the browser
    Q_INVOKABLE QString makerPage(const QString &maker) const;
    Q_INVOKABLE QString openMakerPage(const QString &maker) const;
    // The whole printer box, its drivers and printers (an administrator's password)
    Q_INVOKABLE void removePrintBox();

signals:
    void changed();
    void foundChanged();
    void activeChanged();
    // what: test | cancel | pause | add | remove
    void done(const QString &what, bool ok, const QString &message);

private slots:
    void printBoxProgress(const QString &job, const QString &line);
    void itemNew(int iface, int protocol, const QString &name, const QString &type, const QString &domain, uint flags);
    void itemRemove(int iface, int protocol, const QString &name, const QString &type, const QString &domain, uint flags);

private:
    void request(bool devices);
    void apply(const printing::Snapshot &s);
    void rebuild();
    void rebuildFound();
    void startLooking();
    void stopLooking();
    void resolve(const QString &key);
    QHash<QString, QString> resolvedPrinters() const;
    QVariantMap boxPrinterOf(const QString &deviceUri) const;
    bool isAdded(const QString &host, const QString &address, const QString &instance, const QString &uuid) const;
    bool isAddedUsb(int port) const;
    bool isAddedUri(const QString &uri) const;
    void checkDrivers();
    QString queueName(const QString &model) const;
    QString titleOf(const QString &name) const;
    QString uriFor(const QString &text, QString *why) const;
    void runTask(const QString &what, const std::function<QString()> &task, const QString &okMessage);
    void runLpadmin(const QString &what, const QStringList &args, const QString &queue, const QString &title);
    void finish(const QString &what, const QString &why, const QString &okMessage);
    void readPrintBox();
    // A job of the printer box's service (org.zirah.PrintBox): METHOD(args), followed to its end
    void printBoxJob(const QString &what, const QString &method, const QVariantList &args, const QString &okMessage);
    QVariantMap m_printBox;
    QString m_printJob, m_printWhat, m_printOk;

    bool m_active = false, m_loaded = false, m_cups = false, m_looking = false, m_canLook = true, m_admin = false, m_driversHere = false;
    bool m_running = false, m_again = false, m_wantDevices = false;
    int m_ticks = 0, m_generation = 0;
    QString m_user, m_working, m_error, m_default, m_addressNeeds;
    QList<printing::Queue> m_queues;
    QList<printing::Job> m_rawJobs;
    QHash<QString, printing::Device> m_devices;
    QHash<QString, qint64> m_connectingSince;      // queue → when CUPS began trying to reach it (ms since epoch)
    QList<printing::UsbPrinter> m_usb;
    QList<printing::ClassicPrinter> m_classic;
    QHash<QString, printing::Service> m_services;  // by type, domain and name
    QStringList m_browsers;                        // Avahi's service browsers, freed when the page closes
    QHash<QString, QVariantMap> m_foundByKey;
    QVariantList m_printers, m_jobs, m_found;
    QTimer m_tick;
};
