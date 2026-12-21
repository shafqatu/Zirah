#include "screenshot.h"
#include "dbustypes.h"
#include "requests.h"
#include "rules.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

#include <climits>
#include <unistd.h>

namespace portal
{
namespace
{
// The answer came from Zirah Screenshot. A reply doesn't say who sent it
// (QDBusMessage::service() is empty for replies), but the bus delivers it
// only from the connection that was called: the owner of the name.
bool fromScreenshot(const PortalContext &ctx)
{
    if (ctx.screenshotExe.isEmpty()) return true;
    if (!ctx.bus.interface()) return false;
    const QDBusReply<QString> owner = ctx.bus.interface()->serviceOwner(QStringLiteral("org.zirah.Screenshot"));
    return owner.isValid() && ownerIsCaptureProgram(ctx.bus, owner.value(), ctx.screenshotExe);
}

QDBusMessage screenshotCall(const QString &method)
{
    return QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Screenshot"), QStringLiteral("/org/zirah/Screenshot"),
                                          QStringLiteral("org.zirah.Screenshot"), method);
}

// The person's choice in Screenshot's settings: include the pointer or not
bool pointerWanted()
{
    QFile f(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/screenshot.json"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    return QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("pointer")).toBool(false);
}

// Saves into our folder (owner-only) and clears out pictures older than 10
// minutes: the app has read them by then, and they'd pile up otherwise.
QString savePicture(const QImage &image)
{
    const QString folder = ScreenshotPortal::outputFolder();
    if (folder.isEmpty() || !QDir().mkpath(folder)) return {};
    QFile::setPermissions(folder, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    const QDateTime now = QDateTime::currentDateTime();
    const QFileInfoList old = QDir(folder).entryInfoList({QStringLiteral("*.png")}, QDir::Files);
    for (const QFileInfo &fi : old)
        if (fi.lastModified().secsTo(now) > 600) QFile::remove(fi.absoluteFilePath());
    const QString path = folder + QStringLiteral("/Screenshot %1.png").arg(now.toString(QStringLiteral("yyyy-MM-dd hh.mm.ss.zzz")));
    QImage plain = image;
    plain.setDevicePixelRatio(1);
    if (!plain.save(path, "PNG")) return {};
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return path;
}
}

ScreenshotPortal::ScreenshotPortal(PortalContext *ctx, QObject *parent) : QObject(parent), m_ctx(ctx) {}

QString ScreenshotPortal::outputFolder()
{
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    return runtime.isEmpty() ? QString() : runtime + QStringLiteral("/zirah-portal");
}

void ScreenshotPortal::screenshot(const QDBusMessage &call, const QString &handle, const QString &appId, const QVariantMap &options)
{
    if (!acceptCall(*m_ctx, call)) return;
    auto *request = new Request(m_ctx->bus, handle, call, this);
    const AppInfo app = identifyApp(appId, handle, m_ctx->bus);
    if (options.value(QStringLiteral("interactive")).toBool()) pickArea(request, app);
    else askThenShoot(request, app);
}

void ScreenshotPortal::pickArea(Request *request, const AppInfo &app)
{
    // The person draws the area on Zirah Screenshot's overlay; that is the
    // permission, so there's no card. The call waits as long as they take.
    auto *watcher = new QDBusPendingCallWatcher(m_ctx->bus.asyncCall(screenshotCall(QStringLiteral("PickArea")), INT_MAX), request);
    QPointer<Request> req(request);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, req, app, watcher] {
        watcher->deleteLater();
        if (!req || req->answered()) return;
        const QDBusMessage reply = watcher->reply();
        const bool trusted = fromScreenshot(*m_ctx);
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() < 2 || !trusted) {
            // Zirah Screenshot isn't there (or something else took its name): the whole screen, asked first
            qWarning("xdg-desktop-portal-zirah: no area picker (%s); asking for the whole screen",
                     qPrintable(trusted ? reply.errorMessage() : QStringLiteral("not zirah-screenshot")));
            askThenShoot(req, app);
            return;
        }
        if (!reply.arguments().at(0).toBool()) {
            req->reply(Cancelled);
            return;
        }
        const QString file = adopt(reply.arguments().at(1).toString());
        if (file.isEmpty()) {
            req->reply(Failed);
            return;
        }
        Rules::remember(app.key, app.name, app.icon, app.exe, QStringLiteral("screenshot"), {});
        req->reply(Success, {{QStringLiteral("uri"), QUrl::fromLocalFile(file).toString()}});
    });
}

