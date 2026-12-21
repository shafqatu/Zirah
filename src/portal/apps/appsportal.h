#pragma once
// xdg-desktop-portal-zirah-apps on the session bus: what other apps (Flatpak
// apps above all) need to fit in, in Zirah's look.
//
//   org.freedesktop.impl.portal.desktop.zirahapps
//     /org/freedesktop/portal/desktop   org.freedesktop.impl.portal.FileChooser (OpenFile, SaveFile,
//                                         SaveFiles): Zirah's Open and Save windows, drawn as
//                                         Files (filechooser.h)
//                                       org.freedesktop.impl.portal.Settings: light or dark, the
//                                         accent, contrast, less motion, fonts, the window
//                                         buttons' side (settingsportal.h)
//                                       org.freedesktop.impl.portal.AppChooser: Open with
//                                       org.freedesktop.impl.portal.Notification: to the shell's
//                                         notifications (notification.h)
//                                       org.freedesktop.impl.portal.Inhibit: keeping the computer
//                                         from sleeping and the screen on (inhibit.h)
//                                       org.freedesktop.impl.portal.Background: which apps run,
//                                         starting at login (background.h)
//                                       org.freedesktop.impl.portal.Print: Zirah's one print sheet
//                                         (print.h, src/common/print)
//                                       org.freedesktop.impl.portal.Email: Zirah Mail's New message
//                                         (email.h)
//
// As in the capture backend (portal.h), only xdg-desktop-portal itself may
// call: it knows which app asks, and a Flatpak's id can't be faked through it.
// Unlike it, this is an ordinary program: no capture group, no layer shell,
// its windows are ordinary app windows in the theme (the app frame of Files).
#include "appstypes.h"
#include "portal.h"

#include <QDBusAbstractAdaptor>
#include <QDBusVariant>
#include <QDBusUnixFileDescriptor>
#include <QObject>
#include <QStringList>
#include <QVariantMap>

class QQmlEngine;
class QQuickWindow;

namespace portal
{
class FileChooserPortal;
class SettingsPortal;
class AppChooserPortal;
class NotificationPortal;
class InhibitPortal;
class BackgroundPortal;
class PrintPortal;
class EmailPortal;

struct AppsContext
{
    PortalContext portal;        // the bus, and who may call (xdg-desktop-portal)
    QQmlEngine *engine = nullptr;
    QObject *look = nullptr;     // AppearanceSource.qml: the desktop's look, live
    bool canShow = true;         // a display to put windows on (else questions are answered "no")
};

/**
 * How a window answers: its QML calls answer.give({...}) once (property
 * `answer`), and the portal replies to the app.
 */
class WindowAnswer : public QObject
{
    Q_OBJECT

  public:
    using QObject::QObject;
    Q_INVOKABLE void give(const QVariant &result) { emit given(result); }

  signals:
    void given(const QVariant &result);
};

/** acceptCall (portal.h) for calls answered at once: a refused one gets only the error. */
inline bool acceptNow(const PortalContext &ctx, const QDBusMessage &call)
{
    if (acceptCall(ctx, call)) return true;
    call.setDelayedReply(true);
    return false;
}

/** A window from this module's QML (Picker, AppChooserWindow), shown; nullptr if it can't be made. */
QQuickWindow *makeWindow(AppsContext *ctx, const QString &type, const QVariantMap &properties);
/** The person's name for an app ("Lumen Photo"), from its desktop file; the id itself when there is none. */
QString appName(const QString &appId);

class AppsService : public QObject
{
    Q_OBJECT

  public:
    explicit AppsService(const AppsContext &context, QObject *parent = nullptr);
    bool registerOnBus(QString *error = nullptr);
    /** --demo open|save|savefiles|folder|apps|print|prepare|email: a window with sample choices. */
    bool demo(const QString &what);

  private:
    AppsContext m_ctx;
    QObject *m_root = nullptr;
    FileChooserPortal *m_files = nullptr;
    SettingsPortal *m_settings = nullptr;
    AppChooserPortal *m_apps = nullptr;
    NotificationPortal *m_notes = nullptr;
    InhibitPortal *m_inhibit = nullptr;
    BackgroundPortal *m_background = nullptr;
    PrintPortal *m_print = nullptr;
    EmailPortal *m_email = nullptr;
};

class FileChooserAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.FileChooser")
    Q_PROPERTY(uint version READ version)

  public:
    FileChooserAdaptor(QObject *root, FileChooserPortal *impl);
    uint version() const { return 4; }

  public slots:
    uint OpenFile(const QDBusObjectPath &handle, const QString &app_id, const QString &parent_window, const QString &title,
                  const QVariantMap &options, const QDBusMessage &message, QVariantMap &results);
    uint SaveFile(const QDBusObjectPath &handle, const QString &app_id, const QString &parent_window, const QString &title,
                  const QVariantMap &options, const QDBusMessage &message, QVariantMap &results);
    uint SaveFiles(const QDBusObjectPath &handle, const QString &app_id, const QString &parent_window, const QString &title,
                   const QVariantMap &options, const QDBusMessage &message, QVariantMap &results);

