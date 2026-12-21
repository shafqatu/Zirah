// zirah-phone-bridge: the phone link's service (user unit zirah-phone.service,
// D-Bus org.zirah.Phone). See bridge.h and ../README.md.
//
//   zirah-phone-bridge            the service (started by D-Bus or systemd)
//   zirah-phone-bridge --login    at login: starts the service only when a phone is linked
#include "bridge.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <csignal>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-phone-bridge"));
    std::signal(SIGPIPE, SIG_IGN);
    if (app.arguments().contains(QStringLiteral("--login"))) {
        QFile f(QDir::homePath() + QStringLiteral("/.config/zirah/phone.json"));
        const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.read(1 << 20)).object() : QJsonObject();
        if (o.value(QLatin1String("phones")).toArray().isEmpty()) return 0;   // nothing linked: nothing runs
        QDBusConnection::sessionBus().interface()->startService(QStringLiteral("org.zirah.Phone"));
        return 0;
    }
    phone::Bridge bridge;
    const QString why = bridge.start();
    if (!why.isEmpty()) {
        qWarning("zirah-phone-bridge: %s", qPrintable(why));
        return 1;
    }
    return app.exec();
}
