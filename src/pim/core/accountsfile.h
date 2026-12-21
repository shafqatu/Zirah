#pragma once
// One list of accounts for Mail, Calendar and Contacts (Control Panel ›
// Accounts): ~/.config/zirah/accounts.json. Passwords and sign-in tokens are
// never here; each program keeps its own in the keyring.
//
//   {"version": 2, "accounts": [{
//      "id": "k3j2m0q9zt",           the same id Mail used, so Mail's keyring items still match
//      "kind": "google" | "microsoft" | "icloud" | "fastmail" | "nextcloud" | "caldav"
//              | "mail" (mail only) | "webcal" (a calendar from a link) | "local" | "holidays",
//      "email": "alex@example.com", "label": "Google", "name": "Alex Morgan",
//      "mail":     {…Mail's own settings (src/mail/accounts.h)…, "on": true},
//      "calendar": {"on": true}, "contacts": {"on": true},
//      "dav":      {"server": "https://…", "username": "…", "calendars": "home URL",
//                   "contacts": "home URL", "pin": "sha256 of a home-made certificate"},
//      "webcal":   {"url": "https://…/term.ics"},
//      "holidays": {"country": "GB"}
//   }]}
//
// Moving Mail over: the first program that finds mail.json and no
// accounts.json writes accounts.json with each Mail account as it was (same
// id, same settings, the Mail part on). mail.json is left where it was, as a
// copy of the old list; nothing reads it again while accounts.json is there.
//
// Several programs change the file (Mail, the service, Control Panel), so
// every change re-reads it under a lock file and saves it in one go.
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

#include <functional>

namespace pim
{
QString accountsPath();
QString oldMailAccountsPath();

/** The accounts, moving Mail's old list over first if it's still the only one. */
QJsonArray readAccounts();

/**
 * Re-read the list under the lock, let `change` edit it (return false to
 * leave the file alone) and save it. False when it couldn't be saved.
 */
bool changeAccounts(const std::function<bool(QJsonArray &accounts)> &change);

QJsonObject findAccount(const QJsonArray &accounts, const QString &id);
QString newAccountId();

/** A kind for an address Mail knew only as "other": icloud, fastmail or mail. */
QString kindForMailAccount(const QJsonObject &mail);
/** "Google", "Microsoft 365", "iCloud", "Fastmail", the server's name… */
QString accountLabel(const QJsonObject &account);
}
