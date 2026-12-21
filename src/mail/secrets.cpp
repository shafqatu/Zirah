#include "secrets.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QObject>
#include <QStandardPaths>

#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace mail
{
namespace
{
class FileSecretStore : public SecretStore
{
  public:
    explicit FileSecretStore(const QString &path) : m_path(path) {}
    QString kind() const override { return QStringLiteral("file"); }
    QString description() const override
    {
        QString shown = m_path;
        if (shown.startsWith(QDir::homePath() + "/")) shown = "~" + shown.mid(QDir::homePath().size());
        return QObject::tr("A private file only you can read (%1). No keyring is running, so this is the fallback.").arg(shown);
    }
    bool write(const QString &account, const QString &key, const QByteArray &secret) override
    {
        QMutexLocker lock(&m_mutex);
        QJsonObject all = load();
        QJsonObject acc = all.value(account).toObject();
        acc.insert(key, QString::fromLatin1(secret.toBase64()));
        all.insert(account, acc);
        return save(all);
    }
    QByteArray read(const QString &account, const QString &key) override
    {
        QMutexLocker lock(&m_mutex);
        return QByteArray::fromBase64(load().value(account).toObject().value(key).toString().toLatin1());
    }
    void removeAccount(const QString &account) override
    {
        QMutexLocker lock(&m_mutex);
        QJsonObject all = load();
        all.remove(account);
        save(all);
    }

  private:
    QJsonObject load() const
    {
        QFile f(m_path);
        if (!f.open(QIODevice::ReadOnly)) return {};
        return QJsonDocument::fromJson(f.read(4 * 1024 * 1024)).object();
    }
    // Written beside the old file with mode 0600 from the start, then renamed over it.
    bool save(const QJsonObject &all) const
    {
        const QString dir = QFileInfo(m_path).path();
        if (!QDir().mkpath(dir)) return false;
        ::chmod(QFile::encodeName(dir).constData(), 0700);
        const QByteArray tmp = QFile::encodeName(m_path + ".new");
        const QByteArray data = QJsonDocument(all).toJson(QJsonDocument::Compact);
        const int fd = ::open(tmp.constData(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0) return false;
        ::fchmod(fd, 0600);
        qsizetype done = 0;
        while (done < data.size()) {
            const ssize_t n = ::write(fd, data.constData() + done, size_t(data.size() - done));
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) { ::close(fd); ::unlink(tmp.constData()); return false; }
            done += n;
        }
        ::fsync(fd);
        ::close(fd);
        return ::rename(tmp.constData(), QFile::encodeName(m_path).constData()) == 0;
    }
    QString m_path;
    QMutex m_mutex;
};
}

#ifndef ZIRAH_SECRETS_FOLDER
#define ZIRAH_SECRETS_FOLDER "mail"   // the calendar service (src/pim) keeps its own in "pim"
#endif

QString defaultSecretsFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/zirah/" ZIRAH_SECRETS_FOLDER "/secrets.json";
}

std::unique_ptr<SecretStore> makeFileSecretStore(const QString &path) { return std::make_unique<FileSecretStore>(path); }

SecretStore &SecretStore::instance()
{
    static std::unique_ptr<SecretStore> store = [] {
        const QString forced = qEnvironmentVariable("ZIRAH_MAIL_SECRETS");   // "file" for tests
        if (forced != "file" && keyringAvailable())
            if (auto keyring = makeKeyringSecretStore()) return keyring;
        return makeFileSecretStore(defaultSecretsFile());
    }();
    return *store;
}
}
