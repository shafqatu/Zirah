#include "aihistory.h"
#include "aichats.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

#include <openssl/evp.h>
#include <openssl/rand.h>
#include <sys/stat.h>

// The Secret Service's secret: (session, parameters, value, content type)
struct AiSecret
{
    QDBusObjectPath session;
    QByteArray parameters, value;
    QString contentType;
};
Q_DECLARE_METATYPE(AiSecret)
typedef QMap<QDBusObjectPath, AiSecret> AiSecretMap;
Q_DECLARE_METATYPE(AiSecretMap)

QDBusArgument &operator<<(QDBusArgument &a, const AiSecret &s)
{
    a.beginStructure();
    a << s.session << s.parameters << s.value << s.contentType;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, AiSecret &s)
{
    a.beginStructure();
    a >> s.session >> s.parameters >> s.value >> s.contentType;
    a.endStructure();
    return a;
}

namespace {
const QString kSecrets = QStringLiteral("org.freedesktop.secrets");
const QString kSchema = QStringLiteral("org.zirah.AI.History");
qint64 now() { return QDateTime::currentSecsSinceEpoch(); }

QString configPath() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/ai.json"); }

void writePrivate(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(data);
    if (f.commit()) ::chmod(QFile::encodeName(path).constData(), 0600);
}
// Answers kept before 12 December 2026 say they came from "Ask Zirah"
void renamed(QVariantMap &e)
{
    if (e.value(QStringLiteral("source")).toString() == QLatin1String("Ask Zirah")) e.insert(QStringLiteral("source"), QStringLiteral("Ask Professor"));
}
}   // namespace

AiHistory::AiHistory(QObject *parent)
    : QObject(parent)
{
    qDBusRegisterMetaType<AiSecret>();
    qDBusRegisterMetaType<AiSecretMap>();
    // The item's attributes (a{ss}), on their own and inside the properties' variant
    qDBusRegisterMetaType<QMap<QString, QString>>();
    // Pictures: made-up entries, in memory only
    if (const QString sample = qEnvironmentVariable("ZIRAH_AI_SAMPLE"); !sample.isEmpty()) {
        QFile f(sample);
        const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
        if (o.contains(QLatin1String("sampleHistory"))) {
            m_sample = true;
            m_keepDays = o.value(QLatin1String("sampleKeepDays")).toInt(30);
            const qint64 t0 = now();
            for (const QJsonValue &v : o.value(QLatin1String("sampleHistory")).toArray()) {
                QVariantMap e = v.toObject().toVariantMap();
                const QString id = QString::number(QRandomGenerator::global()->generate64(), 36);
                const qint64 t = t0 - e.take(QStringLiteral("ago")).toLongLong();
                e.insert(QStringLiteral("id"), id);
                e.insert(QStringLiteral("t"), t);
                m_sampleEntries.insert(id, e);
                m_index.append(QVariantMap{{"id", id}, {"t", t}, {"source", e.value(QStringLiteral("source"))}, {"kind", e.value(QStringLiteral("kind"))},
                                           {"chars", e.value(QStringLiteral("question")).toString().size()}, {"deletesAt", t + qint64(m_keepDays) * 86400}});
            }
            // The chat window's: whole chats ("ago" for created and t), projects, About you
            for (const QJsonValue &v : o.value(QLatin1String("sampleChats")).toArray()) {
                QVariantMap c = v.toObject().toVariantMap();
                const QString id = c.value(QStringLiteral("id")).toString().isEmpty() ? QString::number(QRandomGenerator::global()->generate64(), 36)
                                                                                     : c.value(QStringLiteral("id")).toString();
                const qint64 t = t0 - c.take(QStringLiteral("ago")).toLongLong();
                c.insert(QStringLiteral("id"), id);
                c.insert(QStringLiteral("t"), t);
                if (!c.contains(QStringLiteral("created"))) c.insert(QStringLiteral("created"), t);
                m_chatCache.insert(id, c);
                const bool keep = c.value(QStringLiteral("starred")).toBool() || !c.value(QStringLiteral("project")).toString().isEmpty();
                m_index.append(QVariantMap{{"id", id}, {"t", t}, {"created", c.value(QStringLiteral("created"))}, {"source", QStringLiteral("Ask Professor")},
                                           {"kind", QStringLiteral("chat")}, {"chars", 0}, {"turns", c.value(QStringLiteral("turns")).toList().size()},
                                           {"keep", keep}, {"deletesAt", aichats::deletesAt(t, m_keepDays, keep)}});
            }
            std::sort(m_index.begin(), m_index.end(), [](const QVariant &a, const QVariant &b) {
                return a.toMap().value(QStringLiteral("t")).toLongLong() > b.toMap().value(QStringLiteral("t")).toLongLong();
            });
            m_projects = o.value(QLatin1String("sampleProjects")).toArray().toVariantList();
            m_profile = o.value(QLatin1String("sampleProfile")).toObject().toVariantMap();
            m_profileLoaded = true;
            m_defaults = o.value(QLatin1String("sampleDefaults")).toObject().toVariantMap();
            return;
        }
    }
    reload();
}

