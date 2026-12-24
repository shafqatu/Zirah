#include "secretservice.h"

#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusVariant>
#include <QDateTime>
#include <QJsonArray>

#include <memory>

namespace keyring
{
namespace
{
const QString kService = QStringLiteral("org.freedesktop.Secret.Service");
const QString kCollection = QStringLiteral("org.freedesktop.Secret.Collection");
const QString kItem = QStringLiteral("org.freedesktop.Secret.Item");
const QString kSession = QStringLiteral("org.freedesktop.Secret.Session");
const QString kPrompt = QStringLiteral("org.freedesktop.Secret.Prompt");
const QString kProps = QStringLiteral("org.freedesktop.DBus.Properties");
const QString kErrLocked = QStringLiteral("org.freedesktop.Secret.Error.IsLocked");
const QString kErrNoSession = QStringLiteral("org.freedesktop.Secret.Error.NoSession");
const QString kErrNoObject = QStringLiteral("org.freedesktop.Secret.Error.NoSuchObject");
const QString kDh = QStringLiteral("dh-ietf1024-sha256-aes128-cbc-pkcs7");
constexpr qint64 kPlaceholderLife = 120 * 1000;

qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }
StringMap toStringMap(const QJsonObject &o)
{
    StringMap m;
    for (auto it = o.begin(); it != o.end(); ++it) m.insert(it.key(), it.value().toString());
    return m;
}
QJsonObject toJson(const StringMap &m)
{
    QJsonObject o;
    for (auto it = m.cbegin(); it != m.cend(); ++it) o.insert(it.key(), it.value());
    return o;
}
bool matches(const QJsonObject &have, const StringMap &want)
{
    for (auto it = want.cbegin(); it != want.cend(); ++it)
        if (have.value(it.key()).toString() != it.value() || !have.contains(it.key())) return false;
    return true;
}
QDBusObjectPath none() { return QDBusObjectPath("/"); }

const char *kServiceXml = R"xml(  <interface name="org.freedesktop.Secret.Service">
    <method name="OpenSession"><arg name="algorithm" type="s" direction="in"/><arg name="input" type="v" direction="in"/><arg name="output" type="v" direction="out"/><arg name="result" type="o" direction="out"/></method>
    <method name="CreateCollection"><arg name="properties" type="a{sv}" direction="in"/><arg name="alias" type="s" direction="in"/><arg name="collection" type="o" direction="out"/><arg name="prompt" type="o" direction="out"/></method>
    <method name="SearchItems"><arg name="attributes" type="a{ss}" direction="in"/><arg name="unlocked" type="ao" direction="out"/><arg name="locked" type="ao" direction="out"/></method>
    <method name="Unlock"><arg name="objects" type="ao" direction="in"/><arg name="unlocked" type="ao" direction="out"/><arg name="prompt" type="o" direction="out"/></method>
    <method name="Lock"><arg name="objects" type="ao" direction="in"/><arg name="locked" type="ao" direction="out"/><arg name="Prompt" type="o" direction="out"/></method>
    <method name="LockService"/>
    <method name="GetSecrets"><arg name="items" type="ao" direction="in"/><arg name="session" type="o" direction="in"/><arg name="secrets" type="a{o(oayays)}" direction="out"/></method>
    <method name="ReadAlias"><arg name="name" type="s" direction="in"/><arg name="collection" type="o" direction="out"/></method>
    <method name="SetAlias"><arg name="name" type="s" direction="in"/><arg name="collection" type="o" direction="in"/></method>
    <property name="Collections" type="ao" access="read"/>
    <signal name="CollectionCreated"><arg name="collection" type="o"/></signal>
    <signal name="CollectionDeleted"><arg name="collection" type="o"/></signal>
    <signal name="CollectionChanged"><arg name="collection" type="o"/></signal>
  </interface>
)xml";
const char *kCollectionXml = R"xml(  <interface name="org.freedesktop.Secret.Collection">
    <method name="Delete"><arg name="prompt" type="o" direction="out"/></method>
    <method name="SearchItems"><arg name="attributes" type="a{ss}" direction="in"/><arg name="results" type="ao" direction="out"/></method>
    <method name="CreateItem"><arg name="properties" type="a{sv}" direction="in"/><arg name="secret" type="(oayays)" direction="in"/><arg name="replace" type="b" direction="in"/><arg name="item" type="o" direction="out"/><arg name="prompt" type="o" direction="out"/></method>
    <property name="Items" type="ao" access="read"/>
    <property name="Label" type="s" access="readwrite"/>
    <property name="Locked" type="b" access="read"/>
    <property name="Created" type="t" access="read"/>
    <property name="Modified" type="t" access="read"/>
    <signal name="ItemCreated"><arg name="item" type="o"/></signal>
    <signal name="ItemDeleted"><arg name="item" type="o"/></signal>
    <signal name="ItemChanged"><arg name="item" type="o"/></signal>
  </interface>
)xml";
const char *kItemXml = R"xml(  <interface name="org.freedesktop.Secret.Item">
    <method name="Delete"><arg name="Prompt" type="o" direction="out"/></method>
    <method name="GetSecret"><arg name="session" type="o" direction="in"/><arg name="secret" type="(oayays)" direction="out"/></method>
    <method name="SetSecret"><arg name="secret" type="(oayays)" direction="in"/></method>
    <property name="Locked" type="b" access="read"/>
    <property name="Attributes" type="a{ss}" access="readwrite"/>
    <property name="Label" type="s" access="readwrite"/>
    <property name="Created" type="t" access="read"/>
    <property name="Modified" type="t" access="read"/>
  </interface>
)xml";
const char *kSessionXml = R"xml(  <interface name="org.freedesktop.Secret.Session"><method name="Close"/></interface>
)xml";
const char *kPromptXml = R"xml(  <interface name="org.freedesktop.Secret.Prompt">
    <method name="Prompt"><arg name="window-id" type="s" direction="in"/></method>
    <method name="Dismiss"/>
    <signal name="Completed"><arg name="dismissed" type="b"/><arg name="result" type="v"/></signal>
  </interface>
)xml";
}

QDBusArgument &operator<<(QDBusArgument &arg, const SecretStruct &s)
{
    arg.beginStructure();
    arg << s.session << s.parameters << s.value << s.contentType;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, SecretStruct &s)
{
    arg.beginStructure();
    arg >> s.session >> s.parameters >> s.value >> s.contentType;
    arg.endStructure();
    return arg;
}

