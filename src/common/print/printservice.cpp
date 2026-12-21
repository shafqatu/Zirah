#include "printservice.h"

#include "client.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QPainter>
#include <QPdfWriter>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSizeF>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtConcurrent/QtConcurrentRun>

#include <cups/cups.h>

#include <algorithm>
#include <memory>

namespace
{
QString text(const char *s) { return s ? QString::fromUtf8(s) : QString(); }

struct Dests
{
    cups_dest_t *list = nullptr;
    int count = 0;
    Dests() { count = cupsGetDests2(CUPS_HTTP_DEFAULT, &list); }
    ~Dests() { cupsFreeDests(count, list); }
    Dests(const Dests &) = delete;
    Dests &operator=(const Dests &) = delete;
    cups_dest_t *find(const QString &name) const
    {
        return cupsGetDest(name.toUtf8().constData(), nullptr, count, list);
    }
};

QString option(const cups_dest_t &d, const char *name) { return text(cupsGetOption(name, d.num_options, d.options)); }

// The papers the sheet offers, and CUPS's names for them (PWG media keywords)
struct Paper
{
    const char *id;
    const char *media;
    double w, h;   // mm
};
constexpr Paper kPapers[] = {
    {"A4", "iso_a4_210x297mm", 210, 297},
    {"Letter", "na_letter_8.5x11in", 215.9, 279.4},
    {"A5", "iso_a5_148x210mm", 148, 210},
    {"Legal", "na_legal_8.5x14in", 215.9, 355.6},
    {"Photo10x15", "na_index-4x6_4x6in", 101.6, 152.4},
    {"Photo13x18", "na_5x7_5x7in", 127, 177.8},
};

const Paper *paperById(const QString &id)
{
    for (const Paper &p : kPapers)
        if (id == QLatin1String(p.id)) return &p;
    return nullptr;
}

QString paperForMedia(const QString &media)
{
    for (const Paper &p : kPapers)
        if (media == QLatin1String(p.media)) return QString::fromLatin1(p.id);
    // Close relatives: A4 and Letter come with other names on some printers
    if (media.startsWith(QLatin1String("iso_a4_"))) return QStringLiteral("A4");
    if (media.startsWith(QLatin1String("na_letter_"))) return QStringLiteral("Letter");
    if (media.startsWith(QLatin1String("iso_a5_"))) return QStringLiteral("A5");
    return {};
}

QVariantMap describePrinter(const cups_dest_t &d, const QString &defaultName)
{
    const QString name = text(d.name);
    QString label = option(d, "printer-info");
    if (label.isEmpty()) label = QString(name).replace(u'_', u' ');
    const int st = option(d, "printer-state").toInt();
    const QStringList reasons = option(d, "printer-state-reasons").split(u',', Qt::SkipEmptyParts);
    const bool offline = std::any_of(reasons.begin(), reasons.end(), [](const QString &r) { return r.startsWith(QLatin1String("offline")); });
    const QString uri = option(d, "device-uri");
    const bool temporary = option(d, "printer-is-temporary") == QLatin1String("true") || uri.isEmpty();
    QString connection = QStringLiteral("other");
    if (uri.contains(QLatin1String("://localhost:600")) || uri.startsWith(QLatin1String("usb:"))) connection = QStringLiteral("usb");
    else if (temporary || uri.startsWith(QLatin1String("ipp")) || uri.startsWith(QLatin1String("dnssd:")) || uri.startsWith(QLatin1String("implicitclass:")))
        connection = QStringLiteral("network");

    QString state = QStringLiteral("ready"), words = QCoreApplication::translate("PrintService", "Ready");
    if (st == 5 || offline) {
        state = QStringLiteral("stopped");
        words = offline ? QCoreApplication::translate("PrintService", "Not answering") : QCoreApplication::translate("PrintService", "Paused");
    } else if (st == 4) {
        state = QStringLiteral("printing");
        words = QCoreApplication::translate("PrintService", "Printing");
    }
    QStringList where{words};
    const QString location = option(d, "printer-location");
    if (!location.isEmpty()) where << location;
    else if (connection == QLatin1String("usb")) where << QCoreApplication::translate("PrintService", "plugged in");
    else if (connection == QLatin1String("network")) where << QCoreApplication::translate("PrintService", "on the network");
    where << QCoreApplication::translate("PrintService", "needs no driver");

    // Toner or ink, as the printer last told CUPS
    const QStringList names = option(d, "marker-names").split(u',', Qt::SkipEmptyParts);
    const QStringList levels = option(d, "marker-levels").split(u',', Qt::SkipEmptyParts);
    const QStringList colors = option(d, "marker-colors").split(u',', Qt::SkipEmptyParts);
    const QStringList types = option(d, "marker-types").split(u',', Qt::SkipEmptyParts);
    QVariantList supplies;
    for (int i = 0; i < names.size() && i < 6; ++i) {
        const QString type = types.value(i);
        if (!type.isEmpty() && !type.contains(QLatin1String("toner")) && !type.contains(QLatin1String("ink"))) continue;
        bool ok = false;
        int level = levels.value(i).toInt(&ok);
        if (!ok || level < 0 || level > 100) level = -1;
        static const QRegularExpression hex(QStringLiteral("#[0-9A-Fa-f]{6}"));
        const QRegularExpressionMatch m = hex.match(colors.value(i));
        const QString color = m.hasMatch() ? m.captured(0) : QStringLiteral("#111827");
        supplies << QVariantMap{{"label", names.value(i).trimmed()}, {"level", level}, {"color", color}};
    }
    return QVariantMap{{"name", name},
                       {"label", label},
                       {"where", where.join(QStringLiteral(" · "))},
                       {"state", state},
                       {"stateWords", words},
                       {"ready", state != QLatin1String("stopped")},
                       {"isDefault", name == defaultName},
                       {"connection", connection},
                       {"temporary", temporary},
                       {"supplies", supplies}};
}

// The person's own default (lpoptions, LPDEST, PRINTER), or the computer's
QString defaultFrom(const Dests &dests)
{
    for (int i = 0; i < dests.count; ++i)
        if (dests.list[i].is_default && !dests.list[i].instance) return text(dests.list[i].name);
    return {};
}

// Integers an attribute allows: listed, or a range (number-up 1-16)
QList<int> integersOf(ipp_attribute_t *a)
{
    QList<int> out;
    if (!a) return out;
    for (int i = 0; i < ippGetCount(a); ++i) {
        if (ippGetValueTag(a) == IPP_TAG_RANGE) {
            int upper = 0;
            const int lower = ippGetRange(a, i, &upper);
            for (int v = lower; v <= upper && v <= 16; ++v) out << v;
        } else {
            out << ippGetInteger(a, i);
        }
    }
    return out;
}

QStringList keywordsOf(ipp_attribute_t *a)
{
    QStringList out;
    if (!a) return out;
    for (int i = 0; i < ippGetCount(a); ++i) out << text(ippGetString(a, i, nullptr));
    return out;
}

// The connection for a printer: CUPS's own local socket for a queue it keeps (so apps with no
// network at all, behind AppArmor, still print), or a connection made for a printer CUPS only
// found on the network (CUPS makes it a queue on the way). *own: close it afterwards.
http_t *connectionFor(cups_dest_t *dest, int timeoutMs, bool *own)
{
    *own = false;
    if (cupsGetOption("printer-uri-supported", dest->num_options, dest->options)) return CUPS_HTTP_DEFAULT;
    char resource[1024];
    if (http_t *http = cupsConnectDest(dest, CUPS_DEST_FLAGS_NONE, timeoutMs, nullptr, resource, sizeof resource, nullptr, nullptr)) {
        *own = true;
        return http;
    }
    return CUPS_HTTP_DEFAULT;
}

QString runtimeDir()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (dir.isEmpty()) dir = QDir::tempPath();
    return dir;
}