void AiHistory::reload()
{
    if (m_sample) return;
    QFile c(configPath());
    if (c.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(c.readAll()).object();
        m_keepDays = o.value(QLatin1String("keepDays")).toInt(30);
        m_defaults = o.value(QLatin1String("chatDefaults")).toObject().toVariantMap();
        m_enterSends = o.value(QLatin1String("enterSends")).toBool(true);
    }
    m_chatsLoaded = false;
    m_profileLoaded = false;
    m_chatCache.clear();
    QFile i(dir() + QStringLiteral("/index.json"));
    m_index.clear();
    if (i.open(QIODevice::ReadOnly)) m_index = QJsonDocument::fromJson(i.readAll()).array().toVariantList();
    for (QVariant &v : m_index) {
        QVariantMap e = v.toMap();
        renamed(e);
        v = e;
    }
    prune();
    emit changed();
    emit chatsChanged();
    emit profileChanged();
}

QString AiHistory::dir() const
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/ai/history");
}

void AiHistory::setKeepDays(int days)
{
    if (days != 0 && days != 1 && days != 7 && days != 30 && days != aichats::kUntilDeleted) return;
    m_keepDays = days;
    saveConfig();
    // Kept for less now: what's older goes at once (starred chats and chats in a project stay)
    QVariantList kept;
    for (const QVariant &v : std::as_const(m_index)) {
        QVariantMap e = v.toMap();
        e.insert(QStringLiteral("deletesAt"), aichats::deletesAt(e.value(QStringLiteral("t")).toLongLong(), days, e.value(QStringLiteral("keep")).toBool()));
        kept.append(e);
    }
    m_index = kept;
    prune();
    saveIndex();
    emit changed();
    emit chatsChanged();
}

double AiHistory::bytes() const
{
    double n = 0;
    if (m_sample) {
        for (const QVariantMap &e : m_sampleEntries) n += QJsonDocument(QJsonObject::fromVariantMap(e)).toJson(QJsonDocument::Compact).size() + 28;
        return n;
    }
    for (const QVariant &v : m_index) n += QFileInfo(dir() + QLatin1Char('/') + v.toMap().value(QStringLiteral("id")).toString() + QStringLiteral(".bin")).size();
    return n;
}

void AiHistory::saveIndex()
{
    if (m_sample) return;
    writePrivate(dir() + QStringLiteral("/index.json"), QJsonDocument(QJsonArray::fromVariantList(m_index)).toJson(QJsonDocument::Compact));
}

void AiHistory::prune()
{
    const qint64 t = now();
    QVariantList kept;
    bool gone = false;
    for (const QVariant &v : std::as_const(m_index)) {
        const QVariantMap e = v.toMap();
        if (aichats::goesNow(e, m_keepDays, t)) {
            const QString id = e.value(QStringLiteral("id")).toString();
            if (m_sample) m_sampleEntries.remove(id);
            else QFile::remove(dir() + QLatin1Char('/') + id + QStringLiteral(".bin"));
            m_chatCache.remove(id);
            gone = true;
        } else {
            kept.append(e);
        }
    }
    if (gone) {
        m_index = kept;
        saveIndex();
        m_chatsLoaded = false;
    }
}

