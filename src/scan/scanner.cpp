#include "scanner.h"
#include <functional>
#include <QPainter>

#include "helperlink.h"
#include "scansession.h"
#ifdef ZIRAH_SCANIMAGING
#include "scanimaging.h"
#endif

#include <QDir>
#include <QLineF>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImage>
#include <QJSEngine>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QtConcurrent>

#include <algorithm>
#include <memory>

namespace {
constexpr int kUsbFirst = 60000, kUsbLast = 60009;   // where ipp-usb serves devices plugged in by USB

// The colours asked for, made here when the scanner can't (or for the preview)
QImage inColours(QImage img, const QString &colours)
{
    if (img.isNull()) return img;
    if (colours == QLatin1String("grey") && img.format() != QImage::Format_Grayscale8 && img.depth() > 1)
        return img.convertToFormat(QImage::Format_Grayscale8);
    if (colours == QLatin1String("bw") && img.depth() > 1) {
        if (img.format() != QImage::Format_Grayscale8) img = img.convertToFormat(QImage::Format_Grayscale8);
        return img.convertToFormat(QImage::Format_Mono, Qt::ThresholdDither | Qt::MonoOnly);
    }
    return img;
}

// "Many values" in scanimage -A: "75|150|300dpi" or "50..1200dpi"
struct Spec
{
    QStringList values;
    double low = 0, high = 0;
    bool range = false;
    QString unit;
};

Spec parseSpec(QString spec)
{
    Spec s;
    static const QRegularExpression steps(QStringLiteral("\\s*\\(in steps of [^)]*\\)"));
    spec.remove(steps);
    spec = spec.trimmed();
    for (const char *unit : {"dpi", "mm", "pel", "%", "us", "bit"}) {
        if (spec.endsWith(QLatin1String(unit))) {
            s.unit = QString::fromLatin1(unit);
            spec.chop(int(qstrlen(unit)));
            break;
        }
    }
    const int dots = spec.indexOf(QLatin1String(".."));
    if (dots > 0 && !spec.contains(u'|')) {
        bool a = false, b = false;
        s.low = spec.left(dots).toDouble(&a);
        s.high = spec.mid(dots + 2).toDouble(&b);
        s.range = a && b;
        return s;
    }
    for (const QString &v : spec.split(u'|', Qt::SkipEmptyParts)) s.values << v.trimmed();
    return s;
}

QStringList pagesIn(const QString &dir)
{
    QStringList files = QDir(dir).entryList({QStringLiteral("page-*.png"), QStringLiteral("page-*.pnm")}, QDir::Files);
    std::sort(files.begin(), files.end(), [](const QString &a, const QString &b) {
        return a.mid(5).section(u'.', 0, 0).toInt() < b.mid(5).section(u'.', 0, 0).toInt();
    });
    for (QString &f : files) f = dir + u'/' + f;
    return files;
}


#ifdef ZIRAH_SCANIMAGING
// An item (or the page) as the glass's parts, for drawing on the quick look
QVariantMap shapeOf(const ScanImaging::Item &item, QSizeF previewPx, double pxPerMm)
{
    QVariantList corners;
    for (const QPointF &p : item.corners) corners << QVariantMap{{"x", p.x() / previewPx.width()}, {"y", p.y() / previewPx.height()}};
    return {{"corners", corners}, {"degrees", item.degrees},
            {"w", pxPerMm > 0 ? item.size.width() / pxPerMm : 0.0}, {"h", pxPerMm > 0 ? item.size.height() / pxPerMm : 0.0}};
}
#endif
}   // namespace

Scanner::Scanner(QObject *parent) : QObject(parent) {}

Scanner::~Scanner()
{
    if (m_proc) m_proc->kill();
}

Scanner *Scanner::create(QQmlEngine *, QJSEngine *)
{
    static Scanner *one = nullptr;
    if (!one) {
        one = new Scanner;
        QJSEngine::setObjectOwnership(one, QJSEngine::CppOwnership);
    }
    return one;
}

QString Scanner::deviceName() const
{
    for (const QVariant &v : m_scanners)
        if (v.toMap().value("device").toString() == m_device) return v.toMap().value("name").toString();
    return {};
}

void Scanner::setState(const QString &state)
{
    if (state == m_state) return;
    m_state = state;
    emit changed();
}

void Scanner::clearError()
{
    if (m_error.isEmpty()) return;
    m_error.clear();
    emit changed();
}

// Zirah Scan has no network of its own (AppArmor), and network scanners
// speak HTTP: scanimage runs in zirah-scan-helper when it's installed.
// Without it (a developer's build) scanimage runs here.
bool Scanner::useHelper()
{
    if (m_helperState == 0) {
        const QString here = QCoreApplication::applicationDirPath() + QStringLiteral("/zirah-scan-helper");
        m_helperState = QFileInfo::exists(here) || QFileInfo::exists(QStringLiteral("/usr/bin/zirah-scan-helper")) ? 1 : -1;
        if (m_helperState == 1 && qEnvironmentVariableIsSet("ZIRAH_SCAN_NO_HELPER")) m_helperState = -1;
    }
    if (m_helperState == 1 && !m_helper) m_helper = HelperLink::shared();   // one helper for the app, shared with the phone
    return m_helperState == 1;
}