// The shell's printing card follows this job (printjobs.h in src/shell)
void noteJob(int job, const QString &printer, const QVariantMap &options)
{
    const QString dir = runtimeDir() + QStringLiteral("/zirah-print-jobs");
    if (!QDir().mkpath(dir)) return;
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    const QJsonObject note{{"job", job},
                           {"printer", printer},
                           {"pages", options.value("expected").toInt()},
                           {"app", options.value("app").toString().left(80)},
                           {"at", QDateTime::currentSecsSinceEpoch()}};
    // Written in place (the confined apps' walls allow no renames there); the shell reads it whole
    QFile f(dir + u'/' + QString::number(job) + QStringLiteral(".json"));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    f.write(QJsonDocument(note).toJson(QJsonDocument::Compact));
}

QString formatOf(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QByteArray head = f.read(1024);
    if (head.contains("%PDF-")) return QString::fromLatin1(CUPS_FORMAT_PDF);
    if (head.startsWith("%!")) return QString::fromLatin1(CUPS_FORMAT_POSTSCRIPT);
    return {};
}

QString compressRanges(QList<int> pages)
{
    std::sort(pages.begin(), pages.end());
    pages.erase(std::unique(pages.begin(), pages.end()), pages.end());
    QStringList parts;
    for (int i = 0; i < pages.size();) {
        int j = i;
        while (j + 1 < pages.size() && pages[j + 1] == pages[j] + 1) ++j;
        parts << (i == j ? QString::number(pages[i] + 1) : QStringLiteral("%1-%2").arg(pages[i] + 1).arg(pages[j] + 1));
        i = j + 1;
    }
    return parts.join(u',');
}