// The key from the person's keyring, made the first time
QByteArray AiHistory::key()
{
    if (!m_key.isEmpty()) return m_key;
    // Not got: asked again after a while (each call blocks on the keyring)
    const qint64 t = QDateTime::currentMSecsSinceEpoch();
    if (m_triedAt != 0 && t - m_triedAt < 15000) return {};
    m_triedAt = t;
    const QString was = m_keyWhy;
    m_keyWhy = QStringLiteral("none");
    m_lockedItem.clear();
    auto done = [this, &was]() -> QByteArray {
        if (m_keyWhy != was) QMetaObject::invokeMethod(this, &AiHistory::changed, Qt::QueuedConnection);
        return m_key;
    };
    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusMessage open = QDBusMessage::createMethodCall(kSecrets, QStringLiteral("/org/freedesktop/secrets"), QStringLiteral("org.freedesktop.Secret.Service"),
                                                       QStringLiteral("OpenSession"));
    open << QStringLiteral("plain") << QVariant::fromValue(QDBusVariant(QString()));
    const QDBusMessage opened = bus.call(open, QDBus::Block, 10000);
    if (opened.type() != QDBusMessage::ReplyMessage || opened.arguments().size() < 2) return done();
    const QDBusObjectPath session = opened.arguments().at(1).value<QDBusObjectPath>();
    // Is the keyring itself open? (Else a key that's there reads as locked too)
    QDBusMessage lockedQ = QDBusMessage::createMethodCall(kSecrets, QStringLiteral("/org/freedesktop/secrets/aliases/default"),
                                                          QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    lockedQ << QStringLiteral("org.freedesktop.Secret.Collection") << QStringLiteral("Locked");
    const QDBusMessage lockedA = bus.call(lockedQ, QDBus::Block, 10000);
    const bool closed = lockedA.type() == QDBusMessage::ReplyMessage && !lockedA.arguments().isEmpty()
                        && lockedA.arguments().at(0).value<QDBusVariant>().variant().toBool();
    QDBusMessage search = QDBusMessage::createMethodCall(kSecrets, QStringLiteral("/org/freedesktop/secrets"), QStringLiteral("org.freedesktop.Secret.Service"),
                                                         QStringLiteral("SearchItems"));
    QMap<QString, QString> attrs{{QStringLiteral("xdg:schema"), kSchema}};
    search << QVariant::fromValue(attrs);
    const QDBusMessage found = bus.call(search, QDBus::Block, 10000);
    if (found.type() == QDBusMessage::ReplyMessage && !found.arguments().isEmpty()) {
        QList<QDBusObjectPath> unlocked;
        found.arguments().at(0).value<QDBusArgument>() >> unlocked;
        if (!unlocked.isEmpty()) {
            QDBusMessage get = QDBusMessage::createMethodCall(kSecrets, QStringLiteral("/org/freedesktop/secrets"), QStringLiteral("org.freedesktop.Secret.Service"),
                                                              QStringLiteral("GetSecrets"));
            get << QVariant::fromValue(QList<QDBusObjectPath>{unlocked.first()}) << QVariant::fromValue(session);
            const QDBusMessage got = bus.call(get, QDBus::Block, 60000);
            if (got.type() == QDBusMessage::ReplyMessage && !got.arguments().isEmpty()) {
                AiSecretMap map;
                got.arguments().at(0).value<QDBusArgument>() >> map;
                if (!map.isEmpty() && map.first().value.size() == 32) m_key = map.first().value;
            }
            if (!m_key.isEmpty()) m_keyWhy.clear();
            return done();
        }
        QList<QDBusObjectPath> locked;
        if (found.arguments().size() > 1) found.arguments().at(1).value<QDBusArgument>() >> locked;
        if (!locked.isEmpty()) {
            // The keyring is closed, or it's open and the key is another
            // program's (the desktop's professor card and this window, say)
            m_keyWhy = closed ? QStringLiteral("closed") : QStringLiteral("denied");
            if (!closed) m_lockedItem = locked.first().path();
            return done();
        }
    }
    if (closed) {
        m_keyWhy = QStringLiteral("closed");
        return done();
    }
    // None yet: make one, in the person's default collection
    QByteArray fresh(32, '\0');
    if (RAND_bytes(reinterpret_cast<unsigned char *>(fresh.data()), 32) != 1) return done();
    QVariantMap props{{QStringLiteral("org.freedesktop.Secret.Item.Label"), QStringLiteral("Zirah AI history")},
                      {QStringLiteral("org.freedesktop.Secret.Item.Attributes"), QVariant::fromValue(attrs)}};
    const AiSecret secret{session, QByteArray(), fresh, QStringLiteral("application/octet-stream")};
    QDBusMessage create = QDBusMessage::createMethodCall(kSecrets, QStringLiteral("/org/freedesktop/secrets/aliases/default"),
                                                         QStringLiteral("org.freedesktop.Secret.Collection"), QStringLiteral("CreateItem"));
    create << props << QVariant::fromValue(secret) << true;
    const QDBusMessage made = bus.call(create, QDBus::Block, 60000);
    if (made.type() == QDBusMessage::ReplyMessage) {
        m_key = fresh;
        m_keyWhy.clear();
    } else if (made.errorName() == QLatin1String("org.freedesktop.Secret.Error.IsLocked")) {
        m_keyWhy = QStringLiteral("closed");
    }
    return done();
}

// The keyring's own prompt: for a closed keyring, the login password; for
// another Zirah program's key, Allow. Asked from a click only.
void AiHistory::unlock()
{
    if (m_sample || !m_key.isEmpty() || !m_prompt.isEmpty()) return;
    const QString what = !m_lockedItem.isEmpty() ? m_lockedItem : QStringLiteral("/org/freedesktop/secrets/aliases/default");
    QDBusMessage call = QDBusMessage::createMethodCall(kSecrets, QStringLiteral("/org/freedesktop/secrets"), QStringLiteral("org.freedesktop.Secret.Service"),
                                                       QStringLiteral("Unlock"));
    call << QVariant::fromValue(QList<QDBusObjectPath>{QDBusObjectPath(what)});
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 30000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().size() < 2) { emit unlocked(false); return; }
        const QString prompt = r.arguments().at(1).value<QDBusObjectPath>().path();
        if (prompt.isEmpty() || prompt == QLatin1String("/")) {
            promptDone(false, QDBusVariant());
            return;
        }
        m_prompt = prompt;
        QDBusConnection::sessionBus().connect(kSecrets, prompt, QStringLiteral("org.freedesktop.Secret.Prompt"), QStringLiteral("Completed"),
                                              this, SLOT(promptDone(bool,QDBusVariant)));
        QDBusMessage show = QDBusMessage::createMethodCall(kSecrets, prompt, QStringLiteral("org.freedesktop.Secret.Prompt"), QStringLiteral("Prompt"));
        show << QString();
        QDBusConnection::sessionBus().asyncCall(show);
    });
}

