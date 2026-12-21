#include "scanning.h"
#include "opener.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImage>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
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

QString documents() { return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation); }

QString extensionFor(const QString &format)
{
    return format == QLatin1String("png") ? QStringLiteral("png") : format == QLatin1String("jpeg") ? QStringLiteral("jpg") : QStringLiteral("pdf");
}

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
    QStringList files = QDir(dir).entryList({QStringLiteral("page-*.pnm")}, QDir::Files);
    std::sort(files.begin(), files.end(), [](const QString &a, const QString &b) {
        return a.mid(5).section(u'.', 0, 0).toInt() < b.mid(5).section(u'.', 0, 0).toInt();
    });
    for (QString &f : files) f = dir + u'/' + f;
    return files;
}

// Off the UI thread: the pages as one PDF, or one picture each. {paths, error}
QVariantMap writePages(const QStringList &pages, const QString &base, const QString &format, const QString &colours, int dpi)
{
    QStringList written;
    const auto failed = [&](const QString &why) {
        for (const QString &f : std::as_const(written)) QFile::remove(f);
        return QVariantMap{{"error", why}};
    };
    const int res = dpi > 0 ? dpi : 300;
    if (format == QLatin1String("pdf")) {
        const QString path = base + QStringLiteral(".pdf");
        {
            QPdfWriter pdf(path);
            pdf.setCreator(QStringLiteral("Zirah"));
            pdf.setTitle(QFileInfo(path).completeBaseName());
            pdf.setResolution(res);
            QPainter painter;
            for (int i = 0; i < pages.size(); ++i) {
                const QImage img = inColours(QImage(pages.at(i)), colours);
                if (img.isNull()) {
                    if (painter.isActive()) painter.end();
                    QFile::remove(path);
                    return failed(Scanning::tr("A scanned page couldn’t be read."));
                }
                // Each page as big as what was scanned, so the PDF prints at its real size
                const double w = img.width() * 25.4 / res, h = img.height() * 25.4 / res;
                const bool wide = w > h;
                pdf.setPageLayout(QPageLayout(QPageSize(QSizeF(wide ? h : w, wide ? w : h), QPageSize::Millimeter, QString(), QPageSize::ExactMatch),
                                              wide ? QPageLayout::Landscape : QPageLayout::Portrait, QMarginsF()));
                if (i == 0) {
                    if (!painter.begin(&pdf)) return failed(Scanning::tr("The PDF can’t be written in Documents."));
                } else {
                    pdf.newPage();
                }
                // Black and white stays sharp; colour and grey are compressed as photos
                painter.setRenderHint(QPainter::LosslessImageRendering, img.depth() == 1);
                painter.drawImage(QRectF(0, 0, pdf.width(), pdf.height()), img);
            }
            if (!painter.end()) {
                QFile::remove(path);
                return failed(Scanning::tr("The PDF can’t be written in Documents."));
            }
        }
        written << path;
    } else {
        const QString ext = extensionFor(format);
        for (int i = 0; i < pages.size(); ++i) {
            QImage img = inColours(QImage(pages.at(i)), colours);
            if (img.isNull()) return failed(Scanning::tr("A scanned page couldn’t be read."));
            if (format == QLatin1String("jpeg") && img.depth() == 1) img = img.convertToFormat(QImage::Format_Grayscale8);
            img.setDotsPerMeterX(qRound(res / 0.0254));
            img.setDotsPerMeterY(qRound(res / 0.0254));
            const QString path = pages.size() > 1 ? base + Scanning::tr(" (page %1)").arg(i + 1) + u'.' + ext : base + u'.' + ext;
            if (!img.save(path, format == QLatin1String("jpeg") ? "JPEG" : "PNG", format == QLatin1String("jpeg") ? 90 : -1))
                return failed(Scanning::tr("The picture can’t be written in Documents."));
            written << path;
        }
    }
    return {{"paths", written}};
}
}   // namespace

Scanning::Scanning(QObject *parent) : QObject(parent) {}

Scanning::~Scanning() = default;

void Scanning::setState(const QString &state)
{
    if (state == m_state) return;
    m_state = state;
    emit changed();
}

void Scanning::clearError()
{
    if (m_error.isEmpty()) return;
    m_error.clear();
    emit changed();
}