void registerSecretTypes()
{
    qDBusRegisterMetaType<SecretStruct>();
    qDBusRegisterMetaType<StringMap>();
    qDBusRegisterMetaType<SecretMap>();
    qDBusRegisterMetaType<QList<QDBusObjectPath>>();
}

SecretService::SecretService(Broker &broker, const QDBusConnection &bus, QObject *parent)
    : SecretService(broker, bus, QString(), parent)
{
}

SecretService::SecretService(Broker &broker, const QDBusConnection &bus, const QString &box, QObject *parent)
    : QDBusVirtualObject(parent), m_broker(broker), m_keyring(broker.keyring()), m_bus(bus), m_box(box)
{
    if (boxMode()) {
        m_scope = Keyring::boxCollectionId(box);
        m_callers = std::make_unique<CallerResolver>(bus);
    }
    registerSecretTypes();
    m_watcher.setConnection(m_bus);
    m_watcher.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(&m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, &SecretService::nameGone);

    auto collectionSignal = [this](const QString &name) {
        return [this, name](const QString &cid, const QString &iid) {
            if (!visible(cid)) return;
            signal(collectionPath(cid), kCollection, name, {QVariant::fromValue(QDBusObjectPath(itemPath(cid, iid)))});
            propertiesChanged(collectionPath(cid), kCollection, {{"Items", QVariant::fromValue(itemsOf(cid))}});
        };
    };
    connect(&m_keyring, &Keyring::itemCreated, this, collectionSignal("ItemCreated"));
    connect(&m_keyring, &Keyring::itemChanged, this, collectionSignal("ItemChanged"));
    connect(&m_keyring, &Keyring::itemDeleted, this, collectionSignal("ItemDeleted"));
    auto serviceSignal = [this](const QString &name) {
        return [this, name](const QString &cid) {
            if (!visible(cid)) return;
            signal(kRoot, kService, name, {QVariant::fromValue(QDBusObjectPath(collectionPath(cid)))});
            QList<QDBusObjectPath> list;
            for (const QString &id : visibleIds()) list.append(QDBusObjectPath(collectionPath(id)));
            propertiesChanged(kRoot, kService, {{"Collections", QVariant::fromValue(list)}});
        };
    };
    connect(&m_keyring, &Keyring::collectionCreated, this, serviceSignal("CollectionCreated"));
    connect(&m_keyring, &Keyring::collectionDeleted, this, serviceSignal("CollectionDeleted"));
    connect(&m_keyring, &Keyring::collectionChanged, this, serviceSignal("CollectionChanged"));
    auto lockSignal = [this] {
        // "Locked" differs per program; this tells clients to ask again.
        for (const QString &id : visibleIds())
            propertiesChanged(collectionPath(id), kCollection, {{"Locked", collectionLocked({}, id)}});
    };
    connect(&m_keyring, &Keyring::stateChanged, this, lockSignal);
    connect(&broker, &Broker::graceChanged, this, lockSignal);
}

SecretService::~SecretService() = default;

bool SecretService::registerObject()
{
    return m_bus.registerVirtualObject(kRoot, this, QDBusConnection::SubPath);
}

// ---- paths ------------------------------------------------------------------------------------------------
QString SecretService::collectionPath(const QString &cid) const { return kRoot + "/collection/" + cid; }
QString SecretService::itemPath(const QString &cid, const QString &iid) const { return kRoot + "/collection/" + cid + "/" + iid; }

SecretService::Target SecretService::parse(const QString &path) const
{
    Target t;
    if (path == kRoot) {
        t.kind = Kind::Service;
        return t;
    }
    if (!path.startsWith(kRoot + "/")) return t;
    const QStringList parts = path.mid(kRoot.size() + 1).split('/');
    if (parts.size() == 2 && parts[0] == "session" && m_sessions.contains(parts[1])) {
        t.kind = Kind::Session;
        t.id = parts[1];
    } else if (parts.size() == 2 && parts[0] == "prompt" && m_prompts.contains(parts[1])) {
        t.kind = Kind::Prompt;
        t.id = parts[1];
    } else if ((parts[0] == "collection" || parts[0] == "aliases") && (parts.size() == 2 || parts.size() == 3)) {
        // (in a box every alias is its own keyring: "default", "login", "session"…)
        t.cid = parts[0] != "aliases" ? parts[1] : boxMode() ? m_scope : m_keyring.aliasTarget(parts[1]);
        if (t.cid.isEmpty() || !visible(t.cid) || !m_keyring.collectionIds().contains(t.cid)) return Target();
        t.kind = Kind::Collection;
        if (parts.size() == 3) {
            t.kind = Kind::Item;
            t.iid = parts[2];
            if (m_placeholders.contains(t.iid) && m_placeholders.value(t.iid).cid == t.cid) {
                t.placeholder = true;
            } else {
                const Collection *c = m_keyring.collection(t.cid);
                const Item *it = c ? c->item(t.iid) : nullptr;
                if (!it || it->meta.value("deleted").toInteger() > 0) return Target();
            }
        }
    }
    return t;
}

QString SecretService::resolve(const Target &t) const
{
    if (!t.placeholder) return t.iid;
    const Placeholder p = m_placeholders.value(t.iid);
    const QStringList found = matching(p.cid, p.attributes);
    return found.value(0);
}

QList<QDBusObjectPath> SecretService::itemsOf(const QString &cid) const
{
    QList<QDBusObjectPath> list;
    const Collection *c = m_keyring.collection(cid);
    if (!c) return list;
    for (const Item &it : c->items)
        if (it.meta.value("deleted").toInteger() == 0) list.append(QDBusObjectPath(itemPath(cid, it.id)));
    return list;
}

QStringList SecretService::matching(const QString &cid, const StringMap &attributes) const
{
    QStringList out;
    const Collection *c = m_keyring.collection(cid);
    if (!c || !c->isMetaOpen()) return out;
    for (const Item &it : c->items)
        if (it.meta.value("deleted").toInteger() == 0 && matches(it.meta.value("attributes").toObject(), attributes)) out.append(it.id);
    return out;
}

QString SecretService::placeholderFor(const Caller &c, const QString &cid, const StringMap &attributes)
{
    for (auto it = m_placeholders.begin(); it != m_placeholders.end();) {
        if (it->until < nowMs()) it = m_placeholders.erase(it);
        else if (it->owner == c.busName && it->cid == cid && it->attributes == attributes) {
            it->until = nowMs() + kPlaceholderLife;
            return it.key();
        } else ++it;
    }
    const QString id = QStringLiteral("lookup_%1").arg(m_next++);
    m_placeholders.insert(id, {c.busName, cid, attributes, nowMs() + kPlaceholderLife});
    watch(c.busName);
    return id;
}