void AiHistory::promptDone(bool dismissed, const QDBusVariant &)
{
    if (!m_prompt.isEmpty())
        QDBusConnection::sessionBus().disconnect(kSecrets, m_prompt, QStringLiteral("org.freedesktop.Secret.Prompt"), QStringLiteral("Completed"),
                                                 this, SLOT(promptDone(bool,QDBusVariant)));
    m_prompt.clear();
    m_triedAt = 0;      // look again now
    const bool ok = !dismissed && !key().isEmpty();
    emit changed();
    emit unlocked(ok);
}

bool AiHistory::keyReady() { return m_sample || !key().isEmpty(); }

QByteArray AiHistory::seal(const QByteArray &plain, const QByteArray &aad)
{
    const QByteArray k = key();
    if (k.size() != 32) return {};
    QByteArray nonce(12, '\0'), tag(16, '\0'), out(plain.size(), '\0');
    RAND_bytes(reinterpret_cast<unsigned char *>(nonce.data()), 12);
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    int len = 0, ok = 1;
    ok &= EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, reinterpret_cast<const unsigned char *>(k.constData()), reinterpret_cast<const unsigned char *>(nonce.constData()));
    ok &= EVP_EncryptUpdate(ctx, nullptr, &len, reinterpret_cast<const unsigned char *>(aad.constData()), int(aad.size()));
    ok &= EVP_EncryptUpdate(ctx, reinterpret_cast<unsigned char *>(out.data()), &len, reinterpret_cast<const unsigned char *>(plain.constData()), int(plain.size()));
    ok &= EVP_EncryptFinal_ex(ctx, nullptr, &len);
    ok &= EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, 16, tag.data());
    EVP_CIPHER_CTX_free(ctx);
    return ok ? nonce + out + tag : QByteArray();
}

QByteArray AiHistory::unseal(const QByteArray &sealed, const QByteArray &aad)
{
    const QByteArray k = key();
    if (k.size() != 32 || sealed.size() < 28) return {};
    const QByteArray nonce = sealed.left(12), tag = sealed.right(16), body = sealed.mid(12, sealed.size() - 28);
    QByteArray out(body.size(), '\0');
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    int len = 0, ok = 1;
    ok &= EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, reinterpret_cast<const unsigned char *>(k.constData()), reinterpret_cast<const unsigned char *>(nonce.constData()));
    ok &= EVP_DecryptUpdate(ctx, nullptr, &len, reinterpret_cast<const unsigned char *>(aad.constData()), int(aad.size()));
    ok &= EVP_DecryptUpdate(ctx, reinterpret_cast<unsigned char *>(out.data()), &len, reinterpret_cast<const unsigned char *>(body.constData()), int(body.size()));
    ok &= EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, 16, const_cast<char *>(tag.constData()));
    ok &= EVP_DecryptFinal_ex(ctx, nullptr, &len) > 0;
    EVP_CIPHER_CTX_free(ctx);
    return ok ? out : QByteArray();
}

QString AiHistory::add(const QVariantMap &entry)
{
    if (m_keepDays == 0) return {};
    const QString id = QString::number(QRandomGenerator::system()->generate64(), 36);
    QVariantMap e = entry;
    e.insert(QStringLiteral("id"), id);
    const qint64 t = e.value(QStringLiteral("t")).toLongLong() > 0 ? e.value(QStringLiteral("t")).toLongLong() : now();
    e.insert(QStringLiteral("t"), t);
    if (m_sample) {
        m_sampleEntries.insert(id, e);
    } else {
        const QByteArray sealed = seal(QJsonDocument(QJsonObject::fromVariantMap(e)).toJson(QJsonDocument::Compact), id.toUtf8());
        if (sealed.isEmpty()) return {};
        writePrivate(dir() + QLatin1Char('/') + id + QStringLiteral(".bin"), sealed);
    }
    qint64 chars = e.value(QStringLiteral("question")).toString().size();
    m_index.prepend(QVariantMap{{"id", id}, {"t", t}, {"source", e.value(QStringLiteral("source"))}, {"kind", e.value(QStringLiteral("kind"))},
                                {"chars", chars}, {"deletesAt", aichats::deletesAt(t, m_keepDays, false)}});
    saveIndex();
    m_chatsLoaded = false;
    emit changed();
    emit chatsChanged();
    return id;
}