// Pages (0-based) a typed list means ("1-3, 5", "7-"), or [] when it isn't one
QList<int> rangesOf(const QString &text, int pageCount)
{
    QString s = text;
    s.replace(QChar(0x2013), u'-').replace(QChar(0x2014), u'-').replace(u';', u',');
    s.remove(u' ');
    if (s.isEmpty()) return {};
    static const QRegularExpression part(QStringLiteral("^(\\d{1,6})(?:-(\\d{1,6})?)?$"));
    QList<int> pages;
    for (const QString &p : s.split(u',', Qt::SkipEmptyParts)) {
        const QRegularExpressionMatch m = part.match(p);
        if (!m.hasMatch()) return {};
        const int a = m.captured(1).toInt();
        const int b = m.captured(2).isEmpty() ? (p.endsWith(u'-') ? pageCount : a) : m.captured(2).toInt();
        if (a < 1 || b < a || (pageCount > 0 && b > pageCount)) return {};
        for (int i = a; i <= b && pages.size() < 100000; ++i) pages << i - 1;
    }
    std::sort(pages.begin(), pages.end());
    pages.erase(std::unique(pages.begin(), pages.end()), pages.end());
    return pages;
}

QList<int> chosenPages(const QVariantMap &o)
{
    const int count = o.value("pageCount").toInt();
    const QString pages = o.value("pages").toString();
    QList<int> out;
    if (pages == QLatin1String("current")) {
        out << qMax(0, o.value("current").toInt());
    } else if (pages == QLatin1String("some")) {
        out = rangesOf(o.value("ranges").toString(), count);
    }
    return out;
}
}

// CUPS is asked only when a sheet opens (refresh()): an app that merely starts
// doesn't wake the socket-activated cupsd
PrintService::PrintService(QObject *parent) : QObject(parent) {}

PrintService *PrintService::create(QQmlEngine *, QJSEngine *)
{
    return new PrintService;
}

QVariantList PrintService::printersNow(QString *defaultName)
{
    // Pictures of the sheet (ZIRAH_PRINT_SAMPLE=1, or "none" for no printer): made-up printers
    if (qEnvironmentVariableIsSet("ZIRAH_PRINT_SAMPLE")) {
        if (defaultName) *defaultName = QStringLiteral("Office_Laser");
        if (qEnvironmentVariable("ZIRAH_PRINT_SAMPLE") == QLatin1String("none")) return {};
        const auto toner = [](const QString &label, int level, const QString &color) { return QVariantMap{{"label", label}, {"level", level}, {"color", color}}; };
        return {QVariantMap{{"name", "Office_Laser"}, {"label", "Office Laser"}, {"where", "Ready · Home Wi-Fi · needs no driver"}, {"state", "ready"},
                            {"stateWords", "Ready"}, {"ready", true}, {"isDefault", true}, {"connection", "network"}, {"temporary", false},
                            {"supplies", QVariantList{toner("Black toner", 62, "#111827")}}},
                QVariantMap{{"name", "Hall_Inkjet"}, {"label", "Hall Inkjet"}, {"where", "Ready · plugged in · needs no driver"}, {"state", "ready"},
                            {"stateWords", "Ready"}, {"ready", true}, {"isDefault", false}, {"connection", "usb"}, {"temporary", false},
                            {"supplies", QVariantList{toner("Black ink", 40, "#111827"), toner("Colour ink", 75, "#06B6D4")}}}};
    }
    Dests dests;
    const QString def = defaultFrom(dests);
    if (defaultName) *defaultName = def;
    QVariantList out;
    for (int i = 0; i < dests.count; ++i) {
        if (dests.list[i].instance) continue;   // lpoptions' named settings, not printers
        out << describePrinter(dests.list[i], def);
    }
    std::stable_sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        if (x.value("isDefault").toBool() != y.value("isDefault").toBool()) return x.value("isDefault").toBool();
        return x.value("label").toString().localeAwareCompare(y.value("label").toString()) < 0;
    });
    return out;
}