Caller SecretService::caller(const QDBusMessage &m)
{
    const QString name = m.service();
    auto it = m_callerCache.constFind(name);
    if (it != m_callerCache.cend() && nowMs() - it->second < 2000) return it->first;
    const Caller c = boxMode() ? m_callers->resolve(name) : m_broker.callers().resolve(name);
    m_callerCache.insert(name, {c, nowMs()});
    return c;
}

// ---- the person's, or one box's -----------------------------------------------------------------------------
bool SecretService::visible(const QString &cid) const
{
    return boxMode() ? cid == m_scope : !Keyring::isBoxCollection(cid);
}

QStringList SecretService::visibleIds() const
{
    QStringList ids;
    for (const QString &id : m_keyring.collectionIds())
        if (visible(id)) ids.append(id);
    return ids;
}

QString SecretService::boxScope()
{
    if (!boxMode()) return {};
    return m_keyring.collectionIds().contains(m_scope) ? m_scope : m_keyring.openBoxCollection(m_box);
}

QString SecretService::refusal(const Caller &c) const
{
    if (!boxMode()) return {};
    QString name, path;
    bool box = false;
    if (CallerResolver::containerParts(c.exe, &name, &path, &box) && box && name == m_box) return {};
    return QStringLiteral("Only the programs of the Linux box “%1” use its keyring").arg(m_box);
}

bool SecretService::mayRead(const Caller &c, const QString &cid, const QString &iid) const
{
    // In a box: anything in its own keyring, while the keyring is open
    if (boxMode()) return cid == m_scope && m_keyring.isOpen() && refusal(c).isEmpty();
    return m_broker.mayRead(c, cid, iid);
}

void SecretService::consumeOnce(const Caller &c, const QString &cid, const QString &iid)
{
    if (!boxMode()) m_broker.consumeOnce(c, cid, iid);
}

QString SecretService::brokerName(const QString &busName) const
{
    return boxMode() ? QStringLiteral("box/%1/%2").arg(m_box, busName) : busName;
}

Caller SecretService::forBroker(const Caller &c) const
{
    Caller b = c;
    b.busName = brokerName(c.busName);
    return b;
}

void SecretService::watch(const QString &busName)
{
    if (!m_watcher.watchedServices().contains(busName)) m_watcher.addWatchedService(busName);
}

void SecretService::nameGone(const QString &busName)
{
    m_watcher.removeWatchedService(busName);
    m_callerCache.remove(busName);
    for (auto it = m_sessions.begin(); it != m_sessions.end();) {
        if (it->owner == busName) it = m_sessions.erase(it);
        else ++it;
    }
    for (auto it = m_placeholders.begin(); it != m_placeholders.end();) {
        if (it->owner == busName) it = m_placeholders.erase(it);
        else ++it;
    }
    for (auto it = m_prompts.begin(); it != m_prompts.end();) {
        if (it->owner == busName && !it->started) it = m_prompts.erase(it);
        else ++it;
    }
    if (m_callers) m_callers->forget(busName);
    m_broker.cancelFor(brokerName(busName));
}

// ---- who may see what ------------------------------------------------------------------------------------
bool SecretService::collectionLocked(const Caller &c, const QString &cid) const
{
    if (!m_keyring.isOpen()) return true;
    if (boxMode()) return cid != m_scope;
    if (cid == Keyring::kPasswords) return c.busName.isEmpty() ? !m_keyring.isPasswordsOpen() : !m_broker.hasGrace(c);
    return false;
}

bool SecretService::itemLocked(const Caller &c, const Target &t)
{
    const QString iid = resolve(t);
    return iid.isEmpty() || !mayRead(c, t.cid, iid);
}

// ---- dispatch -------------------------------------------------------------------------------------------------
bool SecretService::handleMessage(const QDBusMessage &m, const QDBusConnection &)
{
    if (m.type() != QDBusMessage::MethodCallMessage) return false;
    const QString iface = m.interface();
    if (iface == "org.freedesktop.DBus.Introspectable" || iface == "org.freedesktop.DBus.Peer") return false;
    const Target t = parse(m.path());
    if (t.kind == Kind::None) {
        error(m, "org.freedesktop.DBus.Error.UnknownObject", QStringLiteral("No such object: %1").arg(m.path()));
        return true;
    }
    const Caller c = caller(m);
    if (const QString why = refusal(c); !why.isEmpty()) {
        error(m, "org.freedesktop.DBus.Error.AccessDenied", why);
        return true;
    }
    if (iface == kProps) {
        properties(m, c, t);
        return true;
    }
    switch (t.kind) {
    case Kind::Service: service(m, c); break;
    case Kind::Collection: collection(m, c, t); break;
    case Kind::Item: item(m, c, t); break;
    case Kind::Session:
        if (m.member() == "Close" && m_sessions.value(t.id).owner == c.busName) {
            m_sessions.remove(t.id);
            reply(m);
        } else {
            error(m, "org.freedesktop.DBus.Error.UnknownMethod", m.member());
        }
        break;
    case Kind::Prompt: {
        auto it = m_prompts.find(t.id);
        if (it->owner != c.busName) {
            error(m, "org.freedesktop.DBus.Error.AccessDenied", QStringLiteral("Not your prompt"));
            break;
        }
        const QString path = m.path(), id = t.id;
        if (m.member() == "Prompt") {
            reply(m);
            if (it->started) break;
            it->started = true;
            auto run = it->run;
            run([this, path, id](bool dismissed, const QVariant &result) {
                if (!m_prompts.contains(id)) return;   // dismissed meanwhile
                const PromptObject p = m_prompts.take(id);
                QVariant value = result;
                if (dismissed || !value.isValid())
                    value = p.resultType == "o" ? QVariant::fromValue(none()) : QVariant::fromValue(QList<QDBusObjectPath>());
                signal(path, kPrompt, "Completed", {dismissed, QVariant::fromValue(QDBusVariant(value))});
            });
        } else if (m.member() == "Dismiss") {
            reply(m);
            const PromptObject p = m_prompts.take(id);
            m_broker.cancelFor(brokerName(p.owner));
            const QVariant empty = p.resultType == "o" ? QVariant::fromValue(none()) : QVariant::fromValue(QList<QDBusObjectPath>());
            signal(path, kPrompt, "Completed", {true, QVariant::fromValue(QDBusVariant(empty))});
        } else {
            error(m, "org.freedesktop.DBus.Error.UnknownMethod", m.member());
        }
        break;
    }
    case Kind::None: break;
    }
    return true;
}