// scanimage's standard output, line by line: with --batch-print, each line is
// a page it has finished, moved out at once so the helper's folder (in memory)
// never holds more than a page or two
void Scanner::readOut(const QByteArray &bytes)
{
    m_out += bytes;
    int nl;
    while ((nl = m_out.indexOf('\n')) >= 0) {
        const QString line = QString::fromLocal8Bit(m_out.left(nl)).trimmed();
        m_out.remove(0, nl + 1);
        if (!m_moveAsYouGo || line.isEmpty()) { m_outText += line + u'\n'; continue; }
        const QString from = QFileInfo(line).isAbsolute() ? line : (m_tmp ? m_tmp->filePath(line) : line);
        if (!m_store || !QFileInfo::exists(from)) continue;
        const QString to = m_store->filePath(QStringLiteral("page-%1.png").arg(m_moved.size() + 1));
        if (QFile::rename(from, to) || (QFile::copy(from, to) && QFile::remove(from))) m_moved << to;
    }
}

void Scanner::run(const QStringList &args, int timeoutMs, const Finished &then)
{
    m_cancelled = false;
    m_stderr.clear();
    m_out.clear();
    m_outText.clear();
    if (useHelper()) {
        QVariantMap env{{"LC_ALL", "C"}};
        if (!m_saneDir.isEmpty()) env.insert(QStringLiteral("SANE_CONFIG_DIR"), m_saneDir + u':');
        else if (qEnvironmentVariableIsSet("SANE_CONFIG_DIR")) env.insert(QStringLiteral("SANE_CONFIG_DIR"), qEnvironmentVariable("SANE_CONFIG_DIR"));
        const int id = m_helper->run(QStringList{QStringLiteral("scanimage")} + args, env);
        m_helperJob = id;
        auto conns = std::make_shared<QList<QMetaObject::Connection>>();
        auto *limit = new QTimer(this);
        limit->setSingleShot(true);
        connect(limit, &QTimer::timeout, this, [this, id] { m_helper->kill(id); });
        limit->start(timeoutMs);
        *conns << connect(m_helper, &HelperLink::output, this, [this, id](int job, const QByteArray &data) { if (job == id) readOut(data); });
        *conns << connect(m_helper, &HelperLink::errorOutput, this, [this, id](int job, const QByteArray &data) { if (job == id) readProgress(data); });
        *conns << connect(m_helper, &HelperLink::finished, this, [this, id, then, conns, limit](int job, int code, const QString &error) {
            if (job != id) return;
            for (const auto &c : *conns) disconnect(c);
            limit->deleteLater();
            m_helperJob = -1;
            readOut("\n");
            // The helper says why when scanimage couldn't start at all
            then(!error.isEmpty() && code != 0 && m_stderr.isEmpty() ? -2 : code, m_outText, m_stderr.isEmpty() ? error : m_stderr);
        });
        return;
    }
    auto *p = new QProcess(this);
    m_proc = p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));   // its messages are read below
    // Ours first (scanners plugged in by USB), then SANE's own folders (the trailing colon)
    if (!m_saneDir.isEmpty()) env.insert(QStringLiteral("SANE_CONFIG_DIR"), m_saneDir + u':');
    p->setProcessEnvironment(env);
    auto *limit = new QTimer(p);
    limit->setSingleShot(true);
    connect(limit, &QTimer::timeout, p, &QProcess::kill);
    limit->start(timeoutMs);
    connect(p, &QProcess::readyReadStandardError, this, [this, p] { readProgress(p->readAllStandardError()); });
    connect(p, &QProcess::readyReadStandardOutput, this, [this, p] { readOut(p->readAllStandardOutput()); });
    auto ended = std::make_shared<bool>(false);
    connect(p, &QProcess::finished, this, [this, p, then, ended](int code, QProcess::ExitStatus status) {
        if (*ended) return;
        *ended = true;
        readProgress(p->readAllStandardError());
        readOut(p->readAllStandardOutput() + "\n");
        if (m_proc == p) m_proc = nullptr;
        p->deleteLater();
        then(status == QProcess::NormalExit ? code : -1, m_outText, m_stderr);
    });
    connect(p, &QProcess::errorOccurred, this, [this, p, then, ended](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart || *ended) return;
        *ended = true;
        if (m_proc == p) m_proc = nullptr;
        p->deleteLater();
        then(-2, QString(), QString());
    });
    p->start(QStringLiteral("scanimage"), args);
}

void Scanner::readProgress(const QByteArray &bytes)
{
    static const QRegularExpression progress(QStringLiteral("Progress: ([0-9.]+)%"));
    static const QRegularExpression scanning(QStringLiteral("Scanning page (\\d+)"));
    static const QRegularExpression lines(QStringLiteral("[\\r\\n]"));
    bool moved = false;
    // scanimage -p rewrites its progress line with \r
    for (const QString &line : QString::fromLocal8Bit(bytes).split(lines, Qt::SkipEmptyParts)) {
        const QRegularExpressionMatch p = progress.match(line);
        if (p.hasMatch()) {
            m_progress = qBound(0.0, p.captured(1).toDouble() / 100.0, 1.0);
            moved = true;
            continue;
        }
        const QRegularExpressionMatch s = scanning.match(line);
        if (s.hasMatch()) {
            m_page = s.captured(1).toInt();
            m_progress = 0;
            moved = true;
        }
        m_stderr += line + u'\n';
    }
    if (m_stderr.size() > 8000) m_stderr = m_stderr.right(4000);
    if (moved) emit progressChanged();
}

