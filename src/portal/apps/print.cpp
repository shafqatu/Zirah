#include "print.h"

#include "dbustypes.h"
#include "printservice.h"
#include "requests.h"

#include <QDBusUnixFileDescriptor>
#include <QLinearGradient>
#include <QPainter>
#include <QPdfWriter>
#include <QTextDocument>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QQuickWindow>
#include <QRandomGenerator>
#include <QtConcurrent/QtConcurrentRun>

#include <unistd.h>

namespace portal
{
namespace
{
// GTK's names for the sheet's papers
struct GtkPaper
{
    const char *sheet, *gtk, *display;
};
constexpr GtkPaper kGtkPapers[] = {
    {"A4", "iso_a4", "A4"},         {"Letter", "na_letter", "US Letter"}, {"A5", "iso_a5", "A5"},
    {"Legal", "na_legal", "US Legal"}, {"Photo10x15", "na_index-4x6", "4×6"}, {"Photo13x18", "na_5x7", "5×7"},
};

const GtkPaper &gtkPaper(const QString &sheet)
{
    for (const GtkPaper &p : kGtkPapers)
        if (sheet == QLatin1String(p.sheet)) return p;
    return kGtkPapers[0];
}

QString sheetPaper(const QString &gtkName)
{
    for (const GtkPaper &p : kGtkPapers)
        if (gtkName == QLatin1String(p.gtk) || gtkName.startsWith(QLatin1String(p.gtk) + u'_')) return QString::fromLatin1(p.sheet);
    return {};
}

// What the app asked for at first (its last settings), as the sheet's choices
QVariantMap startingChoices(const QVariantMap &settings, const QVariantMap &pageSetup)
{
    QVariantMap c;
    const QString paper = sheetPaper(pageSetup.value(QStringLiteral("Name")).toString());
    const QString fromSettings = sheetPaper(settings.value(QStringLiteral("paper-format")).toString());
    if (!paper.isEmpty()) c["paper"] = paper;
    else if (!fromSettings.isEmpty()) c["paper"] = fromSettings;
    const QString orientation = pageSetup.value(QStringLiteral("Orientation"), settings.value(QStringLiteral("orientation"))).toString();
    c["landscape"] = orientation.contains(QLatin1String("landscape"));
    const int copies = settings.value(QStringLiteral("n-copies")).toString().toInt();
    if (copies > 1 && copies < 100) c["copies"] = copies;
    const QString duplex = settings.value(QStringLiteral("duplex")).toString();
    if (duplex == QLatin1String("horizontal")) c["sides"] = QStringLiteral("book");
    else if (duplex == QLatin1String("vertical")) c["sides"] = QStringLiteral("notepad");
    if (settings.value(QStringLiteral("use-color")).toString() == QLatin1String("false")) c["colour"] = false;
    const QString printer = settings.value(QStringLiteral("printer")).toString();
    if (!printer.isEmpty()) c["printer"] = printer;
    return c;
}

// The document the app hands over, kept in a file only this person reads
QString keepDocument(const QDBusUnixFileDescriptor &fd, QString *why)
{
    if (!fd.isValid()) {
        *why = QStringLiteral("no document");
        return {};
    }
    const int own = ::dup(fd.fileDescriptor());
    QFile in;
    if (own < 0 || !in.open(own, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        if (own >= 0) ::close(own);
        *why = QStringLiteral("can't read the document");
        return {};
    }
    const QByteArray head = in.peek(1024);
    const QString suffix = head.startsWith("%!") ? QStringLiteral("ps") : QStringLiteral("pdf");
    const QString path = PrintService::newWorkFile(suffix);
    QFile out(path);
    if (path.isEmpty() || !out.open(QIODevice::WriteOnly)) {
        *why = QStringLiteral("can't keep the document");
        return {};
    }
    out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    qint64 total = 0;
    char buffer[65536];
    qint64 got;
    while ((got = in.read(buffer, sizeof buffer)) > 0) {
        total += got;
        if (total > (qint64(1) << 30) || out.write(buffer, got) != got) {
            out.remove();
            *why = QStringLiteral("the document is too big");
            return {};
        }
    }
    return total > 0 ? path : QString();
}

// GTK names the print dialog, and often the job, just "Print": the app's name says more
QString titleFor(const QString &title, const QString &appName)
{
    const QString t = title.trimmed();
    if (t.isEmpty() || t.compare(QLatin1String("Print"), Qt::CaseInsensitive) == 0 || t.compare(QLatin1String("Print…"), Qt::CaseInsensitive) == 0)
        return appName;
    return t;
}

QString iconSource(const QString &icon)
{
    if (icon.isEmpty()) return {};
    return QStringLiteral("image://themeicon/") + icon;
}
}

QString PrintPortal::sampleDocument()
{
    // Made up, like the boards: a novel's chapter with a picture, in Fable Reader
    const QString path = PrintService::newWorkFile();
    QPdfWriter w(path);
    w.setResolution(150);
    w.setTitle(QStringLiteral("Harbour Lights"));
    w.setPageLayout(QPageLayout(QPageSize(QPageSize::A4), QPageLayout::Portrait, QMarginsF(22, 24, 22, 24), QPageLayout::Millimeter));
    QImage picture(1200, 520, QImage::Format_RGB32);
    {
        QPainter p(&picture);
        QLinearGradient g(0, 0, 1200, 520);
        g.setColorAt(0, QColor("#67C3D6"));
        g.setColorAt(0.6, QColor("#0E7490"));
        g.setColorAt(1, QColor("#0B3B4A"));
        p.fillRect(picture.rect(), g);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 236, 170));
        for (int i = 0; i < 9; ++i) p.drawEllipse(QPointF(140 + i * 120, 360 + (i % 3) * 14), 7, 7);
        p.setBrush(QColor(15, 23, 42));
        p.drawRect(0, 400, 1200, 120);
    }
    QTextDocument doc;
    doc.setDefaultFont(QFont(QStringLiteral("Inter"), 11));
    doc.addResource(QTextDocument::ImageResource, QUrl(QStringLiteral("pic:ferry")), picture);
    const QStringList lines{
        QStringLiteral("The ferry left the north pier a little after nine, with its lamps already lit and the gulls gone quiet on the rail."),
        QStringLiteral("Mara stood at the back where the engine shook the deck, counting the lights of the town as they slipped behind the breakwater."),
        QStringLiteral("Nobody on board seemed to notice the second boat, low and dark, keeping the same distance all the way across the sound."),
        QStringLiteral("By the time the island harbour came into view, the wind had turned, and the smell of rain came in off the water."),
        QStringLiteral("She thought of the letter in her coat, folded twice, and of the name at the bottom that she had not expected to see again."),
    };
    QString html = QStringLiteral("<p style='color:#64748B'>Harbour Lights · Chapter 3</p><h1>The night ferry</h1><p><img src='pic:ferry' width='560'></p>");
    for (int i = 0; i < 44; ++i) {
        if (i == 22) html += QStringLiteral("<h2>The island</h2>");
        html += QStringLiteral("<p>") + lines.at(i % lines.size()) + u' ' + lines.at((i + 2) % lines.size()) + u' ' + lines.at((i + 3) % lines.size()) + QStringLiteral("</p>");
    }
    doc.setHtml(html);
    doc.print(&w);
    return path;
}

