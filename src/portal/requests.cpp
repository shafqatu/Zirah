#include "requests.h"
#include "dbustypes.h"
#include "sharestream.h"

namespace portal
{
Request::Request(const QDBusConnection &bus, const QString &path, const QDBusMessage &call, QObject *parent)
    : QObject(parent), m_bus(bus), m_path(path), m_call(call)
{
    m_call.setDelayedReply(true);
    new RequestAdaptor(this);
    m_exported = m_bus.registerObject(m_path, this, QDBusConnection::ExportAdaptors);
    if (!m_exported) qWarning("xdg-desktop-portal-zirah: can't export request %s", qPrintable(m_path));
}

Request::~Request()
{
    if (m_exported) m_bus.unregisterObject(m_path);
}

void Request::reply(uint response, const QVariantMap &results)
{
    if (m_answered) return;
    m_answered = true;
    m_bus.send(m_call.createReply({QVariant::fromValue(response), QVariant::fromValue(results)}));
    if (m_exported) {
        m_bus.unregisterObject(m_path);
        m_exported = false;
    }
    deleteLater();
}

void Request::close()
{
    if (m_answered) return;
    reply(Failed);
    emit closed();
}

Session::Session(const QDBusConnection &bus, const QString &path, const QString &appId, QObject *parent)
    : QObject(parent), m_bus(bus), m_path(path), m_appId(appId)
{
    new SessionAdaptor(this);
    m_exported = m_bus.registerObject(m_path, this, QDBusConnection::ExportAdaptors);
    if (!m_exported) qWarning("xdg-desktop-portal-zirah: can't export session %s", qPrintable(m_path));
}

Session::~Session()
{
    if (m_exported) m_bus.unregisterObject(m_path);
}

void Session::close(bool notify)
{
    if (m_closed) return;
    m_closed = true;
    emit closing(this);          // the owner cancels the question and forgets us
    if (starting) {
        starting->reply(Failed);
        starting = nullptr;
    }
    if (share) {
        share->stop();
        share->deleteLater();
        share = nullptr;
    }
    // Sent as a message of its own: QtDBus relays an adaptor's signals from its
    // own thread, by which time the object below is already off the bus
    if (notify && m_exported)
        m_bus.send(QDBusMessage::createSignal(m_path, QStringLiteral("org.freedesktop.impl.portal.Session"), QStringLiteral("Closed")));
    if (m_exported) {
        m_bus.unregisterObject(m_path);
        m_exported = false;
    }
    deleteLater();
}

SessionAdaptor::SessionAdaptor(Session *parent) : QDBusAbstractAdaptor(parent), m_session(parent) {}

void SessionAdaptor::Close()
{
    // The portal closed it: it knows, so no Closed back
    m_session->close(false);
}
}