void Scanner::fail(int code, const QString &err, const QString &fallback)
{
    const QString e = err.toLower();
    QString why;
    if (code == -2) {
        why = tr("Scanning needs SANE’s scanimage, which isn’t installed.");
    } else if (e.contains(QLatin1String("device busy"))) {
        why = tr("The scanner is busy. Wait a moment, then try again.");
    } else if (e.contains(QLatin1String("out of documents")) || e.contains(QLatin1String("no docs"))) {
        why = tr("The feeder is empty. Put the pages in, then scan again.");
    } else if (e.contains(QLatin1String("jammed"))) {
        why = tr("Paper is stuck in the feeder. Take it out gently, then scan again.");
    } else if (e.contains(QLatin1String("cover"))) {
        why = tr("The scanner’s lid is open. Close it, then try again.");
    } else if (code == -1 || e.contains(QLatin1String("open of device")) || e.contains(QLatin1String("i/o")) || e.contains(QLatin1String("invalid argument"))
               || e.contains(QLatin1String("no such device")) || e.contains(QLatin1String("not found"))) {
        why = tr("The scanner isn’t answering. Check that it’s on, then try again.");
        m_trouble = true;
    } else {
        const QString detail = err.trimmed().section(u'\n', -1).remove(QRegularExpression(QStringLiteral("^scanimage:\\s*"))).trimmed();
        why = detail.isEmpty() ? fallback : tr("%1 (%2)").arg(fallback, detail);
    }
    m_error = why;
    emit changed();
}

// ================= Finding scanners =================

void Scanner::list()
{
    if (m_proc || !m_state.isEmpty()) return;
    m_error.clear();
    m_trouble = false;
    setState(QStringLiteral("listing"));
    findUsbScanners();
}

void Scanner::findUsbScanners()
{
    if (useHelper()) {
        auto conn = std::make_shared<QMetaObject::Connection>();
        *conn = connect(m_helper, &HelperLink::usbScanners, this, [this, conn](const QVariantList &found) {
            disconnect(*conn);
            m_usb.clear();
            for (const QVariant &v : found) m_usb << qMakePair(v.toMap().value("port").toInt(), v.toMap().value("model").toString());
            writeSaneConfig();
            listDevices();
        });
        m_helper->probeUsb();
        return;
    }
    if (!m_net) {
        m_net = new QNetworkAccessManager(this);
        m_net->setProxy(QNetworkProxy::NoProxy);   // these are on this computer
    }
    m_usb.clear();
    m_probes = kUsbLast - kUsbFirst + 1;
    for (int port = kUsbFirst; port <= kUsbLast; ++port) {
        QNetworkRequest request(QUrl(QStringLiteral("http://localhost:%1/eSCL/ScannerCapabilities").arg(port)));
        request.setTransferTimeout(2500);
        QNetworkReply *reply = m_net->get(request);
        connect(reply, &QNetworkReply::finished, this, [this, reply, port] {
            reply->deleteLater();
            if (reply->error() == QNetworkReply::NoError) {
                static const QRegularExpression model(QStringLiteral("<(?:[A-Za-z]+:)?MakeAndModel>\\s*([^<]+?)\\s*<"));
                const QRegularExpressionMatch m = model.match(QString::fromUtf8(reply->readAll()));
                m_usb << qMakePair(port, m.hasMatch() ? m.captured(1) : tr("Scanner"));
            }
            if (--m_probes == 0) {
                writeSaneConfig();
                listDevices();
            }
        });
    }
}

// sane-airscan's settings for Zirah Scan's own scanimage, and the webcam
// part's list of cameras, read before /etc/sane.d's (SANE_CONFIG_DIR). WS-Discovery is off: the answers to its
// question come back to a port of their own, which the firewall drops (they
// don't answer a connection this computer made), so all it did was ask, on
// the first search, whether scanimage may accept connections on UDP 3702.
// Network scanners are found by eSCL over mDNS, as Control Panel finds them.
// Scanners plugged in by USB, which ipp-usb serves on this computer but
// can't announce, are listed by their port.
void Scanner::writeSaneConfig()
{
    // In the helper's own folder when it runs scanimage (the only place it reads from)
    const QString dir = useHelper() ? QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/zirah-scan/sane")
                                    : QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah/scan-sane");
    const QString file = dir + QStringLiteral("/airscan.conf");
    m_saneDir.clear();
    std::sort(m_usb.begin(), m_usb.end());
    QString text = QStringLiteral("# Zirah Scan, for its own scanning (src/scan/scanner.cpp)\n"
                                  "[options]\nws-discovery = off\n");
    if (!m_usb.isEmpty()) text += QStringLiteral("[devices]\n");
    for (const auto &[port, model] : std::as_const(m_usb))
        text += QStringLiteral("\"%1 (USB)\" = http://localhost:%2/eSCL, eSCL\n").arg(QString(model).remove(u'"'), QString::number(port));
    QDir().mkpath(dir);
    // SANE's webcam part (v4l) opens the cameras in its list, /dev/video0 in
    // Debian's, to offer them as scanners. A camera isn't a scanner, and the
    // helper's wall keeps it from cameras (the Acer's journal, 29 Dec 2026):
    // its list here is empty
    QSaveFile cameras(dir + QStringLiteral("/v4l.conf"));
    if (cameras.open(QIODevice::WriteOnly | QIODevice::Text)) {
        cameras.write("# Zirah Scan: no cameras (src/scan/scanner.cpp)\n");
        cameras.commit();
    }
    QSaveFile f(file);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text) && f.write(text.toUtf8()) >= 0 && f.commit()) m_saneDir = dir;
}