PrintPortal::PrintPortal(AppsContext *ctx, QObject *parent) : QObject(parent), m_ctx(ctx) {}

QQuickWindow *PrintPortal::show(const QVariantMap &properties)
{
    return makeWindow(m_ctx, QStringLiteral("PrintWindow"), properties);
}

void PrintPortal::forgetOld()
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    for (auto it = m_prepared.begin(); it != m_prepared.end();)
        it = it->until < now ? m_prepared.erase(it) : std::next(it);
}

QVariantMap PrintPortal::gtkSettings(const QVariantMap &choices, const QString &printer)
{
    const GtkPaper p = gtkPaper(choices.value("paper").toString());
    const QSizeF mm = PrintService::paperSize(choices.value("paper").toString());
    const bool landscape = choices.value("landscape").toBool();
    // Copies, pages on a sheet and both sides are done by CUPS with the
    // finished pages (the token keeps them): GTK makes each page once
    return QVariantMap{{"printer", printer},
                       {"n-copies", "1"},
                       {"collate", "true"},
                       {"reverse", "false"},
                       {"number-up", "1"},
                       {"number-up-layout", "lrtb"},
                       {"duplex", "simplex"},
                       {"use-color", choices.value("colour", true).toBool() ? "true" : "false"},
                       {"orientation", landscape ? "landscape" : "portrait"},
                       {"paper-format", QString::fromLatin1(p.gtk)},
                       {"paper-width", QString::number(mm.width(), 'f', 2)},
                       {"paper-height", QString::number(mm.height(), 'f', 2)},
                       {"print-pages", "all"},
                       {"page-set", "all"},
                       {"scale", "100"},
                       {"output-file-format", "pdf"}};
}

