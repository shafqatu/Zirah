#include "sharing.h"
#include "passwordwait.h"

#include "opener.h"
#include "../securityd/linerules.h"

#include <QClipboard>
#include <QDateTime>
#include <QDBusConnection>
#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSysInfo>
#include <QTimer>

#include <algorithm>

#include <grp.h>
#include <pwd.h>
#include <unistd.h>

namespace {
const QString kService = QStringLiteral("org.zirah.Security");
const QString kPath = QStringLiteral("/org/zirah/Security");
const QString kInterface = QStringLiteral("org.zirah.Security1");

QVariant callJson(const QString &method)
{
    const QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 5000);
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return {};
    return QJsonDocument::fromJson(r.arguments().first().toString().toUtf8()).toVariant();
}

// A public key line: [options] type base64 [comment]
const QRegularExpression &keyLine()
{
    static const QRegularExpression re(QStringLiteral(
        "^(?:\\S+\\s+)?((?:ssh-(?:ed25519|rsa)|ecdsa-sha2-nistp(?:256|384|521)|sk-ssh-ed25519@openssh\\.com|sk-ecdsa-sha2-nistp256@openssh\\.com))\\s+([A-Za-z0-9+/]{40,}={0,3})(?:\\s+(.*))?$"));
    return re;
}

QString typeWords(const QString &type)
{
    if (type.contains(QLatin1String("ed25519"))) return type.startsWith(QLatin1String("sk-")) ? QStringLiteral("security key") : QStringLiteral("ed25519");
    if (type.contains(QLatin1String("ecdsa"))) return type.startsWith(QLatin1String("sk-")) ? QStringLiteral("security key") : QStringLiteral("ECDSA");
    return QStringLiteral("RSA");
}
}   // namespace

SharingStatus::SharingStatus(QObject *parent) : QObject(parent)
{
    // A setup waits 10 minutes in the security service: its card goes then too
    m_setupTimer = new QTimer(this);
    m_setupTimer->setSingleShot(true);
    m_setupTimer->setInterval(600 * 1000);
    connect(m_setupTimer, &QTimer::timeout, this, [this] {
        if (m_secondSetup.isEmpty()) return;
        forgetSetup();
        m_secondError.clear();
        m_error = tr("That took longer than 10 minutes. Set it up again.");
        emit changed();
    });
    QDBusConnection::systemBus().connect(kService, kPath, kInterface, QStringLiteral("Changed"), this, SLOT(serviceChanged()));
    refresh();
}

void SharingStatus::serviceChanged() { refresh(); }

QString SharingStatus::userName() const
{
    const passwd *pw = getpwuid(getuid());
    return pw ? QString::fromLocal8Bit(pw->pw_name) : QString();
}

bool SharingStatus::admin() const
{
    const passwd *pw = getpwuid(getuid());
    if (!pw) return false;
    int count = 64;
    QList<gid_t> groups(count);
    if (getgrouplist(pw->pw_name, pw->pw_gid, groups.data(), &count) < 0) {
        groups.resize(count);
        if (getgrouplist(pw->pw_name, pw->pw_gid, groups.data(), &count) < 0) return false;
    }
    for (int i = 0; i < count; ++i)
        if (const group *g = getgrgid(groups[i]); g && qstrcmp(g->gr_name, "sudo") == 0) return true;
    return false;
}

void SharingStatus::openNearby()
{
    zirah::launchApp(QStringLiteral("org.zirah.Nearby"), {QStringLiteral("--page"), QStringLiteral("who")});
}

void SharingStatus::openCast()
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"),
                                                    QStringLiteral("org.zirah.Shell"), QStringLiteral("TogglePanel"));
    m << QStringLiteral("cast");
    QDBusConnection::sessionBus().asyncCall(m);
}

void SharingStatus::tryDesktopAgain()
{
    // (this person's own shell: it runs their line; the security service then
    // says it's starting, as the shell tells it)
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"),
                                                    QStringLiteral("org.zirah.Shell"), QStringLiteral("TryRemoteDesktopAgain"));
    QDBusConnection::sessionBus().asyncCall(m);
}

