#pragma once
// Calling Zirah Phone's service (org.zirah.Phone, src/phone/bridge) from
// Zirah's own programs: the Phone window, Control Panel › Phones and the
// shell. One D-Bus method, Call(method, JSON arguments) → JSON; the bridge
// checks who calls. Header only.
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QPointer>

#include <functional>

namespace phone::bus
{
inline const QString kService = QStringLiteral("org.zirah.Phone");
inline const QString kPath = QStringLiteral("/org/zirah/Phone");
inline const QString kInterface = QStringLiteral("org.zirah.Phone1");

using Done = std::function<void(const QJsonValue &result, const QString &error)>;

inline QJsonValue parse(const QString &text)
{
    if (text.isEmpty()) return {};
    const QByteArray b = text.toUtf8();
    if (b.startsWith('{') || b.startsWith('[')) {
        const QJsonDocument d = QJsonDocument::fromJson(b);
        if (d.isObject()) return d.object();
        if (d.isArray()) return d.array();
    }
    return text;
}

/** Call @method; @done gets the answer (or why not) later. Starts the service if needed. */
inline void call(QObject *ctx, const QString &method, const QJsonArray &args = {}, Done done = {})
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("Call"));
    m.setArguments({method, QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact))});
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 40000), ctx);
    QObject::connect(w, &QDBusPendingCallWatcher::finished, ctx, [w, done] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (!done) return;
        if (r.type() != QDBusMessage::ReplyMessage) done({}, r.errorMessage().isEmpty() ? r.errorName() : r.errorMessage());
        else done(r.arguments().isEmpty() ? QJsonValue() : parse(r.arguments().first().toString()), QString());
    });
}

/** The service runs now (without starting it). */
inline bool running()
{
    QDBusConnectionInterface *i = QDBusConnection::sessionBus().interface();
    return i && i->isServiceRegistered(kService).value();
}
}
