#include "screencast.h"
#include "dbustypes.h"
#include "requests.h"
#include "rules.h"
#include "sharestream.h"

#include <QDBusServiceWatcher>

namespace portal
{
ScreenCastPortal::ScreenCastPortal(PortalContext *ctx, QObject *parent) : QObject(parent), m_ctx(ctx)
{
    // If xdg-desktop-portal goes away it can't close what it opened: stop sharing
    auto *watcher = new QDBusServiceWatcher(QStringLiteral("org.freedesktop.portal.Desktop"), m_ctx->bus,
                                            QDBusServiceWatcher::WatchForUnregistration, this);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
        const auto sessions = m_sessions.values();
        for (const QPointer<Session> &s : sessions)
            if (s) s->close(true);
    });
}

void ScreenCastPortal::createSession(const QDBusMessage &call, const QString &handle, const QString &sessionPath, const QString &appId)
{
    if (!acceptCall(*m_ctx, call)) return;
    auto *request = new Request(m_ctx->bus, handle, call, this);
    if (m_sessions.value(sessionPath)) {
        request->reply(Failed);
        return;
    }
    auto *session = new Session(m_ctx->bus, sessionPath, appId, this);
    if (!session->exported()) {
        delete session;
        request->reply(Failed);
        return;
    }
    m_sessions.insert(sessionPath, session);
    connect(session, &Session::closing, this, [this](Session *s) {
        if (s->askId >= 0 && m_ctx->asker) m_ctx->asker->cancel(s->askId);
        s->askId = -1;
        m_sessions.remove(s->path());
    });
    request->reply(Success, {{QStringLiteral("session_id"), sessionPath}});
}

void ScreenCastPortal::selectSources(const QDBusMessage &call, const QString &handle, const QString &sessionPath,
                                     const QVariantMap &options)
{
    if (!acceptCall(*m_ctx, call)) return;
    auto *request = new Request(m_ctx->bus, handle, call, this);
    Session *s = m_sessions.value(sessionPath);
    if (!s || s->started || s->askId >= 0) {
        request->reply(Failed);
        return;
    }
    s->types = options.value(QStringLiteral("types"), uint(Monitor)).toUInt() & (Monitor | Window);
    s->multiple = options.value(QStringLiteral("multiple")).toBool();
    s->cursorMode = options.value(QStringLiteral("cursor_mode"), uint(CursorHidden)).toUInt();
    s->persistMode = options.value(QStringLiteral("persist_mode"), 0u).toUInt();
    // Only virtual screens asked for (which Zirah doesn't make), or a cursor mode not offered
    if (s->types == 0 || (s->cursorMode != CursorHidden && s->cursorMode != CursorEmbedded)) {
        request->reply(Failed);
        return;
    }
    s->restored.clear();
    const QVariant restore = options.value(QStringLiteral("restore_data"));
    if (restore.isValid() && restore.canConvert<QDBusArgument>()) {
        const RestoreData data = qdbus_cast<RestoreData>(restore);
        if (data.vendor == QLatin1String("Zirah") && data.version == 1) {
            const QVariant inner = data.data.variant();
            s->restored = inner.canConvert<QDBusArgument>() ? qdbus_cast<QVariantMap>(inner) : inner.toMap();
        }
    }
    s->sourcesSelected = true;
    request->reply(Success);
}

void ScreenCastPortal::start(const QDBusMessage &call, const QString &handle, const QString &sessionPath, const QString &appId)
{
    if (!acceptCall(*m_ctx, call)) return;
    auto *request = new Request(m_ctx->bus, handle, call, this);
    Session *s = m_sessions.value(sessionPath);
    if (!s || s->started || s->askId >= 0 || s->starting || !m_ctx->asker || !m_ctx->sources) {
        request->reply(Failed);
        return;
    }
    const AppInfo app = identifyApp(appId.isEmpty() ? s->appId() : appId, handle, m_ctx->bus);
    s->label = app.name.isEmpty() ? tr("An app") : app.name;

    const QList<Source> windows = (s->types & Window) ? offered(m_ctx->sources->windows()) : QList<Source>();
    const QList<Source> screens = (s->types & Monitor) ? m_ctx->sources->screens() : QList<Source>();

    // What it saw last: what the app kept for itself (restore data), else what we noted
    const QJsonObject history = Rules::history(app.key);
    const QJsonObject last = s->restored.isEmpty() ? history.value(QStringLiteral("last")).toObject()
                                                   : QJsonObject::fromVariantMap(s->restored);
    const Source *remembered = find(last, windows, screens);
    // "Always allow" holds for the program that was allowed, and only while
    // what it saw is still there; otherwise the card asks again
    const bool allowed = Rules::rule(app.key) == QLatin1String("allow") && !app.exe.isEmpty()
                         && history.value(QStringLiteral("exe")).toString() == app.exe;
    if (allowed && remembered) {
        share(s, request, app, *remembered);
        return;
    }

    Question q;
    q.kind = Question::ScreenCast;
    q.app = app;
    q.offerWindows = s->types & Window;
    q.offerScreens = s->types & Monitor;
    q.windows = windows;
    q.screens = screens;
    q.rule = Rules::rule(app.key);
    if (remembered) {
        q.preselect = remembered->key;
    } else if (q.offerWindows && !windows.isEmpty()) {
        // Not the asking app's own window (it is usually the one in front)
        const Source *pick = nullptr;
        for (const Source &w : windows)
            if (w.pid != app.pid || app.pid == 0) {
                if (!pick || w.focused) pick = &w;
                if (w.focused) break;
            }
        q.preselect = (pick ? pick : &windows.first())->key;
    } else if (!screens.isEmpty()) {
        q.preselect = screens.first().key;
    }

    s->starting = request;
    QPointer<Session> ses(s);
    connect(request, &Request::closed, s, [this, ses] {
        // The app gave up while the card was up
        if (!ses) return;
        if (ses->askId >= 0) m_ctx->asker->cancel(ses->askId);
        ses->askId = -1;
        ses->starting = nullptr;
    });
    s->askId = m_ctx->asker->ask(q, [this, ses, app, windows, screens](const Answer &a) {
        if (!ses || !ses->starting) return;
        ses->askId = -1;
        Request *req = ses->starting;
        if (!a.share) {
            ses->starting = nullptr;
            req->reply(Cancelled);
            return;
        }
        const Source *chosen = nullptr;
        for (const QList<Source> *list : {&windows, &screens})
            for (const Source &src : *list)
                if (src.key == a.key) chosen = &src;
        if (!chosen) {
            ses->starting = nullptr;
            req->reply(Failed);
            return;
        }
        Rules::setRule(app.key, a.rule);
        share(ses, req, app, *chosen);
    });
}

