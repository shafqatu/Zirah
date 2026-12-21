// The Secret Service side of Zirah Backup, through libsecret. In its own
// file: GLib's headers must come before Qt's (Qt defines "signals").
#include <libsecret/secret.h>

#include "backupsecret.h"

#include <QCoreApplication>

namespace zirah::backup
{
namespace
{
const SecretSchema *schema()
{
    static const SecretSchema s = {
        "org.zirah.Backup", SECRET_SCHEMA_NONE,
        {{"repo", SECRET_SCHEMA_ATTRIBUTE_STRING}, {nullptr, SECRET_SCHEMA_ATTRIBUTE_STRING}},
        0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    return &s;
}

QString tr(const char *text) { return QCoreApplication::translate("Backup", text); }

// GLib's message, then free the error
QString take(GError *error)
{
    if (!error) return {};
    const QString message = QString::fromUtf8(error->message);
    g_error_free(error);
    return message;
}
}

QByteArray readPassword(const QString &repoId, QString *why)
{
    if (repoId.isEmpty()) {
        if (why) *why = tr("Backups aren’t set up yet.");
        return {};
    }
    GError *error = nullptr;
    const QByteArray id = repoId.toUtf8();
    gchar *value = secret_password_lookup_sync(schema(), nullptr, &error, "repo", id.constData(), nullptr);
    const QString problem = take(error);
    if (!value) {
        if (why) *why = problem.isEmpty() ? tr("The backup password isn’t in your keyring, so Zirah can’t open the backup. Type it in again to go on.")
                                          : tr("The keyring couldn’t be asked for the backup password: %1").arg(problem);
        return {};
    }
    QByteArray out(value);
    secret_password_free(value);   // wipes it
    return out;
}

bool storePassword(const QString &repoId, const QString &label, const QByteArray &password, QString *why)
{
    GError *error = nullptr;
    const QByteArray id = repoId.toUtf8();
    const QByteArray name = label.toUtf8();
    const gboolean ok = secret_password_store_sync(schema(), SECRET_COLLECTION_DEFAULT, name.constData(), password.constData(),
                                                   nullptr, &error, "repo", id.constData(), nullptr);
    const QString problem = take(error);
    if (!ok && why) *why = problem.isEmpty() ? tr("The keyring didn’t keep the backup password.")
                                             : tr("The keyring didn’t keep the backup password: %1").arg(problem);
    return ok;
}

void clearPassword(const QString &repoId)
{
    GError *error = nullptr;
    const QByteArray id = repoId.toUtf8();
    secret_password_clear_sync(schema(), nullptr, &error, "repo", id.constData(), nullptr);
    take(error);
}
}