void Scanning::run(const QStringList &args, int timeoutMs, const Finished &then)
{
    auto *p = new QProcess(this);
    m_proc = p;
    m_cancelled = false;
    m_stderr.clear();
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
    auto ended = std::make_shared<bool>(false);
    connect(p, &QProcess::finished, this, [this, p, then, ended](int code, QProcess::ExitStatus status) {
        if (*ended) return;
        *ended = true;
        readProgress(p->readAllStandardError());
        const QString out = QString::fromLocal8Bit(p->readAllStandardOutput());
        if (m_proc == p) m_proc = nullptr;
        p->deleteLater();
        then(status == QProcess::NormalExit ? code : -1, out, m_stderr);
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

void Scanning::readProgress(const QByteArray &bytes)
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

void Scanning::fail(int code, const QString &err, const QString &fallback)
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

void Scanning::list()
{
    if (m_proc || !m_state.isEmpty()) return;
    m_error.clear();
    m_trouble = false;
    setState(QStringLiteral("listing"));
    findUsbScanners();
}

void Scanning::findUsbScanners()
{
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
                writeUsbConfig();
                listDevices();
            }
        });
    }
}

void Scanning::writeUsbConfig()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah/sane");
    const QString file = dir + QStringLiteral("/airscan.conf");
    m_saneDir.clear();
    if (m_usb.isEmpty()) {
        QFile::remove(file);
        return;
    }
    std::sort(m_usb.begin(), m_usb.end());
    QString text = QStringLiteral("# Zirah Control Panel, for its own scanning: scanners plugged in by USB,\n"
                                  "# which ipp-usb serves on this computer but can't announce.\n[devices]\n");
    for (const auto &[port, model] : std::as_const(m_usb))
        text += QStringLiteral("\"%1 (USB)\" = http://localhost:%2/eSCL, eSCL\n").arg(QString(model).remove(u'"'), QString::number(port));
    QDir().mkpath(dir);
    QSaveFile f(file);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text) && f.write(text.toUtf8()) >= 0 && f.commit()) m_saneDir = dir;
}