void Scanner::listDevices()
{
    // device, vendor, model, type: one scanner a line
    run({QStringLiteral("-f"), QStringLiteral("%d\t%v\t%m\t%t%n")}, 90000, [this](int code, const QString &out, const QString &) {
        if (m_demo) return;     // a test view's made-up scanner stays
        m_listed = true;
        if (code == -2) m_error = tr("Scanning needs SANE’s scanimage, which isn’t installed.");
        static const QRegularExpression ipField(QStringLiteral("\\s+ip=(\\S+)"));
        static const QRegularExpression urlHost(QStringLiteral("^escl:https?://(\\[[^\\]]+\\]|[^:/]+)"));
        struct Found
        {
            QString device, name, ip;
            bool network = false, escl = false;
            QString vendor;
        };
        QList<Found> found;
        for (const QString &line : out.split(u'\n', Qt::SkipEmptyParts)) {
            const QStringList f = line.split(u'\t');
            if (f.size() < 4 || f.at(0).isEmpty()) continue;
            Found s;
            s.device = f.at(0);
            const QString vendor = f.at(1).trimmed();
            s.vendor = vendor;
            QString model = f.at(2).trimmed();
            const QRegularExpressionMatch ip = ipField.match(model);
            if (ip.hasMatch()) s.ip = ip.captured(1);
            model.remove(ipField);
            const bool airscan = s.device.startsWith(QLatin1String("airscan:"));
            s.escl = s.device.startsWith(QLatin1String("escl:"));
            if (s.escl) {
                const QRegularExpressionMatch h = urlHost.match(s.device);
                if (h.hasMatch()) s.ip = h.captured(1).remove(u'[').remove(u']');
            }
            const bool usb = model.endsWith(QLatin1String(" (USB)")) || s.ip.startsWith(QLatin1String("127.")) || s.ip == QLatin1String("::1")
                          || s.device.contains(QLatin1String("localhost"));
            if (model.endsWith(QLatin1String(" (USB)"))) model.chop(6);
            s.network = (airscan || s.escl) && !usb;
            // sane-airscan and eSCL say "eSCL"/"WSD" as the maker; other backends the real one
            s.name = airscan || s.escl || model.startsWith(vendor, Qt::CaseInsensitive) ? model : (vendor + u' ' + model).trimmed();
            found << s;
        }
        // SANE's own eSCL backend and sane-airscan both find a network scanner: keep sane-airscan's
        QVariantList list;
        for (const Found &s : std::as_const(found)) {
            if (s.escl && !s.ip.isEmpty() && std::any_of(found.begin(), found.end(), [&](const Found &o) { return !o.escl && o.ip == s.ip; })) continue;
            // A maker's own driver in the printer box (src/printbox): SANE's net backend reaches it
            // through the box's scanner door on this computer's 127.0.0.1
            if (s.device.startsWith(QLatin1String("net:127.0.0.1:"))) {
                const QString maker = s.vendor.isEmpty() ? s.name.section(u' ', 0, 0) : s.vendor;
                list << QVariantMap{{"device", s.device}, {"name", s.name}, {"network", false}, {"printBox", true},
                                    {"label", s.name + QStringLiteral(" · ") + tr("%1’s driver · in the printer box").arg(maker)}};
                continue;
            }
            list << QVariantMap{{"device", s.device}, {"name", s.name}, {"network", s.network},
                                {"label", s.name + QStringLiteral(" · ") + (s.network ? tr("on this network") : tr("plugged in"))}};
        }
        m_scanners = list;
        setState(QString());
        // The one asked for, else the one chosen before, else the first
        QString want = m_device;
        if (!m_hint.isEmpty()) {
            for (const QVariant &v : std::as_const(list)) {
                const QVariantMap s = v.toMap();
                if (s.value("name").toString().contains(m_hint, Qt::CaseInsensitive) || s.value("device").toString().contains(m_hint, Qt::CaseInsensitive)) {
                    want = s.value("device").toString();
                    break;
                }
            }
            m_hint.clear();
        }
        const bool known = std::any_of(list.begin(), list.end(), [&](const QVariant &v) { return v.toMap().value("device").toString() == want; });
        if (!known) want = list.isEmpty() ? QString() : list.first().toMap().value("device").toString();
        if (want != m_device || m_options.isEmpty()) {
            m_device = want;
            resetOptions();
            if (!want.isEmpty()) readOptions();
        }
        emit changed();
    });
}

void Scanner::pick(const QString &hint)
{
    if (hint.isEmpty()) return;
    m_hint = hint;
    if (!m_listed || !m_state.isEmpty()) return;   // applied once the list is in
    for (const QVariant &v : std::as_const(m_scanners)) {
        const QVariantMap s = v.toMap();
        if (s.value("name").toString().contains(hint, Qt::CaseInsensitive) || s.value("device").toString().contains(hint, Qt::CaseInsensitive)) {
            m_hint.clear();
            choose(s.value("device").toString());
            return;
        }
    }
    // Not found yet (it may have just been turned on): look again
    list();
}

void Scanner::choose(const QString &device)
{
    if (device.isEmpty() || m_proc || (device == m_device && !m_options.isEmpty())) return;
    m_device = device;
    resetOptions();
    emit changed();
    readOptions();
}