QVariantMap PrintPortal::gtkPageSetup(const QVariantMap &choices, const QVariantMap &margins)
{
    const GtkPaper p = gtkPaper(choices.value("paper").toString());
    const QSizeF mm = PrintService::paperSize(choices.value("paper").toString());
    const auto margin = [&](const char *key) { return qBound(0.0, margins.value(QLatin1String(key), 5.0).toDouble(), 30.0); };
    return QVariantMap{{"PPDName", QString()},
                       {"Name", QString::fromLatin1(p.gtk)},
                       {"DisplayName", QString::fromLatin1(p.display)},
                       {"Width", mm.width()},
                       {"Height", mm.height()},
                       {"MarginTop", margin("top")},
                       {"MarginBottom", margin("bottom")},
                       {"MarginLeft", margin("left")},
                       {"MarginRight", margin("right")},
                       {"Orientation", choices.value("landscape").toBool() ? QStringLiteral("landscape") : QStringLiteral("portrait")}};
}

void PrintPortal::preparePrint(const QDBusMessage &call, const QString &handle, const QString &appId, const QString &title,
                               const QVariantMap &settings, const QVariantMap &pageSetup, const QVariantMap &options)
{
    if (!acceptCall(m_ctx->portal, call)) return;
    auto *request = new Request(m_ctx->portal.bus, handle, call, this);
    if (!m_ctx->canShow) {
        request->reply(Failed);
        return;
    }
    const AppInfo app = identifyApp(appId, handle, m_ctx->portal.bus);
    auto *answer = new WindowAnswer(request);
    const QVariantMap props{
        {QStringLiteral("mode"), QStringLiteral("settings")},
        {QStringLiteral("documentTitle"), titleFor(title, app.name.isEmpty() ? appName(appId) : app.name)},
        {QStringLiteral("acceptLabel"), options.value(QStringLiteral("accept_label")).toString().remove(u'_')},
        {QStringLiteral("appName"), app.name.isEmpty() ? appName(appId) : app.name},
        {QStringLiteral("appIcon"), iconSource(app.icon)},
        {QStringLiteral("choices"), startingChoices(settings, pageSetup)},
        {QStringLiteral("answer"), QVariant::fromValue<QObject *>(answer)},
    };
    QPointer<QQuickWindow> window = show(props);
    if (!window) {
        request->reply(Failed);
        return;
    }
    QPointer<Request> req(request);
    const QString id = app.id.isEmpty() ? appId : app.id;
    connect(answer, &WindowAnswer::given, this, [this, req, window, id](const QVariant &value) {
        if (window) {
            window->hide();
            window->deleteLater();
        }
        if (!req || req->answered()) return;
        const QVariantMap r = value.toMap();
        if (!r.value(QStringLiteral("settings")).toBool()) {
            req->reply(Cancelled);
            return;
        }
        forgetOld();
        const QVariantMap choices = r.value(QStringLiteral("options")).toMap();
        uint token = 0;
        while (token == 0 || m_prepared.contains(token)) token = QRandomGenerator::system()->generate();
        m_prepared.insert(token, Prepared{id, choices, r.value(QStringLiteral("save")).toMap(), QDateTime::currentDateTimeUtc().addSecs(600)});
        const QString printer = choices.value("printer").toString() == QLatin1String("pdf") ? QString() : choices.value("printer").toString();
        req->reply(Success, QVariantMap{{QStringLiteral("settings"), gtkSettings(choices, printer)},
                                         {QStringLiteral("page-setup"), gtkPageSetup(choices, r.value(QStringLiteral("margins")).toMap())},
                                         {QStringLiteral("token"), QVariant::fromValue<uint>(token)}});
    });
    connect(request, &Request::closed, this, [window] {
        if (window) {
            window->hide();
            window->deleteLater();
        }
    });
}