QString SecretService::introspect(const QString &path) const
{
    const Target t = parse(path);
    QString xml;
    switch (t.kind) {
    case Kind::Service:
        xml = QString::fromLatin1(kServiceXml);
        xml += "  <node name=\"collection\"/>\n  <node name=\"aliases\"/>\n";
        break;
    case Kind::Collection:
        xml = QString::fromLatin1(kCollectionXml);
        for (const QDBusObjectPath &p : itemsOf(t.cid)) xml += "  <node name=\"" + p.path().section('/', -1) + "\"/>\n";
        break;
    case Kind::Item: xml = QString::fromLatin1(kItemXml); break;
    case Kind::Session: xml = QString::fromLatin1(kSessionXml); break;
    case Kind::Prompt: xml = QString::fromLatin1(kPromptXml); break;
    case Kind::None:
        if (path == kRoot + "/collection")
            for (const QString &id : visibleIds()) xml += "  <node name=\"" + id + "\"/>\n";
        break;
    }
    return xml;
}

// ---- Service ------------------------------------------------------------------------------------------------------
void SecretService::service(const QDBusMessage &m, const Caller &c)
{
    const QString member = m.member();
    const QVariantList args = m.arguments();
    if (member == "OpenSession" && args.size() == 2) {
        const QString algorithm = args[0].toString();
        const QVariant input = qdbus_cast<QDBusVariant>(args[1]).variant();
        Session s;
        s.owner = c.busName;
        QVariant output;
        if (algorithm == "plain") {
            output = QString();
        } else if (algorithm == kDh) {
            QByteArray serverPublic;
            s.key = std::make_shared<SecureBytes>();
            if (!crypto::dhServer(input.toByteArray(), &serverPublic, s.key.get())) {
                error(m, "org.freedesktop.DBus.Error.InvalidArgs", QStringLiteral("Bad DH public value"));
                return;
            }
            s.dh = true;
            output = serverPublic;
        } else {
            error(m, "org.freedesktop.DBus.Error.NotSupported", QStringLiteral("Unsupported algorithm: %1").arg(algorithm));
            return;
        }
        const QString id = QString::number(m_next++);
        m_sessions.insert(id, std::move(s));
        watch(c.busName);
        reply(m, {QVariant::fromValue(QDBusVariant(output)), QVariant::fromValue(QDBusObjectPath(kRoot + "/session/" + id))});
    } else if (member == "SearchItems" && args.size() == 1) {
        const StringMap attributes = qdbus_cast<StringMap>(args[0]);
        QList<QDBusObjectPath> unlocked, locked;
        for (const QString &cid : visibleIds()) {
            const Collection *col = m_keyring.collection(cid);
            if (!col) continue;
            if (!col->isMetaOpen()) {
                // Nothing about locked items can be read: one stand-in per search.
                if (cid != Keyring::kPasswords && !col->items.isEmpty())
                    locked.append(QDBusObjectPath(itemPath(cid, placeholderFor(c, cid, attributes))));
                continue;
            }
            for (const QString &iid : matching(cid, attributes))
                (mayRead(c, cid, iid) ? unlocked : locked).append(QDBusObjectPath(itemPath(cid, iid)));
        }
        reply(m, {QVariant::fromValue(unlocked), QVariant::fromValue(locked)});
    } else if (member == "Unlock" && args.size() == 1) {
        unlock(m, c, qdbus_cast<QList<QDBusObjectPath>>(args[0]));
    } else if (boxMode() && (member == "Lock" || member == "LockService")) {
        // A box doesn't lock the person's keyring (nothing of its own is locked: it's open with the login)
        if (member == "Lock") reply(m, {QVariant::fromValue(QList<QDBusObjectPath>()), QVariant::fromValue(none())});
        else reply(m);
    } else if (member == "Lock" && args.size() == 1) {
        QList<QDBusObjectPath> done;
        bool all = false, passwords = false;
        for (const QDBusObjectPath &p : qdbus_cast<QList<QDBusObjectPath>>(args[0])) {
            const Target t = parse(p.path());
            if (t.kind != Kind::Collection && t.kind != Kind::Item) continue;
            (t.cid == Keyring::kPasswords ? passwords : all) = true;
            done.append(p);
        }
        if (all) m_broker.lockAll();
        else if (passwords) m_broker.endGrace();
        reply(m, {QVariant::fromValue(done), QVariant::fromValue(none())});
    } else if (member == "LockService") {
        m_broker.lockAll();
        reply(m);
    } else if (member == "GetSecrets" && args.size() == 2) {
        const QString session = qdbus_cast<QDBusObjectPath>(args[1]).path();
        const QString sid = session.section('/', -1);
        if (!m_sessions.contains(sid) || m_sessions.value(sid).owner != c.busName) {
            error(m, kErrNoSession, QStringLiteral("No such session"));
            return;
        }
        SecretMap out;
        for (const QDBusObjectPath &p : qdbus_cast<QList<QDBusObjectPath>>(args[0])) {
            const Target t = parse(p.path());
            if (t.kind != Kind::Item) continue;
            const QString iid = resolve(t);
            if (iid.isEmpty() || !mayRead(c, t.cid, iid)) continue;
            SecureBytes plain;
            SecretStruct s;
            if (!m_keyring.readSecret(t.cid, iid, Keyring::kValue, &plain)) continue;
            const Item *it = m_keyring.collection(t.cid)->item(iid);
            if (!encode(session, plain, it->meta.value("contentType").toString("text/plain"), &s)) continue;
            out.insert(p, s);
            consumeOnce(c, t.cid, iid);
            if (t.cid == Keyring::kPasswords) m_keyring.markUsed(iid);
        }
        reply(m, {QVariant::fromValue(out)});
    } else if (member == "ReadAlias" && args.size() == 1) {
        const QString cid = boxMode() ? m_scope : m_keyring.aliasTarget(args[0].toString());
        reply(m, {QVariant::fromValue(cid.isEmpty() || !m_keyring.collectionIds().contains(cid) ? none()
                                                                                               : QDBusObjectPath(collectionPath(cid)))});
    } else if (member == "SetAlias" && args.size() == 2) {
        const QString path = qdbus_cast<QDBusObjectPath>(args[1]).path();
        const Target t = parse(path);
        if (boxMode()) {
            // Every alias already is the box's keyring
            if (t.kind == Kind::Collection) reply(m);
            else error(m, "org.freedesktop.DBus.Error.AccessDenied", QStringLiteral("In a Linux box every alias is its own keyring"));
            return;
        }
        if (path != "/" && t.kind != Kind::Collection) {
            error(m, kErrNoObject, QStringLiteral("No such collection"));
            return;
        }
        if (!m_keyring.setAlias(args[0].toString(), path == "/" ? QString() : t.cid)) {
            error(m, "org.freedesktop.DBus.Error.AccessDenied", QStringLiteral("That alias can’t be changed"));
            return;
        }
        reply(m);
    } else if (boxMode() && member == "CreateCollection" && args.size() == 2) {
        // A box has one: its own (made now, or once the keyring is open)
        if (const QString id = boxScope(); !id.isEmpty()) {
            reply(m, {QVariant::fromValue(QDBusObjectPath(collectionPath(id))), QVariant::fromValue(none())});
            return;
        }
        const QString prompt = newPrompt(c.busName, "o", [this, c](auto complete) {
            m_broker.ensureOpen(forBroker(c), guarded([this, complete](bool ok) {
                const QString id = ok ? boxScope() : QString();
                complete(!ok, id.isEmpty() ? QVariant() : QVariant::fromValue(QDBusObjectPath(collectionPath(id))));
            }));
        });
        reply(m, {QVariant::fromValue(none()), QVariant::fromValue(QDBusObjectPath(prompt))});
    } else if (member == "CreateCollection" && args.size() == 2) {
        const QVariantMap props = qdbus_cast<QVariantMap>(args[0]);
        const QString alias = args[1].toString();
        const QString existing = alias.isEmpty() ? QString() : m_keyring.aliasTarget(alias);
        if (!existing.isEmpty() && m_keyring.collectionIds().contains(existing)) {
            reply(m, {QVariant::fromValue(QDBusObjectPath(collectionPath(existing))), QVariant::fromValue(none())});
            return;
        }
        const QString label = props.value("org.freedesktop.Secret.Collection.Label").toString();
        auto make = [this, label, alias]() -> QString {
            const QString id = m_keyring.createCollection(label.isEmpty() ? tr("Untitled") : label);
            if (!id.isEmpty() && !alias.isEmpty()) m_keyring.setAlias(alias, id);
            return id;
        };
        if (m_keyring.isOpen()) {
            const QString id = make();
            if (id.isEmpty()) error(m, "org.freedesktop.DBus.Error.Failed", QStringLiteral("Couldn’t create the collection"));
            else reply(m, {QVariant::fromValue(QDBusObjectPath(collectionPath(id))), QVariant::fromValue(none())});
            return;
        }
        const QString prompt = newPrompt(c.busName, "o", [this, c, make](auto complete) {
            m_broker.ensureOpen(c, guarded([this, make, complete](bool ok) {
                const QString id = ok ? make() : QString();
                complete(!ok, id.isEmpty() ? QVariant() : QVariant::fromValue(QDBusObjectPath(collectionPath(id))));
            }));
        });
        reply(m, {QVariant::fromValue(none()), QVariant::fromValue(QDBusObjectPath(prompt))});
    } else {
        error(m, "org.freedesktop.DBus.Error.UnknownMethod", QStringLiteral("No method %1 here").arg(member));
    }
}

