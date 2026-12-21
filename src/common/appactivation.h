#pragma once
// Zirah's one-window apps on the session bus: a second start hands the
// running copy its activation token (activation.h) through the freedesktop
// org.freedesktop.Application interface, at the app's own name and path
// (org.zirah.Paint, /org/zirah/Paint), then makes the app's own call (Open,
// ShowPage …). Callers that follow the freedesktop spec (DBusActivatable
// launchers) can use it the same way.
#include <QDBusAbstractAdaptor>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

namespace zirah
{
/** org.freedesktop.Application on an app's exported object. Make it on that
 *  object, and register the object with QDBusConnection::ExportAdaptors. */
class AppActivation : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Application")

  public:
    explicit AppActivation(QObject *object);

    /** Optional: the app's own raise (the token is in place when it runs; without it the first window is activated). */
    std::function<void()> onActivate;
    /** Optional: files or links to open (file:// URIs or addresses). Without it Open only activates. */
    std::function<void(const QStringList &uris)> onOpen;

  public slots:
    void Activate(const QVariantMap &platformData);
    void Open(const QStringList &uris, const QVariantMap &platformData);
    void ActivateAction(const QString &action, const QVariantList &parameter, const QVariantMap &platformData);
};

/** A second copy: hand the running copy (bus name, object path) the token this
 *  process was started with. Call it before the app's own call. True when it answered. */
bool activateRunning(const QString &service, const QString &path);

/** For apps that are one window and take nothing else from a second start:
 *  true when this copy owns `service` now (it answers Activate at `path`);
 *  false when another copy has it and was handed our token (quit then). */
bool claimOrActivate(const QString &service, const QString &path);
}
