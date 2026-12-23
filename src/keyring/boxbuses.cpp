#include "boxbuses.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QRegularExpression>
#include <QTimer>

#include <sys/stat.h>
#include <unistd.h>

namespace keyring
{
namespace
{
const QString kSecrets = QStringLiteral("org.freedesktop.secrets");

bool plainBoxName(const QString &n)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_.-]{0,100}$"));
    return re.match(n).hasMatch();
}
}

BoxCompartments::BoxCompartments(Broker &broker, QObject *parent) : QObject(parent), m_broker(broker) {}

BoxCompartments::~BoxCompartments()
{
    while (!m_open.empty()) close(m_open.begin()->first);
}

bool BoxCompartments::plainAddress(const QString &box, const QString &address, uint uid, QString *socketPath)
{
    if (!plainBoxName(box)) return false;
    const QString prefix = QStringLiteral("unix:path=/run/user/%1/zirah-box-doors/").arg(uid);
    if (!address.startsWith(prefix) || !address.endsWith(QLatin1String("/bus"))) return false;
    // <box>.<the box's first process>
    const QString folder = address.mid(prefix.size()).chopped(4);
    static const QRegularExpression re(QStringLiteral("^([A-Za-z0-9][A-Za-z0-9_.-]{0,100})\\.([0-9]{1,10})$"));
    const QRegularExpressionMatch m = re.match(folder);
    if (!m.hasMatch() || m.captured(1) != box) return false;
    if (socketPath) *socketPath = address.mid(QStringLiteral("unix:path=").size());
    return true;
}

bool BoxCompartments::open(const QString &box, const QString &address, QString *why)
{
    QString socket;
    if (!plainAddress(box, address, ::getuid(), &socket)) {
        *why = QStringLiteral("not a Linux box’s bus");
        return false;
    }
    struct stat st;
    if (::lstat(socket.toLocal8Bit().constData(), &st) != 0 || !S_ISSOCK(st.st_mode) || st.st_uid != ::getuid()) {
        *why = QStringLiteral("the box’s bus isn’t there");
        return false;
    }
    close(box);
    const QString name = QStringLiteral("zirah-box-keyring-%1").arg(m_next++);
    QDBusConnection bus = QDBusConnection::connectToBus(address, name);
    if (!bus.isConnected()) {
        *why = bus.lastError().message();
        QDBusConnection::disconnectFromBus(name);
        return false;
    }
    auto service = std::make_unique<SecretService>(m_broker, bus, box);
    if (!service->registerObject() || !bus.registerService(kSecrets)) {
        *why = QStringLiteral("another program answers there already");
        service.reset();
        QDBusConnection::disconnectFromBus(name);
        return false;
    }
    // (its keyring is there from the start, while the login keyring is open)
    m_broker.keyring().openBoxCollection(box);
    // When the box stops its bus goes, and the box's keyring with it (zirah-box-doors
    // also says so: CloseBoxBus). Later, not inside the call that tells it.
    auto watch = std::make_unique<BoxBusWatch>([this, name] { QTimer::singleShot(0, this, [this, name] { gone(name); }); });
    bus.connect(QString(), QStringLiteral("/org/freedesktop/DBus/Local"), QStringLiteral("org.freedesktop.DBus.Local"),
                QStringLiteral("Disconnected"), watch.get(), SLOT(disconnected()));
    m_open[box] = Compartment{name, std::move(service), std::move(watch)};
    return true;
}

void BoxCompartments::close(const QString &box)
{
    auto it = m_open.find(box);
    if (it == m_open.end()) return;
    const QString name = it->second.connection;
    QDBusConnection bus(name);
    if (bus.isConnected()) {
        bus.unregisterService(kSecrets);
        bus.unregisterObject(SecretService::kRoot, QDBusConnection::UnregisterTree);
    }
    it->second.service.reset();
    m_open.erase(it);
    QDBusConnection::disconnectFromBus(name);
}

void BoxCompartments::gone(const QString &connection)
{
    for (auto it = m_open.begin(); it != m_open.end(); ++it)
        if (it->second.connection == connection) {
            close(it->first);
            return;
        }
}
}
