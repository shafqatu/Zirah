#include "launch.h"
#include "../common/diarytell.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusVariant>
#include <QRandomGenerator>
#include <QRegularExpression>

#include <unistd.h>

// org.freedesktop.systemd1.Manager.StartTransientUnit(ssa(sv)a(sa(sv))):
// a property is (sv), ExecStart's value a(sasb), auxiliary units a(sa(sv)).
struct UnitProperty
{
    QString name;
    QDBusVariant value;
};
struct ExecCommand
{
    QString path;
    QStringList argv;
    bool ignoreFailure = false;
};
struct AuxUnit
{
    QString name;
    QList<UnitProperty> properties;
};
Q_DECLARE_METATYPE(UnitProperty)
Q_DECLARE_METATYPE(ExecCommand)
Q_DECLARE_METATYPE(AuxUnit)

QDBusArgument &operator<<(QDBusArgument &a, const UnitProperty &p)
{
    a.beginStructure();
    a << p.name << p.value;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, UnitProperty &p)
{
    a.beginStructure();
    a >> p.name >> p.value;
    a.endStructure();
    return a;
}
QDBusArgument &operator<<(QDBusArgument &a, const ExecCommand &c)
{
    a.beginStructure();
    a << c.path << c.argv << c.ignoreFailure;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, ExecCommand &c)
{
    a.beginStructure();
    a >> c.path >> c.argv >> c.ignoreFailure;
    a.endStructure();
    return a;
}
QDBusArgument &operator<<(QDBusArgument &a, const AuxUnit &u)
{
    a.beginStructure();
    a << u.name << u.properties;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, AuxUnit &u)
{
    a.beginStructure();
    a >> u.name >> u.properties;
    a.endStructure();
    return a;
}

namespace zirahopen
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("zirah::Open", s); }

UnitProperty prop(const QString &name, const QVariant &value) { return {name, QDBusVariant(value)}; }
}

QString startApp(const QStringList &argv, const QString &appId, const QString &appName, const QString &home,
                 const QString &activationToken)
{
    const QString couldnt = tr("Couldn't start %1.").arg(appName);
    if (argv.isEmpty() || !argv.first().startsWith(u'/')) return couldnt;
    qDBusRegisterMetaType<UnitProperty>();
    qDBusRegisterMetaType<QList<UnitProperty>>();
    qDBusRegisterMetaType<ExecCommand>();
    qDBusRegisterMetaType<QList<ExecCommand>>();
    qDBusRegisterMetaType<AuxUnit>();
    qDBusRegisterMetaType<QList<AuxUnit>>();

    // This user's session bus, by its fixed place: never an address from the environment
    const QString address = QStringLiteral("unix:path=/run/user/%1/bus").arg(::getuid());
    QDBusConnection bus = QDBusConnection::connectToBus(address, QStringLiteral("zirah-open"));
    if (!bus.isConnected()) return tr("Couldn't start %1: the session's service manager can't be reached.").arg(appName);

    // The same unit names as Zirah's launcher (src/common/opener.cpp, launchDetached)
    QString hint = appId;
    hint.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.-]")), QStringLiteral("-"));
    const QString unit = QStringLiteral("app-zirah-%1-%2.service")
                             .arg(hint.left(150))
                             .arg(QRandomGenerator::system()->bounded(100000, 999999));

    const QStringList command = zirah::readyFirst(argv, home);   // (a Store app being put back: src/common/diarytell.h)
    QList<UnitProperty> properties{
        prop(QStringLiteral("Description"), appName),
        prop(QStringLiteral("Slice"), QStringLiteral("app.slice")),
        prop(QStringLiteral("CollectMode"), QStringLiteral("inactive-or-failed")),   // --collect
        prop(QStringLiteral("ExitType"), QStringLiteral("cgroup")),
        prop(QStringLiteral("WorkingDirectory"), home),
        prop(QStringLiteral("ExecStart"), QVariant::fromValue(QList<ExecCommand>{{command.first(), command, false}})),
    };
    // The person's click in the caller: the app (or its running copy) comes forward
    if (!activationToken.isEmpty())
        properties << prop(QStringLiteral("Environment"), QStringList{QStringLiteral("XDG_ACTIVATION_TOKEN=") + activationToken});
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                                       QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("StartTransientUnit"));
    call << unit << QStringLiteral("fail") << QVariant::fromValue(properties) << QVariant::fromValue(QList<AuxUnit>{});
    const QDBusMessage reply = bus.call(call, QDBus::Block, 10000);
    // A document handed to a Store app is in its diary (src/common/diarytell.h); this program
    // may start nothing by itself (its AppArmor profile), so systemd does that too
    if (const QStringList word = zirah::diaryWord(argv); reply.type() == QDBusMessage::ReplyMessage && !word.isEmpty()) {
        QDBusMessage tell = QDBusMessage::createMethodCall(call.service(), call.path(), call.interface(), call.member());
        tell << QStringLiteral("zirah-diary-file-%1.service").arg(QRandomGenerator::system()->bounded(100000, 999999)) << QStringLiteral("fail")
             << QVariant::fromValue(QList<UnitProperty>{prop(QStringLiteral("Description"), QStringLiteral("Zirah: the locker diary")), prop(QStringLiteral("CollectMode"), QStringLiteral("inactive-or-failed")),
                                                        prop(QStringLiteral("ExecStart"), QVariant::fromValue(QList<ExecCommand>{{word.first(), word, false}}))})
             << QVariant::fromValue(QList<AuxUnit>{});
        bus.call(tell, QDBus::Block, 3000);
    }
    QDBusConnection::disconnectFromBus(QStringLiteral("zirah-open"));
    if (reply.type() == QDBusMessage::ReplyMessage) return {};
    const QString detail = reply.errorMessage().simplified();
    return detail.isEmpty() ? couldnt : tr("Couldn't start %1 (%2).").arg(appName, detail.left(200));
}

