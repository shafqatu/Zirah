#include "service.h"

#include "app.h"
#include "callers.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QFileInfo>
#include <QTimer>

namespace
{
const QString kService = QStringLiteral("org.zirah.Screenshot");
const QString kPath = QStringLiteral("/org/zirah/Screenshot");
}

Service::Service(ScreenshotApp *app, QObject *parent) : QObject(parent), m_app(app) {}

bool Service::registerOnBus()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return false;
    if (!bus.registerObject(kPath, this, QDBusConnection::ExportScriptableSlots)) return false;
    if (!bus.registerService(kService)) {
        bus.unregisterObject(kPath);
        return false;
    }
    return true;
}

void Service::later(std::function<void()> f)
{
    // Answer the caller first (a shortcut's command shouldn't wait while the
    // screens are read), then do it
    QTimer::singleShot(0, m_app, std::move(f));
}

void Service::Bar() { later([this] { m_app->bar(); }); }
void Service::Open(const QString &mode, bool copyOnly)
{
    static const QStringList modes{"", "area", "window", "screen", "scrolling", "text", "colour", "record"};
    if (!modes.contains(mode)) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("No such mode: %1").arg(mode));
        return;
    }
    later([this, mode, copyOnly] { m_app->bar(mode, copyOnly); });
}

void Service::Area(bool copyOnly) { later([this, copyOnly] { m_app->bar(QStringLiteral("area"), copyOnly); }); }
void Service::Window(bool copyOnly) { takeNow(QStringLiteral("window"), copyOnly); }
void Service::Screen(bool copyOnly) { takeNow(QStringLiteral("screen"), copyOnly); }

void Service::takeNow(const QString &what, bool copyOnly)
{
    // The shell, on the person's own keys: at once, as ever. Anyone else: the
    // person says yes first (callers.h).
    const QDBusMessage call = message();
    if (callers::isShell(call)) {
        later([this, what, copyOnly] {
            if (what == QLatin1String("window")) m_app->windowNow(copyOnly);
            else m_app->screenNow(copyOnly);
        });
        return;
    }
    const QVariantMap who = callers::describeCaller(call);
    later([this, what, copyOnly, who] { m_app->askFirst(what, copyOnly, who); });
}
void Service::Colour() { later([this] { m_app->bar(QStringLiteral("colour")); }); }
void Service::Text() { later([this] { m_app->bar(QStringLiteral("text")); }); }
void Service::Record() { later([this] { m_app->bar(QStringLiteral("record")); }); }
void Service::StopRecording() { later([this] { m_app->stopRecording(); }); }

void Service::Edit(const QString &path)
{
    if (!QFileInfo(path).isAbsolute() || !QFileInfo(path).isFile()) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Edit needs the full path of a picture"));
        return;
    }
    later([this, path] { m_app->edit(path); });
}

void Service::Pin(const QString &path)
{
    if (!QFileInfo(path).isAbsolute() || !QFileInfo(path).isFile()) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Pin needs the full path of a picture"));
        return;
    }
    later([this, path] { m_app->pin(path); });
}

bool Service::PickArea(QString &)
{
    // Answered when the person has picked (or pressed Esc)
    setDelayedReply(true);
    const QDBusMessage call = message();
    later([this, call] {
        m_app->pickArea([call](bool ok, const QString &path) {
            QDBusConnection::sessionBus().send(call.createReply(QVariantList{ok, path}));
        });
    });
    return false;
}

bool Service::PickColour(double &, double &, double &)
{
    setDelayedReply(true);
    const QDBusMessage call = message();
    later([this, call] {
        m_app->pickColour([call](bool ok, double r, double g, double b) {
            QDBusConnection::sessionBus().send(call.createReply(QVariantList{ok, r, g, b}));
        });
    });
    return false;
}