void ScreenCastPortal::share(Session *s, Request *request, const AppInfo &app, const Source &source)
{
    s->starting = request;
    const bool screen = source.target.kind == Target::Output;
    const int flags = s->cursorMode == CursorEmbedded ? GrabCursor : 0;
    const QString description = screen ? tr("Screen shared with %1").arg(s->label) : tr("Window shared with %1").arg(s->label);
    auto *stream = new ShareStream(m_ctx->grabbers, source.target, flags, s->label, description, s);
    s->share = stream;
    QPointer<Session> ses(s);
    connect(stream, &ShareStream::ready, s, [ses, stream, app, source, screen](quint32 node) {
        if (!ses || !ses->starting) return;
        Stream st;
        st.nodeId = node;
        // Sizes are in the compositor's (logical) units; a screen also says where it is
        const QRect where = screen ? source.logical : stream->logical();
        st.properties.insert(QStringLiteral("size"), QVariant::fromValue(IntPair{where.width(), where.height()}));
        if (screen) st.properties.insert(QStringLiteral("position"), QVariant::fromValue(IntPair{where.x(), where.y()}));
        st.properties.insert(QStringLiteral("source_type"), uint(screen ? Monitor : Window));
        QVariantMap results{{QStringLiteral("streams"), QVariant::fromValue(Streams{st})}};
        const QJsonObject target = describe(source);
        if (ses->persistMode > 0)
            results.insert(QStringLiteral("restore_data"),
                           QVariant::fromValue(RestoreData{QStringLiteral("Zirah"), 1, QDBusVariant(target.toVariantMap())}));
        Rules::remember(app.key, app.name, app.icon, app.exe, screen ? QStringLiteral("screen") : QStringLiteral("window"), target);
        ses->started = true;
        Request *req = ses->starting;
        ses->starting = nullptr;
        req->reply(Success, results);
    });
    connect(stream, &ShareStream::failed, s, [ses](const QString &why) {
        qWarning("xdg-desktop-portal-zirah: can't share: %s", qPrintable(why));
        if (!ses) return;
        if (ses->share) {
            ses->share->stop();
            ses->share->deleteLater();
            ses->share = nullptr;
        }
        // xdg-desktop-portal closes the session after a failed Start
        if (Request *req = ses->starting) {
            ses->starting = nullptr;
            req->reply(Failed);
        }
    });
    connect(stream, &ShareStream::ended, s, [ses](const QString &why) {
        qInfo("xdg-desktop-portal-zirah: share with %s ended: %s", ses ? qPrintable(ses->label) : "?", qPrintable(why));
        if (ses) ses->close(true);
    });
    stream->start();
}

void ScreenCastPortal::stopAll()
{
    const auto sessions = m_sessions.values();
    for (const QPointer<Session> &s : sessions)
        if (s && (s->started || s->share)) s->close(true);
}

QStringList ScreenCastPortal::shares() const
{
    QStringList out;
    for (const QPointer<Session> &s : m_sessions)
        if (s && s->started) out << s->label;
    return out;
}

const Source *ScreenCastPortal::find(const QJsonObject &last, const QList<Source> &windows, const QList<Source> &screens)
{
    const QString kind = last.value(QStringLiteral("kind")).toString();
    if (kind == QLatin1String("screen")) {
        for (const Source &s : screens)
            if (s.target.output == last.value(QStringLiteral("output")).toString()) return &s;
        return nullptr;
    }
    if (kind != QLatin1String("window")) return nullptr;
    // Window ids don't survive a restart: the same app's window with the same
    // title, or its only window
    const QString appId = last.value(QStringLiteral("appId")).toString();
    const QString title = last.value(QStringLiteral("title")).toString();
    const Source *only = nullptr;
    int count = 0;
    for (const Source &w : windows) {
        if (w.appId != appId) continue;
        if (w.title == title) return &w;
        only = &w;
        ++count;
    }
    return count == 1 ? only : nullptr;
}

QJsonObject ScreenCastPortal::describe(const Source &source)
{
    if (source.target.kind == Target::Output)
        return {{QStringLiteral("kind"), QStringLiteral("screen")}, {QStringLiteral("output"), source.target.output}};
    return {{QStringLiteral("kind"), QStringLiteral("window")}, {QStringLiteral("appId"), source.appId},
            {QStringLiteral("title"), source.title}};
}
}
