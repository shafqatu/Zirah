#include "printing.h"
#include "opener.h"
#include "../printbox/makers.h"
#include "../printbox/paths.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSysInfo>
#include <QUrl>
#include <QtConcurrent>

#include <cups/cups.h>

#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <memory>

using namespace printing;

namespace {
const QString kAvahi = QStringLiteral("org.freedesktop.Avahi");
const QString kAvahiServer = QStringLiteral("org.freedesktop.Avahi.Server");
const QString kAvahiBrowser = QStringLiteral("org.freedesktop.Avahi.ServiceBrowser");
// IPP printers (AirPrint, IPP Everywhere, Mopria) and eSCL scanners (AirScan)
const QString kIpp = QStringLiteral("_ipp._tcp"), kIpps = QStringLiteral("_ipps._tcp");
const QString kUscan = QStringLiteral("_uscan._tcp"), kUscans = QStringLiteral("_uscans._tcp");
// Older network printers: raw printing on port 9100 (_pdl-datastream) and LPD
// (_printer); these always need a driver
const QString kPdl = QStringLiteral("_pdl-datastream._tcp"), kLpd = QStringLiteral("_printer._tcp");
const QStringList kTypes{kIpp, kIpps, kUscan, kUscans, kPdl, kLpd};
constexpr uint kAvahiLocal = 8 | 16;                 // AVAHI_LOOKUP_RESULT_LOCAL | AVAHI_LOOKUP_RESULT_OUR_OWN
constexpr int kUsbFirst = 60000, kUsbLast = 60009;   // where ipp-usb serves printers plugged in by USB
const char *const kTestPage = "/usr/share/cups/data/testprint";
const QString kNotAnswering = QStringLiteral("zirah-not-answering");
// The printers the Printer drivers add-on's free drivers know: "key <TAB>
// ppd-name <TAB> driver" (mkosi/addons/printer-drivers/printers.py). The image
// has a copy; the add-on's own copy lies over it once merged, and the add-on's
// extension-release file says it's merged.
const char *const kFreeList = "/usr/share/zirah/printers/free-drivers.tsv";
const QString kDriversMark = QStringLiteral("/usr/lib/extension-release.d/extension-release.printer-drivers");

using Ipp = std::unique_ptr<ipp_t, void (*)(ipp_t *)>;
Ipp own(ipp_t *ipp) { return Ipp(ipp, ippDelete); }

const char *noPassword(const char *, http_t *, const char *, const char *, void *) { return nullptr; }

// A connection of this thread's own, to cupsd (its local socket) or to a
// printer. libcups keeps its state per thread, so each worker sets it up;
// closing after use lets cupsd go idle and stop (it's socket-activated).
class Connection
{
public:
    Connection()
    {
        prepare();
        m_http = httpConnect2(cupsServer(), ippPort(), nullptr, AF_UNSPEC, cupsEncryption(), 1, 5000, nullptr);
    }
    Connection(const char *host, int port, bool tls, int msec)
    {
        prepare();
        m_http = httpConnect2(host, port, nullptr, AF_UNSPEC, tls ? HTTP_ENCRYPTION_ALWAYS : HTTP_ENCRYPTION_IF_REQUESTED, 1, msec, nullptr);
        // A printer that went to sleep mid-answer mustn't hold the refresh up
        if (m_http) httpSetTimeout(m_http, 5.0, nullptr, nullptr);
    }
    ~Connection()
    {
        if (m_http) httpClose(m_http);
    }
    Connection(const Connection &) = delete;
    Connection &operator=(const Connection &) = delete;
    http_t *http() const { return m_http; }

private:
    // Never ask for a password: started from a terminal, libcups would wait there for one
    static void prepare() { cupsSetPasswordCB2(noPassword, nullptr); }
    http_t *m_http = nullptr;
};

QString text(ipp_attribute_t *a, int i = 0)
{
    const char *s = ippGetString(a, i, nullptr);
    return s ? QString::fromUtf8(s) : QString();
}

QStringList texts(ipp_attribute_t *a)
{
    QStringList out;
    for (int i = 0; i < ippGetCount(a); ++i) out << text(a, i);
    return out;
}

QList<int> integers(ipp_attribute_t *a)
{
    QList<int> out;
    for (int i = 0; i < ippGetCount(a); ++i) out << ippGetInteger(a, i);
    return out;
}

template <size_t N>
void requestAttributes(ipp_t *request, const char *const (&names)[N])
{
    ippAddStrings(request, IPP_TAG_OPERATION, IPP_TAG_KEYWORD, "requested-attributes", int(N), nullptr, names);
}

void addUser(ipp_t *request)
{
    ippAddString(request, IPP_TAG_OPERATION, IPP_TAG_NAME, "requesting-user-name", nullptr, cupsUser());
}

bool ok(const Ipp &response) { return response && ippGetStatusCode(response.get()) <= IPP_STATUS_OK_CONFLICTING; }

// The marker-* attributes come as parallel lists
struct MarkerLists
{
    QStringList names, types, colors;
    QList<int> levels, lows;
    bool take(const char *name, ipp_attribute_t *a)
    {
        if (!strcmp(name, "marker-names")) names = texts(a);
        else if (!strcmp(name, "marker-types")) types = texts(a);
        else if (!strcmp(name, "marker-colors")) colors = texts(a);
        else if (!strcmp(name, "marker-levels")) levels = integers(a);
        else if (!strcmp(name, "marker-low-levels")) lows = integers(a);
        else return false;
        return true;
    }
    QList<Marker> markers() const
    {
        QList<Marker> out;
        for (int i = 0; i < names.size(); ++i) out << Marker{names.at(i), types.value(i), colors.value(i), levels.value(i, -1), lows.value(i, -1)};
        return out;
    }
};

const char *const kQueueAttributes[] = {"printer-name", "printer-info", "printer-make-and-model", "printer-location", "device-uri",
                                        "printer-state", "printer-state-reasons", "printer-state-message", "printer-is-accepting-jobs",
                                        "marker-names", "marker-types", "marker-colors", "marker-levels", "marker-low-levels"};
const char *const kDeviceAttributes[] = {"printer-state-reasons", "printer-more-info",
                                         "marker-names", "marker-types", "marker-colors", "marker-levels", "marker-low-levels"};
// client-info (which app printed it) is newer IPP; CUPS skips what it doesn't know
const char *const kJobAttributes[] = {"job-id", "job-name", "job-state", "job-printer-uri", "job-originating-user-name",
                                      "job-impressions", "job-impressions-completed", "job-pages", "job-pages-completed",
                                      "job-media-sheets-completed", "client-info"};

QList<Queue> readQueues(ipp_t *response)
{
    QList<Queue> out;
    Queue q;
    MarkerLists m;
    const auto endGroup = [&] {
        if (!q.name.isEmpty()) {
            q.markers = m.markers();
            out << q;
        }
        q = Queue();
        m = MarkerLists();
    };
    // Each printer's attributes are a group; a separator (no name) or another group ends it
    for (ipp_attribute_t *a = ippFirstAttribute(response); a; a = ippNextAttribute(response)) {
        const char *name = ippGetName(a);
        if (ippGetGroupTag(a) != IPP_TAG_PRINTER || !name) {
            endGroup();
            continue;
        }
        if (!strcmp(name, "printer-name")) q.name = text(a);
        else if (!strcmp(name, "printer-info")) q.info = text(a);
        else if (!strcmp(name, "printer-make-and-model")) q.model = text(a);
        else if (!strcmp(name, "printer-location")) q.location = text(a);
        else if (!strcmp(name, "device-uri")) q.deviceUri = text(a);
        else if (!strcmp(name, "printer-state")) q.state = ippGetInteger(a, 0);
        else if (!strcmp(name, "printer-state-reasons")) q.reasons = texts(a);
        else if (!strcmp(name, "printer-state-message")) q.stateMessage = text(a);
        else if (!strcmp(name, "printer-is-accepting-jobs")) q.accepting = ippGetBoolean(a, 0);
        else m.take(name, a);
    }
    endGroup();
    return out;
}

QList<Job> readJobs(http_t *http)
{
    ipp_t *request = ippNewRequest(IPP_OP_GET_JOBS);
    ippAddString(request, IPP_TAG_OPERATION, IPP_TAG_URI, "printer-uri", nullptr, "ipp://localhost/");
    addUser(request);
    ippAddString(request, IPP_TAG_OPERATION, IPP_TAG_KEYWORD, "which-jobs", nullptr, "not-completed");
    ippAddBoolean(request, IPP_TAG_OPERATION, "my-jobs", 0);
    requestAttributes(request, kJobAttributes);
    const Ipp response = own(cupsDoRequest(http, request, "/"));
    QList<Job> out;
    if (!ok(response)) return out;
    Job j;
    int sheets = 0, pages = 0, pagesDone = 0, impressions = 0, impressionsDone = -1;
    const auto endGroup = [&] {
        if (j.id > 0) {
            j.total = impressions > 0 ? impressions : pages;
            j.done = impressionsDone >= 0 ? impressionsDone : pagesDone > 0 ? pagesDone : sheets;
            out << j;
        }
        j = Job();
        sheets = pages = pagesDone = impressions = 0;
        impressionsDone = -1;
    };
    for (ipp_attribute_t *a = ippFirstAttribute(response.get()); a; a = ippNextAttribute(response.get())) {
        const char *name = ippGetName(a);
        if (ippGetGroupTag(a) != IPP_TAG_JOB || !name) {
            endGroup();
            continue;
        }
        if (!strcmp(name, "job-id")) j.id = ippGetInteger(a, 0);
        else if (!strcmp(name, "job-name")) j.title = text(a);
        else if (!strcmp(name, "job-state")) j.state = ippGetInteger(a, 0);
        else if (!strcmp(name, "job-printer-uri")) j.printer = text(a).section(u'/', -1);
        else if (!strcmp(name, "job-originating-user-name")) j.user = text(a);
        else if (!strcmp(name, "job-impressions")) impressions = ippGetInteger(a, 0);
        else if (!strcmp(name, "job-impressions-completed")) impressionsDone = ippGetInteger(a, 0);
        else if (!strcmp(name, "job-pages")) pages = ippGetInteger(a, 0);
        else if (!strcmp(name, "job-pages-completed")) pagesDone = ippGetInteger(a, 0);
        else if (!strcmp(name, "job-media-sheets-completed")) sheets = ippGetInteger(a, 0);
        else if (!strcmp(name, "client-info")) {
            if (ipp_t *info = ippGetCollection(a, 0))
                if (ipp_attribute_t *client = ippFindAttribute(info, "client-name", IPP_TAG_ZERO)) j.app = text(client);
        }
    }
    endGroup();
    return out;
}

QString lpoptionsFile() { return QDir::homePath() + QStringLiteral("/.cups/lpoptions"); }

// The default this person chose ("Default NAME" in ~/.cups/lpoptions)
QString lpoptionsDefault()
{
    QFile f(lpoptionsFile());
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    for (const QString &line : QString::fromUtf8(f.readAll()).split(u'\n')) {
        const QStringList words = line.simplified().split(u' ');
        if (words.size() >= 2 && words.at(0).compare(QLatin1String("Default"), Qt::CaseInsensitive) == 0) return words.at(1).section(u'/', 0, 0);
    }
    return {};
}

// As libcups decides it: LPDEST or PRINTER, then lpoptions, then the computer's default
QString defaultFor(http_t *http, const QList<Queue> &queues)
{
    const auto exists = [&](const QString &name) {
        return !name.isEmpty() && std::any_of(queues.begin(), queues.end(), [&](const Queue &q) { return q.name == name; });
    };
    for (const QString &name : {qEnvironmentVariable("LPDEST"), qEnvironmentVariable("PRINTER"), lpoptionsDefault()})
        if (exists(name)) return name;
    ipp_t *request = ippNewRequest(IPP_OP_CUPS_GET_DEFAULT);
    static const char *const names[] = {"printer-name"};
    requestAttributes(request, names);
    const Ipp response = own(cupsDoRequest(http, request, "/"));
    if (!ok(response)) return {};
    ipp_attribute_t *a = ippFindAttribute(response.get(), "printer-name", IPP_TAG_NAME);
    return a ? text(a) : QString();
}

struct Parts
{
    QString scheme, host, resource;
    int port = 0;
};

Parts split(const QString &uri)
{
    Parts p;
    char scheme[32], user[256], host[256], resource[1024];
    const QByteArray u = uri.toUtf8();
    if (httpSeparateURI(HTTP_URI_CODING_ALL, u.constData(), scheme, int(sizeof scheme), user, int(sizeof user), host, int(sizeof host), &p.port,
                        resource, int(sizeof resource)) < HTTP_URI_STATUS_OK)
        return p;
    p.scheme = QString::fromUtf8(scheme).toLower();
    p.host = QString::fromUtf8(host).toLower();
    if (p.host.endsWith(u'.')) p.host.chop(1);
    p.resource = QString::fromUtf8(resource);
    return p;
}

bool isLoopback(const QString &host)
{
    return host == QLatin1String("localhost") || host == QLatin1String("127.0.0.1") || host == QLatin1String("::1") || host == QLatin1String("[::1]");
}

// "Brother MFC-L2710DW series._ipp._tcp.local" → "brother mfc-l2710dw series"
QString instanceOf(const QString &serviceHost)
{
    static const QRegularExpression type(QStringLiteral("\\._(ipps?|pdl-datastream|printer|ipp-tls|uscans?)\\._tcp"));
    const int at = serviceHost.indexOf(type);
    return (at > 0 ? serviceHost.left(at) : serviceHost).toLower();
}

// Where to ask a queue's printer directly, if it can be: its ipp:// address,
// or what Avahi resolved a dnssd:// one to
QString deviceAddress(const QString &deviceUri, const QHash<QString, QString> &resolved)
{
    // (the printer box's queues: only Zirah's own CUPS reaches the queue door, src/printbox)
    if (deviceUri.startsWith(QLatin1String(printbox::kQueueUriPrefix))) return {};
    const Parts p = split(deviceUri);
    if (p.scheme == QLatin1String("ipp") || p.scheme == QLatin1String("ipps")) return deviceUri;
    if (p.scheme == QLatin1String("dnssd")) return resolved.value(p.host);
    return {};
}

Device askDevice(const QString &uri)
{
    Device d;
    const Parts p = split(uri);
    const bool tls = p.scheme == QLatin1String("ipps");
    if (p.host.isEmpty() || (!tls && p.scheme != QLatin1String("ipp"))) return d;
    const QByteArray host = p.host.toUtf8(), u = uri.toUtf8(), resource = (p.resource.isEmpty() ? QStringLiteral("/") : p.resource).toUtf8();
    const Connection c(host.constData(), p.port > 0 ? p.port : 631, tls, 2500);
    if (!c.http()) return d;
    ipp_t *request = ippNewRequest(IPP_OP_GET_PRINTER_ATTRIBUTES);
    ippAddString(request, IPP_TAG_OPERATION, IPP_TAG_URI, "printer-uri", nullptr, u.constData());
    addUser(request);
    requestAttributes(request, kDeviceAttributes);
    const Ipp response = own(cupsDoRequest(c.http(), request, resource.constData()));
    if (!ok(response)) return d;
    d.answered = true;
    MarkerLists m;
    for (ipp_attribute_t *a = ippFirstAttribute(response.get()); a; a = ippNextAttribute(response.get())) {
        const char *name = ippGetName(a);
        if (!name || ippGetGroupTag(a) != IPP_TAG_PRINTER) continue;
        if (!strcmp(name, "printer-state-reasons")) d.reasons = texts(a);
        else if (!strcmp(name, "printer-more-info")) d.moreInfo = text(a);
        else m.take(name, a);
    }
    d.markers = m.markers();
    return d;
}

// ipp-usb serves each IPP-over-USB printer on its own port, from 60000 up
QList<UsbPrinter> probeUsb()
{
    QList<UsbPrinter> out;
    for (int port = kUsbFirst; port <= kUsbLast; ++port) {
        const Connection c("localhost", port, false, 500);
        if (!c.http()) continue;
        const QByteArray uri = QStringLiteral("ipp://localhost:%1/ipp/print").arg(port).toUtf8();
        ipp_t *request = ippNewRequest(IPP_OP_GET_PRINTER_ATTRIBUTES);
        ippAddString(request, IPP_TAG_OPERATION, IPP_TAG_URI, "printer-uri", nullptr, uri.constData());
        addUser(request);
        static const char *const names[] = {"printer-make-and-model", "printer-info", "color-supported"};
        requestAttributes(request, names);
        const Ipp response = own(cupsDoRequest(c.http(), request, "/ipp/print"));
        if (!ok(response)) continue;
        UsbPrinter p;
        p.port = port;
        if (ipp_attribute_t *a = ippFindAttribute(response.get(), "printer-make-and-model", IPP_TAG_ZERO)) p.model = text(a);
        if (p.model.isEmpty())
            if (ipp_attribute_t *a = ippFindAttribute(response.get(), "printer-info", IPP_TAG_ZERO)) p.model = text(a);
        if (ipp_attribute_t *a = ippFindAttribute(response.get(), "color-supported", IPP_TAG_BOOLEAN)) p.color = ippGetBoolean(a, 0);
        out << p;
    }
    return out;
}

struct Ask
{
    bool devices = false, usb = false, classic = false;
    QHash<QString, QString> resolved;      // a dnssd service's full name (lower case) → its ipp:// address
};

Snapshot gather(const Ask &ask)
{
    Snapshot s;
    {
        const Connection c;
        if (!c.http()) return s;
        ipp_t *request = ippNewRequest(IPP_OP_CUPS_GET_PRINTERS);
        addUser(request);
        requestAttributes(request, kQueueAttributes);
        const Ipp response = own(cupsDoRequest(c.http(), request, "/"));
        // No printers yet is an answer too ("No destinations added")
        const ipp_status_t status = response ? ippGetStatusCode(response.get()) : cupsLastError();
        if (status > IPP_STATUS_OK_CONFLICTING && status != IPP_STATUS_ERROR_NOT_FOUND) return s;
        s.cups = true;
        if (response) s.queues = readQueues(response.get());
        s.jobs = readJobs(c.http());
        s.defaultName = defaultFor(c.http(), s.queues);
    }
    // The printers themselves, after cupsd's connection is closed
    if (ask.devices) {
        s.devicesAsked = true;
        for (const Queue &q : std::as_const(s.queues)) {
            const QString address = deviceAddress(q.deviceUri, ask.resolved);
            if (!address.isEmpty()) s.devices.insert(q.deviceUri, askDevice(address));
        }
    }
    if (ask.usb) {
        s.usbAsked = true;
        s.usb = probeUsb();
    }
    // USB printers that need a driver: CUPS's own usb backend sees them (and
    // the ones on ipp-usb ports too). Only administrators may ask.
    // (CUPS-Get-Devices itself, as lpinfo -v asks: CUPS 2.4 calls libcups'
    // cupsGetDevices deprecated with the rest of its driver functions.) The
    // answer is one group of attributes per device.
    if (ask.classic) {
        const Connection c;
        if (c.http()) {
            ipp_t *request = ippNewRequest(IPP_OP_CUPS_GET_DEVICES);
            ippAddInteger(request, IPP_TAG_OPERATION, IPP_TAG_INTEGER, "timeout", 5);
            ippAddString(request, IPP_TAG_OPERATION, IPP_TAG_NAME, "include-schemes", nullptr, "usb");
            addUser(request);
            const Ipp response = own(cupsDoRequest(c.http(), request, "/"));
            if (ok(response)) {
                s.classicAsked = true;
                ClassicPrinter one;
                const auto keep = [&] {
                    if (one.uri.startsWith(QLatin1String("usb://"))) s.classic << one;
                    one = ClassicPrinter();
                };
                for (ipp_attribute_t *a = ippFirstAttribute(response.get()); a; a = ippNextAttribute(response.get())) {
                    const char *name = ippGetName(a);
                    if (!name) {
                        keep();
                        continue;
                    }
                    if (ippGetGroupTag(a) != IPP_TAG_PRINTER) continue;
                    if (!strcmp(name, "device-uri")) one.uri = text(a);
                    else if (!strcmp(name, "device-make-and-model")) one.makeModel = text(a);
                    else if (!strcmp(name, "device-id")) one.deviceId = text(a);
                }
                keep();
            }
        }
    }
    return s;
}

// Before adding one by its address: does it answer, and print without a driver?
struct Probe
{
    bool answered = false, driverless = false;
    QString model, deviceId;
};

Probe probe(const QString &uri)
{
    Probe out;
    const Parts p = split(uri);
    const bool tls = p.scheme == QLatin1String("ipps");
    const QByteArray host = p.host.toUtf8(), u = uri.toUtf8(), resource = (p.resource.isEmpty() ? QStringLiteral("/") : p.resource).toUtf8();
    const Connection c(host.constData(), p.port > 0 ? p.port : 631, tls, 4000);
    if (!c.http()) return out;
    ipp_t *request = ippNewRequest(IPP_OP_GET_PRINTER_ATTRIBUTES);
    ippAddString(request, IPP_TAG_OPERATION, IPP_TAG_URI, "printer-uri", nullptr, u.constData());
    addUser(request);
    static const char *const names[] = {"printer-make-and-model", "printer-info", "document-format-supported", "printer-device-id"};
    requestAttributes(request, names);
    const Ipp response = own(cupsDoRequest(c.http(), request, resource.constData()));
    if (!ok(response)) return out;
    out.answered = true;
    if (ipp_attribute_t *a = ippFindAttribute(response.get(), "printer-device-id", IPP_TAG_ZERO)) out.deviceId = text(a);
    if (ipp_attribute_t *a = ippFindAttribute(response.get(), "printer-make-and-model", IPP_TAG_ZERO)) out.model = text(a);
    if (out.model.isEmpty())
        if (ipp_attribute_t *a = ippFindAttribute(response.get(), "printer-info", IPP_TAG_ZERO)) out.model = text(a);
    // What IPP Everywhere (PWG raster) and AirPrint (Apple raster) print from
    if (ipp_attribute_t *a = ippFindAttribute(response.get(), "document-format-supported", IPP_TAG_ZERO)) {
        const QStringList formats = texts(a);
        out.driverless = formats.contains(QLatin1String("image/pwg-raster")) || formats.contains(QLatin1String("image/urf"))
                      || formats.contains(QLatin1String("application/pdf"));
    }
    return out;
}

QString cupsWhy(const QString &fallback, const QString &needsAdmin)
{
    const ipp_status_t s = cupsLastError();
    if (s == IPP_STATUS_ERROR_FORBIDDEN || s == IPP_STATUS_ERROR_NOT_AUTHORIZED || s == IPP_STATUS_ERROR_NOT_AUTHENTICATED
        || s == IPP_STATUS_ERROR_CUPS_AUTHENTICATION_CANCELED)
        return needsAdmin;
    if (s == IPP_STATUS_ERROR_SERVICE_UNAVAILABLE) return Printing::tr("The printing service isn’t answering. Try again in a moment.");
    if (s == IPP_STATUS_ERROR_NOT_FOUND) return Printing::tr("That isn’t there any more.");
    if (s == IPP_STATUS_ERROR_NOT_ACCEPTING_JOBS) return Printing::tr("The printer isn’t taking prints right now.");
    const QString detail = QString::fromUtf8(cupsLastErrorString()).trimmed();
    return detail.isEmpty() ? fallback : Printing::tr("%1 (%2)").arg(fallback, detail);
}

// What a reason says, without its severity ("media-empty-error" → "media-empty");
// "-report" ones are only for information
QSet<QString> problems(const QStringList &reasons)
{
    QSet<QString> out;
    for (QString r : reasons) {
        if (r.endsWith(QLatin1String("-report"))) continue;
        if (r.endsWith(QLatin1String("-warning"))) r.chop(8);
        else if (r.endsWith(QLatin1String("-error"))) r.chop(6);
        out.insert(r);
    }
    return out;
}

// "A", "A and B", "A, B and C"
QString listWords(const QStringList &items)
{
    if (items.size() < 2) return items.value(0);
    return Printing::tr("%1 and %2").arg(items.mid(0, items.size() - 1).join(QStringLiteral(", ")), items.last());
}

QString colourFor(const QString &name, const QString &reported)
{
    const QString n = name.toLower();
    // The design's own inks for the usual four; a printer's own colour otherwise
    if (n.contains(QLatin1String("cyan"))) return QStringLiteral("#06B6D4");
    if (n.contains(QLatin1String("magenta"))) return QStringLiteral("#D946EF");
    if (n.contains(QLatin1String("yellow"))) return QStringLiteral("#EAB308");
    if (n.contains(QLatin1String("black"))) return QStringLiteral("#1F2937");
    static const QRegularExpression hex(QStringLiteral("#[0-9A-Fa-f]{6}"));
    const QRegularExpressionMatch m = hex.match(reported);
    return m.hasMatch() ? m.captured(0) : QStringLiteral("#64748B");
}

QString cleanModel(QString model)
{
    // What CUPS adds to a driverless queue's model
    static const QRegularExpression extra(QStringLiteral("\\s*[-,]\\s*(IPP Everywhere|driverless).*$"), QRegularExpression::CaseInsensitiveOption);
    return model.remove(extra).trimmed();
}

// ---- Which free driver knows a printer ----
// A printer's maker and model as one key: lower case, letters and digits
// only, Hewlett-Packard as HP, the maker's name not repeated in the model and
// no "series" at its end ("Brother", "HL-L2300D series" → "brother|hll2300d").
// printers.py's key_of makes the list's keys the same way.
QString normWord(const QString &s)
{
    QString l = s.toLower();
    l.replace(QLatin1String("hewlett-packard"), QLatin1String("hp"));
    l.replace(QLatin1String("hewlett packard"), QLatin1String("hp"));
    QString out;
    for (const QChar ch : std::as_const(l))
        if ((ch >= u'a' && ch <= u'z') || (ch >= u'0' && ch <= u'9')) out += ch;
    return out;
}

QString keyOf(const QString &mfg, const QString &mdl)
{
    const QString m = normWord(mfg);
    QString d = normWord(mdl);
    if (m.isEmpty() || d.isEmpty() || !(m.at(0) >= u'a' && m.at(0) <= u'z')) return {};
    if (d.startsWith(m)) d = d.mid(m.size());
    if (d.endsWith(QLatin1String("series"))) d.chop(6);
    return d.isEmpty() ? QString() : m + u'|' + d;
}

// "Brother HL-L2300D series": the first word is the maker
QString keyOfName(const QString &makeAndModel)
{
    const QString s = makeAndModel.trimmed();
    const int sp = s.indexOf(u' ');
    return sp > 0 ? keyOf(s.left(sp), s.mid(sp + 1)) : QString();
}

// An IEEE 1284 device ID's fields ("MFG:Brother;MDL:HL-L2300D series;…"), keys in upper case
QHash<QString, QString> idFields(const QString &deviceId)
{
    QHash<QString, QString> out;
    for (const QString &part : deviceId.split(u';')) {
        const int colon = part.indexOf(u':');
        if (colon > 0) out.insert(part.left(colon).trimmed().toUpper(), part.mid(colon + 1).trimmed());
    }
    return out;
}

struct FreeDriver
{
    QString ppd, driver;
    bool box = false;    // a maker's driver in the printer box (src/printbox's drivers.tsv)
    QString maker;
};

// The printer box's drivers: key <TAB> ppd <TAB> package <TAB> make and model (src/printbox/paths.h)
const QHash<QString, FreeDriver> &boxDrivers()
{
    static QHash<QString, FreeDriver> list;
    static qint64 when = -1;
    struct stat st {};
    const qint64 now = stat(printbox::kDrivers, &st) == 0 ? qint64(st.st_mtim.tv_sec) * 1000000000 + st.st_mtim.tv_nsec + st.st_size : 0;
    if (now == when) return list;
    when = now;
    list.clear();
    QFile f(QString::fromLatin1(printbox::kDrivers));
    if (f.open(QIODevice::ReadOnly))
        for (const QByteArray &line : f.readAll().split('\n')) {
            const QList<QByteArray> c = line.split('\t');
            if (c.size() < 4 || list.contains(QString::fromUtf8(c.at(0)))) continue;
            const QString makeModel = QString::fromUtf8(c.at(3));
            const printbox::Maker *m = printbox::makerIn(makeModel);
            list.insert(QString::fromUtf8(c.at(0)), FreeDriver{QString::fromUtf8(c.at(1)), makeModel, true, m ? QString::fromLatin1(m->name) : makeModel.section(u' ', 0, 0)});
        }
    return list;
}

// The list, read again when the file under its path is another one (the
// add-on's copy, once merged). Read on the UI thread only.
const QHash<QString, FreeDriver> &freeDrivers()
{
    static QHash<QString, FreeDriver> list;
    static dev_t dev = 0;
    static ino_t ino = 0;
    static off_t size = -1;
    struct stat st;
    if (::stat(kFreeList, &st) != 0) {
        list.clear();
        size = -1;
        return list;
    }
    if (st.st_dev == dev && st.st_ino == ino && st.st_size == size) return list;
    dev = st.st_dev;
    ino = st.st_ino;
    size = st.st_size;
    list.clear();
    QFile f(QString::fromLatin1(kFreeList));
    if (f.open(QIODevice::ReadOnly)) {
        const QList<QByteArray> lines = f.readAll().split('\n');
        list.reserve(lines.size());
        for (const QByteArray &line : lines) {
            const QList<QByteArray> cols = line.split('\t');
            if (cols.size() >= 3) list.insert(QString::fromUtf8(cols.at(0)), FreeDriver{QString::fromUtf8(cols.at(1)), QString::fromUtf8(cols.at(2))});
        }
    }
    return list;
}

FreeDriver freeDriverFor(const QStringList &keys)
{
    const QHash<QString, FreeDriver> &list = freeDrivers();
    for (const QString &k : keys) {
        if (k.isEmpty()) continue;
        const auto it = list.constFind(k);
        if (it != list.constEnd()) return *it;
    }
    // No free one: a maker's driver in the printer box, when one knows it
    const QHash<QString, FreeDriver> &box = boxDrivers();
    for (const QString &k : keys) {
        if (k.isEmpty()) continue;
        const auto it = box.constFind(k);
        if (it != box.constEnd()) return *it;
    }
    return {};
}

// By what a printer says when asked (its device ID and make and model)
FreeDriver freeDriverForId(const QString &deviceId, const QString &makeAndModel)
{
    const QHash<QString, QString> f = idFields(deviceId);
    return freeDriverFor({keyOf(f.value(QStringLiteral("MFG"), f.value(QStringLiteral("MANUFACTURER"))), f.value(QStringLiteral("MDL"), f.value(QStringLiteral("MODEL")))),
                          keyOfName(makeAndModel)});
}

// By what a network printer announces (usb_MFG and usb_MDL, ty, product)
FreeDriver freeDriverForTxt(const QHash<QString, QString> &txt)
{
    QString product = txt.value(QStringLiteral("product"));
    product.remove(u'(').remove(u')');
    return freeDriverFor({keyOf(txt.value(QStringLiteral("usb_mfg")), txt.value(QStringLiteral("usb_mdl"))), keyOfName(txt.value(QStringLiteral("ty"))),
                          keyOfName(product)});
}

QVariantMap foundEntry(const QString &key, const QString &name, const QString &sub, bool canPrint, bool canScan, bool driverless, bool usb,
                       const QString &uri, const QString &scanName, const FreeDriver &known = {})
{
    // driver: "" (none needed), "free" (the Printer drivers know it), "box" (a maker's driver in the
    // printer box does), "none" (no driver here does: its maker's, into the printer box)
    const QString driver = driverless || !canPrint ? QString()
                         : known.ppd.isEmpty() ? QStringLiteral("none") : known.box ? QStringLiteral("box") : QStringLiteral("free");
    const printbox::Maker *m = printbox::makerIn(name);
    const QString maker = known.box ? known.maker : m ? QString::fromLatin1(m->name) : QString();
    return {{"key", key}, {"name", name}, {"sub", sub}, {"canPrint", canPrint}, {"canScan", canScan}, {"driverless", driverless},
            {"usb", usb}, {"uri", uri}, {"scanName", scanName}, {"driver", driver}, {"driverName", known.driver}, {"ppd", known.ppd},
            {"maker", maker}, {"makerPage", m ? QString::fromLatin1(m->page) : QString()}};
}

QHash<QString, QString> txtRecord(const QVariant &v)
{
    QList<QByteArray> items;
    if (v.userType() == qMetaTypeId<QDBusArgument>()) {
        const QDBusArgument arg = v.value<QDBusArgument>();
        arg.beginArray();
        while (!arg.atEnd()) {
            QByteArray item;
            arg >> item;
            items << item;
        }
        arg.endArray();
    } else {
        items = v.value<QList<QByteArray>>();
    }
    QHash<QString, QString> out;
    for (const QByteArray &item : std::as_const(items)) {
        const int eq = item.indexOf('=');
        if (eq <= 0) continue;
        out.insert(QString::fromUtf8(item.left(eq)).toLower(), QString::fromUtf8(item.mid(eq + 1)));
    }
    return out;
}

// The dnssd:// address CUPS itself gives a printer it found: it follows the
// printer when its network address changes
QString dnssdUri(const Service &s)
{
    const QByteArray full = (s.name + u'.' + s.type + u'.' + s.domain).toUtf8();
    const QString uuid = s.txt.value(QStringLiteral("uuid"));
    const bool cupsShared = s.txt.contains(QStringLiteral("printer-type"));   // another computer's CUPS
    const QByteArray resource = (QString::fromLatin1(cupsShared ? "/cups" : "/") + (uuid.isEmpty() ? QString() : QStringLiteral("?uuid=") + uuid)).toUtf8();
    char uri[1024];
    if (httpAssembleURI(HTTP_URI_CODING_ALL, uri, int(sizeof uri), "dnssd", nullptr, full.constData(), 0, resource.constData()) < HTTP_URI_STATUS_OK) return {};
    return QString::fromUtf8(uri);
}

bool inGroup(const char *name)
{
    if (getuid() == 0) return true;
    const passwd *pw = getpwuid(getuid());
    if (!pw) return false;
    const QByteArray user(pw->pw_name);
    const gid_t primary = pw->pw_gid;
    const struct group *g = getgrnam(name);
    if (!g) return false;
    if (g->gr_gid == primary) return true;
    for (char **m = g->gr_mem; m && *m; ++m)
        if (user == *m) return true;
    return false;
}

// Make this printer the person's default in ~/.cups/lpoptions ("" for none),
// as `lpoptions -d` does; other lines stay as they are. "" or why not.
QString writeDefault(const QString &name)
{
    const QString path = lpoptionsFile();
    QStringList lines;
    {
        QFile f(path);
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) lines = QString::fromUtf8(f.readAll()).split(u'\n');
    }
    while (!lines.isEmpty() && lines.last().trimmed().isEmpty()) lines.removeLast();
    bool set = name.isEmpty();
    for (QString &line : lines) {
        const QString trimmed = line.trimmed();
        const QStringList words = trimmed.simplified().split(u' ');
        if (words.size() < 2) continue;
        const bool isDefault = words.at(0).compare(QLatin1String("Default"), Qt::CaseInsensitive) == 0;
        const bool isDest = words.at(0).compare(QLatin1String("Dest"), Qt::CaseInsensitive) == 0;
        if (!isDefault && !isDest) continue;
        const QString rest = trimmed.mid(words.at(0).size());
        if (!set && words.at(1) == name) {
            line = QStringLiteral("Default") + rest;
            set = true;
        } else if (isDefault) {
            line = QStringLiteral("Dest") + rest;
        }
    }
    if (!set) lines << QStringLiteral("Default ") + name;
    const QString dir = QFileInfo(path).path();
    if (!QDir().mkpath(dir)) return Printing::tr("Your printer settings can’t be saved (%1).").arg(dir);
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text) || out.write((lines.join(u'\n') + u'\n').toUtf8()) < 0 || !out.commit())
        return Printing::tr("Your printer settings can’t be saved (%1).").arg(path);
    return {};
}
}   // namespace