void SharingStatus::refresh()
{
    m_remote = callJson(QStringLiteral("Remote")).toMap();
    m_network = callJson(QStringLiteral("Network")).toMap();
    {
        // Nearby Share's choice, from its own settings (its window changes it)
        QFile f(QDir::homePath() + QStringLiteral("/.config/zirah/nearby.json"));
        const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
        const QString mode = o.value(QLatin1String("mode")).toString();
        const bool ended = mode == QLatin1String("everyone") && o.value(QLatin1String("everyoneUntil")).toInteger() <= QDateTime::currentSecsSinceEpoch();
        m_nearbyMode = mode == QLatin1String("off") || (mode == QLatin1String("everyone") && !ended) ? mode : QStringLiteral("known");
    }
    m_strict = callJson(QStringLiteral("Status")).toMap().value(QStringLiteral("level")).toString() == QLatin1String("strict");
    readKeys();
    emit changed();
}

QString SharingStatus::computerName() const { return QSysInfo::machineHostName(); }

void SharingStatus::call(const QString &method, const QVariantList &args, bool interactive)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    m.setArguments(args);
    if (interactive) m.setInteractiveAuthorizationAllowed(true);
    m_busy = true;
    m_error.clear();
    emit changed();
    // A password may take a while (passwordwait.h: the service gives up first)
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        m_busy = false;
        m_error = r.type() != QDBusMessage::ErrorMessage ? QString()
                : r.errorName() == QLatin1String("org.freedesktop.DBus.Error.AccessDenied") && r.errorMessage() == QLatin1String("Not allowed.")
                    ? tr("Nothing changed: that needs an administrator’s password.")
                // (the service's words for a come-back time made longer by someone
                // shortening it while this one was on its way: service.cpp)
                : r.errorMessage() == QLatin1String("The time was shortened meanwhile; a longer one needs an administrator")
                    ? tr("Nothing changed: the time was shortened meanwhile. Pick it again to give an administrator’s password.")
                // (and for the second step lowered the same way)
                : r.errorMessage() == QLatin1String("The second step was raised meanwhile; asking less needs an administrator")
                    ? tr("Nothing changed: the second step was raised meanwhile. Pick it again to give an administrator’s password.")
                    : rulesWords(relayWords(secondWords(r.errorMessage())));
        refresh();
    });
}

void SharingStatus::turnOn(const QString &which, const QVariantMap &choices)
{
    const QString json = QString::fromUtf8(QJsonDocument::fromVariant(choices).toJson(QJsonDocument::Compact));
    call(which == QLatin1String("desktop") ? QStringLiteral("SetRemoteDesktop") : QStringLiteral("SetRemoteLogin"), {true, json}, true);
}

void SharingStatus::turnOff(const QString &which)
{
    call(which == QLatin1String("desktop") ? QStringLiteral("SetRemoteDesktop") : QStringLiteral("SetRemoteLogin"), {false, QStringLiteral("{}")}, true);
}

void SharingStatus::keepOn(const QString &which) { call(QStringLiteral("KeepRemoteOn"), {which}, true); }

void SharingStatus::disconnect(const QString &session) { call(QStringLiteral("DisconnectRemote"), {session}, true); }

void SharingStatus::pair(const QString &may) { call(QStringLiteral("OpenRemotePairing"), {may == QLatin1String("see") ? QStringLiteral("see") : QStringLiteral("use")}, true); }

void SharingStatus::stopPairing() { call(QStringLiteral("CloseRemotePairing"), {}, true); }

void SharingStatus::forgetApp(const QString &key) { call(QStringLiteral("ForgetRemoteApp"), {key}, true); }

void SharingStatus::setAppMay(const QString &key, const QString &may) { call(QStringLiteral("SetRemoteAppMay"), {key, may}, true); }

void SharingStatus::setComeBack(int seconds) { call(QStringLiteral("SetRemoteComeBack"), {seconds}, true); }
void SharingStatus::setEndAfter(int seconds) { call(QStringLiteral("SetRemoteEndAfter"), {seconds}, true); }

// The security service's words about the second step (remote.cpp), in the person's language
QString SharingStatus::secondWords(const QString &said)
{
    if (said == QLatin1String("That took longer than 10 minutes. Set it up again.")) return tr("That took longer than 10 minutes. Set it up again.");
    if (said == QLatin1String("This computer couldn’t make a secret just now. Try again.")) return tr("This computer couldn’t make a secret just now. Try again.");
    if (said == QLatin1String("The second step couldn’t be saved.")) return tr("The second step couldn’t be saved.");
    if (said == QLatin1String("The second step couldn’t be removed.")) return tr("The second step couldn’t be removed.");
    if (said == QLatin1String("Set up the second step first.")) return tr("Set up the second step first.");
    if (said == QLatin1String("Those numbers were wrong 10 times. Set it up again.")) return tr("Those numbers were wrong 10 times. Set it up again.");
    if (said == QLatin1String("Something else began setting it up meanwhile. Set it up again.")) return tr("Something else began setting it up meanwhile. Set it up again.");
    if (said == QLatin1String("That isn’t a choice.")) return tr("That isn’t a choice.");
    return said;
}

