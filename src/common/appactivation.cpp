#include "appactivation.h"
#include "activation.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>

namespace zirah
{
AppActivation::AppActivation(QObject *object) : QDBusAbstractAdaptor(object) {}

void AppActivation::Activate(const QVariantMap &platformData)
{
    const QString token = activationTokenIn(platformData);
    offerActivationToken(token);
    if (onActivate) onActivate();
    finishActivation(token);
}

void AppActivation::Open(const QStringList &uris, const QVariantMap &platformData)
{
    const QString token = activationTokenIn(platformData);
    offerActivationToken(token);
    if (onOpen) onOpen(uris);
    else if (onActivate) onActivate();
    finishActivation(token);
}

void AppActivation::ActivateAction(const QString &, const QVariantList &, const QVariantMap &platformData)
{
    // No actions of their own yet: activating is all an action does
    Activate(platformData);
}

bool activateRunning(const QString &service, const QString &path)
{
    QDBusMessage call = QDBusMessage::createMethodCall(service, path, QStringLiteral("org.freedesktop.Application"), QStringLiteral("Activate"));
    call << activationPlatformData(takeActivationToken());
    const QDBusMessage reply = QDBusConnection::sessionBus().call(call, QDBus::Block, 3000);
    return reply.type() == QDBusMessage::ReplyMessage;
}

bool claimOrActivate(const QString &service, const QString &path)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return true;
    // The object first, so a quick second start already finds Activate
    auto *object = new QObject(QCoreApplication::instance());
    new AppActivation(object);
    bus.registerObject(path, object, QDBusConnection::ExportAdaptors);
    if (bus.registerService(service)) return true;
    bus.unregisterObject(path);
    delete object;
    activateRunning(service, path);
    return false;
}
}