void Scanner::resetOptions()
{
    m_options.clear();
    m_glassSource.clear();
    m_feederSource.clear();
    m_duplexSource.clear();
    m_colourMode.clear();
    m_greyMode.clear();
    m_bwMode.clear();
    m_dpis.clear();
    m_previewDpi = 0;
    m_width = m_height = 0;
    m_trouble = false;
    if (!m_previewFile.isEmpty()) QFile::remove(m_previewFile);
    m_previewFile.clear();
    m_previewImage = QImage();
    m_paper.clear();
    m_items.clear();
    if (!m_preview.isEmpty()) m_preview.clear();
    emit previewChanged();
}

void Scanner::readOptions()
{
    setState(QStringLiteral("opening"));
    m_error.clear();
    run({QStringLiteral("-d"), m_device, QStringLiteral("-A")}, 60000, [this](int code, const QString &out, const QString &err) {
        setState(QString());
        if (code != 0 || !parseOptions(out)) {
            fail(code, err, tr("The scanner didn’t say what it can do."));
            return;
        }
        m_trouble = false;
        emit changed();
        emit opened();
    });
}

bool Scanner::parseOptions(const QString &out)
{
    Spec resolution, mode, source, width, height;
    bool any = false;
    for (const QString &raw : out.split(u'\n')) {
        const QString line = raw.trimmed();
        if (!line.startsWith(u'-')) continue;
        const int space = line.indexOf(u' ');
        if (space < 0) continue;
        const QString name = line.left(space);
        QString spec = line.mid(space + 1).trimmed();
        // The current value ("[300]") or "[inactive]" at the end
        if (spec.endsWith(u']')) {
            const int open = spec.lastIndexOf(QLatin1String(" ["));
            spec = open >= 0 ? spec.left(open).trimmed() : QString();
        }
        if (name == QLatin1String("--resolution")) resolution = parseSpec(spec);
        else if (name == QLatin1String("--mode")) mode = parseSpec(spec);
        else if (name == QLatin1String("--source")) source = parseSpec(spec);
        else if (name == QLatin1String("-x")) width = parseSpec(spec);
        else if (name == QLatin1String("-y")) height = parseSpec(spec);
        else continue;
        any = true;
    }
    if (!any) return false;

    // Where the pages go: the glass (flatbed) and the feeder (ADF; one side)
    QString duplex;
    for (const QString &s : std::as_const(source.values)) {
        const QString l = s.toLower();
        if (l.contains(QLatin1String("adf")) || l.contains(QLatin1String("feeder")) || l.contains(QLatin1String("automatic document"))) {
            if (l.contains(QLatin1String("duplex")) || l.contains(QLatin1String("back")) || l.contains(QLatin1String("rear"))) {
                if (duplex.isEmpty()) duplex = s;
            } else if (m_feederSource.isEmpty()) {
                m_feederSource = s;
            }
        } else if (m_glassSource.isEmpty() && (l.contains(QLatin1String("flatbed")) || l.contains(QLatin1String("platen")) || l.contains(QLatin1String("glass"))
                                               || l.contains(QLatin1String("document table")) || l.contains(QLatin1String("normal")) || l.contains(QLatin1String("reflective")))) {
            m_glassSource = s;
        }
    }
    m_duplexSource = duplex;
    if (m_feederSource.isEmpty()) m_feederSource = duplex;
    if (m_glassSource.isEmpty() && m_feederSource.isEmpty() && !source.values.isEmpty()) m_glassSource = source.values.first();
    const bool glass = source.values.isEmpty() || !m_glassSource.isEmpty();

    // Its colours by their usual names; lineart over halftone (dithered)
    QString halftone;
    for (const QString &m : std::as_const(mode.values)) {
        const QString l = m.toLower();
        if (l.contains(QLatin1String("colo"))) { if (m_colourMode.isEmpty()) m_colourMode = m; }
        else if (l.contains(QLatin1String("gray")) || l.contains(QLatin1String("grey"))) { if (m_greyMode.isEmpty()) m_greyMode = m; }
        else if (l.contains(QLatin1String("lineart")) || l.contains(QLatin1String("binary")) || l.contains(QLatin1String("black"))) { if (m_bwMode.isEmpty()) m_bwMode = m; }
        else if (l.contains(QLatin1String("halftone")) && halftone.isEmpty()) halftone = m;
    }
    if (m_bwMode.isEmpty()) m_bwMode = halftone;

    // Detail: what it has nearest to 150, 300 and 600 dpi; the preview near 75
    QList<int> offered;
    for (const QString &v : std::as_const(resolution.values)) {
        const int d = qRound(v.toDouble());
        if (d > 0) offered << d;
    }
    std::sort(offered.begin(), offered.end());
    const auto nearest = [&](int want) {
        if (resolution.range) return qBound(qMax(1, int(resolution.low)), want, int(resolution.high));
        int best = 0;
        for (int d : std::as_const(offered))
            if (best == 0 || qAbs(d - want) < qAbs(best - want)) best = d;
        return best;
    };
    QVariantList dpis;
    for (int want : {150, 300, 600}) {
        const int d = nearest(want);
        if (d > 0 && !m_dpis.contains(d)) {
            m_dpis << d;
            dpis << d;
        }
    }
    if (resolution.range) m_previewDpi = qMax(int(resolution.low), 75);
    else {
        m_previewDpi = offered.isEmpty() ? 0 : offered.last();
        for (int d : std::as_const(offered))
            if (d >= 75) { m_previewDpi = d; break; }
    }

    // The glass's size, for cropping (only when it's said in millimetres)
    m_width = width.range && width.unit == QLatin1String("mm") ? width.high : 0;
    m_height = height.range && height.unit == QLatin1String("mm") ? height.high : 0;

    m_options = {{"glass", glass}, {"feeder", !m_feederSource.isEmpty()}, {"duplex", !m_duplexSource.isEmpty()}, {"dpis", dpis},
                 {"width", m_width > 0 ? m_width : 215.9}, {"height", m_height > 0 ? m_height : 297.0}, {"crop", m_width > 0 && m_height > 0}};
    return true;
}


