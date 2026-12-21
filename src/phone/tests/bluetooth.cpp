// zirah-phone-tests: what "Link an iPhone" says about this computer's
// Bluetooth, without any (QEMU and the build VM have none). A pretend BlueZ on
// a private bus, the bridge's Bluetooth side (bridge/bluez.cpp) asking it, and
// the engine's Status, which is what the Phone window shows. The pretend BlueZ
// keeps BlueZ 5.82's rules: no "Discoverable" until the adapter is on, and no
// turning on past a wireless switch.
// Run: scripts/dev.sh tests phone (prints each check; exit 0 when all pass).
#include "bluez.h"
#include "engine.h"
#include "frames.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QDateTime>
#include <QElapsedTimer>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTemporaryDir>

#include <cstdio>
#include <functional>

using Interfaces = QMap<QString, QVariantMap>;
using Managed = QMap<QDBusObjectPath, Interfaces>;

namespace
{
int passed = 0, failed = 0;
void check(bool ok, const char *what)
{
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    (ok ? passed : failed)++;
}

bool until(const std::function<bool()> &ok, int ms = 3000)
{
    QElapsedTimer t;
    t.start();
    while (!ok() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 20);
    return ok();
}
void settle(int ms) { until([] { return false; }, ms); }

const QString kAdapter = QStringLiteral("org.bluez.Adapter1");

class FakeBluez : public QDBusVirtualObject
{
  public:
    explicit FakeBluez(const QString &address) : m_bus(QDBusConnection::connectToBus(address, QStringLiteral("pretend-bluez")))
    {
        m_bus.registerVirtualObject(QStringLiteral("/"), this, QDBusConnection::SubPath);
    }
    void start() { m_bus.registerService(QStringLiteral("org.bluez")); }
    void stop() { m_bus.unregisterService(QStringLiteral("org.bluez")); adapters.clear(); }