Printing::Printing(QObject *parent) : QObject(parent)
{
    if (const passwd *pw = getpwuid(getuid())) m_user = QString::fromLocal8Bit(pw->pw_name);
    m_admin = inGroup("lpadmin");
    m_driversHere = QFileInfo::exists(kDriversMark);
    // Jobs move along while the page is open; the printers themselves
    // (paper, toner) are asked every seventh time, as that's a network call
    m_tick.setInterval(3000);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        readPrintBox();
        request(++m_ticks % 7 == 0);
    });
    readPrintBox();
}

Printing::~Printing()
{
    if (m_active) stopLooking();
}

void Printing::setActive(bool on)
{
    if (on == m_active) return;
    m_active = on;
    emit activeChanged();
    if (on) {
        m_ticks = 0;
        request(false);   // what CUPS knows, at once
        request(true);    // then what the printers say, which can take a moment
        m_tick.start();
        startLooking();
    } else {
        m_tick.stop();
        stopLooking();
    }
}

void Printing::refresh()
{
    readPrintBox();
    request(false);
}

// ---- The printer box (src/printbox; docs/design.md, "The printer box") ----------------------
void Printing::readPrintBox()
{
    QFile f(QString::fromLatin1(printbox::kRecord));
    const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.read(4 * 1024 * 1024)).object() : QJsonObject();
    QVariantMap box;
    if (o.contains(QStringLiteral("made"))) {
        QVariantList drivers;
        for (const QJsonValue &v : o.value(QStringLiteral("drivers")).toArray()) {
            const QJsonObject d = v.toObject();
            drivers << QVariantMap{{"package", d.value(QStringLiteral("package")).toString()}, {"maker", d.value(QStringLiteral("maker")).toString()},
                                   {"name", d.value(QStringLiteral("name")).toString().isEmpty() ? d.value(QStringLiteral("package")).toString() : d.value(QStringLiteral("name")).toString()},
                                   {"models", d.value(QStringLiteral("models")).toInt()}, {"scanner", d.value(QStringLiteral("scanner")).toBool()}};
        }
        QVariantList printers;
        for (const QJsonValue &v : o.value(QStringLiteral("printers")).toArray()) {
            QVariantMap p = v.toObject().toVariantMap();
            // the maker of the driver it prints with
            for (auto it = boxDrivers().cbegin(); it != boxDrivers().cend(); ++it)
                if (it->ppd == p.value(QStringLiteral("ppd")).toString()) { p.insert(QStringLiteral("maker"), it->maker); break; }
            printers << p;
        }
        const qint64 size = qint64(o.value(QStringLiteral("sizeBytes")).toDouble());
        const QDateTime updated = QDateTime::fromString(o.value(QStringLiteral("updated")).toString().left(19), Qt::ISODate);
        box = {{"here", true}, {"os", o.value(QStringLiteral("os")).toString()}, {"drivers", drivers}, {"printers", printers.size()},
               {"printerList", printers}, {"sizeText", size > 0 ? QLocale().formattedDataSize(size, 0, QLocale::DataSizeSIFormat) : QString()},
               {"updatedText", updated.isValid() ? QLocale().toString(updated.toLocalTime().date(), QLocale::ShortFormat) : QString()}};
    }
    if (box != m_printBox) {
        m_printBox = box;
        emit changed();
    }
}