void SecretService::unlock(const QDBusMessage &m, const Caller &c, const QList<QDBusObjectPath> &objects)
{
    // What each object needs: the login keyring open, the re-ask (passwords),
    // or another program's permission (an item it saved).
    auto state = [this, c](const QDBusObjectPath &p, bool *needsOpen, bool *needsReask, QString *needsAccess, QString *what) {
        const Target t = parse(p.path());
        if (t.kind != Kind::Collection && t.kind != Kind::Item) return false;
        if (t.cid == Keyring::kPasswords) {
            if (m_keyring.isOpen() && m_broker.hasGrace(c)) return true;
            *needsReask = true;
            const Collection *col = m_keyring.collection(t.cid);
            const Item *it = col && t.kind == Kind::Item ? col->item(t.iid) : nullptr;
            if (it && what->isEmpty()) *what = it->meta.value("sites").toArray().at(0).toString(it->meta.value("title").toString());
            return false;
        }
        if (!m_keyring.isOpen()) {
            *needsOpen = true;
            return false;
        }
        if (t.kind == Kind::Collection) return true;
        const QString iid = resolve(t);
        if (iid.isEmpty()) return false;
        if (mayRead(c, t.cid, iid)) return true;
        *needsAccess = t.cid + "/" + iid;
        return false;
    };
    QList<QDBusObjectPath> unlocked;
    bool needsOpen = false, needsReask = false;
    QStringList access;
    QString what;
    for (const QDBusObjectPath &p : objects) {
        QString a;
        if (state(p, &needsOpen, &needsReask, &a, &what)) unlocked.append(p);
        else if (!a.isEmpty() && !access.contains(a)) access.append(a);
    }
    if (!needsOpen && !needsReask && access.isEmpty()) {
        reply(m, {QVariant::fromValue(unlocked), QVariant::fromValue(none())});
        return;
    }
    const QString prompt = newPrompt(c.busName, "ao", [this, c, objects, needsOpen, needsReask, what, state](auto complete) {
        // The steps run one after another; each prompt waits for the last.
        auto result = [this, c, objects, state]() {
            QList<QDBusObjectPath> list;
            for (const QDBusObjectPath &p : objects) {
                bool o = false, r = false;
                QString a, w;
                if (state(p, &o, &r, &a, &w)) list.append(p);
            }
            return QVariant::fromValue(list);
        };
        // Ask for each item another program saved, one prompt at a time. The
        // function holds itself only weakly; each pending answer holds it.
        auto askAccess = std::make_shared<std::function<void()>>();
        auto denied = std::make_shared<QStringList>();
        std::weak_ptr<std::function<void()>> weak = askAccess;
        *askAccess = [this, c, objects, state, result, complete, weak, denied]() {
            for (const QDBusObjectPath &p : objects) {
                bool o = false, r = false;
                QString a, w;
                if (state(p, &o, &r, &a, &w) || a.isEmpty() || denied->contains(a)) continue;
                const QString cid = a.section('/', 0, 0), iid = a.section('/', 1);
                auto self = weak.lock();
                m_broker.askAccess(c, cid, iid, guarded([self, denied, a](bool ok) {
                    // Not allowed: leave it out and go on with the rest.
                    if (!ok) denied->append(a);
                    (*self)();
                }));
                return;
            }
            complete(false, result());
        };
        auto afterOpen = [this, c, needsReask, what, complete, askAccess](bool ok) {
            if (!ok) {
                complete(true, {});
                return;
            }
            if (!needsReask) {
                (*askAccess)();
                return;
            }
            m_broker.reask(c, "use", what, guarded([complete, askAccess](bool ok) {
                if (!ok) complete(true, {});
                else (*askAccess)();
            }));
        };
        if (needsOpen) m_broker.ensureOpen(forBroker(c), guarded(afterOpen));
        else afterOpen(true);
    });
    reply(m, {QVariant::fromValue(unlocked), QVariant::fromValue(QDBusObjectPath(prompt))});
}

