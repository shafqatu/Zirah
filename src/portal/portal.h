#pragma once
// xdg-desktop-portal-zirah on the session bus:
//
//   org.freedesktop.impl.portal.desktop.zirah
//     /org/freedesktop/portal/desktop   org.freedesktop.impl.portal.Screenshot (Screenshot, PickColor)
//                                       org.freedesktop.impl.portal.ScreenCast (CreateSession,
//                                         SelectSources, Start), with Request and Session objects
//                                       org.freedesktop.impl.portal.Access (AccessDialog: see access.h)
//                                       org.zirah.ScreenShare: Stop() ends every share (the top
//                                         bar's light), Shares() names who sees the screen
//
// Only xdg-desktop-portal itself may call the portal interfaces: it is what
// knows which app asks (a Flatpak's id can't be faked through it), and the
// request path it builds names the app's own bus connection.
#include "asker.h"
#include "grabber.h"
#include "sources.h"

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QObject>
#include <QVariantMap>

namespace portal
{
class ScreenshotPortal;
class ScreenCastPortal;
class AccessPortal;

struct PortalContext
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    GrabberFactory grabbers;
    Sources *sources = nullptr;
    Asker *asker = nullptr;
    // Only the program at this path, owning org.freedesktop.portal.Desktop, may
    // call ("" lets anyone call: the tests talk to the backend directly)
    QString frontendExe;
    // zirah-screenshot's program: its answers count only from it ("" = anyone's, tests)
    QString screenshotExe;
};

/** False (and an error reply sent) when the call doesn't come from xdg-desktop-portal. */
bool acceptCall(const PortalContext &ctx, const QDBusMessage &call);
/** The program behind a bus name is this file. */
bool ownerIs(const QDBusConnection &bus, const QString &name, const QString &exe);
/**
 * The same for one of Zirah's capture programs (zirah-screenshot), which
 * can't be read when installed: then its name and that it isn't dumpable.
 * Only good enough to tell Screenshot's answers from a stand-in's.
 */
bool ownerIsCaptureProgram(const QDBusConnection &bus, const QString &name, const QString &exe);

/** Puts the backend on the bus. */
class PortalService : public QObject
{
    Q_OBJECT

  public:
    explicit PortalService(const PortalContext &context, QObject *parent = nullptr);
    ~PortalService() override;
    /** Exports the objects and takes the bus name; false if another backend has it. */
    bool registerOnBus(QString *error = nullptr);
    ScreenCastPortal *screenCast() const { return m_screenCast; }

  private:
    PortalContext m_ctx;
    QObject *m_root = nullptr;
    ScreenshotPortal *m_screenshot = nullptr;
    ScreenCastPortal *m_screenCast = nullptr;
    AccessPortal *m_access = nullptr;
};

class ScreenshotAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Screenshot")
    // Version 1 on purpose: from version 2 xdg-desktop-portal asks its own
    // (GNOME-style) question before a screenshot without the person choosing
    // the area. Zirah asks with its own card instead, and remembers the
    // answer in screen-apps.json with the screen sharing ones.
    Q_PROPERTY(uint version READ version)

  public:
    ScreenshotAdaptor(QObject *root, ScreenshotPortal *impl);
    uint version() const { return 1; }

  public slots:
    uint Screenshot(const QDBusObjectPath &handle, const QString &app_id, const QString &parent_window,
                    const QVariantMap &options, const QDBusMessage &message, QVariantMap &results);
    uint PickColor(const QDBusObjectPath &handle, const QString &app_id, const QString &parent_window,
                   const QVariantMap &options, const QDBusMessage &message, QVariantMap &results);

  private:
    ScreenshotPortal *m_impl;
};

class ScreenCastAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.ScreenCast")
    Q_PROPERTY(uint AvailableSourceTypes READ availableSourceTypes)
    Q_PROPERTY(uint AvailableCursorModes READ availableCursorModes)
    Q_PROPERTY(uint version READ version)

  public:
    ScreenCastAdaptor(QObject *root, ScreenCastPortal *impl);
    uint availableSourceTypes() const { return 1 | 2; }   // monitors and windows; no virtual screens
    uint availableCursorModes() const { return 1 | 2; }   // hidden or drawn in; no metadata cursor
    uint version() const { return 4; }                    // restore data and persist mode

  public slots:
    uint CreateSession(const QDBusObjectPath &handle, const QDBusObjectPath &session_handle, const QString &app_id,
                       const QVariantMap &options, const QDBusMessage &message, QVariantMap &results);
    uint SelectSources(const QDBusObjectPath &handle, const QDBusObjectPath &session_handle, const QString &app_id,
                       const QVariantMap &options, const QDBusMessage &message, QVariantMap &results);
    uint Start(const QDBusObjectPath &handle, const QDBusObjectPath &session_handle, const QString &app_id,
               const QString &parent_window, const QVariantMap &options, const QDBusMessage &message, QVariantMap &results);

  private:
    ScreenCastPortal *m_impl;
};

class AccessAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Access")

  public:
    AccessAdaptor(QObject *root, AccessPortal *impl);

  public slots:
    uint AccessDialog(const QDBusObjectPath &handle, const QString &app_id, const QString &parent_window,
                      const QString &title, const QString &subtitle, const QString &body, const QVariantMap &options,
                      const QDBusMessage &message, QVariantMap &results);

  private:
    AccessPortal *m_impl;
};

class ScreenShareAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.ScreenShare")

  public:
    ScreenShareAdaptor(QObject *object, ScreenCastPortal *impl);

  public slots:
    /** Ends every screen share now (the top bar's Stop). */
    void Stop();
    /** The apps that see the screen now, by name. */
    QStringList Shares();

  private:
    ScreenCastPortal *m_impl;
};
}