bool Printing::arm() const
{
    return QSysInfo::currentCpuArchitecture().startsWith(QLatin1String("arm"));
}

QString Printing::makerPage(const QString &maker) const
{
    const printbox::Maker *m = printbox::makerIn(maker);
    return m ? QString::fromLatin1(m->page) : QString();
}

QString Printing::openMakerPage(const QString &maker) const
{
    const QString page = makerPage(maker);
    return page.isEmpty() ? tr("Zirah doesn’t know this maker’s page. Look for “Linux driver” on the maker’s own site.") : openUrl(page);
}

void Printing::removePrintBox()
{
    printBoxJob(QStringLiteral("removebox"), QStringLiteral("RemoveBox"), {}, tr("The printer box is gone, with its drivers and printers."));
}

void Printing::printBoxJob(const QString &what, const QString &method, const QVariantList &args, const QString &okMessage)
{
    if (!m_working.isEmpty()) return;
    m_working = what;
    m_error.clear();
    emit changed();
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(QString::fromLatin1(printbox::kService), QString::fromLatin1(printbox::kPath), QString::fromLatin1(printbox::kInterface),
                QStringLiteral("Progress"), this, SLOT(printBoxProgress(QString,QString)));
    QDBusMessage call = QDBusMessage::createMethodCall(QString::fromLatin1(printbox::kService), QString::fromLatin1(printbox::kPath),
                                                       QString::fromLatin1(printbox::kInterface), method);
    call.setArguments(args);
    m_printWhat = what;
    m_printOk = okMessage;
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(call, 60000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, what] {
        w->deleteLater();
        const QDBusPendingReply<QString> r = *w;
        if (r.isError()) {
            finish(what, r.error().type() == QDBusError::ServiceUnknown ? tr("The printer box isn’t part of this copy of Zirah.")
                         : r.error().type() == QDBusError::LimitsExceeded ? tr("The printer box is busy with something else. Try again in a minute.")
                                                                           : r.error().message(), QString());
            return;
        }
        m_printJob = r.value();
    });
}