// ---- Collection ------------------------------------------------------------------------------------------------------
void SecretService::collection(const QDBusMessage &m, const Caller &c, const Target &t)
{
    const QString member = m.member();
    const QVariantList args = m.arguments();
    if (member == "SearchItems" && args.size() == 1) {
        const StringMap attributes = qdbus_cast<StringMap>(args[0]);
        QList<QDBusObjectPath> list;
        const Collection *col = m_keyring.collection(t.cid);
        if (col && !col->isMetaOpen() && t.cid != Keyring::kPasswords && !col->items.isEmpty())
            list.append(QDBusObjectPath(itemPath(t.cid, placeholderFor(c, t.cid, attributes))));
        for (const QString &iid : matching(t.cid, attributes)) list.append(QDBusObjectPath(itemPath(t.cid, iid)));
        reply(m, {QVariant::fromValue(list)});
    } else if (member == "CreateItem" && args.size() == 3) {
        createItem(m, c, t);
    } else if (member == "Delete") {
        if (boxMode()) {
            error(m, "org.freedesktop.DBus.Error.AccessDenied", QStringLiteral("A Linux box’s keyring goes only with the box, in Lockers"));
            return;
        }
        if (t.cid == Keyring::kLogin || t.cid == Keyring::kPasswords) {
            error(m, "org.freedesktop.DBus.Error.AccessDenied", QStringLiteral("This collection is part of Zirah and can’t be deleted"));
            return;
        }
        if (collectionLocked(c, t.cid)) {
            error(m, kErrLocked, QStringLiteral("The keyring is locked"));
            return;
        }
        m_keyring.deleteCollection(t.cid);
        reply(m, {QVariant::fromValue(none())});
    } else {
        error(m, "org.freedesktop.DBus.Error.UnknownMethod", QStringLiteral("No method %1 here").arg(member));
    }
}

// A box's keyring holds what a box's apps keep (sign-ins, tokens), not a box's
// files: so much and no more, and not written over and over (each write saves
// the whole file), so a box can't fill or stall the person's keyring
QString SecretService::boxTooMuch(const QString &cid, qsizetype secretSize, const QString &label, const StringMap &attributes)
{
    if (!boxMode()) return {};
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    while (!m_boxWrites.isEmpty() && now - m_boxWrites.constFirst() > 60000) m_boxWrites.removeFirst();
    if (m_boxWrites.size() >= kBoxWritesPerMinute) return QStringLiteral("A box's keyring takes %1 changes a minute").arg(kBoxWritesPerMinute);
    if (secretSize > kBoxSecretMost) return QStringLiteral("A box's keyring keeps secrets of up to 1 MB");
    if (label.size() > 4096 || attributes.size() > 64) return QStringLiteral("Too long a name, or too many attributes, for a box's keyring");
    qsizetype adding = secretSize * 4 / 3 + label.size() * 2;
    for (auto it = attributes.cbegin(); it != attributes.cend(); ++it) {
        if (it.key().size() > 1024 || it.value().size() > 4096) return QStringLiteral("Too long an attribute for a box's keyring");
        adding += (it.key().size() + it.value().size()) * 2;
    }
    qsizetype kept = 0;
    if (const Collection *c = m_keyring.collection(cid))
        for (const Item &it : c->items) {
            kept += it.sealedMeta.size();
            for (const QString &v : it.secrets) kept += v.size();
        }
    if (kept + adding > kBoxBytesMost) return QStringLiteral("A box's keyring keeps up to 8 MB in all");
    m_boxWrites.append(now);
    return {};
}