void PrintService::refresh()
{
    if (m_refreshing) {
        m_again = true;
        return;
    }
    m_refreshing = true;
    QPointer<PrintService> self(this);
    auto future = QtConcurrent::run([] {
        QString def;
        QVariantList list = printersNow(&def);
        return std::make_pair(list, def);
    });
    future.then(this, [self](const std::pair<QVariantList, QString> &r) {
        if (!self) return;
        self->m_refreshing = false;
        self->m_printers = r.first;
        self->m_default = r.second;
        self->m_loaded = true;
        emit self->printersChanged();
        if (self->m_again) {
            self->m_again = false;
            self->refresh();
        }
    });
}

QVariantMap PrintService::describeNow(const QString &name)
{
    QVariantMap caps{{"ok", false}, {"sides", QStringList{QStringLiteral("one-sided")}}, {"numberUp", QVariantList{1, 2, 4}},
                     {"colour", true}, {"media", QStringList{QStringLiteral("A4"), QStringLiteral("Letter"), QStringLiteral("A5")}},
                     {"defaultMedia", QString()}, {"margins", QVariantMap{{"top", 5.0}, {"bottom", 5.0}, {"left", 5.0}, {"right", 5.0}}}};
    if (qEnvironmentVariableIsSet("ZIRAH_PRINT_SAMPLE")) {
        caps["ok"] = true;
        caps["sides"] = QStringList{QStringLiteral("one-sided"), QStringLiteral("two-sided-long-edge"), QStringLiteral("two-sided-short-edge")};
        caps["defaultMedia"] = QStringLiteral("A4");
        return caps;
    }
    Dests dests;
    cups_dest_t *dest = dests.find(name);
    if (!dest) return caps;
    bool own = false;
    http_t *http = connectionFor(dest, 15000, &own);
    cups_dinfo_t *info = cupsCopyDestInfo(http, dest);
    if (info) {
        caps["ok"] = true;
        const QStringList sides = keywordsOf(cupsFindDestSupported(http, dest, info, CUPS_SIDES));
        if (!sides.isEmpty()) caps["sides"] = sides;
        QVariantList up;
        for (int n : integersOf(cupsFindDestSupported(http, dest, info, CUPS_NUMBER_UP)))
            if ((n == 1 || n == 2 || n == 4) && !up.contains(n)) up << n;
        if (up.size() > 1) caps["numberUp"] = up;   // else CUPS's own page layout does it (pdftopdf)
        const QStringList modes = keywordsOf(cupsFindDestSupported(http, dest, info, CUPS_PRINT_COLOR_MODE));
        if (!modes.isEmpty()) caps["colour"] = modes.contains(QStringLiteral("color")) || modes.contains(QStringLiteral("auto"));
        QStringList media;
        for (const QString &m : keywordsOf(cupsFindDestSupported(http, dest, info, CUPS_MEDIA))) {
            const QString p = paperForMedia(m);
            if (!p.isEmpty() && !media.contains(p)) media << p;
        }
        if (!media.isEmpty()) {
            std::sort(media.begin(), media.end(), [](const QString &a, const QString &b) {
                const auto rank = [](const QString &p) { for (int i = 0; i < int(std::size(kPapers)); ++i) if (p == QLatin1String(kPapers[i].id)) return i; return 99; };
                return rank(a) < rank(b);
            });
            caps["media"] = media;
        }
        if (ipp_attribute_t *a = cupsFindDestDefault(http, dest, info, CUPS_MEDIA)) caps["defaultMedia"] = paperForMedia(text(ippGetString(a, 0, nullptr)));
        if (ipp_attribute_t *a = cupsFindDestDefault(http, dest, info, CUPS_SIDES)) caps["defaultSides"] = text(ippGetString(a, 0, nullptr));
        cups_size_t size;
        if (cupsGetDestMediaDefault(http, dest, info, CUPS_MEDIA_FLAGS_DEFAULT, &size))
            caps["margins"] = QVariantMap{{"top", size.top / 100.0}, {"bottom", size.bottom / 100.0}, {"left", size.left / 100.0}, {"right", size.right / 100.0}};
        cupsFreeDestInfo(info);
    }
    if (own) httpClose(http);
    return caps;
}

