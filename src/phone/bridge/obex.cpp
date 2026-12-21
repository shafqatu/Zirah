#include "obex.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QThread>
#include <QTimer>

using ObexInterfaces = QMap<QString, QVariantMap>;

namespace phone
{
namespace
{
const QString kObex = QStringLiteral("org.bluez.obex");
const char *kBusName = "zirah-phone-obex";

QString obexdPath()
{
#ifdef ZIRAH_PHONE_TESTING
    if (qEnvironmentVariableIsSet("ZIRAH_PHONE_OBEXD")) return qEnvironmentVariable("ZIRAH_PHONE_OBEXD");
#endif
    return QStringLiteral("/usr/libexec/bluetooth/obexd");
}
}

Obex::Obex(const QString &run, QObject *parent) : QObject(parent), m_run(run) {}

Obex::~Obex() { stopDaemons(); }

QDBusConnection Obex::bus() const { return QDBusConnection(QString::fromLatin1(kBusName)); }

bool Obex::startDaemons()
{
    if (m_obexd && m_obexd->state() == QProcess::Running && bus().isConnected()) return true;
    stopDaemons();
    if (!QFileInfo(obexdPath()).isExecutable()) {
        qWarning("zirah-phone: no obexd (%s): an iPhone's texts can't come over Bluetooth", qPrintable(obexdPath()));
        return false;
    }
    const QString dir = m_run + QStringLiteral("/obex-bus");
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    // A bus of its own: only the bridge and obexd are on it (the socket is in a
    // 0700 folder, and dbus-daemon takes only its own user)
    const QString conf = dir + QStringLiteral("/bus.conf");
    const QString socket = dir + QStringLiteral("/bus");
    QFile f(conf);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    // (dbus-daemon wants a <listen> in the file even with --address)
    f.write("<!DOCTYPE busconfig PUBLIC \"-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN\"\n"
            " \"http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd\">\n"
            "<busconfig>\n  <type>session</type>\n  <listen>unix:path=");
    f.write(socket.toHtmlEscaped().toUtf8());
    f.write("</listen>\n  <auth>EXTERNAL</auth>\n"
            "  <policy context=\"default\">\n    <allow send_destination=\"*\" eavesdrop=\"false\"/>\n"
            "    <allow eavesdrop=\"false\"/>\n    <allow own=\"*\"/>\n  </policy>\n</busconfig>\n");
    f.close();
    QFile::remove(socket);
    m_dbus = new QProcess(this);
    m_dbus->setProgram(QStringLiteral("dbus-daemon"));
    m_dbus->setArguments({QStringLiteral("--config-file=") + conf, QStringLiteral("--nofork"), QStringLiteral("--nopidfile"),
                          QStringLiteral("--address=unix:path=") + socket, QStringLiteral("--print-address")});
    m_dbus->start();
    if (!m_dbus->waitForReadyRead(5000)) { qWarning("zirah-phone: the private bus for obexd didn't start"); stopDaemons(); return false; }
    m_address = QString::fromLocal8Bit(m_dbus->readLine()).trimmed();
    m_obexd = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("DBUS_SESSION_BUS_ADDRESS"), m_address);
    m_obexd->setProcessEnvironment(env);
    m_obexd->setProgram(obexdPath());
    // Only MNS (the phone tells us of new messages) and the Bluetooth transport
    m_obexd->setArguments({QStringLiteral("-n"), QStringLiteral("-p"), QStringLiteral("bluetooth,mns"), QStringLiteral("-r"), m_run + QStringLiteral("/obex")});
    m_obexd->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    m_obexd->start();
    if (!m_obexd->waitForStarted(3000)) { stopDaemons(); return false; }
    QDBusConnection c = QDBusConnection::connectToBus(m_address, QString::fromLatin1(kBusName));
    if (!c.isConnected()) { stopDaemons(); return false; }
    for (int i = 0; i < 50 && !c.interface()->isServiceRegistered(kObex).value(); ++i) QThread::msleep(100);
    c.connect(kObex, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesAdded"), this, SLOT(added(QDBusMessage)));
    c.connect(kObex, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesRemoved"), this, SLOT(removed(QDBusMessage)));
    c.connect(kObex, QString(), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), this,
              SLOT(props(QString, QVariantMap, QStringList, QDBusMessage)));
    connect(m_obexd, &QProcess::finished, this, [this] {
        for (const QString &a : std::as_const(m_inReach)) emit event(a, QStringLiteral("gone"), {});
        m_sessions.clear();
        m_mapSession.clear();
    });
    return true;
}

void Obex::stopDaemons()
{
    QDBusConnection::disconnectFromBus(QString::fromLatin1(kBusName));
    for (QProcess *p : {m_obexd, m_dbus}) {
        if (!p) continue;
        p->disconnect(this);
        p->terminate();
        if (!p->waitForFinished(2000)) p->kill();
        p->deleteLater();
    }
    m_obexd = m_dbus = nullptr;
    m_sessions.clear();
    m_mapSession.clear();
    m_transfers.clear();
}

void Obex::setPhones(const QJsonArray &list)
{
    m_phones = list;
    bool any = false;
    for (const QJsonValue &v : list) any = any || v.toObject().value(QLatin1String("texts")).toBool() || v.toObject().value(QLatin1String("names")).toBool();
    if (!any) stopDaemons();
    for (const QString &a : std::as_const(m_inReach)) reach(a, true);
}

void Obex::reach(const QString &address, bool connected)
{
    QJsonObject phone;
    for (const QJsonValue &v : std::as_const(m_phones))
        if (v.toObject().value(QLatin1String("address")).toString().compare(address, Qt::CaseInsensitive) == 0) phone = v.toObject();
    if (!connected || phone.isEmpty()) {
        m_inReach.remove(address);
        for (auto it = m_sessions.begin(); it != m_sessions.end();) {
            if (it.value() != address) { ++it; continue; }
            QDBusMessage m = QDBusMessage::createMethodCall(kObex, QStringLiteral("/org/bluez/obex"), QStringLiteral("org.bluez.obex.Client1"), QStringLiteral("RemoveSession"));
            m.setArguments({QVariant::fromValue(QDBusObjectPath(it.key()))});
            bus().asyncCall(m);
            it = m_sessions.erase(it);
        }
        if (m_mapSession.remove(address)) emit event(address, QStringLiteral("gone"), {});
        return;
    }
    m_inReach.insert(address);
    if (!startDaemons()) return;
    if (phone.value(QLatin1String("texts")).toBool() && !m_mapSession.contains(address)) open(address, QStringLiteral("map"));
    static QHash<QString, qint64> lastNames;
    if (phone.value(QLatin1String("names")).toBool() && QDateTime::currentMSecsSinceEpoch() - lastNames.value(address) > 24 * 3600 * 1000LL) {
        lastNames.insert(address, QDateTime::currentMSecsSinceEpoch());
        open(address, QStringLiteral("pbap"));
    }
}

void Obex::open(const QString &address, const QString &target)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kObex, QStringLiteral("/org/bluez/obex"), QStringLiteral("org.bluez.obex.Client1"), QStringLiteral("CreateSession"));
    m.setArguments({address, QVariantMap{{QStringLiteral("Target"), target}}});
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(m, 30000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, address, target](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) {
            // "Show Notifications" (MAP) or "Sync Contacts" (PBAP) is off on the iPhone, or it's gone
            qWarning("zirah-phone: the iPhone didn't open %s: %s", qPrintable(target), qPrintable(r.errorMessage()));
            return;
        }
        const QString session = r.arguments().first().value<QDBusObjectPath>().path();
        m_sessions.insert(session, address);
        if (target == QLatin1String("map")) {
            m_mapSession.insert(address, session);
            emit event(address, QStringLiteral("ready"), {});
            return;
        }
        // The phone book: names and numbers only
        QDBusMessage sel = QDBusMessage::createMethodCall(kObex, session, QStringLiteral("org.bluez.obex.PhonebookAccess1"), QStringLiteral("Select"));
        sel.setArguments({QStringLiteral("int"), QStringLiteral("pb")});
        bus().call(sel, QDBus::Block, 10000);
        const QString file = m_run + QStringLiteral("/obex/names-%1.vcf").arg(++m_seq);
        QDBusMessage pull = QDBusMessage::createMethodCall(kObex, session, QStringLiteral("org.bluez.obex.PhonebookAccess1"), QStringLiteral("PullAll"));
        pull.setArguments({file, QVariantMap{{QStringLiteral("Format"), QStringLiteral("vcard30")},
                                             {QStringLiteral("Fields"), QStringList{QStringLiteral("FN"), QStringLiteral("N"), QStringLiteral("TEL")}}}});
        const QDBusMessage pr = bus().call(pull, QDBus::Block, 30000);
        if (pr.type() == QDBusMessage::ReplyMessage && !pr.arguments().isEmpty())
            m_transfers.insert(pr.arguments().first().value<QDBusObjectPath>().path(), {{"address", address}, {"kind", "names"}, {"file", file}, {"session", session}});
    });
}