void Printing::printBoxProgress(const QString &job, const QString &line)
{
    if (job.isEmpty() || job != m_printJob) return;
    const QJsonObject e = QJsonDocument::fromJson(line.toUtf8()).object();
    if (!e.contains(QStringLiteral("done")) && !e.contains(QStringLiteral("error"))) return;
    m_printJob.clear();
    const QString code = e.value(QStringLiteral("error")).toString(), detail = e.value(QStringLiteral("detail")).toString();
    QString why;
    if (code == QLatin1String("denied")) why = tr("Nothing changed: an administrator’s password is needed.");
    else if (code == QLatin1String("address")) why = tr("The printer box reaches only printers on this network, and this address isn’t one.");
    else if (code == QLatin1String("nobox")) why = tr("There’s no printer box on this computer.");
    else if (!code.isEmpty()) why = detail.isEmpty() ? tr("The printer box couldn’t do it (%1).").arg(code) : tr("The printer box couldn’t do it: %1").arg(detail);
    readPrintBox();
    finish(m_printWhat, why, m_printOk);
}

void Printing::request(bool devices)
{
    if (devices) m_wantDevices = true;
    if (m_running) {
        m_again = true;
        return;
    }
    m_running = true;
    m_again = false;
    Ask ask;
    ask.devices = m_wantDevices;
    ask.usb = m_wantDevices && m_active;
    ask.classic = ask.usb && m_admin;
    ask.resolved = resolvedPrinters();
    m_wantDevices = false;
    auto *watcher = new QFutureWatcher<Snapshot>(this);
    connect(watcher, &QFutureWatcher<Snapshot>::finished, this, [this, watcher] {
        const Snapshot s = watcher->result();
        watcher->deleteLater();
        m_running = false;
        apply(s);
        if (m_again || m_wantDevices) request(false);
    });
    watcher->setFuture(QtConcurrent::run(gather, ask));
}

void Printing::apply(const Snapshot &s)
{
    const bool wasLoaded = m_loaded, wasCups = m_cups;
    const QString oldDefault = m_default;
    m_loaded = true;
    m_cups = s.cups;
    if (s.cups) {
        m_queues = s.queues;
        m_rawJobs = s.jobs;
        m_default = s.defaultName;
    } else {
        m_queues.clear();
        m_rawJobs.clear();
        m_default.clear();
    }
    if (s.devicesAsked) m_devices = s.devices;
    if (s.usbAsked) m_usb = s.usb;
    if (s.classicAsked) m_classic = s.classic;
    checkDrivers();
    const QVariantList printers = m_printers, jobs = m_jobs;
    rebuild();
    rebuildFound();
    // Only when something changed: the page's lists would be made again
    if (!wasLoaded || wasCups != m_cups || oldDefault != m_default || printers != m_printers || jobs != m_jobs) emit changed();
}

QString Printing::titleOf(const QString &name) const
{
    for (const Queue &q : m_queues)
        if (q.name == name) return q.info.isEmpty() ? QString(q.name).replace(u'_', u' ') : q.info;
    return QString(name).replace(u'_', u' ');
}