// ================= The quick look, and scanning =================

bool Scanner::ensureTmp()
{
    if (m_tmp && m_tmp->isValid() && m_store && m_store->isValid()) return true;
    // scanimage writes where the helper allows (its folder in $XDG_RUNTIME_DIR);
    // finished pages wait on disk in Zirah's cache (a page at 600 dpi is big)
    const QString run = useHelper() ? QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/zirah-scan")
                                    : QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah");
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah");
    QDir().mkpath(run);
    QDir().mkpath(cache);
    // (scan-*: what zirah.scan allows in the cache, when there's no helper)
    m_tmp = std::make_unique<QTemporaryDir>(run + QStringLiteral("/scan-tmp-XXXXXX"));
    m_store = std::make_unique<QTemporaryDir>(cache + QStringLiteral("/scan-store-XXXXXX"));
    if (m_tmp->isValid() && m_store->isValid()) return true;
    m_error = tr("There’s no room to keep the scan while it’s made.");
    emit changed();
    return false;
}

void Scanner::runPreview()
{
    if (m_proc || m_helperJob >= 0 || !m_state.isEmpty() || m_device.isEmpty() || !m_options.value("glass").toBool() || !ensureTmp()) return;
    const QString out = m_tmp->filePath(QStringLiteral("preview-%1.png").arg(++m_serial));
    QStringList args{QStringLiteral("-d"), m_device, QStringLiteral("--format=png"), QStringLiteral("-o"), out, QStringLiteral("-p")};
    if (m_previewDpi > 0) args << QStringLiteral("--resolution") << QString::number(m_previewDpi);
    const QString mode = !m_colourMode.isEmpty() ? m_colourMode : m_greyMode;
    if (!mode.isEmpty()) args << QStringLiteral("--mode") << mode;
    if (!m_glassSource.isEmpty()) args << QStringLiteral("--source") << m_glassSource;
    m_error.clear();
    m_progress = 0;
    m_page = 1;
    emit progressChanged();
    setState(QStringLiteral("previewing"));
    run(args, 180000, [this, out](int code, const QString &, const QString &err) {
        setState(QString());
        if (m_cancelled || code != 0 || !QFileInfo::exists(out)) {
            QFile::remove(out);
            if (!m_cancelled) fail(code, err, tr("The quick look didn’t work."));
            return;
        }
        if (!m_previewFile.isEmpty()) QFile::remove(m_previewFile);
        m_previewFile = out;
        m_previewImage = QImage(out);
        m_trouble = false;
        lookAtPreview();
        emit changed();
    });
}

// What's on the glass: the page (to crop to and straighten), and separate items
void Scanner::addDemo(bool items)
{
    if (!ensureTmp()) return;
    m_demo = true;
    m_error.clear();
    m_scanners = {QVariantMap{{"device", "demo:0"}, {"name", "HP ENVY 6000"}, {"label", "HP ENVY 6000"}, {"network", true}}};
    m_listed = true;
    m_device = QStringLiteral("demo:0");
    m_width = 215.9;
    m_height = 297.0;
    m_dpis = {150, 300, 600};
    m_glassSource = QStringLiteral("Flatbed");
    m_feederSource = QStringLiteral("ADF");
    m_duplexSource = QStringLiteral("ADF Duplex");
    m_options = {{"glass", true}, {"feeder", true}, {"duplex", true}, {"dpis", QVariantList{150, 300, 600}},
                 {"width", m_width}, {"height", m_height}, {"crop", true}};
    // The glass at 50 dpi: the lid's white, and what lies on it
    m_previewDpi = 50;
    QImage img(qRound(m_width / 25.4 * 50), qRound(m_height / 25.4 * 50), QImage::Format_RGB32);
    img.fill(QColor(236, 236, 232));
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    auto lay = [&](QPointF c, QSizeF mm, double deg, const std::function<void(const QRectF &)> &draw) {
        p.save();
        p.translate(c);
        p.rotate(deg);
        const QSizeF px = mm / 25.4 * 50;
        draw(QRectF(-px.width() / 2, -px.height() / 2, px.width(), px.height()));
        p.restore();
    };
    if (items) {
        auto photo = [&](const QRectF &r, QColor sky) {
            p.fillRect(r, sky);
            p.fillRect(QRectF(r.left(), r.center().y(), r.width(), r.height() / 2), QColor("#15803D"));
        };
        lay(QPointF(140, 140), QSizeF(150, 100), -5, [&](const QRectF &r) { photo(r, QColor("#38BDF8")); });
        lay(QPointF(270, 380), QSizeF(140, 95), 4, [&](const QRectF &r) { photo(r, QColor("#F97316")); });
    } else {
        lay(QPointF(img.width() * 0.47, img.height() * 0.43), QSizeF(148, 210), 1.2, [&](const QRectF &r) {
            p.fillRect(r, Qt::white);
            p.setPen(QColor("#94A3B8"));
            for (int i = 0; i < 18; ++i) p.drawLine(QPointF(r.left() + 18, r.top() + 30 + i * 12), QPointF(r.right() - (i % 5 == 4 ? 80 : 18), r.top() + 30 + i * 12));
        });
    }
    p.end();
    m_previewImage = img;
    m_previewFile = m_tmp->filePath(QStringLiteral("preview-demo.png"));
    img.save(m_previewFile);
    ++m_serial;
    emit changed();
    lookAtPreview();
}