void SharingStatus::beginSecondStep()
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("BeginRemoteSecondStep"));
    m.setInteractiveAuthorizationAllowed(true);
    m_busy = true;
    m_error.clear();
    m_secondError.clear();
    emit changed();
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        m_busy = false;
        if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
            QString json = r.arguments().constFirst().toString();
            QByteArray raw = json.toUtf8();
            const QVariantMap got = QJsonDocument::fromJson(raw).object().toVariantMap();
            raw.fill('\0');
            json.fill(u'\0');
            if (got.value(QStringLiteral("link")).toString().startsWith(QLatin1String("otpauth://"))) {
                forgetSetup();
                m_secondSetup = got;
                m_setupTimer->start();
            }
        } else if (r.type() == QDBusMessage::ErrorMessage) {
            m_error = r.errorName() == QLatin1String("org.freedesktop.DBus.Error.AccessDenied") && r.errorMessage() == QLatin1String("Not allowed.")
                          ? tr("Nothing changed: that needs an administrator’s password.")
                          : secondWords(r.errorMessage());
        }
        emit changed();
    });
}

void SharingStatus::confirmSecondStep(const QString &code)
{
    QString digits = code;
    digits.remove(u' ');
    if (digits.size() != 6 || !std::all_of(digits.cbegin(), digits.cend(), [](QChar c) { return c >= u'0' && c <= u'9'; })) {
        m_secondError = tr("Type the six numbers the app on your phone shows.");
        emit changed();
        return;
    }
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("ConfirmRemoteSecondStep"));
    m.setArguments({digits});
    m_busy = true;
    m_secondError.clear();
    emit changed();
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        m_busy = false;
        if (r.type() == QDBusMessage::ErrorMessage) {
            // (wrong: the card stays for the newest numbers; anything else ends it)
            if (r.errorName() == QLatin1String("org.zirah.Security.WrongCode")) {
                m_secondError = tr("Those aren’t the numbers. Type the newest ones, and check that the phone’s clock is right.");
            } else {
                forgetSetup();
                m_error = secondWords(r.errorMessage());
            }
            emit changed();
            return;
        }
        forgetSetup();
        refresh();
    });
}

void SharingStatus::cancelSecondStep()
{
    forgetSetup();
    m_secondError.clear();
    emit changed();
}

void SharingStatus::forgetSetup()
{
    // (the secret's copies here: gone with the card)
    for (const QString &k : {QStringLiteral("link"), QStringLiteral("key")}) {
        QString v = m_secondSetup.value(k).toString();
        m_secondSetup.remove(k);
        v.fill(u'\0');
    }
    m_secondSetup.clear();
    m_setupTimer->stop();
}

void SharingStatus::setSecondStep(const QString &require) { call(QStringLiteral("SetRemoteSecondStep"), {require}, true); }

void SharingStatus::removeSecondStep() { call(QStringLiteral("RemoveRemoteSecondStep"), {}, true); }

// ---- Through a relay ----

// The security service's words about a relay's setting (remote.cpp checkRelay,
// setRelay; service.cpp SetRemoteRelay), in the person's language
QString SharingStatus::relayWords(const QString &said)
{
    if (said == QLatin1String("That isn’t a relay’s setting.")) return tr("That isn’t a relay’s setting.");
    if (said == QLatin1String("Type the relay’s address.")) return tr("Type the relay’s address.");
    if (said == QLatin1String("That isn’t an address: a name like relay.example.com, or numbers like 203.0.113.5."))
        return tr("That isn’t an address: a name like relay.example.com, or numbers like 203.0.113.5.");
    if (said == QLatin1String("That address is this computer itself, or not one another computer can have."))
        return tr("That address is this computer itself, or not one another computer can have.");
    if (said == QLatin1String("A port is a number from 1 to 65535.")) return tr("A port is a number from 1 to 65535.");
    if (said == QLatin1String("The relay’s key is 64 digits and letters a to f: zirah-relay key prints it on the relay."))
        return tr("The relay’s key is 64 digits and letters a to f: zirah-relay key prints it on the relay.");
    if (said == QLatin1String("That’s this computer’s own key. The relay’s is the one zirah-relay key prints on the relay."))
        return tr("That’s this computer’s own key. The relay’s is the one zirah-relay key prints on the relay.");
    return said;
}