void Printing::rebuild()
{
    QHash<QString, int> waiting;
    for (const Job &j : std::as_const(m_rawJobs)) waiting[j.printer] += 1;
    QHash<QString, QString> waitWords;   // what a printer's waiting prints wait for
    QVariantList printers;
    for (const Queue &q : std::as_const(m_queues)) {
        const auto dev = m_devices.constFind(q.deviceUri);
        const bool asked = dev != m_devices.constEnd();
        QStringList reasons = q.reasons;
        if (asked) reasons += dev->reasons;
        if (asked && !dev->answered) reasons << kNotAnswering;
        const QSet<QString> p = problems(reasons);
        const QList<Marker> markers = asked && dev->answered && !dev->markers.isEmpty() ? dev->markers : q.markers;
        const int count = waiting.value(q.name);
        const QString title = q.info.isEmpty() ? QString(q.name).replace(u'_', u' ') : q.info;

        // ---- where it is ----
        const Parts where = split(q.deviceUri);
        QString connection = QStringLiteral("other");
        if (where.scheme == QLatin1String("usb") || ((where.scheme == QLatin1String("ipp") || where.scheme == QLatin1String("ipps"))
                                                      && isLoopback(where.host) && where.port >= kUsbFirst && where.port <= kUsbLast))
            connection = QStringLiteral("usb");
        else if (QStringList{"dnssd", "ipp", "ipps", "socket", "lpd", "http", "https"}.contains(where.scheme))
            connection = QStringLiteral("network");
        // A printer of the printer box: where it really is, from the box's record
        const bool inBox = q.deviceUri.startsWith(QLatin1String(printbox::kQueueUriPrefix));
        QString boxMaker;
        if (inBox) {
            const QString queue = q.deviceUri.mid(qstrlen(printbox::kQueueUriPrefix));
            for (const QVariant &v : m_printBox.value(QStringLiteral("printerList")).toList()) {
                const QVariantMap bp = v.toMap();
                if (bp.value(QStringLiteral("queue")).toString() != queue) continue;
                connection = bp.contains(QStringLiteral("usb")) ? QStringLiteral("usb") : QStringLiteral("network");
                boxMaker = bp.value(QStringLiteral("maker")).toString();
            }
        }
        const QString model = cleanModel(q.model);
        const QString whereWords = connection == QLatin1String("usb") ? tr("plugged in by USB") : connection == QLatin1String("network") ? tr("on this network") : QString();
        QString line = !model.isEmpty() && model.compare(title, Qt::CaseInsensitive) != 0
                           ? (whereWords.isEmpty() ? model : model + QStringLiteral(" · ") + whereWords)
                           : whereWords;
        if (!line.isEmpty()) line[0] = line.at(0).toUpper();

        // ---- its supplies ----
        const bool consumables = std::any_of(markers.begin(), markers.end(), [](const Marker &m) {
            const QString t = m.type.toLower();
            return (t.contains(QLatin1String("toner")) || t.contains(QLatin1String("ink"))) && !t.contains(QLatin1String("waste"));
        });
        QVariantList supplies;
        QStringList low, empty;
        bool toner = false, ink = false, anyKnown = false;
        for (const Marker &m : markers) {
            const QString type = m.type.toLower();
            if (type.contains(QLatin1String("waste"))) continue;
            const bool consumable = type.contains(QLatin1String("toner")) || type.contains(QLatin1String("ink"));
            if (consumables && !consumable) continue;   // the drum, the fuser…: not what people buy
            toner = toner || type.contains(QLatin1String("toner"));
            ink = ink || type.contains(QLatin1String("ink"));
            static const QRegularExpression words(QStringLiteral("\\b(toner|ink|cartridge|tank|bottle)s?\\b"), QRegularExpression::CaseInsensitiveOption);
            QString label = QString(m.name).remove(words).simplified();
            if (label.isEmpty()) label = m.name.simplified();
            if (!label.isEmpty()) label[0] = label.at(0).toUpper();
            const int level = m.level >= 0 ? qMin(m.level, 100) : -1;
            const bool isLow = level >= 0 && level <= (m.low > 0 ? m.low : 15);
            anyKnown = anyKnown || level >= 0;
            if (level == 0) empty << label;
            else if (isLow) low << label;
            supplies << QVariantMap{{"label", label}, {"level", level}, {"color", colourFor(m.name, m.color)}, {"low", isLow}};
        }
        QString supplyNote;
        if (!empty.isEmpty()) supplyNote = empty.size() == 1 ? tr("%1 is empty").arg(empty.first()) : tr("%1 are empty").arg(listWords(empty));
        else if (!low.isEmpty()) supplyNote = low.size() == 1 ? tr("%1 is low").arg(low.first()) : tr("%1 are low").arg(listWords(low));
        else if (!supplies.isEmpty() && !anyKnown) supplyNote = tr("Levels not reported");
        const QString supplyLabel = toner && !ink ? tr("Toner") : ink && !toner ? tr("Ink") : tr("Supplies");

        // ---- its state: the problem people can fix first ----
        const bool paused = q.state == IPP_PSTATE_STOPPED;
        // CUPS trying to reach it for a while: it keeps trying, but say so (it
        // said "Printing…" while CUPS reported "may not exist or is unavailable").
        // The socket backend gives no reason for that, only its message, so the
        // message counts too (in English; other languages wait for the reason).
        bool unreachable = false;
        const bool trying = p.contains(QStringLiteral("connecting-to-device"))
                            || q.stateMessage.contains(QLatin1String("may not exist or is unavailable"), Qt::CaseInsensitive)
                            || q.stateMessage.contains(QLatin1String("Unable to locate printer"), Qt::CaseInsensitive);
        if (q.state == IPP_PSTATE_PROCESSING && trying) {
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            const qint64 since = m_connectingSince.value(q.name, 0);
            if (!since) m_connectingSince.insert(q.name, now);
            unreachable = since && now - since > 20000;
        } else {
            m_connectingSince.remove(q.name);
        }
        const bool noPaper = p.contains(QStringLiteral("media-empty")) || p.contains(QStringLiteral("media-needed"));
        QString state, words, kind, note;
        if (paused && p.contains(QStringLiteral("paused"))) {
            state = QStringLiteral("paused"); words = tr("Paused"); kind = QStringLiteral("warn");
            note = m_admin ? tr("Nothing prints until it’s resumed (… › Resume printing).") : tr("Nothing prints until an administrator resumes it.");
        } else if (paused) {
            state = QStringLiteral("stopped"); words = tr("Stopped"); kind = QStringLiteral("bad");
            note = q.stateMessage.isEmpty() ? tr("Printing stopped after a problem. Resuming it tries again.") : q.stateMessage;
        } else if (p.contains(kNotAnswering) || p.contains(QStringLiteral("offline")) || p.contains(QStringLiteral("shutdown")) || unreachable) {
            state = QStringLiteral("offline"); words = tr("Not answering"); kind = QStringLiteral("bad");
            note = connection == QLatin1String("usb") ? tr("Check that it’s on and its cable is plugged in.") : tr("Check that it’s on, and on the same network as this computer.");
            if (unreachable) note += u' ' + tr("Zirah keeps trying, and the waiting pages print once it answers.");
        } else if (p.contains(QStringLiteral("media-jam"))) {
            state = QStringLiteral("jam"); words = tr("Paper jam"); kind = QStringLiteral("bad");
            note = tr("Open the printer and gently pull out the stuck paper.");
        } else if (noPaper) {
            state = QStringLiteral("paper"); words = tr("Out of paper"); kind = QStringLiteral("warn");
            note = count == 0 ? tr("Put paper in the tray.") : count == 1 ? tr("Put paper in the tray; the waiting page prints by itself.")
                                                                          : tr("Put paper in the tray; the waiting pages print by themselves.");
        } else if (p.contains(QStringLiteral("door-open")) || p.contains(QStringLiteral("cover-open")) || p.contains(QStringLiteral("interlock-open"))) {
            state = QStringLiteral("open"); words = tr("A cover is open"); kind = QStringLiteral("warn");
            note = tr("Close the printer’s covers and doors.");
        } else if (p.contains(QStringLiteral("toner-empty")) || p.contains(QStringLiteral("marker-supply-empty"))) {
            state = QStringLiteral("empty"); words = ink && !toner ? tr("Out of ink") : tr("Out of toner"); kind = QStringLiteral("bad");
            note = tr("Put in a new cartridge.");
        } else if (p.contains(QStringLiteral("input-tray-missing"))) {
            state = QStringLiteral("tray"); words = tr("A tray is missing"); kind = QStringLiteral("warn");
            note = tr("Push the paper tray all the way in.");
        } else if (!q.accepting) {
            state = QStringLiteral("refusing"); words = tr("Not taking prints"); kind = QStringLiteral("warn");
        } else if (q.state == IPP_PSTATE_PROCESSING) {
            state = QStringLiteral("printing"); words = tr("Printing…"); kind = QStringLiteral("busy");
        } else {
            state = QStringLiteral("ready"); words = tr("Ready"); kind = QStringLiteral("ok");
        }
        if (kind != QLatin1String("ok") && kind != QLatin1String("busy")) {
            waitWords.insert(q.name, state == QLatin1String("paper") ? tr("Waiting for paper") : state == QLatin1String("paused") ? tr("Waiting: printing is paused")
                                     : state == QLatin1String("jam") ? tr("Waiting: paper jam") : tr("Waiting for the printer"));
        }

        // Its own web page: what it says, or its address
        QString adminUrl = asked ? dev->moreInfo : QString();
        if (adminUrl.isEmpty() && connection == QLatin1String("network") && (where.scheme == QLatin1String("ipp") || where.scheme == QLatin1String("ipps")))
            adminUrl = where.host.contains(u':') ? QStringLiteral("http://[%1]/").arg(where.host) : QStringLiteral("http://%1/").arg(where.host);

        printers << QVariantMap{
            {"name", q.name}, {"title", title}, {"model", model}, {"line", line}, {"connection", connection},
            {"isDefault", q.name == m_default}, {"state", state}, {"stateWords", words}, {"kind", kind}, {"note", note},
            {"supplyLabel", supplyLabel}, {"supplyNote", supplyNote}, {"supplies", supplies},
            {"waiting", count},
            {"queueWords", count == 0 ? tr("Nothing waiting") : kind == QLatin1String("ok") || kind == QLatin1String("busy") ? tr("%n in the queue", nullptr, count) : tr("%n waiting", nullptr, count)},
            {"paused", paused}, {"accepting", q.accepting}, {"adminUrl", adminUrl},
            {"paperIn", !noPaper}, {"paperOut", kind == QLatin1String("ok") || kind == QLatin1String("busy")},
            {"inBox", inBox}, {"boxWords", inBox ? (boxMaker.isEmpty() ? tr("A maker’s own driver · in the printer box")
                                                                       : tr("%1’s own driver · in the printer box").arg(boxMaker)) : QString()}};
    }
    // The default first, then by name
    std::stable_sort(printers.begin(), printers.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        if (x.value("isDefault").toBool() != y.value("isDefault").toBool()) return x.value("isDefault").toBool();
        return x.value("title").toString().localeAwareCompare(y.value("title").toString()) < 0;
    });
    m_printers = printers;

    // ---- what's printing: the ones printing first, then the queue in order ----
    QList<Job> sorted = m_rawJobs;
    std::stable_sort(sorted.begin(), sorted.end(), [](const Job &a, const Job &b) {
        return (a.state == IPP_JSTATE_PROCESSING) > (b.state == IPP_JSTATE_PROCESSING);
    });
    QSet<QString> printersInUse, nextShown;
    for (const Job &j : std::as_const(sorted)) printersInUse.insert(j.printer);
    QVariantList jobs;
    for (const Job &j : std::as_const(sorted)) {
        const bool mine = j.user == m_user;
        QString state, words, sub;
        int percent = 0;
        if (j.state == IPP_JSTATE_PROCESSING && waitWords.contains(j.printer)) {
            // Its printer has a problem (not answering, no paper…): it waits, it doesn't print
            state = QStringLiteral("waiting"); words = tr("Waiting"); sub = waitWords.value(j.printer);
        } else if (j.state == IPP_JSTATE_PROCESSING) {
            state = QStringLiteral("printing");
            if (j.total > 0) {
                percent = qBound(0, 100 * j.done / j.total, 100);
                words = QStringLiteral("%1%").arg(percent);
                sub = tr("Page %1 of %2").arg(qMin(j.done + 1, j.total)).arg(j.total);
            } else {
                percent = -1;
                words = tr("Printing");
                sub = tr("Printing");
            }
        } else if (j.state == IPP_JSTATE_HELD) {
            state = QStringLiteral("held"); words = tr("Held"); sub = tr("Held until it’s released");
        } else if (j.state == IPP_JSTATE_STOPPED) {
            state = QStringLiteral("stopped"); words = tr("Stopped"); sub = tr("Stopped");
        } else {
            state = QStringLiteral("waiting");
            words = tr("Waiting");
            if (waitWords.contains(j.printer)) sub = waitWords.value(j.printer);
            else if (!nextShown.contains(j.printer)) { sub = tr("Next"); nextShown.insert(j.printer); }
            else sub = tr("Waiting");
        }
        if (!j.app.isEmpty()) sub += QStringLiteral(" · ") + tr("from %1").arg(j.app);
        if (printersInUse.size() > 1) sub += QStringLiteral(" · ") + tr("on %1").arg(titleOf(j.printer));
        // CUPS keeps other people's titles private
        const QString title = !j.title.isEmpty() ? j.title : mine ? tr("Untitled") : tr("Someone else’s print");
        jobs << QVariantMap{{"id", j.id}, {"printer", j.printer}, {"printerTitle", titleOf(j.printer)}, {"title", title}, {"sub", sub},
                            {"state", state}, {"percent", percent}, {"stateWords", words}, {"canCancel", mine || m_admin}};
    }
    m_jobs = jobs;
}