void Scanner::lookAtPreview()
{
    m_paper.clear();
    m_items.clear();
    // A new name each time, so the picture doesn't come from a cache
    m_preview = QUrl::fromLocalFile(m_previewFile).toString() + QStringLiteral("#") + QString::number(m_serial);
#ifdef ZIRAH_SCANIMAGING
    if (!m_previewImage.isNull()) {
        const QSizeF px = m_previewImage.size();
        const double pxPerMm = m_width > 0 ? px.width() / m_width : m_previewDpi / 25.4;
        if (const std::optional<ScanImaging::Item> paper = ScanImaging::findPaper(m_previewImage)) m_paper = shapeOf(*paper, px, pxPerMm);
        for (const ScanImaging::Item &item : ScanImaging::findItems(m_previewImage)) m_items << shapeOf(item, px, pxPerMm);
    }
#endif
    emit previewChanged();
}

void Scanner::scan(const QVariantMap &how)
{
    if (m_proc || m_helperJob >= 0 || !m_state.isEmpty() || m_device.isEmpty() || m_options.isEmpty() || !ensureTmp()) return;
    const QString source = how.value("source").toString();
    const bool both = source == QLatin1String("both") && !m_duplexSource.isEmpty();
    const bool feeder = both || (source == QLatin1String("feeder") && !m_feederSource.isEmpty());
    const QString colours = how.value("colours").toString();
    const int dpi = m_dpis.isEmpty() ? 0 : how.value("dpi").toInt();
    const QString dir = m_tmp->filePath(QStringLiteral("scan-%1").arg(++m_serial));
    QDir().mkpath(dir);
    QString mode;
    if (colours == QLatin1String("bw")) mode = !m_bwMode.isEmpty() ? m_bwMode : !m_greyMode.isEmpty() ? m_greyMode : m_colourMode;
    else if (colours == QLatin1String("grey")) mode = !m_greyMode.isEmpty() ? m_greyMode : m_colourMode;
    else mode = !m_colourMode.isEmpty() ? m_colourMode : m_greyMode;
    // Separate items and finding the page need the whole glass, and black and
    // white is made here from grey, so the page can be straightened first
    const QString paper = how.value("paper").toString();
    // Corners the person dragged on the quick look: the whole glass, then that part of it
    const bool corners = !feeder && how.value("corners").toList().size() == 4;
    const bool whole = !feeder && (how.value("separate").toBool() || paper == QLatin1String("find") || corners);
    if (colours == QLatin1String("bw") && !m_greyMode.isEmpty()) mode = m_greyMode;
    QStringList args{QStringLiteral("-d"), m_device, QStringLiteral("--format=png"), QStringLiteral("-p")};
    if (dpi > 0) args << QStringLiteral("--resolution") << QString::number(dpi);
    if (!mode.isEmpty()) args << QStringLiteral("--mode") << mode;
    const QString src = both ? m_duplexSource : feeder ? m_feederSource : m_glassSource;
    if (!src.isEmpty()) args << QStringLiteral("--source") << src;
    if (feeder) {
        args << QStringLiteral("--batch=") + dir + QStringLiteral("/page-%d.png") << QStringLiteral("--batch-print");
    } else {
        args << QStringLiteral("-o") << dir + QStringLiteral("/page-1.png");
        // A4 or Letter: only that part of the glass, from its corner
        double w = 0, h = 0;
        if (!whole && paper == QLatin1String("a4")) { w = 210; h = 297; }
        else if (!whole && paper == QLatin1String("letter")) { w = 215.9; h = 279.4; }
        if (w > 0 && m_width > 0 && m_height > 0) {
            const auto mm = [](double v) { return QString::number(v, 'f', 1); };
            args << QStringLiteral("-l") << QStringLiteral("0") << QStringLiteral("-t") << QStringLiteral("0")
                 << QStringLiteral("-x") << mm(qMin(w, m_width)) << QStringLiteral("-y") << mm(qMin(h, m_height));
        }
    }
    m_error.clear();
    m_progress = 0;
    m_page = 1;
    m_blanks = 0;
    emit progressChanged();
    setState(QStringLiteral("scanning"));
    m_moved.clear();
    m_moveAsYouGo = feeder;
    QVariantMap job = how;
    job.insert(QStringLiteral("both"), both);
    job.insert(QStringLiteral("feeder"), feeder);
    job.insert(QStringLiteral("whole"), whole);
    run(args, feeder ? 60 * 60 * 1000 : 15 * 60 * 1000, [this, dir, job, dpi, feeder](int code, const QString &, const QString &err) {
        // A feeder that ran out after some pages has done its job
        m_moveAsYouGo = false;
        QStringList pages = feeder ? m_moved + pagesIn(dir) : code == 0 ? pagesIn(dir) : QStringList();
        if (m_cancelled || pages.isEmpty()) {
            QDir(dir).removeRecursively();
            setState(QString());
            if (!m_cancelled) fail(code, err, tr("The scan didn’t work."));
            return;
        }
        m_trouble = false;
        deliver(pages, job, dpi > 0 ? dpi : 300);
    });
}