void SecretService::createItem(const QDBusMessage &m, const Caller &c, const Target &t)
{
    const QVariantList args = m.arguments();
    if (collectionLocked(c, t.cid)) {
        error(m, kErrLocked, QStringLiteral("The collection is locked"));
        return;
    }
    const QVariantMap props = qdbus_cast<QVariantMap>(args[0]);
    const SecretStruct secret = qdbus_cast<SecretStruct>(args[1]);
    const bool replace = args[2].toBool();
    SecureBytes plain;
    QString why;
    if (!decode(c, secret, &plain, &why)) {
        error(m, why == "session" ? kErrNoSession : QStringLiteral("org.freedesktop.DBus.Error.InvalidArgs"),
              why == "session" ? QStringLiteral("No such session") : why);
        return;
    }
    const QString label = props.value(kItem + ".Label").toString();
    const QVariant attrsVariant = props.value(kItem + ".Attributes");
    const StringMap attributes = attrsVariant.isValid() ? qdbus_cast<StringMap>(attrsVariant) : StringMap();
    if (const QString too = boxTooMuch(t.cid, qsizetype(plain.size()), label, attributes); !too.isEmpty()) {
        error(m, "org.freedesktop.DBus.Error.LimitsExceeded", too);
        return;
    }
    QString iid;
    if (replace) {
        // Only an item this program could read is replaced; another
        // program's item with the same attributes stays as it was.
        for (const QString &id : matching(t.cid, attributes)) {
            const Item *it = m_keyring.collection(t.cid)->item(id);
            if (toStringMap(it->meta.value("attributes").toObject()) == attributes || t.cid == Keyring::kPasswords)
                if (mayRead(c, t.cid, id)) {
                    iid = id;
                    break;
                }
        }
    }
    // (a box's: a thousand items at most; one replaced doesn't count)
    if (iid.isEmpty() && boxMode())
        if (const Collection *col = m_keyring.collection(t.cid); col && col->items.size() >= kBoxItemsMost) {
            error(m, "org.freedesktop.DBus.Error.LimitsExceeded", QStringLiteral("A box's keyring keeps up to %1 items").arg(kBoxItemsMost));
            return;
        }
    QByteArray value = plain.toByteArray();
    bool ok = false;
    if (!iid.isEmpty()) {
        QJsonObject meta = m_keyring.collection(t.cid)->item(iid)->meta;
        meta.insert("label", label);
        if (t.cid == Keyring::kPasswords) {
            meta.insert("title", label.isEmpty() ? meta.value("title").toString() : label);
            meta.insert("attributes", toJson(attributes));
            meta.insert("attributes", Keyring::entryAttributes(meta));
        } else {
            meta.insert("attributes", toJson(attributes));
        }
        meta.insert("contentType", secret.contentType.isEmpty() ? QStringLiteral("text/plain") : secret.contentType);
        ok = m_keyring.setItemMeta(t.cid, iid, meta) && m_keyring.setItemSecret(t.cid, iid, value);
    } else if (t.cid == Keyring::kPasswords) {
        EntryChanges e;
        e.kind = QStringLiteral("login");
        e.title = label;
        e.username = attributes.value("username", attributes.value("user"));
        QString site;
        for (const char *k : {"site", "url", "origin", "server", "host", "domain"})
            if (site.isEmpty()) site = attributes.value(QLatin1String(k));
        e.sites = site.isEmpty() ? QStringList() : QStringList{site};
        e.password = QString::fromUtf8(value);
        iid = m_keyring.addEntry(std::move(e), {{"attributes", toJson(attributes)}, {"creator", c.exe}});
        ok = !iid.isEmpty();
    } else {
        QJsonObject meta{{"label", label},
                         {"attributes", toJson(attributes)},
                         {"contentType", secret.contentType.isEmpty() ? QStringLiteral("text/plain") : secret.contentType},
                         {"allowed", QJsonArray()}};
        Broker::setCreator(meta, c);
        iid = m_keyring.addItem(t.cid, meta, value);
        ok = !iid.isEmpty();
    }
    wipe(value);
    if (!ok) {
        error(m, "org.freedesktop.DBus.Error.Failed", QStringLiteral("The item couldn’t be saved: %1").arg(m_keyring.lastError()));
        return;
    }
    reply(m, {QVariant::fromValue(QDBusObjectPath(itemPath(t.cid, iid))), QVariant::fromValue(none())});
}

// ---- Item -------------------------------------------------------------------------------------------------------------
void SecretService::item(const QDBusMessage &m, const Caller &c, const Target &t)
{
    const QString member = m.member();
    const QVariantList args = m.arguments();
    const QString iid = resolve(t);
    if (iid.isEmpty() || !mayRead(c, t.cid, iid)) {
        error(m, kErrLocked, QStringLiteral("The item is locked"));
        return;
    }
    if (member == "GetSecret" && args.size() == 1) {
        const QString session = qdbus_cast<QDBusObjectPath>(args[0]).path();
        const QString sid = session.section('/', -1);
        if (!m_sessions.contains(sid) || m_sessions.value(sid).owner != c.busName) {
            error(m, kErrNoSession, QStringLiteral("No such session"));
            return;
        }
        SecureBytes plain;
        SecretStruct s;
        const Item *it = m_keyring.collection(t.cid)->item(iid);
        if (!m_keyring.readSecret(t.cid, iid, Keyring::kValue, &plain)
            || !encode(session, plain, it->meta.value("contentType").toString("text/plain"), &s)) {
            error(m, "org.freedesktop.DBus.Error.Failed", QStringLiteral("The secret couldn’t be read"));
            return;
        }
        consumeOnce(c, t.cid, iid);
        if (t.cid == Keyring::kPasswords) m_keyring.markUsed(iid);
        reply(m, {QVariant::fromValue(s)});
    } else if (member == "SetSecret" && args.size() == 1) {
        SecureBytes plain;
        QString why;
        if (!decode(c, qdbus_cast<SecretStruct>(args[0]), &plain, &why)) {
            error(m, why == "session" ? kErrNoSession : QStringLiteral("org.freedesktop.DBus.Error.InvalidArgs"), why);
            return;
        }
        if (const QString too = boxTooMuch(t.cid, qsizetype(plain.size()), {}, {}); !too.isEmpty()) {
            error(m, "org.freedesktop.DBus.Error.LimitsExceeded", too);
            return;
        }
        QByteArray value = plain.toByteArray();
        const bool ok = m_keyring.setItemSecret(t.cid, iid, value);
        wipe(value);
        if (ok) reply(m);
        else error(m, "org.freedesktop.DBus.Error.Failed", m_keyring.lastError());
    } else if (member == "Delete") {
        if (const QString too = boxTooMuch(t.cid, 0, {}, {}); !too.isEmpty()) {
            error(m, "org.freedesktop.DBus.Error.LimitsExceeded", too);
            return;
        }
        const bool ok = t.cid == Keyring::kPasswords ? m_keyring.setDeleted(iid, true) : m_keyring.removeItem(t.cid, iid);
        if (ok) reply(m, {QVariant::fromValue(none())});
        else error(m, "org.freedesktop.DBus.Error.Failed", m_keyring.lastError());
    } else {
        error(m, "org.freedesktop.DBus.Error.UnknownMethod", QStringLiteral("No method %1 here").arg(member));
    }
}

// ---- properties --------------------------------------------------------------------------------------------------------
QVariantMap SecretService::propertiesOf(const Caller &c, const Target &t, QString *iface)
{
    QVariantMap p;
    if (t.kind == Kind::Service) {
        *iface = kService;
        QList<QDBusObjectPath> list;
        for (const QString &id : visibleIds()) list.append(QDBusObjectPath(collectionPath(id)));
        p.insert("Collections", QVariant::fromValue(list));
    } else if (t.kind == Kind::Collection) {
        *iface = kCollection;
        const Collection *col = m_keyring.collection(t.cid);
        p.insert("Items", QVariant::fromValue(itemsOf(t.cid)));
        p.insert("Label", col ? col->label : (t.cid == Keyring::kLogin ? tr("Login") : tr("Passwords")));
        p.insert("Locked", collectionLocked(c, t.cid));
        p.insert("Created", QVariant::fromValue(quint64(col ? col->created : 0)));
        p.insert("Modified", QVariant::fromValue(quint64(col ? col->modified : 0)));
    } else if (t.kind == Kind::Item) {
        *iface = kItem;
        const QString iid = resolve(t);
        const Collection *col = m_keyring.collection(t.cid);
        const Item *it = col && !iid.isEmpty() ? col->item(iid) : nullptr;
        p.insert("Locked", itemLocked(c, t));
        if (it) {
            p.insert("Label", it->meta.value("label").toString());
            p.insert("Attributes", QVariant::fromValue(toStringMap(it->meta.value("attributes").toObject())));
            p.insert("Created", QVariant::fromValue(quint64(it->meta.value("created").toInteger())));
            p.insert("Modified", QVariant::fromValue(quint64(it->meta.value("modified").toInteger())));
        } else {
            // A stand-in while locked: only what the search asked for.
            p.insert("Label", QString());
            p.insert("Attributes", QVariant::fromValue(m_placeholders.value(t.iid).attributes));
            p.insert("Created", QVariant::fromValue(quint64(0)));
            p.insert("Modified", QVariant::fromValue(quint64(0)));
        }
    }
    return p;
}