// The security service's words about the rules (remotework.cpp, remoterules.cpp, service.cpp)
QString SharingStatus::rulesWords(const QString &said)
{
    if (said == QLatin1String("Nothing to change.")) return tr("Nothing to change.");
    if (said == QLatin1String("That isn’t one of Zirah Remote’s rules.")) return tr("That isn’t one of Zirah Remote’s rules.");
    if (said == QLatin1String("Your company’s rules set this, so it can’t be changed here."))
        return tr("Your company’s rules set this, so it can’t be changed here.");
    if (said == QLatin1String("The rules were changed meanwhile; this needs an administrator."))
        return tr("Nothing changed: the rules were changed meanwhile. Pick it again to give an administrator’s password.");
    if (said.startsWith(QLatin1String("logTo isn’t a log server’s address")))
        return tr("That isn’t a log server’s address: a name like logs.example.com, or numbers, and a port if it isn’t 6514.");
    if (said.startsWith(QLatin1String("That isn’t a company’s key")))
        return tr("That isn’t a company’s key: it’s 64 digits and letters a to f, as zirah-remote-rules new-key prints it.");
    if (said == QLatin1String("The company’s key couldn’t be kept.")) return tr("The company’s key couldn’t be kept.");
    if (said == QLatin1String("The company’s key couldn’t be taken away.")) return tr("The company’s key couldn’t be taken away.");
    if (said == QLatin1String("The rules couldn’t be saved, so nothing changed.")) return tr("The rules couldn’t be saved, so nothing changed.");
    return said;
}

void SharingStatus::setRule(const QString &name, const QVariant &value)
{
    const QString json = QString::fromUtf8(QJsonDocument(QJsonObject{{name, QJsonValue::fromVariant(value)}}).toJson(QJsonDocument::Compact));
    call(QStringLiteral("SetRemoteRules"), {json}, true);
}

QString SharingStatus::logToWhy(const QString &address) const
{
    if (address.trimmed().isEmpty()) return {};
    QString host;
    int port = 0;
    if (!splitAddress(address, &host, &port)) return tr("A port is a number from 1 to 65535.");
    // (the rest as the security service checks it, which says why after Save)
    static const QRegularExpression allowed(QStringLiteral("^[A-Za-z0-9.:-]{1,253}\\.?\\z"));
    if (!allowed.match(host).hasMatch() || host.startsWith(u'.') || host.contains(QLatin1String("..")))
        return tr("That isn’t a log server’s address: a name like logs.example.com, or numbers, and a port if it isn’t 6514.");
    return {};
}

QString SharingStatus::companyKeyWhy(const QString &key) const
{
    const QString k = plainKey(key);
    if (k.isEmpty()) return {};
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]*\\z"));
    if (!hex.match(k).hasMatch()) return tr("Only digits and the letters a to f.");
    if (k.size() < 64) return tr("%1 of 64 so far.").arg(k.size());
    if (k.size() > 64) return tr("%1 of 64: that’s too many.").arg(k.size());
    return {};
}

void SharingStatus::setCompanyKey(const QString &key) { call(QStringLiteral("SetRemoteCompanyKey"), {plainKey(key)}, true); }
void SharingStatus::removeCompanyKey() { call(QStringLiteral("SetRemoteCompanyKey"), {QString()}, true); }

bool SharingStatus::splitAddress(const QString &address, QString *host, int *port)
{
    // relay.example.com · relay.example.com:4433 · 203.0.113.5:4433 ·
    // 2001:db8::5 · [2001:db8::5]:4433 (an IPv6 address's port after brackets)
    const QString a = address.trimmed();
    *port = 443;
    static const QRegularExpression bracketed(QStringLiteral("^\\[([^\\]]*)\\](?::([0-9]*))?\\z"));
    static const QRegularExpression number(QStringLiteral("^[0-9]{1,5}\\z"));
    QString portText;
    const QRegularExpressionMatch m = bracketed.match(a);
    if (m.hasMatch()) {
        *host = m.captured(1);
        // ("[…]:" with nothing after it isn't a port)
        if (m.capturedStart(2) >= 0) portText = m.captured(2).isEmpty() ? QStringLiteral("x") : m.captured(2);
    } else if (a.count(u':') == 1) {
        *host = a.section(u':', 0, 0);
        portText = a.section(u':', 1);
        if (portText.isEmpty()) portText = QStringLiteral("x");
    } else {
        *host = a;
    }
    if (portText.isEmpty()) return true;
    if (!number.match(portText).hasMatch()) {
        *port = 0;
        return false;
    }
    *port = portText.toInt();
    return *port >= 1 && *port <= 65535;
}