void Scanning::listDevices()
{
    // device, vendor, model, type: one scanner a line
    run({QStringLiteral("-f"), QStringLiteral("%d\t%v\t%m\t%t%n")}, 90000, [this](int code, const QString &out, const QString &) {
        m_listed = true;
        if (code == -2) m_error = tr("Scanning needs SANE’s scanimage, which isn’t installed.");
        static const QRegularExpression ipField(QStringLiteral("\\s+ip=(\\S+)"));
        static const QRegularExpression urlHost(QStringLiteral("^escl:https?://(\\[[^\\]]+\\]|[^:/]+)"));
        struct Found
        {
            QString device, name, ip;
            bool network = false, escl = false;
        };
        QList<Found> found;
        for (const QString &line : out.split(u'\n', Qt::SkipEmptyParts)) {
            const QStringList f = line.split(u'\t');
            if (f.size() < 4 || f.at(0).isEmpty()) continue;
            Found s;
            s.device = f.at(0);
            const QString vendor = f.at(1).trimmed();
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

void Scanning::pick(const QString &hint)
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

void Scanning::choose(const QString &device)
{
    if (device.isEmpty() || m_proc || (device == m_device && !m_options.isEmpty())) return;
    m_device = device;
    resetOptions();
    emit changed();
    readOptions();
}

void Scanning::resetOptions()
{
    m_options.clear();
    m_glassSource.clear();
    m_feederSource.clear();
    m_colourMode.clear();
    m_greyMode.clear();
    m_bwMode.clear();
    m_dpis.clear();
    m_previewDpi = 0;
    m_width = m_height = 0;
    m_trouble = false;
    if (!m_previewBase.isEmpty()) QFile::remove(m_previewBase);
    if (!m_shown.isEmpty()) QFile::remove(m_shown);
    m_previewBase.clear();
    m_shown.clear();
    if (!m_preview.isEmpty()) {
        m_preview.clear();
        emit previewChanged();
    }
}

void Scanning::readOptions()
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

bool Scanning::parseOptions(const QString &out)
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

    m_options = {{"glass", glass}, {"feeder", !m_feederSource.isEmpty()}, {"dpis", dpis},
                 {"width", m_width > 0 ? m_width : 215.9}, {"height", m_height > 0 ? m_height : 297.0}, {"crop", m_width > 0 && m_height > 0}};
    return true;
}

// ================= Preview and scan =================

bool Scanning::ensureTmp()
{
    if (m_tmp && m_tmp->isValid()) return true;
    // On disk, not in memory: a page from the feeder at 600 dpi is a hundred megabytes until it's saved
    const QString parent = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah");
    QDir().mkpath(parent);
    m_tmp = std::make_unique<QTemporaryDir>(parent + QStringLiteral("/scan-XXXXXX"));
    if (m_tmp->isValid()) return true;
    m_error = tr("There’s no room to keep the scan while it’s made.");
    emit changed();
    return false;
}

void Scanning::runPreview(const QString &colours)
{
    if (m_proc || !m_state.isEmpty() || m_device.isEmpty() || !m_options.value("glass").toBool() || !ensureTmp()) return;
    const QString out = m_tmp->filePath(QStringLiteral("preview-%1.png").arg(++m_serial));
    QStringList args{QStringLiteral("-d"), m_device, QStringLiteral("--format=png"), QStringLiteral("-o"), out, QStringLiteral("-p")};
    if (m_previewDpi > 0) args << QStringLiteral("--resolution") << QString::number(m_previewDpi);
    // In colour when it can: grey and black and white are made from that
    const QString mode = !m_colourMode.isEmpty() ? m_colourMode : m_greyMode;
    if (!mode.isEmpty()) args << QStringLiteral("--mode") << mode;
    if (!m_glassSource.isEmpty()) args << QStringLiteral("--source") << m_glassSource;
    m_error.clear();
    m_progress = 0;
    m_page = 1;
    emit progressChanged();
    setState(QStringLiteral("previewing"));
    run(args, 180000, [this, out, colours](int code, const QString &, const QString &err) {
        setState(QString());
        if (m_cancelled || code != 0 || !QFileInfo::exists(out)) {
            QFile::remove(out);
            if (!m_cancelled) fail(code, err, tr("The preview didn’t work."));
            return;
        }
        if (!m_previewBase.isEmpty()) QFile::remove(m_previewBase);
        m_previewBase = out;
        m_trouble = false;
        emit changed();
        showAs(colours);
    });
}

void Scanning::showAs(const QString &colours)
{
    if (m_previewBase.isEmpty() || !m_tmp) return;
    // A small picture (75 dpi): quick enough here
    const QImage img = inColours(QImage(m_previewBase), colours);
    if (img.isNull()) return;
    const QString path = m_tmp->filePath(QStringLiteral("shown-%1.png").arg(++m_serial));
    if (!img.save(path, "PNG")) return;
    if (!m_shown.isEmpty()) QFile::remove(m_shown);
    m_shown = path;
    // A new name each time, so the page's picture doesn't come from a cache
    m_preview = QUrl::fromLocalFile(path).toString();
    emit previewChanged();
}

void Scanning::scan(const QVariantMap &how)
{
    if (m_proc || !m_state.isEmpty() || m_device.isEmpty() || m_options.isEmpty() || !ensureTmp()) return;
    const bool feeder = how.value("source").toString() == QLatin1String("feeder") && !m_feederSource.isEmpty();
    const QString colours = how.value("colours").toString();
    const QString format = how.value("format").toString();
    const int dpi = m_dpis.isEmpty() ? 0 : how.value("dpi").toInt();
    const QString dir = m_tmp->filePath(QStringLiteral("scan-%1").arg(++m_serial));
    QDir().mkpath(dir);
    // The scanner's own colours where it has them; grey and black and white are made here otherwise
    QString mode;
    if (colours == QLatin1String("bw")) mode = !m_bwMode.isEmpty() ? m_bwMode : !m_greyMode.isEmpty() ? m_greyMode : m_colourMode;
    else if (colours == QLatin1String("grey")) mode = !m_greyMode.isEmpty() ? m_greyMode : m_colourMode;
    else mode = !m_colourMode.isEmpty() ? m_colourMode : m_greyMode;
    QStringList args{QStringLiteral("-d"), m_device, QStringLiteral("--format=pnm"), QStringLiteral("-p")};
    if (dpi > 0) args << QStringLiteral("--resolution") << QString::number(dpi);
    if (!mode.isEmpty()) args << QStringLiteral("--mode") << mode;
    const QString source = feeder ? m_feederSource : m_glassSource;
    if (!source.isEmpty()) args << QStringLiteral("--source") << source;
    if (feeder) {
        // Page after page until the feeder is empty
        args << QStringLiteral("--batch=") + dir + QStringLiteral("/page-%d.pnm");
    } else {
        args << QStringLiteral("-o") << dir + QStringLiteral("/page-1.pnm");
        // Part of the glass: left, top, width and height in millimetres
        const QVariantMap crop = how.value("crop").toMap();
        if (!crop.isEmpty() && m_width > 0 && m_height > 0) {
            const double x = qBound(0.0, crop.value("x").toDouble(), 1.0), y = qBound(0.0, crop.value("y").toDouble(), 1.0);
            const double w = qBound(0.0, crop.value("w").toDouble(), 1.0 - x), h = qBound(0.0, crop.value("h").toDouble(), 1.0 - y);
            if (w > 0.02 && h > 0.02 && (w < 0.995 || h < 0.995)) {
                const auto mm = [](double v) { return QString::number(v, 'f', 1); };
                args << QStringLiteral("-l") << mm(x * m_width) << QStringLiteral("-t") << mm(y * m_height)
                     << QStringLiteral("-x") << mm(w * m_width) << QStringLiteral("-y") << mm(h * m_height);
            }
        }
    }
    m_error.clear();
    m_progress = 0;
    m_page = 1;
    emit progressChanged();
    setState(QStringLiteral("scanning"));
    run(args, feeder ? 60 * 60 * 1000 : 15 * 60 * 1000, [this, dir, format, colours, dpi, feeder](int code, const QString &, const QString &err) {
        // A feeder that ran out after some pages has done its job; a page from
        // the glass is whole only if scanimage finished well
        const QStringList pages = feeder || code == 0 ? pagesIn(dir) : QStringList();
        if (m_cancelled || pages.isEmpty()) {
            QDir(dir).removeRecursively();
            setState(QString());
            if (!m_cancelled) fail(code, err, tr("The scan didn’t work."));
            return;
        }
        m_trouble = false;
        save(pages, dir, format, colours, dpi);
    });
}

void Scanning::cancel()
{
    if (!m_proc) return;
    m_cancelled = true;
    // scanimage stops the scanner properly on SIGTERM; kill it if it doesn't
    m_proc->terminate();
    const QPointer<QProcess> p = m_proc;
    QTimer::singleShot(5000, this, [p] {
        if (p) p->kill();
    });
}

QString Scanning::uniqueBase(const QString &format, bool manyFiles) const
{
    const QString dir = documents();
    const QString stamp = tr("Scan %1").arg(QLocale().toString(QDateTime::currentDateTime(), QStringLiteral("d MMM yyyy HH.mm")));
    const QString ext = extensionFor(format);
    for (int n = 1;; ++n) {
        const QString base = dir + u'/' + (n == 1 ? stamp : QStringLiteral("%1 (%2)").arg(stamp).arg(n));
        const bool taken = manyFiles && format != QLatin1String("pdf") ? QFileInfo::exists(base + tr(" (page %1)").arg(1) + u'.' + ext)
                                                                       : QFileInfo::exists(base + u'.' + ext);
        if (!taken) return base;
    }
}

QString Scanning::fileName(const QString &format) const
{
    return QFileInfo(uniqueBase(format, false) + u'.' + extensionFor(format)).fileName();
}

void Scanning::save(const QStringList &pages, const QString &dir, const QString &format, const QString &colours, int dpi)
{
    setState(QStringLiteral("saving"));
    QDir().mkpath(documents());
    const QString base = uniqueBase(format, pages.size() > 1);
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher, dir] {
        const QVariantMap r = watcher->result();
        watcher->deleteLater();
        QDir(dir).removeRecursively();
        setState(QString());
        const QStringList paths = r.value("paths").toStringList();
        if (paths.isEmpty()) {
            m_error = r.value("error").toString();
            emit changed();
            return;
        }
        emit saved(paths.first(), r.value("pages").toInt());
    });
    const int count = int(pages.size());
    watcher->setFuture(QtConcurrent::run([pages, base, format, colours, dpi, count] {
        QVariantMap r = writePages(pages, base, format, colours, dpi);
        r.insert(QStringLiteral("pages"), count);
        return r;
    }));
}

QString Scanning::open(const QString &path) const
{
    return zirah::openDocument(path.startsWith(QLatin1String("file:")) ? QUrl(path).toLocalFile() : path);
}