// ================= Found on the network, or plugged in =================

void Printing::startLooking()
{
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        m_canLook = false;
        emit foundChanged();
        return;
    }
    ++m_generation;
    // Every browser's items, from before the browser's path is known: Avahi
    // can send the first ones before its answer to ServiceBrowserNew arrives
    bus.connect(kAvahi, QString(), kAvahiBrowser, QStringLiteral("ItemNew"), this, SLOT(itemNew(int,int,QString,QString,QString,uint)));
    bus.connect(kAvahi, QString(), kAvahiBrowser, QStringLiteral("ItemRemove"), this, SLOT(itemRemove(int,int,QString,QString,QString,uint)));
    const int generation = m_generation;
    for (const QString &type : kTypes) {
        // Asking starts Avahi if it isn't running (D-Bus activation)
        QDBusMessage m = QDBusMessage::createMethodCall(kAvahi, QStringLiteral("/"), kAvahiServer, QStringLiteral("ServiceBrowserNew"));
        m << -1 << -1 << type << QStringLiteral("local") << 0u;   // any interface, IPv4 and IPv6
        auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(m, 25000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation] {
            watcher->deleteLater();
            QDBusPendingReply<QDBusObjectPath> reply = *watcher;
            if (generation != m_generation) {   // the page closed meanwhile
                if (!reply.isError()) {
                    const QDBusMessage release = QDBusMessage::createMethodCall(kAvahi, reply.value().path(), kAvahiBrowser, QStringLiteral("Free"));
                    QDBusConnection::systemBus().call(release, QDBus::NoBlock);
                }
                return;
            }
            if (reply.isError()) {
                if (m_browsers.isEmpty() && m_canLook) {
                    m_canLook = false;
                    emit foundChanged();
                }
                return;
            }
            m_browsers << reply.value().path();
            if (!m_looking || !m_canLook) {
                m_looking = true;
                m_canLook = true;
                emit foundChanged();
            }
        });
    }
}

void Printing::stopLooking()
{
    ++m_generation;
    QDBusConnection bus = QDBusConnection::systemBus();
    if (bus.isConnected()) {
        for (const QString &path : std::as_const(m_browsers)) {
            const QDBusMessage release = QDBusMessage::createMethodCall(kAvahi, path, kAvahiBrowser, QStringLiteral("Free"));
            bus.call(release, QDBus::NoBlock);
        }
        bus.disconnect(kAvahi, QString(), kAvahiBrowser, QStringLiteral("ItemNew"), this, SLOT(itemNew(int,int,QString,QString,QString,uint)));
        bus.disconnect(kAvahi, QString(), kAvahiBrowser, QStringLiteral("ItemRemove"), this, SLOT(itemRemove(int,int,QString,QString,QString,uint)));
    }
    m_browsers.clear();
    m_services.clear();
    m_looking = false;
    m_canLook = true;   // try again next time
    rebuildFound();
    emit foundChanged();
}

void Printing::itemNew(int iface, int protocol, const QString &name, const QString &type, const QString &domain, uint flags)
{
    // This computer's own services (it announces none; this is a guard)
    if (!m_active || !kTypes.contains(type) || (flags & kAvahiLocal)) return;
    const QString key = type + u'\x1f' + domain + u'\x1f' + name;
    Service &s = m_services[key];
    if (s.name.isEmpty()) {
        s.name = name;
        s.type = type;
        s.domain = domain;
    }
    const QPair<int, int> at(iface, protocol);
    if (!s.seen.contains(at)) s.seen << at;
    resolve(key);
}

void Printing::itemRemove(int iface, int protocol, const QString &name, const QString &type, const QString &domain, uint flags)
{
    Q_UNUSED(flags)
    auto it = m_services.find(type + u'\x1f' + domain + u'\x1f' + name);
    if (it == m_services.end()) return;
    it->seen.removeAll(QPair<int, int>(iface, protocol));
    if (it->seen.isEmpty()) {
        m_services.erase(it);
        rebuildFound();
    }
}

void Printing::resolve(const QString &key)
{
    auto it = m_services.find(key);
    if (it == m_services.end() || it->resolving || it->resolved || it->seen.isEmpty()) return;
    it->resolving = true;
    const QPair<int, int> at = it->seen.first();
    QDBusMessage m = QDBusMessage::createMethodCall(kAvahi, QStringLiteral("/"), kAvahiServer, QStringLiteral("ResolveService"));
    // An IPv4 address first: a link-local IPv6 one can't be used in an
    // address without its interface. Any address if that fails.
    m << at.first << at.second << it->name << it->type << it->domain << (it->retried ? -1 : 0) << 0u;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 15000), this);
    const int generation = m_generation;
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, key, generation] {
        watcher->deleteLater();
        if (generation != m_generation) return;
        auto it = m_services.find(key);
        if (it == m_services.end()) return;
        it->resolving = false;
        const QDBusMessage reply = watcher->reply();
        const QVariantList a = reply.arguments();
        // (interface, protocol, name, type, domain, host, aprotocol, address, port, txt, flags)
        if (reply.type() != QDBusMessage::ReplyMessage || a.size() < 11) {
            if (!it->retried) {
                it->retried = true;
                resolve(key);
            }
            return;
        }
        it->host = a.at(5).toString().toLower();
        if (it->host.endsWith(u'.')) it->host.chop(1);
        it->address = a.at(7).toString();
        it->port = quint16(a.at(8).toUInt());
        it->txt = txtRecord(a.at(9));
        it->resolved = true;
        rebuildFound();
    });
}

QHash<QString, QString> Printing::resolvedPrinters() const
{
    QHash<QString, QString> out;
    for (const Service &s : m_services) {
        if (!s.resolved || (s.type != kIpp && s.type != kIpps) || s.address.isEmpty()) continue;
        if (s.address.startsWith(QLatin1String("fe80"), Qt::CaseInsensitive)) continue;
        const QString host = s.address.contains(u':') ? QStringLiteral("[%1]").arg(s.address) : s.address;
        const QString rp = s.txt.value(QStringLiteral("rp"));
        out.insert((s.name + u'.' + s.type + u'.' + s.domain).toLower(),
                   QStringLiteral("%1://%2:%3/%4").arg(s.type == kIpps ? QStringLiteral("ipps") : QStringLiteral("ipp"), host, QString::number(s.port), rp));
    }
    return out;
}

// A printer-box queue's printer, from the box's record: the queue on this computer only
// knows the box's door (QEMU 28 Dec 2026: an added box printer stayed under Found)
QVariantMap Printing::boxPrinterOf(const QString &deviceUri) const
{
    if (!deviceUri.startsWith(QLatin1String(printbox::kQueueUriPrefix))) return {};
    const QString queue = deviceUri.mid(qstrlen(printbox::kQueueUriPrefix));
    for (const QVariant &v : m_printBox.value(QStringLiteral("printerList")).toList())
        if (v.toMap().value(QStringLiteral("queue")).toString() == queue) return v.toMap();
    return {};
}

bool Printing::isAdded(const QString &host, const QString &address, const QString &instance, const QString &uuid) const
{
    for (const Queue &q : m_queues) {
        const QVariantMap box = boxPrinterOf(q.deviceUri);
        if (!box.isEmpty()) {
            const QString at = box.value(QStringLiteral("address")).toString();
            if (!at.isEmpty() && at.compare(address, Qt::CaseInsensitive) == 0) return true;
            const Parts was = split(box.value(QStringLiteral("hostUri")).toString());
            if (was.scheme == QLatin1String("dnssd") && !instance.isEmpty() && instanceOf(was.host) == instance.toLower()) return true;
            continue;
        }
        const Parts p = split(q.deviceUri);
        if (p.scheme == QLatin1String("dnssd")) {
            if (!instance.isEmpty() && instanceOf(p.host) == instance.toLower()) return true;
            if (!uuid.isEmpty() && p.resource.contains(uuid, Qt::CaseInsensitive)) return true;
        } else if (!p.host.isEmpty() && ((!host.isEmpty() && p.host == host) || (!address.isEmpty() && p.host == address.toLower()))) {
            return true;
        }
    }
    return false;
}

bool Printing::isAddedUsb(int port) const
{
    for (const Queue &q : m_queues) {
        const Parts p = split(q.deviceUri);
        if (isLoopback(p.host) && p.port == port) return true;
    }
    return false;
}