void Obex::added(const QDBusMessage &m)
{
    if (m.arguments().size() < 2) return;
    const QString path = m.arguments().at(0).value<QDBusObjectPath>().path();
    const ObexInterfaces ifaces = qdbus_cast<ObexInterfaces>(m.arguments().at(1));
    if (!ifaces.contains(QStringLiteral("org.bluez.obex.Message1"))) return;
    // A new message the phone told us about (MNS): saved for the engine to read
    QString address;
    for (auto it = m_mapSession.cbegin(); it != m_mapSession.cend(); ++it)
        if (path.startsWith(it.value() + u'/')) address = it.key();
    if (address.isEmpty()) return;
    const QString file = m_run + QStringLiteral("/obex/msg-%1.bmsg").arg(++m_seq);
    QDBusMessage get = QDBusMessage::createMethodCall(kObex, path, QStringLiteral("org.bluez.obex.Message1"), QStringLiteral("Get"));
    get.setArguments({file, false});
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(get, 30000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, address, file](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty())
            m_transfers.insert(r.arguments().first().value<QDBusObjectPath>().path(), {{"address", address}, {"kind", "message"}, {"file", file}});
    });
}

void Obex::removed(const QDBusMessage &m)
{
    if (m.arguments().isEmpty()) return;
    const QString path = m.arguments().at(0).value<QDBusObjectPath>().path();
    if (m_sessions.contains(path)) {
        const QString address = m_sessions.take(path);
        if (m_mapSession.value(address) == path) { m_mapSession.remove(address); emit event(address, QStringLiteral("gone"), {}); }
    }
}