    static QVariantMap adapter(const QString &alias, bool on, uchar version, const QStringList &roles)
    {
        return {{"Alias", alias}, {"Powered", on}, {"Discoverable", false}, {"DiscoverableTimeout", 180u},
                {"Version", QVariant::fromValue(version)}, {"Roles", roles}};
    }
    void plug(const QString &path, const QVariantMap &props)
    {
        adapters.insert(path, props);
        QDBusMessage m = QDBusMessage::createSignal(QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesAdded"));
        m.setArguments({QVariant::fromValue(QDBusObjectPath(path)), QVariant::fromValue(Interfaces{{kAdapter, props}})});
        m_bus.send(m);
    }
    void unplug(const QString &path)
    {
        adapters.remove(path);
        QDBusMessage m = QDBusMessage::createSignal(QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesRemoved"));
        m.setArguments({QVariant::fromValue(QDBusObjectPath(path)), QStringList{kAdapter}});
        m_bus.send(m);
    }
    void set(const QString &path, const QString &prop, const QVariant &v)
    {
        adapters[path].insert(prop, v);
        QDBusMessage m = QDBusMessage::createSignal(path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
        m.setArguments({kAdapter, QVariantMap{{prop, v}}, QStringList()});
        m_bus.send(m);
    }

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &m, const QDBusConnection &) override
    {
        if (m.member() == QLatin1String("GetManagedObjects")) {
            Managed all;
            for (auto it = adapters.cbegin(); it != adapters.cend(); ++it) all.insert(QDBusObjectPath(it.key()), {{kAdapter, *it}});
            return m_bus.send(m.createReply(QVariant::fromValue(all)));
        }
        if (m.member() == QLatin1String("Set")) {
            const QString path = m.path(), prop = m.arguments().value(1).toString();
            const QVariant v = m.arguments().value(2).value<QDBusVariant>().variant();
            asked << prop;
            if (prop == QLatin1String("Powered") && v.toBool() && blocked)
                return m_bus.send(m.createErrorReply(QStringLiteral("org.bluez.Error.Failed"), QStringLiteral("Blocked through rfkill")));
            if (prop == QLatin1String("Powered") && v.toBool() != adapters.value(path).value(prop).toBool()) {
                // An adapter takes a moment to come on, and answers then
                QTimer::singleShot(200, this, [this, m, path, prop, v] { set(path, prop, v); m_bus.send(m.createReply()); });
                return true;
            }
            if (prop == QLatin1String("Discoverable") && v.toBool() && !adapters.value(path).value(QStringLiteral("Powered")).toBool())
                return m_bus.send(m.createErrorReply(QStringLiteral("org.bluez.Error.Failed"), QStringLiteral("Not Powered")));
            m_bus.send(m.createReply());
            if (adapters.value(path).value(prop) != v) set(path, prop, v);
            return true;
        }
        return m_bus.send(m.createReply());   // the LE advertisement
    }

    QMap<QString, QVariantMap> adapters;
    QStringList asked;   // the properties set, in order
    bool blocked = false;

  private:
    QDBusConnection m_bus;
};
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    // BlueZ is on the system bus: here that's the tests' own private one
    const QByteArray bus = qgetenv("DBUS_SESSION_BUS_ADDRESS");
    if (bus.isEmpty()) { std::printf("FAIL  no private bus: run it with dbus-run-session\n"); return 1; }
    qputenv("DBUS_SYSTEM_BUS_ADDRESS", bus);
    qDBusRegisterMetaType<Interfaces>();
    qDBusRegisterMetaType<Managed>();
    FakeBluez bluez(QString::fromLatin1(bus));
    const QString hci0 = QStringLiteral("/org/bluez/hci0"), hci1 = QStringLiteral("/org/bluez/hci1");
    const QStringList le{QStringLiteral("central"), QStringLiteral("peripheral")};

    // The two halves and the socket between them, as bridge.cpp joins them
    QTemporaryDir home;
    phone::Engine engine({home.filePath("phone.json"), home.filePath("data"), home.filePath("run"), home.filePath("shares")});
    QLocalServer server;
    server.listen(home.filePath("bridge.sock"));
    auto *engineSocket = new QLocalSocket;
    engineSocket->connectToServer(server.fullServerName());
    server.waitForNewConnection(3000);
    phone::FrameLink link(server.nextPendingConnection());
    engine.attach(new phone::FrameLink(engineSocket, &app));
    phone::Bluez side;
    auto tell = [&] { link.send({{"t", "bt"}, {"e", "devices"}, {"list", side.devices()}, {"adapter", side.adapter()}}); };
    QObject::connect(&side, &phone::Bluez::changed, &link, tell);
    QObject::connect(&link, &phone::FrameLink::frame, &side, [&](const QJsonObject &f) {
        if (f.value(QLatin1String("e")).toString() == QLatin1String("visible")) side.setVisible(f.value(QLatin1String("secs")).toInt());
    });

    QString error;
    auto status = [&] { return engine.call(QStringLiteral("Status"), {}, QStringLiteral("own"), &error).toObject(); };
    auto bt = [&](const char *key) { return status().value(QLatin1String("bluetooth")).toObject().value(QLatin1String(key)); };
    auto left = [&] { const double u = status().value(QLatin1String("visibleUntil")).toDouble(); return u > 0 ? (u - double(QDateTime::currentMSecsSinceEpoch())) / 1000 : 0; };
    auto showIt = [&] { engine.call(QStringLiteral("Visible"), {}, QStringLiteral("own"), &error); };

    check(status().value(QLatin1String("bluetooth")).toObject().isEmpty(), "before BlueZ has answered, nothing is said");
    QElapsedTimer t;
    t.start();
    check(until([&] { return bt("present").isBool(); }) && !bt("present").toBool() && t.elapsed() < 2000, "no BlueZ, no adapter: none, said at once");
    showIt();
    settle(300);
    check(!bt("visible").toBool() && left() == 0, "with no adapter, \"show it\" doesn't claim two minutes");

    bluez.start();
    bluez.plug(hci0, bluez.adapter(QStringLiteral("Alex’s Zirah"), false, 12, le));
    check(until([&] { return bt("present").toBool(); }) && !bt("on").toBool(), "an adapter plugged in, not on yet: off");
    check(status().value(QLatin1String("btName")).toString() == QStringLiteral("Alex’s Zirah"), "its name is the one others see");

    bluez.asked.clear();
    showIt();
    check(!bt("visible").toBool() && left() == 0, "asked to show: nothing claimed before it happened");
    check(until([&] { return bt("visible").toBool(); }) && bt("on").toBool(), "Bluetooth comes on and the computer is visible");
    check(bluez.asked == QStringList({"Powered", "DiscoverableTimeout", "Discoverable"}), "on first, then visible, each asked once");
    check(bluez.adapters[hci0].value("DiscoverableTimeout").toUInt() == 120 && left() > 110 && left() <= 120, "for two minutes, and the time left is told");
    check(bt("notes").toBool(), "a Bluetooth 5.3 adapter with LE: notifications aren't ruled out");

    bluez.set(hci0, QStringLiteral("Discoverable"), false);
    check(until([&] { return !bt("visible").toBool(); }) && left() == 0, "no longer visible: said so, with no time left");
    bluez.set(hci0, QStringLiteral("Discoverable"), true);
    check(until([&] { return bt("visible").toBool(); }) && left() == 0, "made visible elsewhere (Control Panel): visible, for an unknown time");
    bluez.asked.clear();
    showIt();
    check(until([&] { return left() > 110 && bluez.asked.size() == 3; }), "shown again while visible: two minutes from now");

    bluez.set(hci0, QStringLiteral("Powered"), false);
    check(until([&] { return !bt("on").toBool(); }) && bt("present").toBool() && !bt("visible").toBool() && left() == 0, "turned off: off, and not visible");
    bluez.set(hci0, QStringLiteral("Discoverable"), false);
    bluez.blocked = true;
    bluez.asked.clear();
    showIt();
    settle(500);
    check(!bt("on").toBool() && !bt("visible").toBool() && left() == 0 && bluez.asked == QStringList("Powered"), "a wireless switch keeps it off: off, not visible");
    bluez.blocked = false;

    bluez.unplug(hci0);
    check(until([&] { return !bt("present").toBool(); }), "unplugged: none");
    bluez.plug(hci0, bluez.adapter(QStringLiteral("Old"), true, 6, le));
    check(until([&] { return bt("on").toBool(); }) && !bt("notes").toBool(), "Bluetooth 4.0 is older than Secure Connections: no notifications");
    bluez.plug(hci1, bluez.adapter(QStringLiteral("New"), true, 7, le));
    settle(200);
    check(!bt("notes").toBool(), "a second adapter changes nothing while the first is there");
    bluez.unplug(hci0);
    check(until([&] { return bt("notes").toBool(); }) && status().value(QLatin1String("btName")).toString() == QLatin1String("New"), "the first unplugged: the second (4.1) is used");
    bluez.set(hci1, QStringLiteral("Roles"), QStringList());
    check(until([&] { return !bt("notes").toBool(); }), "no Bluetooth LE: no notifications");
    bluez.set(hci1, QStringLiteral("Roles"), le);
    bluez.set(hci1, QStringLiteral("Version"), QVariant::fromValue(uchar(0)));
    check(until([&] { return bt("notes").toBool(); }), "a version BlueZ doesn't know rules nothing out");

    bluez.stop();
    check(until([&] { return !bt("present").toBool(); }), "bluetoothd stopped: none");
    bluez.adapters.insert(hci0, bluez.adapter(QStringLiteral("Back"), true, 12, le));
    bluez.start();
    check(until([&] { return bt("on").toBool(); }), "bluetoothd back: its adapter is read again");
    showIt();
    check(until([&] { return bt("visible").toBool() && left() > 110; }), "and can be shown");

    std::printf("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
