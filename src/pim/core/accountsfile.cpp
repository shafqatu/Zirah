#include "accountsfile.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLockFile>
#include <QObject>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

namespace pim
{
namespace
{
QString configDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah");
}

QJsonArray parse(const QByteArray &bytes, bool *ok)
{
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
    *ok = err.error == QJsonParseError::NoError && doc.isObject();
    return doc.object().value(QStringLiteral("accounts")).toArray();
}

bool save(const QJsonArray &accounts)
{
    QDir().mkpath(configDir());
    QSaveFile f(accountsPath());
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(QJsonDocument(QJsonObject{{"version", 2}, {"accounts", accounts}}).toJson());
    return f.commit();
}

// Mail's list (version 1) as the shared one: same ids, same settings, the Mail part on
QJsonArray fromMailList(const QByteArray &bytes)
{
    bool ok = false;
    const QJsonArray old = parse(bytes, &ok);
    QJsonArray out;
    for (const QJsonValue &v : old) {
        QJsonObject mail = v.toObject();
        const QString id = mail.value("id").toString();
        const QString email = mail.value("email").toString().trimmed();
        if (id.isEmpty() || email.isEmpty() || mail.value("provider").toString() == "demo") continue;
        mail.insert("on", true);
        QJsonObject a{{"id", id}, {"kind", kindForMailAccount(mail)}, {"email", email},
                      {"name", mail.value("name").toString()}, {"mail", mail}};
        a.insert("label", accountLabel(a));
        out << a;
    }
    return out;
}

// Under the lock: the list, moving Mail's over when there's no shared one yet
QJsonArray loadLocked(bool *exists)
{
    QFile f(accountsPath());
    if (f.open(QIODevice::ReadOnly)) {
        *exists = true;
        bool ok = false;
        const QJsonArray list = parse(f.read(4 * 1024 * 1024), &ok);
        return list;
    }
    *exists = false;
    QFile old(oldMailAccountsPath());
    if (!old.open(QIODevice::ReadOnly)) return {};
    return fromMailList(old.read(4 * 1024 * 1024));
}
}

QString accountsPath()
{
    const QString env = qEnvironmentVariable("ZIRAH_ACCOUNTS_FILE");
    return env.isEmpty() ? configDir() + QStringLiteral("/accounts.json") : env;
}

QString oldMailAccountsPath()
{
    return QFileInfo(accountsPath()).absolutePath() + QStringLiteral("/mail.json");
}

QJsonArray readAccounts()
{
    if (QFile::exists(accountsPath())) {
        QFile f(accountsPath());
        if (!f.open(QIODevice::ReadOnly)) return {};
        bool ok = false;
        return parse(f.read(4 * 1024 * 1024), &ok);
    }
    if (!QFile::exists(oldMailAccountsPath())) return {};
    // Move Mail's list over once (under the lock, in case two programs start together)
    QJsonArray moved;
    changeAccounts([&](QJsonArray &list) {
        moved = list;
        return !list.isEmpty();
    });
    return moved;
}

bool changeAccounts(const std::function<bool(QJsonArray &)> &change)
{
    QDir().mkpath(QFileInfo(accountsPath()).absolutePath());
    QLockFile lock(accountsPath() + QStringLiteral(".lock"));
    lock.setStaleLockTime(30 * 1000);
    if (!lock.tryLock(5000)) return false;
    bool exists = false;
    QJsonArray list = loadLocked(&exists);
    const QJsonArray before = list;
    if (!change(list)) {
        // Still write the moved-over list, so the move happens once
        return exists || before.isEmpty() ? true : save(before);
    }
    if (exists && list == before) return true;
    return save(list);
}

QJsonObject findAccount(const QJsonArray &accounts, const QString &id)
{
    for (const QJsonValue &v : accounts)
        if (v.toObject().value("id").toString() == id) return v.toObject();
    return {};
}

QString newAccountId()
{
    return QString::number(QRandomGenerator::system()->generate64(), 36).left(10);
}

QString kindForMailAccount(const QJsonObject &mail)
{
    const QString provider = mail.value("provider").toString();
    if (provider == "google" || provider == "microsoft") return provider;
    const QString email = mail.value("email").toString().toLower();
    const QString domain = email.mid(email.lastIndexOf('@') + 1);
    if (domain == "icloud.com" || domain == "me.com" || domain == "mac.com") return QStringLiteral("icloud");
    if (domain == "fastmail.com" || domain == "fastmail.fm") return QStringLiteral("fastmail");
    return QStringLiteral("mail");
}

QString accountLabel(const QJsonObject &a)
{
    const QString kind = a.value("kind").toString();
    if (kind == "google") return QStringLiteral("Google");
    if (kind == "microsoft") return QStringLiteral("Microsoft 365");
    if (kind == "icloud") return QStringLiteral("iCloud");
    if (kind == "fastmail") return QStringLiteral("Fastmail");
    if (kind == "nextcloud") return QStringLiteral("Nextcloud");
    if (kind == "local") return QObject::tr("On this computer");
    if (kind == "holidays") return QObject::tr("Holidays");
    if (kind == "webcal") {
        const QUrl u(a.value("webcal").toObject().value("url").toString());
        return u.host().isEmpty() ? QObject::tr("Web calendar") : u.host();
    }
    if (kind == "caldav") {
        const QUrl u(a.value("dav").toObject().value("server").toString());
        if (!u.host().isEmpty()) return u.host();
    }
    const QString email = a.value("email").toString();
    const QString domain = email.mid(email.indexOf('@') + 1);
    return domain.isEmpty() ? email : domain;
}
}
