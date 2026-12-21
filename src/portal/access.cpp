#include "access.h"
#include "dbustypes.h"
#include "requests.h"

#include <QPointer>

namespace portal
{
AccessPortal::AccessPortal(PortalContext *ctx, QObject *parent) : QObject(parent), m_ctx(ctx) {}

void AccessPortal::accessDialog(const QDBusMessage &call, const QString &handle, const QString &appId, const QString &title,
                                const QString &subtitle, const QString &body, const QVariantMap &options)
{
    if (!acceptCall(*m_ctx, call)) return;
    auto *request = new Request(m_ctx->bus, handle, call, this);
    if (!m_ctx->asker) {
        request->reply(Failed);
        return;
    }
    Question q;
    q.kind = Question::Access;
    q.app = identifyApp(appId, handle, m_ctx->bus);
    q.title = title;
    q.subtitle = subtitle;
    q.body = body;
    q.icon = options.value(QStringLiteral("icon")).toString();
    q.denyLabel = options.value(QStringLiteral("deny_label")).toString();
    q.grantLabel = options.value(QStringLiteral("grant_label")).toString();
    const QVariant choices = options.value(QStringLiteral("choices"));
    if (choices.canConvert<QDBusArgument>()) q.choices = qdbus_cast<Choices>(choices);
    // The camera portal's question (a Store app), in Zirah Camera's words (canvas
    // board "Camera for other apps"): the portal keeps the answer, and WirePlumber
    // shows the app the cameras only once it's yes
    if (q.icon.startsWith(QLatin1String("camera")) || title.contains(QLatin1String("Camera"), Qt::CaseInsensitive)) {
        const QString who = q.app.name.isEmpty() ? tr("An app") : q.app.name;
        q.title = tr("%1 wants to use the camera").arg(who);
        q.subtitle = tr("Through the camera portal: it gets the picture and nothing else");
        q.body = tr("While it's on, the top bar's green light names %1. Change this later in Control Panel › Privacy › Camera.").arg(who);
        q.grantLabel = tr("Allow");
        q.denyLabel = tr("Don't allow");
    }

    QPointer<Request> req(request);
    const int id = m_ctx->asker->ask(q, [req, q](const Answer &a) {
        if (!req || req->answered()) return;
        if (!a.share) {
            req->reply(Cancelled);
            return;
        }
        // Every choice is answered, with what was picked or what it started as
        StringPairs picked;
        for (const Choice &c : q.choices)
            picked.append({c.id, a.choices.value(c.id, c.initial).toString()});
        QVariantMap results;
        if (!picked.isEmpty()) results.insert(QStringLiteral("choices"), QVariant::fromValue(picked));
        req->reply(Success, results);
    });
    connect(request, &Request::closed, this, [this, id] { m_ctx->asker->cancel(id); });
}
}