QString SharingStatus::relayAddressWhy(const QString &address) const
{
    if (address.trimmed().isEmpty()) return {};
    QString host;
    int port = 0;
    if (!splitAddress(address, &host, &port)) return tr("A port is a number from 1 to 65535.");
    // (the rest as the security service checks it, which says why after Save)
    static const QRegularExpression allowed(QStringLiteral("^[A-Za-z0-9.:-]{1,253}\\.?\\z"));
    if (!allowed.match(host).hasMatch() || host.startsWith(u'.') || host.contains(QLatin1String("..")))
        return tr("That isn’t an address: a name like relay.example.com, or numbers like 203.0.113.5.");
    return {};
}

QString SharingStatus::plainKey(const QString &key) const
{
    QString k = key.toLower();
    k.remove(QRegularExpression(QStringLiteral("\\s")));
    return k;
}

QString SharingStatus::relayKeyWhy(const QString &key) const
{
    const QString k = plainKey(key);
    if (k.isEmpty()) return {};
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]*\\z"));
    if (!hex.match(k).hasMatch()) return tr("Only digits and the letters a to f.");
    if (k.size() < 64) return tr("%1 of 64 so far.").arg(k.size());
    if (k.size() > 64) return tr("%1 of 64: that’s too many.").arg(k.size());
    if (k == m_remote.value(QStringLiteral("desktop")).toMap().value(QStringLiteral("ownKey")).toString())
        return tr("That’s this computer’s own key. The relay’s is the one zirah-relay key prints on the relay.");
    if (k == QString(64, u'0')) return tr("The relay’s key is 64 digits and letters a to f: zirah-relay key prints it on the relay.");
    return {};
}

void SharingStatus::setRelay(const QString &address, const QString &key, const QString &where)
{
    QString host;
    int port = 0;
    if (!splitAddress(address, &host, &port)) {
        m_error = tr("A port is a number from 1 to 65535.");
        emit changed();
        return;
    }
    QJsonObject o{{"host", host}, {"port", port}, {"key", plainKey(key)}};
    if (relayIsName(address)) o.insert(QStringLiteral("where"), where);
    call(QStringLiteral("SetRemoteRelay"), {QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact))}, true);
}

bool SharingStatus::relayIsName(const QString &address) const
{
    // (as the security service tells them apart: remote.cpp checkRelay)
    QString host;
    int port = 0;
    splitAddress(address, &host, &port);
    static const QRegularExpression numbers(QStringLiteral("^[0-9.]+\\z"));
    return !host.isEmpty() && !host.contains(u':') && !numbers.match(host).hasMatch();
}

void SharingStatus::lookRelayUp(const QString &address)
{
    QString host;
    int port = 0;
    splitAddress(address, &host, &port);
    host = host.toLower();
    if (host.endsWith(u'.')) host.chop(1);
    const quint64 ask = ++m_relayAsks;
    m_relayLookup = relayIsName(address) && relayAddressWhy(address).isEmpty()
                        ? QVariantMap{{"typed", address}, {"host", host}, {"where", QString()}, {"done", false}} : QVariantMap();
    emit changed();
    if (m_relayLookup.isEmpty()) return;
    // resolved, over DNS alone, as the service asks (service.cpp lookUpRelay)
    constexpr quint64 dnsOnly = (quint64(1) << 0) | (quint64(1) << 8) | (quint64(1) << 11);
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.resolve1"), QStringLiteral("/org/freedesktop/resolve1"),
                                                    QStringLiteral("org.freedesktop.resolve1.Manager"), QStringLiteral("ResolveHostname"));
    m << 0 << host << 0 << dnsOnly;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, ask, host, address](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (ask != m_relayAsks) return;   // (another name typed since)
        QList<QHostAddress> found;
        const QDBusMessage r = w->reply();
        if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
            // a(iiay): interface, family, the address's bytes
            const QDBusArgument arg = r.arguments().first().value<QDBusArgument>();
            arg.beginArray();
            while (!arg.atEnd() && found.size() < 64) {
                int ifindex = 0, family = 0;
                QByteArray bytes;
                arg.beginStructure();
                arg >> ifindex >> family >> bytes;
                arg.endStructure();
                if (bytes.size() == 4) found << QHostAddress(quint32((quint8(bytes[0]) << 24) | (quint8(bytes[1]) << 16) | (quint8(bytes[2]) << 8) | quint8(bytes[3])));
                else if (bytes.size() == 16) found << QHostAddress(reinterpret_cast<const quint8 *>(bytes.constData()));
            }
            arg.endArray();
        }
        // (answers of both kinds pick nothing: the page asks)
        m_relayLookup = QVariantMap{{"typed", address}, {"host", host}, {"where", linerules::whereOf(found)},
                                    {"mixed", linerules::bothKinds(found)}, {"done", true}};
        emit changed();
    });
}