bool Printing::isAddedUri(const QString &uri) const
{
    return std::any_of(m_queues.begin(), m_queues.end(), [&](const Queue &q) {
        return q.deviceUri == uri || boxPrinterOf(q.deviceUri).value(QStringLiteral("hostUri")).toString() == uri;
    });
}

// The Printer drivers add-on joined (or left) the running system
void Printing::checkDrivers()
{
    const bool here = QFileInfo::exists(kDriversMark);
    if (here == m_driversHere) return;
    m_driversHere = here;
    if (here && !m_addressNeeds.isEmpty()) m_addressNeeds.clear();
    emit changed();
}

void Printing::rebuildFound()
{
    // One card per device: a printer that also scans announces both
    struct Unit
    {
        // legacy: raw printing (port 9100) or LPD, used when the printer has no IPP
        const Service *printer = nullptr, *scanner = nullptr, *legacy = nullptr;
    };
    QHash<QString, Unit> devices;
    for (const Service &s : m_services) {
        if (!s.resolved) continue;
        Unit &d = devices[s.host.isEmpty() ? s.address : s.host];
        if (s.type == kIpp || (s.type == kIpps && (!d.printer || d.printer->type != kIpp))) d.printer = &s;
        else if (s.type == kUscan || (s.type == kUscans && !d.scanner)) d.scanner = &s;
        else if (s.type == kPdl || (s.type == kLpd && !d.legacy)) d.legacy = &s;
    }
    QVariantList found;
    QHash<QString, QVariantMap> byKey;
    for (auto it = devices.cbegin(); it != devices.cend(); ++it) {
        const Service *pr = it->printer ? it->printer : it->legacy, *sc = it->scanner;
        const Service *any = pr ? pr : sc;
        if (!any) continue;
        const QString uuid = it->printer ? it->printer->txt.value(QStringLiteral("uuid")) : QString();
        bool canPrint = pr != nullptr && !isAdded(any->host, any->address, pr->name, uuid);
        const bool canScan = sc != nullptr;
        if (!canPrint && !canScan) continue;
        QString name = pr ? pr->txt.value(QStringLiteral("ty")) : QString();
        if (name.isEmpty() && sc) name = sc->txt.value(QStringLiteral("ty"));
        if (name.isEmpty()) name = any->name;
        const bool colour = (pr && pr->txt.value(QStringLiteral("color")).compare(QLatin1String("T"), Qt::CaseInsensitive) == 0)
                         || (sc && sc->txt.value(QStringLiteral("cs")).contains(QLatin1String("color"), Qt::CaseInsensitive));
        // IPP Everywhere (PWG raster) or AirPrint (URF): no driver needed. A scanner's eSCL never needs one;
        // raw printing and LPD always do.
        const QString pdl = it->printer ? it->printer->txt.value(QStringLiteral("pdl")) : QString();
        const bool driverless = !canPrint || (it->printer && (pdl.contains(QLatin1String("image/pwg-raster")) || pdl.contains(QLatin1String("image/urf"))
                                                              || it->printer->txt.contains(QStringLiteral("urf"))));
        QString sub;
        if (canPrint && canScan) sub = colour ? tr("Colour printer and scanner") : tr("Printer and scanner");
        else if (canPrint) sub = colour ? tr("Colour printer") : tr("Black-and-white printer");
        else sub = tr("Scanner: to PDF or pictures");
        // Which free driver knows it: from what it announces (any of its services)
        FreeDriver known;
        if (canPrint && !driverless) {
            for (const Service *one : {it->printer, it->legacy, it->scanner})
                if (one && known.ppd.isEmpty()) known = freeDriverForTxt(one->txt);
        }
        const QString key = QStringLiteral("net:") + it.key();
        QVariantMap entry = foundEntry(key, name, sub, canPrint, canScan, driverless, false, canPrint ? dnssdUri(*pr) : QString(), sc ? sc->name : QString(), known);
        // A maker's driver in the printer box: the box knows no names, so the printer's own address
        // and way (raw or LPD when it has them, else IPP)
        if (known.box && canPrint) {
            const Service &way = it->legacy ? *it->legacy : *pr;
            const QString host = way.address.contains(u':') ? u'[' + way.address + u']' : way.address;
            const QString rp = way.txt.value(QStringLiteral("rp"));
            QString direct;
            if (way.type == kPdl) direct = QStringLiteral("socket://%1:%2").arg(host).arg(way.port ? way.port : 9100);
            else if (way.type == kLpd) direct = QStringLiteral("lpd://%1:%2/%3").arg(host).arg(way.port ? way.port : 515).arg(rp.isEmpty() ? QStringLiteral("queue") : rp);
            else direct = QStringLiteral("%1://%2:%3/%4").arg(way.type == kIpps ? QStringLiteral("ipps") : QStringLiteral("ipp"), host).arg(way.port ? way.port : 631)
                                                          .arg(rp.isEmpty() ? QStringLiteral("ipp/print") : rp);
            if (!way.address.isEmpty()) {
                entry.insert(QStringLiteral("boxUri"), direct);
                entry.insert(QStringLiteral("address"), way.address);
            }
        }
        found << entry;
        byKey.insert(key, entry);
    }
    QSet<QString> onIppUsb;   // (models)
    for (const UsbPrinter &u : std::as_const(m_usb)) {
        onIppUsb.insert(keyOfName(u.model));
        if (isAddedUsb(u.port)) continue;
        const QString key = QStringLiteral("usb:%1").arg(u.port);
        const QVariantMap entry = foundEntry(key, u.model.isEmpty() ? tr("USB printer") : u.model,
                                             u.color ? tr("Colour printer · plugged in by USB") : tr("Printer · plugged in by USB"), true, false, true, true,
                                             QStringLiteral("ipp://localhost:%1/ipp/print").arg(u.port), QString());
        found << entry;
        byKey.insert(key, entry);
    }
    // USB printers that need a driver (CUPS's usb backend sees the ones on ipp-usb ports too: those print without one)
    for (const ClassicPrinter &cp : std::as_const(m_classic)) {
        if (isAddedUri(cp.uri)) continue;
        const QHash<QString, QString> f = idFields(cp.deviceId);
        const QString mfg = f.value(QStringLiteral("MFG"), f.value(QStringLiteral("MANUFACTURER"))), mdl = f.value(QStringLiteral("MDL"), f.value(QStringLiteral("MODEL")));
        const QString model = keyOf(mfg, mdl);
        if ((!model.isEmpty() && onIppUsb.contains(model)) || (!cp.makeModel.isEmpty() && onIppUsb.contains(keyOfName(cp.makeModel)))) continue;
        QString name = !mfg.isEmpty() && !mdl.isEmpty() ? (mdl.startsWith(mfg, Qt::CaseInsensitive) ? mdl : mfg + u' ' + mdl) : cp.makeModel;
        if (name.isEmpty() || name.compare(QLatin1String("Unknown"), Qt::CaseInsensitive) == 0) name = tr("USB printer");
        const QString key = QStringLiteral("usbc:") + cp.uri;
        const QVariantMap entry = foundEntry(key, name, tr("Printer · plugged in by USB"), true, false, false, true, cp.uri, QString(),
                                             freeDriverForId(cp.deviceId, cp.makeModel));
        found << entry;
        byKey.insert(key, entry);
    }
    std::sort(found.begin(), found.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("name").toString().localeAwareCompare(b.toMap().value("name").toString()) < 0;
    });
    m_foundByKey = byKey;
    if (found != m_found) {
        m_found = found;
        emit foundChanged();
    }
}

// ================= Actions =================

void Printing::clearError()
{
    if (m_error.isEmpty() && m_addressNeeds.isEmpty()) return;
    m_error.clear();
    m_addressNeeds.clear();
    emit changed();
}

void Printing::finish(const QString &what, const QString &why, const QString &okMessage)
{
    m_working.clear();
    m_error = why;
    emit changed();
    emit done(what.section(u':', 0, 0), why.isEmpty(), why.isEmpty() ? okMessage : why);
    request(true);
}

void Printing::runTask(const QString &what, const std::function<QString()> &task, const QString &okMessage)
{
    if (!m_working.isEmpty()) return;
    m_working = what;
    m_error.clear();
    emit changed();
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, what, okMessage] {
        const QString why = watcher->result();
        watcher->deleteLater();
        finish(what, why, okMessage);
    });
    watcher->setFuture(QtConcurrent::run(task));
}

QString Printing::setDefault(const QString &name)
{
    const QString why = writeDefault(name);
    if (!why.isEmpty()) return why;
    m_default = name;
    rebuild();
    emit changed();
    request(false);
    return {};
}

void Printing::printTestPage(const QString &name)
{
    runTask(QStringLiteral("test:") + name, [name]() -> QString {
        if (!QFileInfo::exists(QString::fromLatin1(kTestPage))) return Printing::tr("The test page isn’t installed on this computer.");
        const Connection c;
        if (!c.http()) return Printing::tr("The printing service isn’t answering. Try again in a moment.");
        const QByteArray n = name.toUtf8();
        const QByteArray title = Printing::tr("Test page").toUtf8();
        if (cupsPrintFile2(c.http(), n.constData(), kTestPage, title.constData(), 0, nullptr) > 0) return {};
        return cupsWhy(Printing::tr("The test page couldn’t be sent."), Printing::tr("This printer doesn’t take prints from you."));
    }, tr("A test page is on its way to %1.").arg(titleOf(name)));
}

void Printing::cancelJob(int id, const QString &printer)
{
    runTask(QStringLiteral("cancel:%1").arg(id), [id, printer]() -> QString {
        const Connection c;
        if (!c.http()) return Printing::tr("The printing service isn’t answering. Try again in a moment.");
        const QByteArray n = printer.toUtf8();
        if (cupsCancelJob2(c.http(), n.constData(), id, 0) <= IPP_STATUS_OK_CONFLICTING) return {};
        return cupsWhy(Printing::tr("It couldn’t be cancelled."), Printing::tr("Only whoever printed it, or an administrator, can cancel it."));
    }, tr("Cancelled."));
}

void Printing::pause(const QString &name, bool on)
{
    runTask(QStringLiteral("pause:") + name, [name, on]() -> QString {
        const Connection c;
        if (!c.http()) return Printing::tr("The printing service isn’t answering. Try again in a moment.");
        const QByteArray n = name.toUtf8();
        char uri[1024];
        httpAssembleURIf(HTTP_URI_CODING_ALL, uri, int(sizeof uri), "ipp", nullptr, "localhost", ippPort(), "/printers/%s", n.constData());
        ipp_t *request = ippNewRequest(on ? IPP_OP_PAUSE_PRINTER : IPP_OP_RESUME_PRINTER);
        ippAddString(request, IPP_TAG_OPERATION, IPP_TAG_URI, "printer-uri", nullptr, uri);
        addUser(request);
        if (ok(own(cupsDoRequest(c.http(), request, "/admin/")))) return {};
        return cupsWhy(on ? Printing::tr("It couldn’t be paused.") : Printing::tr("It couldn’t be resumed."),
                       on ? Printing::tr("Only an administrator can pause a printer.") : Printing::tr("Only an administrator can resume a printer."));
    }, on ? tr("%1 is paused. Prints wait until it’s resumed.").arg(titleOf(name)) : tr("%1 is printing again.").arg(titleOf(name)));
}