void PrintPortal::print(const QDBusMessage &call, const QString &handle, const QString &appId, const QString &title,
                        const QDBusUnixFileDescriptor &fd, const QVariantMap &options)
{
    if (!acceptCall(m_ctx->portal, call)) return;
    auto *request = new Request(m_ctx->portal.bus, handle, call, this);
    QString why;
    const QString document = keepDocument(fd, &why);
    if (document.isEmpty()) {
        qWarning("xdg-desktop-portal-zirah-apps: Print: %s", qPrintable(why));
        request->reply(Failed);
        return;
    }
    const AppInfo app = identifyApp(appId, handle, m_ctx->portal.bus);
    const QString id = app.id.isEmpty() ? appId : app.id;
    const QString name = app.name.isEmpty() ? appName(appId) : app.name;
    QPointer<Request> req(request);

    // ---- with a token: the choices made a moment ago, no second question ----
    forgetOld();
    const uint token = options.value(QStringLiteral("token")).toUInt();
    if (token != 0 && m_prepared.contains(token) && m_prepared.value(token).appId == id) {
        const Prepared p = m_prepared.take(token);
        QVariantMap choices = p.options;
        choices["app"] = name;
        choices["rotate"] = false;          // the app made its pages for this paper and turn
        choices["pages"] = QStringLiteral("all");
        if (!p.save.isEmpty()) {
            const QString folder = p.save.value("folder").toString(), saveName = p.save.value("name").toString();
            QtConcurrent::run([document, choices, folder, saveName] { return PrintService::savePdfNow(document, choices, folder, saveName); })
                .then(this, [req](const QVariantMap &r) {
                    if (req && !req->answered()) req->reply(r.value("ok").toBool() ? Success : Failed);
                });
            return;
        }
        const QString jobTitle = titleFor(title, name);
        QtConcurrent::run([document, choices, jobTitle] { return PrintService::submitNow(document, choices, jobTitle); })
            .then(this, [req](const QVariantMap &r) {
                if (!r.value("ok").toBool()) qWarning("xdg-desktop-portal-zirah-apps: Print: %s", qPrintable(r.value("error").toString()));
                if (req && !req->answered()) req->reply(r.value("ok").toBool() ? Success : Failed);
            });
        return;
    }

    // ---- without one: the sheet, with the real pages ----
    if (!m_ctx->canShow) {
        request->reply(Failed);
        return;
    }
    auto *answer = new WindowAnswer(request);
    const QVariantMap props{
        {QStringLiteral("mode"), QStringLiteral("document")},
        {QStringLiteral("documentTitle"), titleFor(title, name)},
        {QStringLiteral("document"), document},
        {QStringLiteral("appName"), name},
        {QStringLiteral("appIcon"), iconSource(app.icon)},
        {QStringLiteral("choices"), QVariantMap()},
        {QStringLiteral("answer"), QVariant::fromValue<QObject *>(answer)},
    };
    QPointer<QQuickWindow> window = show(props);
    if (!window) {
        request->reply(Failed);
        return;
    }
    connect(answer, &WindowAnswer::given, this, [req, window](const QVariant &value) {
        if (window) {
            window->hide();
            window->deleteLater();
        }
        if (!req || req->answered()) return;
        const QVariantMap r = value.toMap();
        req->reply(r.value(QStringLiteral("printed")).toBool() || r.contains(QStringLiteral("saved")) ? Success : Cancelled);
    });
    connect(request, &Request::closed, this, [window] {
        if (window) {
            window->hide();
            window->deleteLater();
        }
    });
}
}
