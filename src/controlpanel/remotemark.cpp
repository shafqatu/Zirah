#include "remotemark.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QJsonDocument>
#include <QJsonObject>

namespace
{
const QString kPath = QStringLiteral("/org/zirah/Security");
const QString kInterface = QStringLiteral("org.zirah.Security1");
}

RemoteMark::RemoteMark(QObject *parent) : QObject(parent)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(300);
    connect(&m_soon, &QTimer::timeout, this, &RemoteMark::ask);
    // (no service name: naming org.zirah.Security would ask the bus for its
    // owner and wait; a Changed from anyone else only asks again)
    QDBusConnection::systemBus().connect(QString(), kPath, kInterface, QStringLiteral("Changed"), this, SLOT(serviceChanged()));
    QTimer::singleShot(0, this, &RemoteMark::ask);
}

void RemoteMark::serviceChanged()
{
    if (!m_soon.isActive()) m_soon.start();
}

void RemoteMark::ask()
{
    if (m_asking) {
        m_again = true;
        return;
    }
    m_asking = true;
    const QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Security"), kPath, kInterface, QStringLiteral("Status"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        m_asking = false;
        const QDBusMessage r = w->reply();
        // No answer: the mark stays as it was (off at start)
        if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
            const QJsonObject remote = QJsonDocument::fromJson(r.arguments().first().toString().toUtf8()).object().value(QLatin1String("remote")).toObject();
            const bool on = remote.value(QLatin1String("login")).toObject().value(QLatin1String("on")).toBool()
                            || remote.value(QLatin1String("desktop")).toObject().value(QLatin1String("on")).toBool();
            if (on != m_on) {
                m_on = on;
                emit changed();
            }
        }
        if (m_again) {
            m_again = false;
            ask();
        }
    });
}
