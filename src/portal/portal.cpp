#include "portal.h"
#include "access.h"
#include "appinfo.h"
#include "dbustypes.h"
#include "screencast.h"
#include "screenshot.h"

#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QFile>
#include <QFileInfo>

#include <unistd.h>

namespace portal
{
bool ownerIs(const QDBusConnection &bus, const QString &name, const QString &exe)
{
    return !exe.isEmpty() && exeOfPid(pidOfBusName(bus, name)) == exe;
}

bool ownerIsCaptureProgram(const QDBusConnection &bus, const QString &name, const QString &exe)
{
    if (exe.isEmpty()) return false;
    const int pid = pidOfBusName(bus, name);
    const QString actual = exeOfPid(pid);
    if (!actual.isEmpty()) return actual == exe;
    // Installed, Zirah's capture programs aren't dumpable (src/capture/
    // program.cpp), so their program file can't be read: its files in /proc
    // belong to root while the folder is still the person's, and the kernel
    // keeps 15 characters of its name.
    if (pid <= 0) return false;
    const QFileInfo dir(QStringLiteral("/proc/%1").arg(pid)), environ(QStringLiteral("/proc/%1/environ").arg(pid));
    if (dir.ownerId() != ::getuid() || environ.ownerId() != 0) return false;
    QFile stat(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!stat.open(QIODevice::ReadOnly)) return false;
    // readAll: a /proc file says its size is 0, and read(n) stops there
    const QByteArray line = stat.readAll();
    const int open = line.indexOf('('), close = line.lastIndexOf(')');
    return open >= 0 && close > open
        && QString::fromUtf8(line.mid(open + 1, close - open - 1)) == QFileInfo(exe).fileName().left(15);
}

bool acceptCall(const PortalContext &ctx, const QDBusMessage &call)
{
    if (ctx.frontendExe.isEmpty()) return true;
    const QDBusReply<QString> owner = ctx.bus.interface()->serviceOwner(QStringLiteral("org.freedesktop.portal.Desktop"));
    if (owner.isValid() && owner.value() == call.service() && ownerIs(ctx.bus, call.service(), ctx.frontendExe)) return true;
    qWarning("xdg-desktop-portal-zirah: refused a call from %s (not xdg-desktop-portal)", qPrintable(call.service()));
    ctx.bus.send(call.createErrorReply(QDBusError::AccessDenied, QStringLiteral("Only xdg-desktop-portal may call this backend")));
    return false;
}

PortalService::PortalService(const PortalContext &context, QObject *parent) : QObject(parent), m_ctx(context)
{
    registerPortalTypes();
    m_screenshot = new ScreenshotPortal(&m_ctx, this);
    m_screenCast = new ScreenCastPortal(&m_ctx, this);
    m_access = new AccessPortal(&m_ctx, this);
    m_root = new QObject(this);
    new ScreenshotAdaptor(m_root, m_screenshot);
    new ScreenCastAdaptor(m_root, m_screenCast);
    new AccessAdaptor(m_root, m_access);
    new ScreenShareAdaptor(m_root, m_screenCast);
}

PortalService::~PortalService()
{
    m_screenCast->stopAll();
}

bool PortalService::registerOnBus(QString *error)
{
    if (!m_ctx.bus.isConnected()) {
        if (error) *error = QStringLiteral("no session bus");
        return false;
    }
    if (!m_ctx.bus.registerObject(QStringLiteral("/org/freedesktop/portal/desktop"), m_root, QDBusConnection::ExportAdaptors)) {
        if (error) *error = QStringLiteral("can't export the portal objects");
        return false;
    }
    if (!m_ctx.bus.registerService(QStringLiteral("org.freedesktop.impl.portal.desktop.zirah"))) {
        if (error) *error = QStringLiteral("another program has org.freedesktop.impl.portal.desktop.zirah");
        return false;
    }
    return true;
}

// ---- adaptors: the calls are answered later, once the person has chosen ----------------

ScreenshotAdaptor::ScreenshotAdaptor(QObject *root, ScreenshotPortal *impl) : QDBusAbstractAdaptor(root), m_impl(impl) {}

uint ScreenshotAdaptor::Screenshot(const QDBusObjectPath &handle, const QString &app_id, const QString &,
                                   const QVariantMap &options, const QDBusMessage &message, QVariantMap &)
{
    message.setDelayedReply(true);
    m_impl->screenshot(message, handle.path(), app_id, options);
    return 0;
}

uint ScreenshotAdaptor::PickColor(const QDBusObjectPath &handle, const QString &app_id, const QString &,
                                  const QVariantMap &, const QDBusMessage &message, QVariantMap &)
{
    message.setDelayedReply(true);
    m_impl->pickColor(message, handle.path(), app_id);
    return 0;
}

ScreenCastAdaptor::ScreenCastAdaptor(QObject *root, ScreenCastPortal *impl) : QDBusAbstractAdaptor(root), m_impl(impl) {}

uint ScreenCastAdaptor::CreateSession(const QDBusObjectPath &handle, const QDBusObjectPath &session_handle,
                                      const QString &app_id, const QVariantMap &, const QDBusMessage &message, QVariantMap &)
{
    message.setDelayedReply(true);
    m_impl->createSession(message, handle.path(), session_handle.path(), app_id);
    return 0;
}

uint ScreenCastAdaptor::SelectSources(const QDBusObjectPath &handle, const QDBusObjectPath &session_handle,
                                      const QString &, const QVariantMap &options, const QDBusMessage &message, QVariantMap &)
{
    message.setDelayedReply(true);
    m_impl->selectSources(message, handle.path(), session_handle.path(), options);
    return 0;
}

uint ScreenCastAdaptor::Start(const QDBusObjectPath &handle, const QDBusObjectPath &session_handle, const QString &app_id,
                              const QString &, const QVariantMap &, const QDBusMessage &message, QVariantMap &)
{
    message.setDelayedReply(true);
    m_impl->start(message, handle.path(), session_handle.path(), app_id);
    return 0;
}

AccessAdaptor::AccessAdaptor(QObject *root, AccessPortal *impl) : QDBusAbstractAdaptor(root), m_impl(impl) {}

uint AccessAdaptor::AccessDialog(const QDBusObjectPath &handle, const QString &app_id, const QString &, const QString &title,
                                 const QString &subtitle, const QString &body, const QVariantMap &options,
                                 const QDBusMessage &message, QVariantMap &)
{
    message.setDelayedReply(true);
    m_impl->accessDialog(message, handle.path(), app_id, title, subtitle, body, options);
    return 0;
}

ScreenShareAdaptor::ScreenShareAdaptor(QObject *object, ScreenCastPortal *impl) : QDBusAbstractAdaptor(object), m_impl(impl) {}

void ScreenShareAdaptor::Stop()
{
    m_impl->stopAll();
}

QStringList ScreenShareAdaptor::Shares()
{
    return m_impl->shares();
}
}
