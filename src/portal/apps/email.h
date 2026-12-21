#pragma once
// org.freedesktop.impl.portal.Email: "Send by email" from store apps opens
// Zirah Mail's New message (canvas board PrintEmail) with what the app
// passes: addresses, subject, text and files. Nothing is sent until the
// person presses Send there.
//
// The files are copied into Mail's own folder (~/.local/share/zirah/mail/
// from-apps/<id>/), which Mail's walls let it read, with a small note of the
// rest (request.json: the app, To, Cc, Bcc, subject, text). Mail is started
// through zirah-open with mailto:?x-zirah-compose=<id>, the way Zirah's
// apps start one another; the id is random and only names a note this
// backend wrote. Mail shows which app started the message, always shows a
// hidden copy (Bcc) the app added, with Remove, and with no account keeps
// the message in Drafts beside an Add account card.
#include "appsportal.h"

#include <QObject>
#include <QVariantMap>

namespace portal
{
class EmailPortal : public QObject
{
    Q_OBJECT

  public:
    explicit EmailPortal(AppsContext *ctx, QObject *parent = nullptr);
    void compose(const QDBusMessage &call, const QString &handle, const QString &appId, const QVariantMap &options);

    /**
     * Writes the note and copies the files for Mail; returns the id, or "" with *why. Also used by
     * --demo email (a made-up app and files).
     */
    static QString prepare(const QString &appId, const QString &appName, const QString &appIcon, const QVariantMap &options, QString *why);
    /** Starts Mail on that message (through zirah-open); "" or why not. */
    static QString startMail(const QString &id, const QString &activationToken);

  private:
    AppsContext *m_ctx;
};
}