void AiHistory::markUsed(const QString &id, const QString &what)
{
    QVariantMap e = open(id);
    if (e.isEmpty()) return;
    e.insert(QStringLiteral("used"), what);
    if (m_sample) {
        e.remove(QStringLiteral("deletesAt"));
        m_sampleEntries.insert(id, e);
        return;
    }
    const QByteArray sealed = seal(QJsonDocument(QJsonObject::fromVariantMap(e)).toJson(QJsonDocument::Compact), id.toUtf8());
    if (!sealed.isEmpty()) writePrivate(dir() + QLatin1Char('/') + id + QStringLiteral(".bin"), sealed);
}

QVariantMap AiHistory::open(const QString &id)
{
    QVariantMap e;
    if (m_sample) {
        e = m_sampleEntries.value(id);
    } else {
        QFile f(dir() + QLatin1Char('/') + id + QStringLiteral(".bin"));
        if (!f.open(QIODevice::ReadOnly)) return {};
        e = QJsonDocument::fromJson(unseal(f.readAll(), id.toUtf8())).object().toVariantMap();
        renamed(e);
    }
    if (e.isEmpty()) return {};
    for (const QVariant &v : std::as_const(m_index))
        if (v.toMap().value(QStringLiteral("id")).toString() == id) e.insert(QStringLiteral("deletesAt"), v.toMap().value(QStringLiteral("deletesAt")));
    return e;
}

QVariantList AiHistory::search(const QString &text)
{
    QVariantList out;
    for (const QVariant &v : std::as_const(m_index)) {
        const QVariantMap e = open(v.toMap().value(QStringLiteral("id")).toString());
        if (e.isEmpty()) continue;
        if (text.isEmpty() || e.value(QStringLiteral("question")).toString().contains(text, Qt::CaseInsensitive)
            || e.value(QStringLiteral("answer")).toString().contains(text, Qt::CaseInsensitive))
            out.append(e);
    }
    return out;
}

void AiHistory::remove(const QString &id)
{
    if (m_sample) m_sampleEntries.remove(id);
    else QFile::remove(dir() + QLatin1Char('/') + id + QStringLiteral(".bin"));
    QVariantList kept;
    for (const QVariant &v : std::as_const(m_index))
        if (v.toMap().value(QStringLiteral("id")).toString() != id) kept.append(v);
    m_index = kept;
    m_chatCache.remove(id);
    m_chatsLoaded = false;
    saveIndex();
    emit changed();
    emit chatsChanged();
}

void AiHistory::clear()
{
    if (!m_sample)
        for (const QVariant &v : std::as_const(m_index)) QFile::remove(dir() + QLatin1Char('/') + v.toMap().value(QStringLiteral("id")).toString() + QStringLiteral(".bin"));
    m_sampleEntries.clear();
    m_chatCache.clear();
    m_index.clear();
    m_chatsLoaded = false;
    saveIndex();
    emit changed();
    emit chatsChanged();
}

QVariantList AiHistory::perDay(int days) const
{
    QVariantList out;
    const QDate today = QDate::currentDate();
    for (int i = days - 1; i >= 0; --i) {
        const QDate d = today.addDays(-i);
        int n = 0;
        for (const QVariant &v : m_index)
            if (QDateTime::fromSecsSinceEpoch(v.toMap().value(QStringLiteral("t")).toLongLong()).date() == d) ++n;
        out.append(QVariantMap{{"date", d.toString(Qt::ISODate)}, {"count", n}, {"kept", m_keepDays < 0 || (m_keepDays > 0 && i < m_keepDays)}});
    }
    return out;
}

// ---- the chat window's whole chats, projects and profile (0.9.6) ----------------------------

