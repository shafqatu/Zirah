#include "discovery.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

namespace
{
const QString kAvahi = QStringLiteral("org.freedesktop.Avahi");
const QString kServer = QStringLiteral("org.freedesktop.Avahi.Server");
const QString kBrowser = QStringLiteral("org.freedesktop.Avahi.ServiceBrowser");
constexpr int kIfUnspec = -1;
constexpr int kProtoInet = 0;   // IPv4: the TV must fetch from us, and link-local IPv6 needs scopes everywhere
const QStringList kTypes{QStringLiteral("_googlecast._tcp"), QStringLiteral("_display._tcp")};

QDBusConnection bus() { return QDBusConnection::systemBus(); }
}

Discovery::Discovery(QObject *parent)
    : QObject(parent)
{
    // Avahi restarting (or starting by activation after we asked): browse again
    auto *watcher = new QDBusServiceWatcher(kAvahi, bus(), QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, &Discovery::onAvahiOwner);
}

void Discovery::setActive(bool on)
{
    if (on == m_active) return;
    m_active = on;
    if (on) startBrowsers();
    else stopBrowsers();
}

const Screen *Discovery::screen(const QString &id) const
{
    auto it = m_screens.constFind(id);
    return it == m_screens.cend() ? nullptr : &*it;
}

void Discovery::addManual(const Screen &s)
{
    m_screens.insert(s.id, s);
    emit changed();
}

void Discovery::removeManual(const QString &id)
{
    if (m_screens.remove(id)) emit changed();
}

void Discovery::onAvahiOwner(const QString &, const QString &, const QString &newOwner)
{
    m_browsers.clear();
    if (m_active && !newOwner.isEmpty()) startBrowsers();
}

void Discovery::startBrowsers()
{
    if (!m_browsers.isEmpty()) return;
    // Listen first, on every browser path: Avahi 0.8 (Debian 13) has no
    // ServiceBrowserPrepare, and ServiceBrowserNew's first ItemNew can come
    // before its reply. Items are told apart by their type, not the path.
    if (!m_subscribed) {
        m_subscribed = bus().connect(kAvahi, QString(), kBrowser, QStringLiteral("ItemNew"), this,
                                     SLOT(onItemNew(int, int, QString, QString, QString, uint)))
                       && bus().connect(kAvahi, QString(), kBrowser, QStringLiteral("ItemRemove"), this,
                                        SLOT(onItemRemove(int, int, QString, QString, QString, uint)));
    }
    for (const QString &type : kTypes) {
        QDBusMessage call = QDBusMessage::createMethodCall(kAvahi, QStringLiteral("/"), kServer, QStringLiteral("ServiceBrowserNew"));
        call << kIfUnspec << kProtoInet << type << QString() << uint(0);
        auto *w = new QDBusPendingCallWatcher(bus().asyncCall(call), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, type](QDBusPendingCallWatcher *w) {
            w->deleteLater();
            QDBusPendingReply<QDBusObjectPath> reply = *w;
            if (reply.isError()) {
                qWarning("cast: Avahi can't browse %s: %s", qPrintable(type), qPrintable(reply.error().message()));
                return;
            }
            m_browsers.append(reply.value());
            if (!m_active) stopBrowsers();
        });
    }
}

void Discovery::stopBrowsers()
{
    for (const QDBusObjectPath &p : std::as_const(m_browsers))
        bus().asyncCall(QDBusMessage::createMethodCall(kAvahi, p.path(), kBrowser, QStringLiteral("Free")));
    m_browsers.clear();
}

void Discovery::onItemNew(int interface, int protocol, const QString &name, const QString &type, const QString &domain, uint)
{
    if (!m_active || !kTypes.contains(type)) return;   // another program's browser, or after we stopped
    resolve(interface, protocol, name, type, domain);
}

void Discovery::onItemRemove(int, int, const QString &name, const QString &type, const QString &, uint)
{
    const QString id = m_byService.take(type + QLatin1Char('|') + name);
    if (!id.isEmpty() && m_screens.remove(id)) emit changed();
}

void Discovery::resolve(int interface, int protocol, const QString &name, const QString &type, const QString &domain)
{
    QDBusMessage call = QDBusMessage::createMethodCall(kAvahi, QStringLiteral("/"), kServer, QStringLiteral("ResolveService"));
    call << interface << protocol << name << type << domain << kProtoInet << uint(0);
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(call, 8000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, name, type](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage reply = w->reply();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() < 11) return;
        const QList<QVariant> a = reply.arguments();
        // (i interface, i protocol, s name, s type, s domain, s host, i aprotocol, s address, q port, aay txt, u flags)
        Screen s;
        s.interfaceIndex = a.at(0).toInt();
        s.address = QHostAddress(a.at(7).toString());
        s.port = quint16(a.at(8).toUInt());
        QList<QByteArray> records;
        const QDBusArgument arg = a.at(9).value<QDBusArgument>();
        arg >> records;
        const QHash<QString, QString> t = txt(records);
        if (s.address.isNull() || s.port == 0) return;

        if (type == QLatin1String("_googlecast._tcp")) {
            s.kind = QStringLiteral("googlecast");
            s.id = t.value(QStringLiteral("id"));
            s.name = t.value(QStringLiteral("fn"), name);
            s.model = t.value(QStringLiteral("md"));
            s.status = t.value(QStringLiteral("rs"));
            const int ca = t.value(QStringLiteral("ca")).toInt();
            s.video = (ca & 1) != 0;
            s.group = (ca & 32) != 0 || s.model == QLatin1String("Google Cast Group");
        } else {
            // MS-MICE: the display's TXT carries its container id; the name is the instance
            s.kind = QStringLiteral("mice");
            s.id = t.value(QStringLiteral("container_id"));
            s.name = name;
            s.model = QStringLiteral("Miracast over the network");
        }
        if (s.id.isEmpty()) s.id = type + QLatin1Char(':') + name;
        s.id = s.kind + QLatin1Char(':') + s.id;
        const QString key = type + QLatin1Char('|') + name;
        m_byService.insert(key, s.id);
        m_screens.insert(s.id, s);
        emit changed();
    });
}

QHash<QString, QString> Discovery::txt(const QList<QByteArray> &records)
{
    QHash<QString, QString> out;
    for (const QByteArray &r : records) {
        const qsizetype eq = r.indexOf('=');
        if (eq <= 0) continue;
        out.insert(QString::fromUtf8(r.left(eq)).toLower(), QString::fromUtf8(r.mid(eq + 1)));
    }
    return out;
}
