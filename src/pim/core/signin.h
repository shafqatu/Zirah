#pragma once
// Signing in to Google and Microsoft for calendars and contacts: the same
// registration as Mail's (/etc/zirah/mail-oauth.conf), asking only for the
// parts ticked (incremental), so ticking only Mail never asks for calendars.
//
//   Google      CalDAV and CardDAV: the "calendar" and "carddav" scopes (Google
//               calls them sensitive: its review of Zirah's registration)
//   Microsoft   Microsoft Graph: Calendars.ReadWrite and Contacts.ReadWrite
//
// Until Zirah has its own registrations (a pre-release item), the file has
// no client ids and these accounts say so plainly. Header only.
#include "../../mail/accounts.h"   // by its path: Control Panel has an accounts.h of its own

#include <QObject>
#include <QStringList>

namespace pim
{
inline mail::OAuthClient signInClient(const QString &kind, const QStringList &parts)
{
    mail::OAuthClient c = mail::oauthClient(kind);
    QStringList scopes;
    if (kind == "google") {
        if (parts.contains("mail")) scopes << QStringLiteral("https://mail.google.com/");
        if (parts.contains("calendar")) scopes << QStringLiteral("https://www.googleapis.com/auth/calendar");
        if (parts.contains("contacts")) scopes << QStringLiteral("https://www.googleapis.com/auth/carddav");
    } else if (kind == "microsoft") {
        scopes << QStringLiteral("offline_access");
        if (parts.contains("mail"))   // with OpenID's: the id_token names the account signed in (mail's net.h)
            scopes << QStringLiteral("openid") << QStringLiteral("profile") << QStringLiteral("email")
                   << QStringLiteral("https://outlook.office.com/IMAP.AccessAsUser.All") << QStringLiteral("https://outlook.office.com/SMTP.Send");
        // Graph's scopes can't be asked together with Outlook's in one token; calendars and contacts get their own sign-in
        else {
            if (parts.contains("calendar")) scopes << QStringLiteral("https://graph.microsoft.com/Calendars.ReadWrite");
            if (parts.contains("contacts")) scopes << QStringLiteral("https://graph.microsoft.com/Contacts.ReadWrite");
        }
    }
    if (!scopes.isEmpty()) c.scope = scopes.join(' ');
    return c;
}

/** Why a Google or Microsoft account can't sign in yet, in plain words. */
inline QString notRegisteredWords(const QString &kind)
{
    const QString who = kind == "microsoft" ? QStringLiteral("Microsoft") : QStringLiteral("Google");
    return QObject::tr("Signing in with %1 needs Zirah’s own registration with %1, which doesn’t exist yet (a pre-release item). "
                       "Until then %1 calendars and contacts can’t be added.").arg(who);
}
}