void AiHistory::saveConfig()
{
    if (m_sample) return;
    QFile c(configPath());
    QJsonObject o;
    if (c.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(c.readAll()).object();
    c.close();
    o.insert(QStringLiteral("keepDays"), m_keepDays);
    o.insert(QStringLiteral("chatDefaults"), QJsonObject::fromVariantMap(m_defaults));
    o.insert(QStringLiteral("enterSends"), m_enterSends);
    writePrivate(configPath(), QJsonDocument(o).toJson(QJsonDocument::Indented));
}

void AiHistory::setChatDefaults(const QVariantMap &d)
{
    // Only the choices themselves: never words
    QVariantMap clean;
    for (const char *k : {"style", "creativity", "answerIn"})
        if (d.contains(QLatin1String(k))) clean.insert(QLatin1String(k), d.value(QLatin1String(k)).toString().left(16));
    if (d.contains(QStringLiteral("think"))) clean.insert(QStringLiteral("think"), d.value(QStringLiteral("think")).toBool());
    if (clean == m_defaults) return;
    m_defaults = clean;
    saveConfig();
    emit profileChanged();
}

void AiHistory::setEnterSends(bool on)
{
    if (on == m_enterSends) return;
    m_enterSends = on;
    saveConfig();
    emit profileChanged();
}

bool AiHistory::writeSealed(const QString &name, const QVariant &value, const QByteArray &aad)
{
    if (m_sample) return true;
    const QByteArray sealed = seal(QJsonDocument::fromVariant(value).toJson(QJsonDocument::Compact), aad);
    if (sealed.isEmpty()) return false;
    writePrivate(dir() + QLatin1Char('/') + name, sealed);
    return true;
}

QVariant AiHistory::readSealed(const QString &name, const QByteArray &aad)
{
    QFile f(dir() + QLatin1Char('/') + name);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(unseal(f.readAll(), aad)).toVariant();
}

int AiHistory::indexOf(const QString &id) const
{
    for (int i = 0; i < m_index.size(); ++i)
        if (m_index.at(i).toMap().value(QStringLiteral("id")).toString() == id) return i;
    return -1;
}

void AiHistory::loadProfile()
{
    if (m_profileLoaded || m_sample) return;
    if (key().isEmpty()) return;
    m_profileLoaded = true;
    m_profile = readSealed(QStringLiteral("profile.bin"), "profile").toMap();
    m_projects = readSealed(QStringLiteral("projects.bin"), "projects").toList();
}

QString AiHistory::about()
{
    loadProfile();
    return m_profile.value(QStringLiteral("about")).toString();
}

QString AiHistory::ownStyle()
{
    loadProfile();
    return m_profile.value(QStringLiteral("ownStyle")).toString();
}

void AiHistory::setProfile(const QString &about, const QString &ownStyle)
{
    loadProfile();
    const QVariantMap p{{"about", about.left(1000)}, {"ownStyle", ownStyle.left(500)}};
    if (p == m_profile) return;
    if (!writeSealed(QStringLiteral("profile.bin"), p, "profile")) return;
    m_profile = p;
    emit profileChanged();
}

void AiHistory::loadChats()
{
    if (m_chatsLoaded) return;
    if (!m_sample && key().isEmpty()) return;
    m_chatsLoaded = true;
    m_chats.clear();
    for (const QVariant &v : std::as_const(m_index)) {
        const QString id = v.toMap().value(QStringLiteral("id")).toString();
        const QVariantMap c = openChat(id);
        if (!c.isEmpty()) m_chats.append(aichats::summary(c));
    }
}

QVariantList AiHistory::chats()
{
    loadChats();
    return m_chats;
}

QVariantMap AiHistory::openChat(const QString &id)
{
    if (id.isEmpty()) return {};
    if (m_chatCache.contains(id)) return m_chatCache.value(id);
    const int at = indexOf(id);
    if (at < 0) return {};
    const QVariantMap entry = m_index.at(at).toMap();
    QVariantMap c;
    if (entry.value(QStringLiteral("kind")).toString() == QLatin1String("chat")) {
        if (m_sample) return {};
        c = readSealed(id + QStringLiteral(".bin"), id.toUtf8()).toMap();
        if (c.isEmpty()) return {};
    } else {
        // An answer kept on its own: a chat of one turn
        const QVariantMap e = open(id);
        if (e.isEmpty()) return {};
        c = aichats::chatFromAnswer(e);
    }
    c.insert(QStringLiteral("id"), id);
    c.insert(QStringLiteral("deletesAt"), entry.value(QStringLiteral("deletesAt")));
    m_chatCache.insert(id, c);
    return c;
}

QString AiHistory::saveChat(const QVariantMap &chat)
{
    const bool keep = chat.value(QStringLiteral("starred")).toBool() || !chat.value(QStringLiteral("project")).toString().isEmpty();
    if (m_keepDays == 0 && !keep) return {};
    if (!m_sample && key().isEmpty()) return {};
    loadChats();
    QString id = chat.value(QStringLiteral("id")).toString();
    const int at = id.isEmpty() ? -1 : indexOf(id);
    const QVariantMap was = at < 0 ? QVariantMap() : m_index.at(at).toMap();
    // An answer kept on its own that carries on as a chat: it becomes one, under its id
    if (id.isEmpty() || was.isEmpty()) id = QString::number(QRandomGenerator::system()->generate64(), 36);
    const qint64 t = now();
    QVariantMap c = chat;
    c.remove(QStringLiteral("deletesAt"));
    c.remove(QStringLiteral("single"));
    c.insert(QStringLiteral("id"), id);
    c.insert(QStringLiteral("t"), t);
    if (c.value(QStringLiteral("created")).toLongLong() <= 0) c.insert(QStringLiteral("created"), was.value(QStringLiteral("created"), t));
    if (!m_sample && !writeSealed(id + QStringLiteral(".bin"), c, id.toUtf8())) return {};
    qint64 chars = 0;
    const QVariantList turns = c.value(QStringLiteral("turns")).toList();
    for (const QVariant &v : turns) chars += v.toMap().value(QStringLiteral("q")).toString().size();
    const QVariantMap e{{"id", id}, {"t", t}, {"created", c.value(QStringLiteral("created"))}, {"source", QStringLiteral("Ask Professor")},
                        {"kind", QStringLiteral("chat")}, {"chars", chars}, {"turns", int(turns.size())}, {"keep", keep},
                        {"deletesAt", aichats::deletesAt(t, m_keepDays, keep)}};
    // Newest first
    QVariantList list{e};
    for (const QVariant &v : std::as_const(m_index))
        if (v.toMap().value(QStringLiteral("id")).toString() != id) list.append(v);
    m_index = list;
    saveIndex();
    c.insert(QStringLiteral("deletesAt"), e.value(QStringLiteral("deletesAt")));
    m_chatCache.insert(id, c);
    QVariantList summaries{aichats::summary(c)};
    for (const QVariant &v : std::as_const(m_chats))
        if (v.toMap().value(QStringLiteral("id")).toString() != id) summaries.append(v);
    m_chats = summaries;
    emit changed();
    emit chatsChanged();
    return id;
}

bool AiHistory::setChat(const QString &id, const QString &key, const QVariant &value)
{
    if (key != QLatin1String("title") && key != QLatin1String("starred") && key != QLatin1String("project")) return false;
    QVariantMap c = openChat(id);
    if (c.isEmpty()) return false;
    c.insert(key, key == QLatin1String("title") ? QVariant(value.toString().simplified().left(80)) : value);
    // Keeps its place: a new name or a star isn't a new message
    const qint64 t = c.value(QStringLiteral("t")).toLongLong();
    const bool keep = c.value(QStringLiteral("starred")).toBool() || !c.value(QStringLiteral("project")).toString().isEmpty();
    c.remove(QStringLiteral("deletesAt"));
    c.remove(QStringLiteral("single"));
    if (!m_sample && !writeSealed(id + QStringLiteral(".bin"), c, id.toUtf8())) return false;
    const int at = indexOf(id);
    if (at < 0) return false;
    QVariantMap e = m_index.at(at).toMap();
    e.insert(QStringLiteral("kind"), QStringLiteral("chat"));
    e.insert(QStringLiteral("keep"), keep);
    e.insert(QStringLiteral("deletesAt"), aichats::deletesAt(t, m_keepDays, keep));
    m_index[at] = e;
    saveIndex();
    c.insert(QStringLiteral("deletesAt"), e.value(QStringLiteral("deletesAt")));
    m_chatCache.insert(id, c);
    for (QVariant &v : m_chats)
        if (v.toMap().value(QStringLiteral("id")).toString() == id) v = aichats::summary(c);
    emit changed();
    emit chatsChanged();
    return true;
}

void AiHistory::removeChats(const QStringList &ids)
{
    if (ids.isEmpty()) return;
    QVariantList kept;
    for (const QVariant &v : std::as_const(m_index)) {
        const QString id = v.toMap().value(QStringLiteral("id")).toString();
        if (!ids.contains(id)) { kept.append(v); continue; }
        if (m_sample) m_sampleEntries.remove(id);
        else QFile::remove(dir() + QLatin1Char('/') + id + QStringLiteral(".bin"));
        m_chatCache.remove(id);
    }
    m_index = kept;
    QVariantList summaries;
    for (const QVariant &v : std::as_const(m_chats))
        if (!ids.contains(v.toMap().value(QStringLiteral("id")).toString())) summaries.append(v);
    m_chats = summaries;
    saveIndex();
    emit changed();
    emit chatsChanged();
}

QVariantList AiHistory::searchChats(const QString &text)
{
    QVariantList out;
    if (text.trimmed().isEmpty()) return out;
    loadChats();
    for (const QVariant &v : std::as_const(m_chats)) {
        const QVariantMap c = openChat(v.toMap().value(QStringLiteral("id")).toString());
        // Words around the match in the questions and answers (the name is shown
        // above it anyway); a match only in the name shows how the chat starts
        const QString all = aichats::wordsOf(c);
        const QString body = all.section(QLatin1Char('\n'), 1);
        QString snippet = aichats::snippetAround(body, text);
        if (snippet.isEmpty()) {
            if (aichats::snippetAround(all, text).isEmpty()) continue;
            const QString start = body.simplified();
            snippet = start.size() > 90 ? start.left(90).trimmed() + QStringLiteral("…") : start;
        }
        QVariantMap s = v.toMap();
        s.insert(QStringLiteral("snippet"), snippet);
        out.append(s);
    }
    return out;
}

QVariantList AiHistory::projects()
{
    loadProfile();
    loadChats();
    QVariantList out;
    for (const QVariant &v : std::as_const(m_projects)) {
        QVariantMap p = v.toMap();
        QVariantList files;
        for (const QVariant &f : p.value(QStringLiteral("files")).toList()) {
            QVariantMap x = f.toMap();
            int chars = 0;
            for (const QVariant &part : x.value(QStringLiteral("parts")).toList()) chars += int(part.toString().size());
            x.insert(QStringLiteral("chars"), chars);
            x.remove(QStringLiteral("parts"));
            files.append(x);
        }
        p.insert(QStringLiteral("files"), files);
        int n = 0;
        for (const QVariant &c : std::as_const(m_chats)) n += c.toMap().value(QStringLiteral("project")).toString() == p.value(QStringLiteral("id")).toString();
        p.insert(QStringLiteral("chats"), n);
        out.append(p);
    }
    return out;
}

QVariantMap AiHistory::project(const QString &id)
{
    for (const QVariant &v : projects())
        if (v.toMap().value(QStringLiteral("id")).toString() == id) return v.toMap();
    return {};
}

QVariantList AiHistory::projectFiles(const QString &id)
{
    loadProfile();
    for (const QVariant &v : std::as_const(m_projects))
        if (v.toMap().value(QStringLiteral("id")).toString() == id) return v.toMap().value(QStringLiteral("files")).toList();
    return {};
}

void AiHistory::saveProjects()
{
    writeSealed(QStringLiteral("projects.bin"), m_projects, "projects");
}

QString AiHistory::saveProject(const QVariantMap &project)
{
    loadProfile();
    if (!m_sample && key().isEmpty()) return {};
    QString id = project.value(QStringLiteral("id")).toString();
    if (id.isEmpty()) id = QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    QVariantMap p;
    p.insert(QStringLiteral("id"), id);
    p.insert(QStringLiteral("name"), project.value(QStringLiteral("name")).toString().simplified().left(60));
    p.insert(QStringLiteral("about"), project.value(QStringLiteral("about")).toString().simplified().left(160));
    p.insert(QStringLiteral("hue"), project.value(QStringLiteral("hue")).toString().left(16));
    p.insert(QStringLiteral("instructions"), project.value(QStringLiteral("instructions")).toString().left(2000));
    QVariantList files = project.value(QStringLiteral("files")).toList();
    // Files given without their words keep the words they had; each keeps at
    // most 400,000 letters (a long book's first few hundred pages)
    QVariantList had = projectFiles(id);
    for (QVariant &f : files) {
        QVariantMap x = f.toMap();
        if (!x.contains(QStringLiteral("parts")))
            for (const QVariant &h : std::as_const(had))
                if (h.toMap().value(QStringLiteral("name")) == x.value(QStringLiteral("name"))) x.insert(QStringLiteral("parts"), h.toMap().value(QStringLiteral("parts")));
        QStringList parts;
        qsizetype total = 0;
        for (const QVariant &part : x.value(QStringLiteral("parts")).toList()) {
            if (total >= 400000) break;
            const QString t = part.toString().left(400000 - total);
            total += t.size();
            parts << t;
        }
        x.insert(QStringLiteral("parts"), parts);
        x.remove(QStringLiteral("chars"));
        x.remove(QStringLiteral("state"));
        f = x;
    }
    p.insert(QStringLiteral("files"), files);
    qint64 created = QDateTime::currentSecsSinceEpoch();
    QVariantList list;
    bool found = false;
    for (const QVariant &v : std::as_const(m_projects)) {
        if (v.toMap().value(QStringLiteral("id")).toString() == id) {
            created = v.toMap().value(QStringLiteral("created")).toLongLong();
            p.insert(QStringLiteral("created"), created);
            list.append(p);
            found = true;
        } else {
            list.append(v);
        }
    }
    if (!found) {
        p.insert(QStringLiteral("created"), created);
        list.append(p);
    }
    const QVariantList before = m_projects;
    m_projects = list;
    if (!m_sample && !writeSealed(QStringLiteral("projects.bin"), m_projects, "projects")) {
        m_projects = before;
        return {};
    }
    emit chatsChanged();
    return id;
}

void AiHistory::removeProject(const QString &id)
{
    loadProfile();
    QVariantList list;
    for (const QVariant &v : std::as_const(m_projects))
        if (v.toMap().value(QStringLiteral("id")).toString() != id) list.append(v);
    if (list.size() == m_projects.size()) return;
    m_projects = list;
    saveProjects();
    // Its chats stay, outside any project
    loadChats();
    QStringList inIt;
    for (const QVariant &v : std::as_const(m_chats))
        if (v.toMap().value(QStringLiteral("project")).toString() == id) inIt << v.toMap().value(QStringLiteral("id")).toString();
    for (const QString &c : std::as_const(inIt)) setChat(c, QStringLiteral("project"), QString());
    emit chatsChanged();
}