void PrintService::describe(const QString &name)
{
    if (name.isEmpty() || name == QLatin1String("pdf")) return;
    QPointer<PrintService> self(this);
    QtConcurrent::run([name] { return describeNow(name); }).then(this, [self, name](const QVariantMap &caps) {
        if (self) emit self->described(name, caps);
    });
}

QString PrintService::mediaFor(const QString &paper)
{
    const Paper *p = paperById(paper);
    return QString::fromLatin1(p ? p->media : kPapers[0].media);
}

QSizeF PrintService::paperSize(const QString &paper)
{
    const Paper *p = paperById(paper);
    return p ? QSizeF(p->w, p->h) : QSizeF(kPapers[0].w, kPapers[0].h);
}

QVariantMap PrintService::cupsOptions(const QVariantMap &o)
{
    QVariantMap out;
    const int copies = qBound(1, o.value("copies", 1).toInt(), 99);
    if (copies > 1) {
        out["copies"] = QString::number(copies);
        out["multiple-document-handling"] = QStringLiteral("separate-documents-collated-copies");
    }
    const QList<int> pages = chosenPages(o);
    if (!pages.isEmpty()) out["page-ranges"] = compressRanges(pages);
    const QString sides = o.value("sides").toString();
    out["sides"] = sides == QLatin1String("book") ? QStringLiteral("two-sided-long-edge")
                 : sides == QLatin1String("notepad") ? QStringLiteral("two-sided-short-edge") : QStringLiteral("one-sided");
    const int up = o.value("numberUp", 1).toInt();
    if (up == 2 || up == 4) out["number-up"] = QString::number(up);
    out["print-color-mode"] = o.value("colour", true).toBool() ? QStringLiteral("color") : QStringLiteral("monochrome");
    out["media"] = mediaFor(o.value("paper", QStringLiteral("A4")).toString());
    if (o.value("rotate").toBool() && o.value("landscape").toBool()) out["orientation-requested"] = QStringLiteral("4");
    return out;
}

QVariantMap PrintService::submitNow(const QString &document, const QVariantMap &options, const QString &title)
{
    const auto fail = [](const QString &why) { return QVariantMap{{"ok", false}, {"error", why}}; };
    const QString name = options.value("printer").toString();
    const QString format = formatOf(document);
    if (format.isEmpty()) return fail(QCoreApplication::translate("PrintService", "There was nothing to print."));
    Dests dests;
    cups_dest_t *dest = dests.find(name);
    if (!dest) return fail(QCoreApplication::translate("PrintService", "That printer isn’t here any more. Choose it again, or another one."));
    bool own = false;
    http_t *http = connectionFor(dest, 30000, &own);
    cups_dinfo_t *info = cupsCopyDestInfo(http, dest);
    if (!info) {
        if (own) httpClose(http);
        return fail(QCoreApplication::translate("PrintService", "The printer didn’t answer: %1").arg(text(cupsLastErrorString())));
    }
    cups_option_t *opts = nullptr;
    int n = 0;
    const QVariantMap cupsOpts = cupsOptions(options);
    for (auto it = cupsOpts.begin(); it != cupsOpts.end(); ++it)
        n = cupsAddOption(it.key().toUtf8().constData(), it.value().toString().toUtf8().constData(), n, &opts);
    const QByteArray jobTitle = (title.isEmpty() ? QCoreApplication::translate("PrintService", "Untitled") : title).left(200).toUtf8();
    int job = 0;
    QVariantMap result;
    if (cupsCreateDestJob(http, dest, info, &job, jobTitle.constData(), n, opts) != IPP_STATUS_OK || job <= 0) {
        result = fail(QCoreApplication::translate("PrintService", "The printer didn’t take it: %1").arg(text(cupsLastErrorString())));
    } else {
        QFile f(document);
        bool sent = false;
        if (f.open(QIODevice::ReadOnly)
            && cupsStartDestDocument(http, dest, info, job, jobTitle.constData(), format.toLatin1().constData(), 0, nullptr, 1) == HTTP_STATUS_CONTINUE) {
            sent = true;
            char buffer[65536];
            qint64 got;
            while ((got = f.read(buffer, sizeof buffer)) > 0)
                if (cupsWriteRequestData(http, buffer, size_t(got)) != HTTP_STATUS_CONTINUE) {
                    sent = false;
                    break;
                }
            if (cupsFinishDestDocument(http, dest, info) > IPP_STATUS_OK_CONFLICTING) sent = false;
        }
        if (!sent) {
            cupsCancelDestJob(http, dest, job);
            result = fail(QCoreApplication::translate("PrintService", "The pages didn’t reach the printer: %1").arg(text(cupsLastErrorString())));
        } else {
            noteJob(job, text(dest->name), options);
            result = QVariantMap{{"ok", true}, {"job", job}, {"printer", text(dest->name)}};
        }
    }
    cupsFreeOptions(n, opts);
    cupsFreeDestInfo(info);
    if (own) httpClose(http);
    return result;
}