void SecretService::properties(const QDBusMessage &m, const Caller &c, const Target &t)
{
    const QVariantList args = m.arguments();
    QString iface;
    if (m.member() == "GetAll" && args.size() == 1) {
        const QVariantMap p = propertiesOf(c, t, &iface);
        reply(m, {args[0].toString().isEmpty() || args[0].toString() == iface ? p : QVariantMap()});
    } else if (m.member() == "Get" && args.size() == 2) {
        const QVariantMap p = propertiesOf(c, t, &iface);
        if (!p.contains(args[1].toString())) {
            error(m, "org.freedesktop.DBus.Error.UnknownProperty", args[1].toString());
            return;
        }
        reply(m, {QVariant::fromValue(QDBusVariant(p.value(args[1].toString())))});
    } else if (m.member() == "Set" && args.size() == 3) {
        const QString name = args[1].toString();
        const QVariant value = qdbus_cast<QDBusVariant>(args[2]).variant();
        bool ok = false;
        if (t.kind == Kind::Collection && name == "Label" && boxMode()) {
            // (its name is the box's)
            error(m, "org.freedesktop.DBus.Error.PropertyReadOnly", name);
            return;
        } else if (t.kind == Kind::Collection && name == "Label") {
            if (collectionLocked(c, t.cid)) {
                error(m, kErrLocked, QStringLiteral("The collection is locked"));
                return;
            }
            ok = m_keyring.setCollectionLabel(t.cid, value.toString());
        } else if (t.kind == Kind::Item && (name == "Label" || name == "Attributes")) {
            const QString iid = resolve(t);
            if (iid.isEmpty() || !mayRead(c, t.cid, iid)) {
                error(m, kErrLocked, QStringLiteral("The item is locked"));
                return;
            }
            if (const QString too = name == "Label" ? boxTooMuch(t.cid, 0, value.toString(), {}) : boxTooMuch(t.cid, 0, {}, qdbus_cast<StringMap>(value));
                !too.isEmpty()) {
                error(m, "org.freedesktop.DBus.Error.LimitsExceeded", too);
                return;
            }
            QJsonObject meta = m_keyring.collection(t.cid)->item(iid)->meta;
            if (name == "Label") {
                meta.insert("label", value.toString());
                if (t.cid == Keyring::kPasswords) meta.insert("title", value.toString());
            } else {
                meta.insert("attributes", toJson(qdbus_cast<StringMap>(value)));
            }
            if (t.cid == Keyring::kPasswords) meta.insert("attributes", Keyring::entryAttributes(meta));
            ok = m_keyring.setItemMeta(t.cid, iid, meta);
        } else {
            error(m, "org.freedesktop.DBus.Error.PropertyReadOnly", name);
            return;
        }
        if (ok) reply(m);
        else error(m, "org.freedesktop.DBus.Error.Failed", m_keyring.lastError());
    } else {
        error(m, "org.freedesktop.DBus.Error.UnknownMethod", m.member());
    }
}

// ---- secrets on the wire -------------------------------------------------------------------------------------------------
bool SecretService::decode(const Caller &c, const SecretStruct &s, SecureBytes *out, QString *why) const
{
    const QString sid = s.session.path().section('/', -1);
    auto it = m_sessions.constFind(sid);
    if (!s.session.path().startsWith(kRoot + "/session/") || it == m_sessions.cend() || it->owner != c.busName) {
        *why = QStringLiteral("session");
        return false;
    }
    if (!it->dh) {
        *out = SecureBytes(s.value.constData(), size_t(s.value.size()));
        return true;
    }
    if (!crypto::aes128CbcDecrypt(*it->key, s.parameters, s.value, out)) {
        *why = QStringLiteral("The secret couldn’t be decrypted");
        return false;
    }
    return true;
}

bool SecretService::encode(const QString &sessionPath, const SecureBytes &plain, const QString &contentType, SecretStruct *out) const
{
    const auto it = m_sessions.constFind(sessionPath.section('/', -1));
    if (it == m_sessions.cend()) return false;
    out->session = QDBusObjectPath(sessionPath);
    out->contentType = contentType;
    QByteArray value = plain.toByteArray();
    if (it->dh) {
        out->value = crypto::aes128CbcEncrypt(*it->key, value, &out->parameters);
        wipe(value);
        return !out->value.isEmpty();
    }
    // A plain session: the caller chose to have secrets in the clear.
    out->parameters.clear();
    out->value = value;
    wipe(value);
    return true;
}

// ---- plumbing -------------------------------------------------------------------------------------------------------------
QString SecretService::newPrompt(const QString &owner, const QString &resultType,
                                 std::function<void(std::function<void(bool, const QVariant &)>)> run)
{
    const QString id = QString::number(m_next++);
    m_prompts.insert(id, {owner, resultType, std::move(run), false});
    watch(owner);
    return kRoot + "/prompt/" + id;
}

void SecretService::reply(const QDBusMessage &m, const QVariantList &args)
{
    m_bus.send(m.createReply(args));
}

void SecretService::error(const QDBusMessage &m, const QString &name, const QString &text)
{
    m_bus.send(m.createErrorReply(name, text));
}

void SecretService::signal(const QString &path, const QString &iface, const QString &name, const QVariantList &args)
{
    QDBusMessage s = QDBusMessage::createSignal(path, iface, name);
    s.setArguments(args);
    m_bus.send(s);
}

void SecretService::propertiesChanged(const QString &path, const QString &iface, const QVariantMap &changed)
{
    signal(path, kProps, "PropertiesChanged", {iface, changed, QStringList()});
}
}