QString setWallpaper(const QString &path)
{
    const QString address = QStringLiteral("unix:path=/run/user/%1/bus").arg(::getuid());
    QDBusConnection bus = QDBusConnection::connectToBus(address, QStringLiteral("zirah-open"));
    if (!bus.isConnected()) return tr("The desktop can't be reached.");
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"),
                                                       QStringLiteral("org.zirah.Shell"), QStringLiteral("SetWallpaperFromFile"));
    call << path;
    const QDBusMessage reply = bus.call(call, QDBus::Block, 10000);
    QDBusConnection::disconnectFromBus(QStringLiteral("zirah-open"));
    if (reply.type() != QDBusMessage::ReplyMessage) return tr("The desktop didn't answer.");
    // The shell's own reason when it can't use the picture
    return reply.arguments().value(0).toString().simplified().left(300);
}

QString joinWifiCode(const QString &code)
{
    const QString address = QStringLiteral("unix:path=/run/user/%1/bus").arg(::getuid());
    QDBusConnection bus = QDBusConnection::connectToBus(address, QStringLiteral("zirah-open"));
    if (!bus.isConnected()) return tr("The desktop can't be reached.");
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"),
                                                       QStringLiteral("org.zirah.Shell"), QStringLiteral("JoinWifiCode"));
    call << code;
    const QDBusMessage reply = bus.call(call, QDBus::Block, 10000);
    QDBusConnection::disconnectFromBus(QStringLiteral("zirah-open"));
    if (reply.type() != QDBusMessage::ReplyMessage) return tr("The desktop didn't answer.");
    return reply.arguments().value(0).toString().simplified().left(300);
}

QString shellAction(const QString &name)
{
    const QString address = QStringLiteral("unix:path=/run/user/%1/bus").arg(::getuid());
    QDBusConnection bus = QDBusConnection::connectToBus(address, QStringLiteral("zirah-open"));
    if (!bus.isConnected()) return tr("The desktop can't be reached.");
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"),
                                                       QStringLiteral("org.zirah.Shell"), QStringLiteral("InputAction"));
    call << name;
    const QDBusMessage reply = bus.call(call, QDBus::Block, 10000);
    QDBusConnection::disconnectFromBus(QStringLiteral("zirah-open"));
    return reply.type() == QDBusMessage::ReplyMessage ? QString() : tr("The desktop didn't answer.");
}
}
