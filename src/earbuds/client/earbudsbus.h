#pragma once
// Calling the earbuds service (org.zirah.Earbuds, src/earbuds/service) from
// the shell and Control Panel › Bluetooth. One D-Bus method, Call(method, JSON
// arguments) → JSON; the service checks who calls. Header only.
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>

#include <functional>

namespace earbuds::bus
{
inline const QString kService = QStringLiteral("org.zirah.Earbuds");
inline const QString kPath = QStringLiteral("/org/zirah/Earbuds");
inline const QString kInterface = QStringLiteral("org.zirah.Earbuds1");

using Done = std::function<void(const QJsonValue &result, const QString &error)>;

inline QJsonValue parse(const QString &text)
{
    const QByteArray b = text.toUtf8();
    const QJsonDocument d = QJsonDocument::fromJson(b);
    if (d.isObject()) return d.object();
    if (d.isArray()) return d.array();
    return text == QLatin1String("true") ? QJsonValue(true) : text == QLatin1String("false") ? QJsonValue(false) : QJsonValue(text);
}

/** Call @method; @done gets the answer (or why not) later. Starts the service if needed. */
inline void call(QObject *ctx, const QString &method, const QJsonArray &args = {}, Done done = {})
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("Call"));
    m.setArguments({method, QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact))});
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 20000), ctx);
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
