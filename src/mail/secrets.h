#pragma once
// Where Mail keeps passwords and sign-in tokens: never in mail.json.
// Zirah's keyring, over its control socket (secrets_keyring.cpp; Mail isn't
// on the session bus), when the session has one; otherwise a private file
// (~/.local/share/zirah/mail/secrets.json, 0600 in a 0700 folder). One
// small interface, so either can be swapped.
#include <QByteArray>
#include <QString>

#include <memory>

namespace mail
{
class SecretStore
{
  public:
    virtual ~SecretStore() = default;
    virtual QString kind() const = 0;              // keyring or file
    /** Where secrets are kept, in words for account settings. */
    virtual QString description() const = 0;
    virtual bool write(const QString &account, const QString &key, const QByteArray &secret) = 0;
    virtual QByteArray read(const QString &account, const QString &key) = 0;
    virtual void removeAccount(const QString &account) = 0;

    /** The store in use here (chosen once). Safe to call from any thread. */
    static SecretStore &instance();
};

/** The keyring's control socket ($XDG_RUNTIME_DIR/zirah-keyring/control). */
QString keyringSocketPath();
/** The session has Zirah's keyring (its socket is there). */
bool keyringAvailable();
std::unique_ptr<SecretStore> makeFileSecretStore(const QString &path);
std::unique_ptr<SecretStore> makeKeyringSecretStore();
QString defaultSecretsFile();
}
