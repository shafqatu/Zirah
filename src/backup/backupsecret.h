#pragma once
// The backup password in the login keyring (the Secret Service, through
// libsecret): schema "org.zirah.Backup", one item per repository, keyed by
// its id. Only zirah-backup saves it, so the keyring's per-program rule lets
// the background backups (zirah-backup again) read it without asking, while
// the Control Panel reading it ("Show the password…") is asked about.
// Kept apart from backupcore: libsecret's GLib headers must come before Qt's.
#include <QByteArray>
#include <QString>

namespace zirah::backup
{
/** The password, or empty if there is none or the keyring said no (why: in plain words). Blocks: call off the GUI thread. */
QByteArray readPassword(const QString &repoId, QString *why = nullptr);
bool storePassword(const QString &repoId, const QString &label, const QByteArray &password, QString *why = nullptr);
void clearPassword(const QString &repoId);
}