void ScreenshotPortal::askThenShoot(Request *request, const AppInfo &app)
{
    const QString rule = Rules::rule(app.key);
    const QJsonObject history = Rules::history(app.key);
    if (rule == QLatin1String("allow") && !app.exe.isEmpty() && history.value(QStringLiteral("exe")).toString() == app.exe) {
        shoot(request, app);
        return;
    }
    if (!m_ctx->asker || !m_ctx->sources) {
        request->reply(Failed);
        return;
    }
    Question q;
    q.kind = Question::Screenshot;
    q.app = app;
    q.offerWindows = false;
    q.offerScreens = true;
    q.screens = m_ctx->sources->screens();
    q.rule = rule;
    if (!q.screens.isEmpty()) q.preselect = q.screens.first().key;
    QPointer<Request> req(request);
    const int id = m_ctx->asker->ask(q, [this, req, app](const Answer &a) {
        if (!req || req->answered()) return;
        if (!a.share) {
            req->reply(Cancelled);
            return;
        }
        Rules::setRule(app.key, a.rule);
        // Give the card a moment to leave the screen before the picture is taken
        QTimer::singleShot(200, this, [this, req, app] {
            if (req && !req->answered()) shoot(req, app);
        });
    });
    connect(request, &Request::closed, this, [this, id] { m_ctx->asker->cancel(id); });
}

void ScreenshotPortal::shoot(Request *request, const AppInfo &app)
{
    QRect area;
    if (m_ctx->sources)
        for (const Source &s : m_ctx->sources->screens()) area |= s.logical;
    const int flags = pointerWanted() ? GrabCursor : 0;
    const GrabberFactory factory = m_ctx->grabbers;
    // The picture takes about a frame; the capture client is made in the worker thread that uses it
    auto *watcher = new QFutureWatcher<Grab>(request);
    QPointer<Request> req(request);
    connect(watcher, &QFutureWatcher<Grab>::finished, this, [req, watcher, app] {
        const Grab g = watcher->result();
        watcher->deleteLater();
        if (!req || req->answered()) return;
        if (!g.ok()) {
            qWarning("xdg-desktop-portal-zirah: screenshot failed: %s", qPrintable(g.error));
            req->reply(Failed);
            return;
        }
        const QString path = savePicture(g.image);
        if (path.isEmpty()) {
            req->reply(Failed);
            return;
        }
        Rules::remember(app.key, app.name, app.icon, app.exe, QStringLiteral("screenshot"), {});
        req->reply(Success, {{QStringLiteral("uri"), QUrl::fromLocalFile(path).toString()}});
    });
    watcher->setFuture(QtConcurrent::run([factory, area, flags] {
        std::unique_ptr<Grabber> grabber = factory ? factory() : nullptr;
        if (!grabber || !grabber->available() || area.isEmpty()) {
            Grab g;
            g.fail = Grab::Other;
            g.error = QStringLiteral("unavailable");
            return g;
        }
        Target t;
        t.kind = Target::Region;
        t.region = area;
        return grabber->grab(t, flags);
    }));
}

QString ScreenshotPortal::adopt(const QString &path)
{
    // zirah-screenshot leaves its picture in the runtime folder. Only a plain
    // file of ours there is taken, and it is read as a picture and saved anew,
    // so whatever answered can't hand an app some other file of the person's.
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    const QFileInfo fi(path);
    if (runtime.isEmpty() || !fi.isAbsolute() || fi.isSymLink() || !fi.isFile() || fi.ownerId() != ::getuid()) return {};
    const QString canonical = fi.canonicalFilePath();
    if (!canonical.startsWith(QDir(runtime).canonicalPath() + '/')) return {};
    QImageReader reader(canonical);
    const QImage image = reader.read();
    if (image.isNull()) return {};
    const QString ours = savePicture(image);
    if (!ours.isEmpty()) QFile::remove(canonical);   // it was made for this request only
    return ours;
}

void ScreenshotPortal::pickColor(const QDBusMessage &call, const QString &handle, const QString &)
{
    if (!acceptCall(*m_ctx, call)) return;
    auto *request = new Request(m_ctx->bus, handle, call, this);
    auto *watcher = new QDBusPendingCallWatcher(m_ctx->bus.asyncCall(screenshotCall(QStringLiteral("PickColour")), INT_MAX), request);
    QPointer<Request> req(request);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, req, watcher] {
        watcher->deleteLater();
        if (!req || req->answered()) return;
        const QDBusMessage reply = watcher->reply();
        const bool trusted = fromScreenshot(*m_ctx);
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() < 4 || !trusted) {
            qWarning("xdg-desktop-portal-zirah: no colour picker: %s", qPrintable(reply.errorMessage()));
            req->reply(Failed);
            return;
        }
        const QVariantList a = reply.arguments();
        if (!a.at(0).toBool()) {
            req->reply(Cancelled);
            return;
        }
        const Colour c{qBound(0.0, a.at(1).toDouble(), 1.0), qBound(0.0, a.at(2).toDouble(), 1.0), qBound(0.0, a.at(3).toDouble(), 1.0)};
        req->reply(Success, {{QStringLiteral("color"), QVariant::fromValue(c)}});
    });
}
}