int PrintService::submit(const QString &document, const QVariantMap &options, const QString &title)
{
    const int token = ++m_next;
    QPointer<PrintService> self(this);
    QtConcurrent::run([=] { return submitNow(document, options, title); }).then(this, [self, token](const QVariantMap &r) {
        if (!self) return;
        emit self->submitted(token, r);
        self->refresh();
    });
    return token;
}

QVariantList PrintService::saveFolders() const
{
    QVariantList out;
    const auto add = [&](const QString &id, const QString &label, QStandardPaths::StandardLocation where) {
        const QString path = QStandardPaths::writableLocation(where);
        if (!path.isEmpty() && QFileInfo(path).isDir() && (out.isEmpty() || path != QDir::homePath()))
            out << QVariantMap{{"id", id}, {"label", label}, {"path", path}};
    };
    add(QStringLiteral("documents"), tr("Documents"), QStandardPaths::DocumentsLocation);
    add(QStringLiteral("desktop"), tr("Desktop"), QStandardPaths::DesktopLocation);
    add(QStringLiteral("downloads"), tr("Downloads"), QStandardPaths::DownloadLocation);
    out << QVariantMap{{"id", "home"}, {"label", tr("Home")}, {"path", QDir::homePath()}};
    return out;
}

QString PrintService::safeName(const QString &name) const
{
    return cleanName(name);
}

QString PrintService::cleanName(const QString &name)
{
    QString s = name;
    s.replace(QRegularExpression(QStringLiteral("[/\\\\:*?\"<>|\\x00-\\x1f]")), QStringLiteral(" "));
    s = s.simplified();
    while (s.startsWith(u'.')) s.remove(0, 1);
    if (s.size() > 120) s = s.left(120).trimmed();
    return s.isEmpty() ? QCoreApplication::translate("PrintService", "Printed") : s;
}

QVariantMap PrintService::savePdfNow(const QString &document, const QVariantMap &options, const QString &folder, const QString &name)
{
    const auto fail = [](const QString &why) { return QVariantMap{{"ok", false}, {"error", why}}; };
    QString base = PrintService::cleanName(name);
    if (base.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive)) base.chop(4);
    if (!QFileInfo(folder).isDir()) return fail(QCoreApplication::translate("PrintService", "That folder isn’t there."));
    if (formatOf(document) != QLatin1String(CUPS_FORMAT_PDF)) return fail(QCoreApplication::translate("PrintService", "There was no PDF to save."));
    QFile in(document);
    if (!in.open(QIODevice::ReadOnly)) return fail(QCoreApplication::translate("PrintService", "The pages couldn’t be read."));
    QByteArray bytes = in.readAll();
    const QList<int> pages = chosenPages(options);
    if (!pages.isEmpty()) {
        // Only the chosen pages: cut out by Zirah's safe reader (this process parses no PDF)
        pdfrender::Client reader;
        if (!reader.ensure(bytes.size())) return fail(QCoreApplication::translate("PrintService", "Zirah’s safe PDF reader didn’t start."));
        QCborArray list;
        for (int p : pages) list.append(p);
        const pdfrender::Reply r = reader.call(QStringLiteral("extract"), QCborMap{{QLatin1String("pdf"), bytes}, {QLatin1String("pages"), list}},
                                               pdfrender::kReshapeTimeout, pdfrender::kPdfReply);
        reader.stop();
        pdfrender::Reader answer(r.result);
        const QByteArray out = r.ok ? answer.bytes("pdf", pdfrender::kMaxPdfBytes) : QByteArray();
        if (!r.ok || !answer.ok() || !out.startsWith("%PDF-")) return fail(QCoreApplication::translate("PrintService", "Those pages couldn’t be cut out."));
        bytes = out;
    }
    QString path = QDir(folder).filePath(base + QStringLiteral(".pdf"));
    for (int i = 2; QFileInfo::exists(path) && i < 1000; ++i) path = QDir(folder).filePath(QStringLiteral("%1 %2.pdf").arg(base).arg(i));
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit())
        return fail(QCoreApplication::translate("PrintService", "Couldn’t save in that folder."));
    return QVariantMap{{"ok", true}, {"path", path}};
}

