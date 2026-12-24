#include "accounts.h"

#include "accountsfile.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

namespace mail
{
namespace
{
QJsonObject serverJson(const Server &s) { return {{"host", s.host}, {"port", s.port}, {"security", s.security}}; }
Server serverFrom(const QJsonObject &o)
{
    Server s;
    s.host = o.value("host").toString().trimmed();
    s.port = o.value("port").toInt();
    s.security = o.value("security").toString("tls");
    return s;
}

// Providers people use that don't follow imap.<domain> / smtp.<domain>
struct Known { const char *domain, *imap; int imapPort; const char *smtp; int smtpPort; const char *smtpSec; };
const Known kKnown[] = {
    {"icloud.com", "imap.mail.me.com", 993, "smtp.mail.me.com", 587, "starttls"},
    {"me.com", "imap.mail.me.com", 993, "smtp.mail.me.com", 587, "starttls"},
    {"mac.com", "imap.mail.me.com", 993, "smtp.mail.me.com", 587, "starttls"},
    {"yahoo.com", "imap.mail.yahoo.com", 993, "smtp.mail.yahoo.com", 465, "tls"},
    {"fastmail.com", "imap.fastmail.com", 993, "smtp.fastmail.com", 465, "tls"},
    {"posteo.de", "posteo.de", 993, "posteo.de", 465, "tls"},
    {"mailbox.org", "imap.mailbox.org", 993, "smtp.mailbox.org", 465, "tls"},
    {"gmx.com", "imap.gmx.com", 993, "mail.gmx.com", 465, "tls"},
    {"gmx.net", "imap.gmx.net", 993, "mail.gmx.net", 465, "tls"},
    {"web.de", "imap.web.de", 993, "smtp.web.de", 587, "starttls"},
    {"zoho.com", "imap.zoho.com", 993, "smtp.zoho.com", 465, "tls"},
    {"aol.com", "imap.aol.com", 993, "smtp.aol.com", 465, "tls"},
};
}

QString Account::label() const
{
    if (provider == "google") return QStringLiteral("Gmail");
    if (provider == "microsoft") return QStringLiteral("Outlook");
    if (provider == "demo") return QObject::tr("Demo");
    const QString domain = email.mid(email.indexOf('@') + 1);
    return domain.isEmpty() ? email : domain;
}

QJsonObject Account::toJson() const
{
    return {{"id", id}, {"provider", provider}, {"name", name}, {"email", email}, {"username", username},
            {"auth", auth}, {"imap", serverJson(imap)}, {"smtp", serverJson(smtp)}, {"saveSent", saveSent}};
}

Account Account::fromJson(const QJsonObject &o)
{
    Account a;
    a.id = o.value("id").toString();
    a.provider = o.value("provider").toString("other");
    a.name = o.value("name").toString();
    a.email = o.value("email").toString().trimmed();
    a.username = o.value("username").toString(a.email);
    a.auth = o.value("auth").toString("password");
    a.imap = serverFrom(o.value("imap").toObject());
    a.smtp = serverFrom(o.value("smtp").toObject());
    a.saveSent = o.value("saveSent").toBool(a.provider != "google");
    return a;
}

QString accountsFile()
{
    // One list for Mail, Calendar and Contacts (Control Panel › Accounts; src/pim/core/accountsfile.h)
    return pim::accountsPath();
}

QList<Account> loadAccounts()
{
    // The shared list: every entry with a Mail part that's on. The first
    // program to start after the update moves mail.json over (same ids, so
    // the passwords in the keyring still match); mail.json stays as it was.
    QList<Account> out;
    for (const QJsonValue &v : pim::readAccounts()) {
        const QJsonObject entry = v.toObject();
        QJsonObject m = entry.value("mail").toObject();
        if (m.isEmpty() || !m.value("on").toBool(true)) continue;
        if (m.value("id").toString().isEmpty()) m["id"] = entry.value("id").toString();
        if (m.value("email").toString().isEmpty()) m["email"] = entry.value("email").toString();
        const Account a = Account::fromJson(m);
        if (!a.id.isEmpty() && !a.email.isEmpty() && a.provider != "demo") out << a;
    }
    return out;
}

bool saveAccounts(const QList<Account> &accounts)
{
    // Only the Mail parts change: an account Mail no longer has loses its Mail
    // part (and goes when it has no calendars or contacts either); the others'
    // parts, and keys Mail doesn't know, stay as they were.
    QHash<QString, Account> mine;
    for (const Account &a : accounts)
        if (a.provider != "demo") mine.insert(a.id, a);
    return pim::changeAccounts([&](QJsonArray &list) {
        bool changed = false;
        QSet<QString> seen;
        for (int i = list.size() - 1; i >= 0; --i) {
            QJsonObject entry = list[i].toObject();
            const QString id = entry.value("id").toString();
            QJsonObject old = entry.value("mail").toObject();
            if (mine.contains(id)) {
                seen.insert(id);
                QJsonObject m = mine.value(id).toJson();
                m["on"] = true;
                if (old != m) {
                    entry["mail"] = m;
                    if (entry.value("email").toString().isEmpty()) entry["email"] = m.value("email");
                    if (entry.value("name").toString().isEmpty()) entry["name"] = m.value("name");
                    list[i] = entry;
                    changed = true;
                }
            } else if (!old.isEmpty() && old.value("on").toBool(true)) {
                // Removed in Mail (a Mail part that's off was turned off in Control Panel: kept)
                entry.remove("mail");
                const bool others = entry.value("calendar").toObject().value("on").toBool() || entry.value("contacts").toObject().value("on").toBool()
                                    || entry.value("files").toObject().value("on").toBool();
                if (others) list[i] = entry;
                else list.removeAt(i);
                changed = true;
            }
        }
        for (const Account &a : accounts) {
            if (a.provider == "demo" || seen.contains(a.id)) continue;
            QJsonObject m = a.toJson();
            m["on"] = true;
            QJsonObject entry{{"id", a.id}, {"kind", pim::kindForMailAccount(m)}, {"email", a.email}, {"name", a.name}, {"mail", m}};
            entry["label"] = pim::accountLabel(entry);
            list << entry;
            changed = true;
        }
        return changed;
    });
}

QString newAccountId()
{
    return QString::number(QRandomGenerator::system()->generate64(), 36).left(10);
}

Account preset(const QString &provider, const QString &email)
{
    Account a;
    a.provider = provider;
    a.email = email.trimmed();
    a.username = a.email;
    const QString domain = a.email.mid(a.email.lastIndexOf('@') + 1).toLower();
    if (provider == "google") {
        a.imap = {"imap.gmail.com", 993, "tls"};
        a.smtp = {"smtp.gmail.com", 465, "tls"};
        a.saveSent = false;   // Gmail files sent mail by itself
        a.auth = oauthClient("google").configured() ? "oauth2" : "password";
        return a;
    }
    if (provider == "microsoft") {
        a.imap = {"outlook.office365.com", 993, "tls"};
        a.smtp = {"smtp.office365.com", 587, "starttls"};
        a.auth = "oauth2";
        return a;
    }
    for (const Known &k : kKnown) {
        if (domain == QLatin1String(k.domain)) {
            a.imap = {k.imap, k.imapPort, "tls"};
            a.smtp = {k.smtp, k.smtpPort, k.smtpSec};
            return a;
        }
    }
    a.imap = {domain.isEmpty() ? QString() : "imap." + domain, 993, "tls"};
    a.smtp = {domain.isEmpty() ? QString() : "smtp." + domain, 465, "tls"};
    return a;
}

OAuthClient oauthClient(const QString &provider)
{
    OAuthClient c;
    c.provider = provider;
    const QString file = qEnvironmentVariable("ZIRAH_MAIL_OAUTH_CONF", "/etc/zirah/mail-oauth.conf");
    QSettings s(file, QSettings::IniFormat);
    s.beginGroup(provider);
    c.clientId = s.value("client_id").toString().trimmed();
    c.clientSecret = s.value("client_secret").toString().trimmed();   // Google desktop clients have one; it isn't secret
    c.tenant = s.value("tenant", "common").toString().trimmed();
    s.endGroup();
    if (provider == "google") {
        c.authUrl = "https://accounts.google.com/o/oauth2/v2/auth";
        c.tokenUrl = "https://oauth2.googleapis.com/token";
        c.scope = "https://mail.google.com/";
    } else if (provider == "microsoft") {
        if (c.tenant.isEmpty()) c.tenant = "common";
        c.authUrl = "https://login.microsoftonline.com/" + c.tenant + "/oauth2/v2.0/authorize";
        c.tokenUrl = "https://login.microsoftonline.com/" + c.tenant + "/oauth2/v2.0/token";
        // openid profile email: the id_token says which account signed in, the name IMAP wants (net.h)
        c.scope = "openid profile email offline_access https://outlook.office.com/IMAP.AccessAsUser.All https://outlook.office.com/SMTP.Send";
    }
    return c;
}
}