void Obex::props(const QString &iface, const QVariantMap &changed, const QStringList &, const QDBusMessage &m)
{
    if (iface != QLatin1String("org.bluez.obex.Transfer1") || !changed.contains(QStringLiteral("Status"))) return;
    const QString status = changed.value(QStringLiteral("Status")).toString();
    if (status != QLatin1String("complete") && status != QLatin1String("error")) return;
    const QJsonObject t = m_transfers.take(m.path());
    if (t.isEmpty()) return;
    const QString address = t.value(QLatin1String("address")).toString(), kind = t.value(QLatin1String("kind")).toString();
    const bool ok = status == QLatin1String("complete");
    if (kind == QLatin1String("push")) emit event(address, ok ? QStringLiteral("pushed") : QStringLiteral("failed"), {{"id", t.value(QLatin1String("id"))}});
    else if (ok && kind == QLatin1String("message")) emit event(address, QStringLiteral("message"), {{"file", t.value(QLatin1String("file"))}});
    else if (ok && kind == QLatin1String("names")) emit event(address, QStringLiteral("names"), {{"file", t.value(QLatin1String("file"))}});
    else QFile::remove(t.value(QLatin1String("file")).toString());
    if (kind == QLatin1String("names")) {
        // Done with the phone book until tomorrow
        QDBusMessage rm = QDBusMessage::createMethodCall(kObex, QStringLiteral("/org/bluez/obex"), QStringLiteral("org.bluez.obex.Client1"), QStringLiteral("RemoveSession"));
        rm.setArguments({QVariant::fromValue(QDBusObjectPath(t.value(QLatin1String("session")).toString()))});
        bus().asyncCall(rm);
        m_sessions.remove(t.value(QLatin1String("session")).toString());
    }
}

void Obex::push(const QString &address, const QString &file, const QString &id)
{
    const QString session = m_mapSession.value(address);
    if (session.isEmpty()) { emit event(address, QStringLiteral("failed"), {{"id", id}}); return; }
    QDBusMessage m = QDBusMessage::createMethodCall(kObex, session, QStringLiteral("org.bluez.obex.MessageAccess1"), QStringLiteral("PushMessage"));
    m.setArguments({file, QStringLiteral("telecom/msg/outbox"), QVariantMap{{QStringLiteral("Charset"), QStringLiteral("utf8")}}});
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(m, 30000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, address, id, file](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) { emit event(address, QStringLiteral("failed"), {{"id", id}}); return; }
        m_transfers.insert(r.arguments().first().value<QDBusObjectPath>().path(), {{"address", address}, {"kind", "push"}, {"id", id}, {"file", file}});
    });
}
}