QList<QImage> Scanner::finish(const QImage &scan, const QVariantMap &how, const QImage &preview, int previewDpi, int dpi, int *blanks)
{
    QList<QImage> out;
    if (scan.isNull()) return out;
    const QString colours = how.value("colours").toString();
    auto inLook = [&](QImage img) { return inColours(img, colours); };
#ifdef ZIRAH_SCANIMAGING
    // The part of the glass inside the corners the person dragged, lifted out square-on
    const QVariantList custom = how.value("corners").toList();
    if (how.value("whole").toBool() && !how.value("separate").toBool() && custom.size() == 4) {
        QPolygonF k;
        for (const QVariant &v : custom) {
            const QVariantMap m = v.toMap();
            k << QPointF(qBound(0.0, m.value("x").toDouble(), 1.0) * scan.width(), qBound(0.0, m.value("y").toDouble(), 1.0) * scan.height());
        }
        const double w = (QLineF(k[0], k[1]).length() + QLineF(k[3], k[2]).length()) / 2;
        const double h = (QLineF(k[0], k[3]).length() + QLineF(k[1], k[2]).length()) / 2;
        if (w >= 16 && h >= 16) return {inLook(ScanImaging::flattened(scan, k, QSize(qRound(w), qRound(h))))};
    }
    if (how.value("whole").toBool() && !preview.isNull()) {
        const double scale = double(scan.width()) / preview.width();
        if (how.value("separate").toBool()) {
            const QList<ScanImaging::Item> items = ScanImaging::findItems(preview);
            for (const ScanImaging::Item &item : items) out << inLook(ScanImaging::cutOut(scan, item, scale));
            if (!out.isEmpty()) return out;
        }
        if (const std::optional<ScanImaging::Item> paper = ScanImaging::findPaper(preview)) return {inLook(ScanImaging::cutOut(scan, *paper, scale))};
    }
    // Pages from the feeder, or the whole glass: straightened by their lines.
    // Blank backs are left out of the feeder's pages only: a page put on the
    // glass is scanned because it's wanted, however plain it is
    if (blanks && how.value("feeder").toBool() && how.value("skipBlank").toBool() && ScanImaging::isBlank(scan)) {
        ++*blanks;
        return out;
    }
    QImage page = scan;
    if (const std::optional<double> d = ScanImaging::deskewDegrees(page); d && qAbs(*d) >= 0.3) page = ScanImaging::turned(page, *d, false, Qt::white);
    out << inLook(page);
#else
    Q_UNUSED(preview) Q_UNUSED(previewDpi) Q_UNUSED(dpi) Q_UNUSED(blanks)
    out << inLook(scan);
#endif
    return out;
}

// The scanned files become the scan's pages, made ready off the window's thread
void Scanner::deliver(const QStringList &files, const QVariantMap &how, int dpi)
{
    setState(QStringLiteral("finishing"));
    const QImage preview = m_previewImage;
    const int previewDpi = m_previewDpi;
    struct Done { QList<QImage> pages; int blanks = 0; };
    auto *watcher = new QFutureWatcher<Done>(this);
    connect(watcher, &QFutureWatcher<Done>::finished, this, [this, watcher, how, dpi, files] {
        const Done done = watcher->result();
        watcher->deleteLater();
        for (const QString &f : files) QFile::remove(f);   // the pages are in the scan's list now
        ScanSession *session = ScanSession::create(nullptr, nullptr);
        const QString source = how.value("both").toBool() ? QStringLiteral("both") : how.value("feeder").toBool() ? QStringLiteral("feeder") : QStringLiteral("glass");
        int row = how.value("replaceRow", -1).toInt();
        for (int i = 0; i < done.pages.size(); ++i) {
            if (row >= 0 && i == 0) session->replacePicture(row, done.pages[i], dpi, source);
            else session->addPicture(done.pages[i], dpi, source, row >= 0 ? row + i : -1);
        }
        m_lastAdded = int(done.pages.size());
        m_blanks = done.blanks;
        emit progressChanged();
        setState(QString());
        emit scanned(m_lastAdded);
    });
    watcher->setFuture(QtConcurrent::run([files, how, preview, previewDpi, dpi]() {
        Done done;
        for (int i = 0; i < files.size(); ++i) {
            // With both sides, every other page is a back: those may be blank
            QVariantMap h = how;
            if (h.value("both").toBool() && i % 2 == 0) h.insert(QStringLiteral("skipBlank"), false);
            done.pages << finish(QImage(files[i]), h, preview, previewDpi, dpi, &done.blanks);
        }
        return done;
    }));
}

void Scanner::cancel()
{
    if (m_helper && m_helperJob >= 0) {
        m_cancelled = true;
        m_helper->kill(m_helperJob);
        return;
    }
    if (!m_proc) return;
    m_cancelled = true;
    // scanimage stops the scanner properly on SIGTERM; kill it if it doesn't
    m_proc->terminate();
    const QPointer<QProcess> p = m_proc;
    QTimer::singleShot(5000, this, [p] {
        if (p) p->kill();
    });
}