void SharingStatus::removeRelay() { call(QStringLiteral("SetRemoteRelay"), {QStringLiteral("{}")}, true); }

QString SharingStatus::grouped(const QString &key) const
{
    QStringList parts;
    for (qsizetype i = 0; i < key.size(); i += 8) parts << key.mid(i, 8);
    return parts.join(u' ');
}

void SharingStatus::setTrusted(bool on) { call(QStringLiteral("SetTrusted"), {on}, true); }

// ---- the keys that may log in ----------------------------------------------

QString SharingStatus::keysFile() const { return QDir::homePath() + QStringLiteral("/.ssh/authorized_keys"); }

void SharingStatus::readKeys()
{
    m_keys.clear();
    QFile f(keysFile());
    if (!f.open(QIODevice::ReadOnly)) return;
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith(u'#')) continue;
        const auto m = keyLine().match(line);
        if (!m.hasMatch()) continue;
        const QString blob = m.captured(2);
        m_keys << QVariantMap{{QStringLiteral("type"), typeWords(m.captured(1))}, {QStringLiteral("comment"), m.captured(3).trimmed()},
                              {QStringLiteral("short"), QStringLiteral("…") + blob.right(10).remove(u'=')}, {QStringLiteral("line"), line}};
    }
}

QString SharingStatus::addKey(const QString &text)
{
    const QString line = text.simplified();
    if (line.contains(QLatin1String("PRIVATE KEY"))) return tr("That’s a private key: keep it on the other computer. Paste the public one (it ends in .pub).");
    if (!keyLine().match(line).hasMatch())
        return tr("That doesn’t look like a public key. It starts with ssh-ed25519 or ssh-rsa, from a file ending in .pub on the other computer.");
    for (const QVariant &k : std::as_const(m_keys))
        if (keyLine().match(k.toMap().value(QStringLiteral("line")).toString()).captured(2) == keyLine().match(line).captured(2)) return tr("That key is already here.");
    const QString dir = QDir::homePath() + QStringLiteral("/.ssh");
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QFile f(keysFile());
    if (!f.open(QIODevice::Append)) return tr("The key couldn’t be saved: %1").arg(f.errorString());
    if (f.size() > 0) {
        // Start on a new line if the file doesn't end with one
        QFile r(keysFile());
        if (r.open(QIODevice::ReadOnly) && r.seek(r.size() - 1) && r.read(1) != "\n") f.write("\n");
    }
    f.write(line.toUtf8() + '\n');
    f.close();
    QFile::setPermissions(keysFile(), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    readKeys();
    emit changed();
    return {};
}

void SharingStatus::removeKey(const QString &line)
{
    QFile f(keysFile());
    if (!f.open(QIODevice::ReadOnly)) return;
    QByteArray kept;
    while (!f.atEnd()) {
        const QByteArray raw = f.readLine();
        if (QString::fromUtf8(raw).trimmed() != line) kept += raw;
    }
    f.close();
    QSaveFile out(keysFile());
    if (out.open(QIODevice::WriteOnly)) {
        out.write(kept);
        if (out.commit()) QFile::setPermissions(keysFile(), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
    readKeys();
    emit changed();
}

void SharingStatus::copy(const QString &text) { QGuiApplication::clipboard()->setText(text); }

QString SharingStatus::clock(qint64 secs) const { return QDateTime::fromSecsSinceEpoch(secs).toString(QStringLiteral("HH:mm")); }
QString SharingStatus::when(qint64 secs) const { return QLocale().toString(QDateTime::fromSecsSinceEpoch(secs), QLocale::ShortFormat); }

QString SharingStatus::left(qint64 secs) const
{
    const qint64 s = qMax<qint64>(0, secs - QDateTime::currentSecsSinceEpoch());
    const qint64 h = s / 3600, m = (s % 3600) / 60;
    if (h > 0) return tr("in %1 h %2 min").arg(h).arg(m);
    return m <= 1 ? tr("in 1 minute") : tr("in %1 minutes").arg(m);
}
