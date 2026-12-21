#pragma once
// ScreenCast: an app asks to see the screen; the person picks one window or
// the whole screen on Zirah's card (or the app is always allowed and gets
// what it saw last time), and the app reads a PipeWire node fed from the
// capture plugin. Each session shares one source.
#include "portal.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>

namespace portal
{
class Request;
class Session;

class ScreenCastPortal : public QObject
{
    Q_OBJECT

  public:
    explicit ScreenCastPortal(PortalContext *ctx, QObject *parent = nullptr);
    void createSession(const QDBusMessage &call, const QString &handle, const QString &sessionPath, const QString &appId);
    void selectSources(const QDBusMessage &call, const QString &handle, const QString &sessionPath, const QVariantMap &options);
    void start(const QDBusMessage &call, const QString &handle, const QString &sessionPath, const QString &appId);

    /** Ends every running share (the top bar's Stop). */
    void stopAll();
    /** Who sees the screen now. */
    QStringList shares() const;

  private:
    void share(Session *session, Request *request, const AppInfo &app, const Source &source);
    /** The source a remembered target names, if it is still there. */
    static const Source *find(const QJsonObject &last, const QList<Source> &windows, const QList<Source> &screens);
    static QJsonObject describe(const Source &source);

    PortalContext *m_ctx;
    QHash<QString, QPointer<Session>> m_sessions;
};
}
