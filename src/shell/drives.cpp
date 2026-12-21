#include "drives.h"

#include <QDBusArgument>
#include <QDBusObjectPath>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QTimer>

namespace {
const QString kService = QStringLiteral("org.freedesktop.UDisks2");
}

DriveMounter::DriveMounter(QObject *parent) : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(kService, QStringLiteral("/org/freedesktop/UDisks2"), QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                QStringLiteral("InterfacesAdded"), this, SLOT(onInterfacesAdded(QDBusMessage)));
    // Ask once, so udisks2 starts (it's started on demand) and sends what
    // comes next; what is already plugged in at login stays as it is
    QDBusMessage m = QDBusMessage::createMethodCall(kService, QStringLiteral("/org/freedesktop/UDisks2/Manager"),
                                                    QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    m << QStringLiteral("org.freedesktop.UDisks2.Manager") << QStringLiteral("Version");
    bus.asyncCall(m);
}

void DriveMounter::onInterfacesAdded(const QDBusMessage &message)
{
    const QVariantList args = message.arguments();
    if (args.size() < 2) return;
    const QString p = args.at(0).value<QDBusObjectPath>().path();
    // Only the interfaces' names matter here: a{sa{sv}}, read as a map's keys
    const QDBusArgument arg = args.at(1).value<QDBusArgument>();
    QStringList names;
    arg.beginMap();
    while (!arg.atEnd()) {
        QString name;
        QVariantMap props;
        arg.beginMapEntry();
        arg >> name >> props;
        arg.endMapEntry();
        names << name;
    }
    arg.endMap();
    if (!names.contains(QStringLiteral("org.freedesktop.UDisks2.Filesystem"))) return;
    // The block's details arrive a moment later than the filesystem's
    QTimer::singleShot(400, this, [this, p] { mountIfWanted(p); });
}

void DriveMounter::mountNow(const QString &uuid)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, QStringLiteral("/org/freedesktop/UDisks2/Manager"),
                                                    QStringLiteral("org.freedesktop.UDisks2.Manager"), QStringLiteral("ResolveDevice"));
    m << QVariantMap{{QStringLiteral("uuid"), uuid}} << QVariantMap{};
    auto *watch = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        const QDBusPendingReply<QList<QDBusObjectPath>> r = *w;
        if (!r.isError())
            for (const QDBusObjectPath &p : r.value()) mountIfWanted(p.path());
        w->deleteLater();
    });
}

void DriveMounter::mountIfWanted(const QString &path)
{
    QDBusInterface block(kService, path, QStringLiteral("org.freedesktop.UDisks2.Block"), QDBusConnection::systemBus());
    if (!block.isValid()) return;
    // udisks2's own hints: HintAuto for drives meant to be mounted when they
    // appear; never the system's disks or ones it was told to ignore
    if (!block.property("HintAuto").toBool() || block.property("HintSystem").toBool() || block.property("HintIgnore").toBool()) return;
    if (block.property("IdUsage").toString() != QLatin1String("filesystem")) return;
    QDBusMessage m = QDBusMessage::createMethodCall(kService, path, QStringLiteral("org.freedesktop.UDisks2.Filesystem"), QStringLiteral("Mount"));
    m << QVariantMap{{QStringLiteral("auth.no_user_interaction"), true}};
    auto *watch = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    const QString label = block.property("IdLabel").toString();
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, path, label](QDBusPendingCallWatcher *w) {
        const QDBusPendingReply<QString> r = *w;
        if (r.isError()) qInfo().noquote() << "zirah-shell: a drive wasn't mounted:" << path << r.error().message();
        else if (!r.value().isEmpty()) emit mounted(r.value(), label.isEmpty() ? r.value().section(u'/', -1) : label);
        w->deleteLater();
    });
}
