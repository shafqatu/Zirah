#include "aihistory.h"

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
            return;
        }
    }
    reload();
}

void AiHistory::reload()
{
    if (m_sample) return;
    QFile c(configPath());
    if (c.open(QIODevice::ReadOnly)) m_keepDays = QJsonDocument::fromJson(c.readAll()).object().value(QLatin1String("keepDays")).toInt(30);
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
}

QString AiHistory::dir() const
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/ai/history");
}

void AiHistory::setKeepDays(int days)
{
    if (days != 0 && days != 1 && days != 7 && days != 30) return;
    m_keepDays = days;
    if (!m_sample) {
        QFile c(configPath());
        QJsonObject o;
        if (c.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(c.readAll()).object();
        c.close();
        o.insert(QStringLiteral("keepDays"), days);
        writePrivate(configPath(), QJsonDocument(o).toJson(QJsonDocument::Indented));
    }
    // Kept for less now: what's older goes at once
    QVariantList kept;
    for (const QVariant &v : std::as_const(m_index)) {
        QVariantMap e = v.toMap();
        e.insert(QStringLiteral("deletesAt"), e.value(QStringLiteral("t")).toLongLong() + qint64(qMax(days, 0)) * 86400);
        kept.append(e);
    }
    m_index = kept;
    prune();
    saveIndex();
    emit changed();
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
        if (m_keepDays == 0 || e.value(QStringLiteral("deletesAt")).toLongLong() <= t) {
            if (m_sample) m_sampleEntries.remove(e.value(QStringLiteral("id")).toString());
            else QFile::remove(dir() + QLatin1Char('/') + e.value(QStringLiteral("id")).toString() + QStringLiteral(".bin"));
            gone = true;
        } else {
            kept.append(e);
        }
    }
    if (gone) {
        m_index = kept;
        saveIndex();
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
                                {"chars", chars}, {"deletesAt", t + qint64(m_keepDays) * 86400}});
    saveIndex();
    emit changed();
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
    saveIndex();
    emit changed();
}

void AiHistory::clear()
{
    if (!m_sample)
        for (const QVariant &v : std::as_const(m_index)) QFile::remove(dir() + QLatin1Char('/') + v.toMap().value(QStringLiteral("id")).toString() + QStringLiteral(".bin"));
    m_sampleEntries.clear();
    m_index.clear();
    saveIndex();
    emit changed();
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
        out.append(QVariantMap{{"date", d.toString(Qt::ISODate)}, {"count", n}, {"kept", m_keepDays > 0 && i < m_keepDays}});
    }
    return out;
}