QString Printing::queueName(const QString &model) const
{
    // CUPS names: plain letters, digits, - and _
    QString base;
    for (const QChar ch : model.normalized(QString::NormalizationForm_KD)) {
        if (ch.unicode() < 128 && (ch.isLetterOrNumber() || ch == u'-')) base += ch;
        else if (!base.isEmpty() && !base.endsWith(u'_') && (ch.isSpace() || ch.isPunct())) base += u'_';
    }
    while (base.endsWith(u'_') || base.endsWith(u'-')) base.chop(1);
    if (base.isEmpty()) base = QStringLiteral("Printer");
    base = base.left(40);
    const auto taken = [this](const QString &name) {
        return std::any_of(m_queues.begin(), m_queues.end(), [&](const Queue &q) { return q.name.compare(name, Qt::CaseInsensitive) == 0; });
    };
    QString name = base;
    for (int n = 2; taken(name); ++n) name = base + u'_' + QString::number(n);
    return name;
}

void Printing::runLpadmin(const QString &what, const QStringList &args, const QString &queue, const QString &title)
{
    m_working = what;
    m_error.clear();
    emit changed();
    const bool adding = what.startsWith(QLatin1String("add"));
    auto *p = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    p->setProcessEnvironment(env);
    // A session of its own, away from any terminal Control Panel was started
    // from: lpadmin would ask there for a password, and wait
    p->setChildProcessModifier([] { ::setsid(); });
    // Adding asks the printer how it prints; one that's gone quiet mustn't hang this
    auto *limit = new QTimer(p);
    limit->setSingleShot(true);
    connect(limit, &QTimer::timeout, p, &QProcess::kill);
    limit->start(120000);
    auto ended = std::make_shared<bool>(false);
    const auto end = [this, p, what, adding, queue, title, ended](int code, const QString &err) {
        if (*ended) return;
        *ended = true;
        p->deleteLater();
        if (code == 0) {
            QString message;
            if (adding) {
                // The first printer becomes this person's default
                if (m_default.isEmpty()) writeDefault(queue);
                message = tr("%1 is added and ready to print.").arg(title);
            } else {
                if (lpoptionsDefault() == queue) writeDefault(QString());
                message = tr("%1 is removed.").arg(title);
            }
            finish(what, QString(), message);
            return;
        }
        const QString e = err.toLower();
        QString why;
        if (code == -2)
            why = tr("Printers can’t be added or removed: lpadmin (from CUPS) isn’t installed.");
        else if (e.contains(QLatin1String("forbidden")) || e.contains(QLatin1String("unauthorized")) || e.contains(QLatin1String("not authorized"))
                 || e.contains(QLatin1String("authentication")) || e.contains(QLatin1String("permission")))
            why = adding ? tr("Only an administrator can add printers. Ask one to add it on this computer.") : tr("Only an administrator can remove printers.");
        else if (adding && (e.contains(QLatin1String("ipp attributes")) || e.contains(QLatin1String("document formats")) || e.contains(QLatin1String("ppd"))))
            why = tr("This printer needs a driver, so it can’t be added this way.");
        else if (adding && (code == -1 || e.contains(QLatin1String("unable to connect")) || e.contains(QLatin1String("unable to resolve"))
                            || e.contains(QLatin1String("unable to query")) || e.contains(QLatin1String("unable to get")) || e.contains(QLatin1String("timed out"))))
            why = tr("The printer didn’t answer. Check that it’s on, then try again.");
        else {
            const QString detail = err.trimmed().section(u'\n', -1).remove(QRegularExpression(QStringLiteral("^lpadmin:\\s*"))).trimmed();
            why = (adding ? tr("It couldn’t be added.") : tr("It couldn’t be removed.")) + (detail.isEmpty() ? QString() : QStringLiteral(" ") + detail);
        }
        finish(what, why, QString());
    };
    connect(p, &QProcess::finished, this, [p, end](int code, QProcess::ExitStatus status) {
        end(status == QProcess::NormalExit ? code : -1, QString::fromLocal8Bit(p->readAllStandardError()));
    });
    connect(p, &QProcess::errorOccurred, this, [end](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) end(-2, QString());
    });
    p->start(QStringLiteral("lpadmin"), args);
    p->closeWriteChannel();
}

void Printing::add(const QString &key)
{
    if (!m_working.isEmpty()) return;
    const QVariantMap f = m_foundByKey.value(key);
    const QString uri = f.value("uri").toString();
    if (uri.isEmpty()) return;
    const QString title = f.value("name").toString();
    const QString name = queueName(title);
    // A printer that needs a driver: the free one that knows it, once the
    // Printer drivers are here (the page offers them first); none knows it: not this way
    const QString driver = f.value("driver").toString(), ppd = f.value("ppd").toString();
    if (driver == QLatin1String("box")) {
        // Into the printer box, with the maker's driver there; Zirah's own queue sends it the pages.
        // A network printer by its address on this network (the box knows no names)
        const QString boxUri = f.value("boxUri").toString().isEmpty() ? uri : f.value("boxUri").toString();
        printBoxJob(QStringLiteral("add:") + key, QStringLiteral("AddPrinter"), {boxUri, f.value("address").toString(), ppd, title, QString()},
                    tr("%1 is added, with its maker’s driver in the printer box.").arg(title));
        return;
    }
    if (driver == QLatin1String("none") || (driver == QLatin1String("free") && (!m_driversHere || ppd.isEmpty()))) return;
    // Driverless (IPP Everywhere) or with the driver's own description, and never shared from this computer
    runLpadmin(QStringLiteral("add:") + key,
               {QStringLiteral("-p"), name, QStringLiteral("-E"), QStringLiteral("-v"), uri, QStringLiteral("-m"), driver == QLatin1String("free") ? ppd : QStringLiteral("everywhere"),
                QStringLiteral("-D"), title, QStringLiteral("-o"), QStringLiteral("printer-is-shared=false")},
               name, title);
}

QString Printing::uriFor(const QString &text, QString *why) const
{
    const QString s = text.trimmed();
    if (s.isEmpty()) {
        *why = tr("Type the printer’s address.");
        return {};
    }
    if (s.contains(QLatin1String("://"))) {
        const QUrl u(s);
        if (!u.isValid() || u.host().isEmpty() || (u.scheme() != QLatin1String("ipp") && u.scheme() != QLatin1String("ipps"))) {
            *why = tr("Use an ipp:// address, or just the printer’s name or number on the network.");
            return {};
        }
        return u.path().isEmpty() || u.path() == QLatin1String("/") ? u.toString(QUrl::RemovePath) + QStringLiteral("/ipp/print") : u.toString();
    }
    static const QRegularExpression address(QStringLiteral("^(\\[[0-9A-Fa-f:.]+\\]|[A-Za-z0-9]([A-Za-z0-9.-]*[A-Za-z0-9])?)(:\\d{1,5})?$"));
    if (!address.match(s).hasMatch()) {
        *why = tr("That isn’t an address. It’s a name like printer.local, or numbers like 192.168.1.20.");
        return {};
    }
    // A .local name only Avahi knows: use the address it found (cupsd can't look .local names up)
    QString host = s.section(u':', 0, 0).toLower();
    if (host.endsWith(u'.')) host.chop(1);
    for (const Service &svc : m_services)
        if (svc.resolved && svc.host == host && !svc.address.isEmpty() && !svc.address.contains(u':'))
            return QStringLiteral("ipp://%1%2/ipp/print").arg(svc.address, s.contains(u':') ? QStringLiteral(":") + s.section(u':', 1) : QString());
    return QStringLiteral("ipp://") + s + QStringLiteral("/ipp/print");
}

QString Printing::checkAddress(const QString &text) const
{
    QString why;
    uriFor(text, &why);
    return why;
}

void Printing::addAddress(const QString &text)
{
    if (!m_working.isEmpty()) return;
    QString why;
    const QString uri = uriFor(text, &why);
    if (uri.isEmpty()) {
        m_error = why;
        emit changed();
        emit done(QStringLiteral("add"), false, why);
        return;
    }
    m_working = QStringLiteral("add:address");
    m_error.clear();
    m_addressNeeds.clear();
    emit changed();
    // Ask it first: whether anything answers there, and what it is
    const QString shown = text.trimmed();
    auto *watcher = new QFutureWatcher<Probe>(this);
    connect(watcher, &QFutureWatcher<Probe>::finished, this, [this, watcher, uri, shown] {
        const Probe p = watcher->result();
        watcher->deleteLater();
        if (!p.answered) {
            finish(QStringLiteral("add:address"), tr("No printer answered at %1. Check the address, and that the printer is on.").arg(shown), QString());
            return;
        }
        // One that needs a driver: the free one that knows it, if one does
        const FreeDriver known = p.driverless ? FreeDriver() : freeDriverForId(p.deviceId, p.model);
        if (!p.driverless && known.ppd.isEmpty()) {
            finish(QStringLiteral("add:address"), tr("The printer at %1 needs a driver, and none of Zirah’s free drivers knows it.").arg(shown), QString());
            return;
        }
        if (!p.driverless && !m_driversHere) {
            m_addressNeeds = known.driver;
            finish(QStringLiteral("add:address"), tr("The printer at %1 needs a driver: %2, one of Zirah’s free Printer drivers. Get them, then add it again.").arg(shown, known.driver), QString());
            return;
        }
        const QString title = p.model.isEmpty() ? shown : cleanModel(p.model);
        const QString name = queueName(title);
        runLpadmin(QStringLiteral("add:address"),
                   {QStringLiteral("-p"), name, QStringLiteral("-E"), QStringLiteral("-v"), uri, QStringLiteral("-m"), p.driverless ? QStringLiteral("everywhere") : known.ppd,
                    QStringLiteral("-D"), title, QStringLiteral("-o"), QStringLiteral("printer-is-shared=false")},
                   name, title);
    });
    watcher->setFuture(QtConcurrent::run(probe, uri));
}

void Printing::remove(const QString &name)
{
    if (!m_working.isEmpty() || name.isEmpty()) return;
    // A printer of the printer box: out of the box too (its service, an administrator's password)
    for (const QVariant &v : std::as_const(m_printers)) {
        const QVariantMap p = v.toMap();
        if (p.value("name").toString() == name && p.value("inBox").toBool()) {
            printBoxJob(QStringLiteral("remove:") + name, QStringLiteral("RemovePrinter"), {name}, tr("%1 is removed.").arg(titleOf(name)));
            return;
        }
    }
    runLpadmin(QStringLiteral("remove:") + name, {QStringLiteral("-x"), name}, name, titleOf(name));
}

QString Printing::openUrl(const QString &url) const
{
    const QUrl u(url);
    if (!u.isValid() || (u.scheme() != QLatin1String("http") && u.scheme() != QLatin1String("https")))
        return tr("This printer has no page of its own.");
    const QString app = zirah::defaultAppForType(QStringLiteral("x-scheme-handler/") + u.scheme());
    if (app.isEmpty() || !zirah::launchApp(app, {u.toString()})) return tr("No web browser could be started to show it.");
    return {};
}