  private:
    FileChooserPortal *m_impl;
};

class SettingsAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Settings")
    Q_PROPERTY(uint version READ version)

  public:
    SettingsAdaptor(QObject *root, SettingsPortal *impl);
    uint version() const { return 2; }

  public slots:
    SettingsMap ReadAll(const QStringList &namespaces, const QDBusMessage &message);
    QDBusVariant Read(const QString &namespace_, const QString &key, const QDBusMessage &message);

  signals:
    void SettingChanged(const QString &namespace_, const QString &key, const QDBusVariant &value);

  private:
    SettingsPortal *m_impl;
};

class AppChooserAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.AppChooser")
    Q_PROPERTY(uint version READ version)

  public:
    AppChooserAdaptor(QObject *root, AppChooserPortal *impl);
    uint version() const { return 2; }

  public slots:
    uint ChooseApplication(const QDBusObjectPath &handle, const QString &app_id, const QString &parent_window,
                           const QStringList &choices, const QVariantMap &options, const QDBusMessage &message, QVariantMap &results);
    void UpdateChoices(const QDBusObjectPath &handle, const QStringList &choices, const QDBusMessage &message);

  private:
    AppChooserPortal *m_impl;
};

class NotificationAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Notification")
    Q_PROPERTY(uint version READ version)
    Q_PROPERTY(QVariantMap SupportedOptions READ supportedOptions)

  public:
    NotificationAdaptor(QObject *root, NotificationPortal *impl);
    uint version() const { return 2; }
    QVariantMap supportedOptions() const { return {}; }

  public slots:
    void AddNotification(const QString &app_id, const QString &id, const QVariantMap &notification, const QDBusMessage &message);
    void RemoveNotification(const QString &app_id, const QString &id, const QDBusMessage &message);

  signals:
    void ActionInvoked(const QString &app_id, const QString &id, const QString &action, const QVariantList &parameter);

  private:
    NotificationPortal *m_impl;
};

class InhibitAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Inhibit")
    Q_PROPERTY(uint version READ version)

  public:
    InhibitAdaptor(QObject *root, InhibitPortal *impl);
    uint version() const { return 3; }

  public slots:
    void Inhibit(const QDBusObjectPath &handle, const QString &app_id, const QString &window, uint flags,
                 const QVariantMap &options, const QDBusMessage &message);
    uint CreateMonitor(const QDBusObjectPath &handle, const QDBusObjectPath &session_handle, const QString &app_id,
                       const QString &window, const QDBusMessage &message);
    void QueryEndResponse(const QDBusObjectPath &session_handle, const QDBusMessage &message);

  signals:
    void StateChanged(const QDBusObjectPath &session_handle, const QVariantMap &state);

  private:
    InhibitPortal *m_impl;
};

class PrintAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Print")
    Q_PROPERTY(uint version READ version)

  public:
    PrintAdaptor(QObject *root, PrintPortal *impl);
    uint version() const { return 3; }

  public slots:
    uint PreparePrint(const QDBusObjectPath &handle, const QString &app_id, const QString &parent_window, const QString &title,
                      const QVariantMap &settings, const QVariantMap &page_setup, const QVariantMap &options, const QDBusMessage &message,
                      QVariantMap &results);
    uint Print(const QDBusObjectPath &handle, const QString &app_id, const QString &parent_window, const QString &title,
               const QDBusUnixFileDescriptor &fd, const QVariantMap &options, const QDBusMessage &message, QVariantMap &results);

  private:
    PrintPortal *m_impl;
};

class EmailAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Email")
    Q_PROPERTY(uint version READ version)

  public:
    EmailAdaptor(QObject *root, EmailPortal *impl);
    uint version() const { return 4; }

  public slots:
    uint ComposeEmail(const QDBusObjectPath &handle, const QString &app_id, const QString &parent_window, const QVariantMap &options,
                      const QDBusMessage &message, QVariantMap &results);

  private:
    EmailPortal *m_impl;
};

class BackgroundAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Background")
    Q_PROPERTY(uint version READ version)

  public:
    BackgroundAdaptor(QObject *root, BackgroundPortal *impl);
    uint version() const { return 2; }

  public slots:
    QVariantMap GetAppState(const QDBusMessage &message);
    uint NotifyBackground(const QDBusObjectPath &handle, const QString &app_id, const QString &name,
                          const QDBusMessage &message, QVariantMap &results);
    bool EnableAutostart(const QString &app_id, bool enable, const QStringList &commandline, uint flags, const QDBusMessage &message);

  signals:
    void RunningApplicationsChanged();

  private:
    BackgroundPortal *m_impl;
};
}