int PrintService::savePdf(const QString &document, const QVariantMap &options, const QString &folder, const QString &name)
{
    const int token = ++m_next;
    QPointer<PrintService> self(this);
    QtConcurrent::run([=] { return savePdfNow(document, options, folder, name); }).then(this, [self, token](const QVariantMap &r) {
        if (self) emit self->saved(token, r);
    });
    return token;
}

QString PrintService::workFile(const QString &suffix) const
{
    return newWorkFile(suffix);
}

QString PrintService::newWorkFile(const QString &suffix)
{
    static std::unique_ptr<QTemporaryDir> dir;
    static int counter = 0;
    if (!dir || !dir->isValid()) {
        QString app = QCoreApplication::applicationName();
        app.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.-]")), QStringLiteral("-"));
        if (app.isEmpty()) app = QStringLiteral("zirah");
        dir = std::make_unique<QTemporaryDir>(runtimeDir() + u'/' + app + QStringLiteral("-print-XXXXXX"));
        if (!dir->isValid()) return {};
    }
    return dir->filePath(QStringLiteral("document-%1.%2").arg(++counter).arg(suffix.isEmpty() ? QStringLiteral("pdf") : suffix));
}

QVariantList PrintService::parseRanges(const QString &text, int pageCount) const
{
    QVariantList out;
    for (int p : rangesOf(text, pageCount)) out << p;
    return out;
}

QString PrintService::openPrinterSettings() const
{
    // Zirah's confined apps start other apps only through zirah-open
    const QString opener = QStringLiteral("/usr/libexec/zirah-open");
    if (QFileInfo(opener).isExecutable() && QProcess::startDetached(opener, {QStringLiteral("printers")})) return {};
    if (QProcess::startDetached(QStringLiteral("zirah-control-panel"), {QStringLiteral("--page"), QStringLiteral("printers")})) return {};
    return tr("Control Panel couldn’t be started.");
}

QPageLayout PrintService::pageLayout(const QVariantMap &options, qreal marginMm)
{
    const QSizeF mm = paperSize(options.value("paper", QStringLiteral("A4")).toString());
    return QPageLayout(QPageSize(mm, QPageSize::Millimeter), options.value("landscape").toBool() ? QPageLayout::Landscape : QPageLayout::Portrait,
                       QMarginsF(marginMm, marginMm, marginMm, marginMm), QPageLayout::Millimeter);
}

QString PrintService::textPdf(const QString &text, const QVariantMap &options, const QString &title, const QStringList &heading, bool monospace)
{
    const QString path = newWorkFile();
    if (path.isEmpty()) return {};
    QPdfWriter writer(path);
    writer.setCreator(QCoreApplication::applicationName());
    writer.setTitle(title);
    writer.setResolution(300);
    writer.setPageLayout(pageLayout(options, 18));

    QTextDocument doc;
    QFont font = monospace ? QFontDatabase::systemFont(QFontDatabase::FixedFont) : QFont(QStringLiteral("Inter"));
    font.setPointSizeF(monospace ? 9.5 : 10.5);
    doc.setDefaultFont(font);
    doc.setDocumentMargin(0);
    QTextCursor cursor(&doc);
    if (!heading.isEmpty()) {
        QTextCharFormat bold;
        bold.setFontWeight(QFont::DemiBold);
        QTextCharFormat plain;
        for (int i = 0; i < heading.size(); ++i) {
            if (i > 0) cursor.insertBlock();
            cursor.insertText(heading.at(i), i == 0 ? bold : plain);
        }
        cursor.insertBlock();
        cursor.insertBlock();
    }
    // Text as text: nothing in it is read as markup
    cursor.insertText(text);
    QTextOption wrap = doc.defaultTextOption();
    wrap.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    doc.setDefaultTextOption(wrap);
    // QTextDocument::print lays the text on the writer's pages and numbers them
    doc.print(&writer);
    return QFileInfo(path).size() > 0 ? path : QString();
}
