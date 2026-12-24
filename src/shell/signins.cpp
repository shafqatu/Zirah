#include "signins.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlEngine>

namespace
{
const QString kService = QStringLiteral("org.zirah.BoxDoors");
const QString kPath = QStringLiteral("/org/zirah/BoxDoors");
SignIns *s_instance = nullptr;

QDBusMessage call(const QString &method, const QVariantList &args = {})
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kService, method);
    m.setArguments(args);
    m.setAutoStartService(false);
    return m;
}
}

SignIns::SignIns(QObject *parent) : QObject(parent)
{
    s_instance = this;
    QDBusConnection bus = QDBusConnection::sessionBus();
    m_watcher.setConnection(bus);
    m_watcher.setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
    m_watcher.addWatchedService(kService);
    connect(&m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &owner) {
        if (owner.isEmpty()) setState({});
        else look();
    });
    bus.connect(kService, kPath, kService, QStringLiteral("Changed"), this, SLOT(look()));
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        m_now = QDateTime::currentMSecsSinceEpoch();
        emit nowChanged();
    });
    m_now = QDateTime::currentMSecsSinceEpoch();
    if (bus.interface() && bus.interface()->isServiceRegistered(kService)) look();
}

SignIns *SignIns::instance() { return s_instance; }

SignIns *SignIns::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) new SignIns;
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

QVariantMap SignIns::which() const
{
    for (const QVariant &c : m_cards)
        if (c.toMap().value("kind").toString() == QLatin1String("which")) return c.toMap();
    return {};
}

QString SignIns::title(const QString &box) const
{
    if (box == QLatin1String("debian-apps")) return tr("Debian apps");
    if (box == QLatin1String("fedora-apps")) return tr("Fedora apps");
    return box;
}

void SignIns::look()
{
    if (m_picture) return;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call(QStringLiteral("State")), 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        QDBusPendingReply<QString> r = *w;
        setState(r.isError() ? QString() : r.value());
    });
}

void SignIns::setState(const QString &json)
{
    const QJsonObject o = QJsonDocument::fromJson(json.toUtf8()).object();
    const QVariantList ports = o.value("ports").toVariant().toList(), cards = o.value("cards").toVariant().toList();
    if (ports == m_ports && cards == m_cards) return;
    m_ports = ports;
    m_cards = cards;
    m_now = QDateTime::currentMSecsSinceEpoch();
    if (m_ports.isEmpty()) m_tick.stop();
    else if (!m_tick.isActive()) m_tick.start();
    emit nowChanged();
    emit changed();
}

void SignIns::closePort(const QString &id)
{
    if (m_picture) return;
    QDBusConnection::sessionBus().asyncCall(call(QStringLiteral("ClosePort"), {id}), 5000);
}

void SignIns::answer(const QString &card, const QString &box)
{
    if (m_picture) {
        m_cards.clear();
        emit changed();
        return;
    }
    // Gone from here at once; the service says the rest
    QVariantList left;
    for (const QVariant &c : std::as_const(m_cards))
        if (c.toMap().value("id").toString() != card) left << c;
    m_cards = left;
    emit changed();
    QDBusConnection::sessionBus().asyncCall(call(QStringLiteral("Answer"), {card, box}), 5000);
}

void SignIns::picture(const QString &what)
{
    m_picture = true;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    m_ports.clear();
    m_cards.clear();
    if (what == QLatin1String("port"))
        m_ports << QVariantMap{{"id", "p1"}, {"box", "Work"}, {"letter", "U"}, {"hue", "#E95420"}, {"port", 53682}, {"host", "localhost"},
                               {"app", "tally"}, {"opened", now - 22000}, {"until", now - 22000 + 5 * 60 * 1000}, {"back", false}};
    if (what == QLatin1String("which"))
        m_cards << QVariantMap{{"id", "c1"}, {"kind", "which"}, {"shown", "quillmate://auth/done?code=•••••••"}, {"scheme", "quillmate"},
                               {"app", "Quillmate"}, {"reason", "none"},
                               {"boxes", QVariantList{QVariantMap{{"box", "debian-apps"}, {"app", "Quillmate"}, {"letter", "D"}, {"hue", "#BE123C"}, {"system", "Debian 13"}},
                                                      QVariantMap{{"box", "Work"}, {"app", "Quillmate"}, {"letter", "U"}, {"hue", "#E95420"}, {"system", "Ubuntu 26.04"}}}}};
    if (what == QLatin1String("sent"))
        m_cards << QVariantMap{{"id", "s1"}, {"kind", "sent"}, {"app", "Quillmate"}, {"box", "debian-apps"}, {"letter", "D"}, {"hue", "#BE123C"},
                               {"system", "Debian 13"}, {"scheme", "quillmate"}};
    m_now = now;
    if (!m_ports.isEmpty()) m_tick.start();
    emit nowChanged();
    emit changed();
}
