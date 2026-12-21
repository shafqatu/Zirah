#include "store.h"
#include "vault.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonDocument>
#include <QSet>

namespace phone
{
namespace
{
constexpr qint64 kKeepMs = 30LL * 24 * 3600 * 1000;

QString fileKey(const QString &s)
{
    return QString::fromLatin1(QCryptographicHash::hash(s.toUtf8(), QCryptographicHash::Sha256).toHex().left(32));
}
}

Store::Store(Vault *vault, const QString &dir) : m_vault(vault), m_dir(dir)
{
    QDir().mkpath(m_dir);
    QFile::setPermissions(m_dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    // Left out of backups (restic --exclude-caches): the phone keeps the real copies
    QFile tag(m_dir + QStringLiteral("/CACHEDIR.TAG"));
    if (!tag.exists() && tag.open(QIODevice::WriteOnly))
        tag.write("Signature: 8a477f597d28d172789f06886806bc55\n# Zirah Phone: messages kept from linked phones, encrypted; not backed up.\n");
}

void Store::setKeep(const QString &mode)
{
    if (mode != QLatin1String("30days") && mode != QLatin1String("linked") && mode != QLatin1String("forever")) return;
    m_keep = mode;
    if (mode == QLatin1String("linked")) {
        // Nothing stays on the disk any more (what's in memory stays while linked)
        QDirIterator it(m_dir, {QStringLiteral("*.fxph")}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) QFile::remove(it.next());
    } else {
        for (auto it = m_data.cbegin(); it != m_data.cend(); ++it) m_dirty.insert(it.key());
        for (auto it = m_pictures.cbegin(); it != m_pictures.cend(); ++it)
            for (auto p = it->cbegin(); p != it->cend(); ++p) putPicture(it.key(), p.key(), p.value());
        flush();
    }
}

bool Store::persistent() const { return m_vault->hasKey() && m_keep != QLatin1String("linked"); }

QString Store::path(const QString &phone) const { return m_dir + u'/' + fileKey(phone) + QStringLiteral(".fxph"); }

QJsonObject &Store::data(const QString &phone)
{
    auto it = m_data.find(phone);
    if (it != m_data.end()) return *it;
    QJsonObject o;
    QByteArray plain;
    if (persistent() && m_vault->readFile(path(phone), &plain)) {
        o = QJsonDocument::fromJson(plain).object();
        Vault::wipe(plain);
    }
    for (const char *k : {"threads", "names", "counts"})
        if (!o.value(QLatin1String(k)).isObject()) o.insert(QLatin1String(k), QJsonObject());
    if (!o.value(QLatin1String("calls")).isArray()) o.insert(QStringLiteral("calls"), QJsonArray());
    pruneOne(phone, o, QDateTime::currentMSecsSinceEpoch());
    return *m_data.insert(phone, o);
}

void Store::adoptDisk()
{
    if (!persistent()) return;
    for (auto it = m_data.begin(); it != m_data.end(); ++it) {
        QByteArray plain;
        if (!m_vault->readFile(path(it.key()), &plain)) { m_dirty.insert(it.key()); continue; }
        QJsonObject disk = QJsonDocument::fromJson(plain).object();
        Vault::wipe(plain);
        const QJsonObject mem = *it;
        // Messages by id (what came meanwhile is added); names and counts from memory win
        QJsonObject threads = disk.value(QLatin1String("threads")).toObject();
        const QJsonObject memThreads = mem.value(QLatin1String("threads")).toObject();
        for (auto t = memThreads.begin(); t != memThreads.end(); ++t) {
            QJsonObject th = threads.value(t.key()).toObject();
            QJsonArray msgs = th.value(QLatin1String("messages")).toArray();
            QSet<QString> ids;
            for (const QJsonValue &m : std::as_const(msgs)) ids.insert(m.toObject().value(QLatin1String("id")).toString());
            for (const QJsonValue &m : t.value().toObject().value(QLatin1String("messages")).toArray())
                if (!ids.contains(m.toObject().value(QLatin1String("id")).toString())) msgs.append(m);
            QList<QJsonValue> sorted(msgs.begin(), msgs.end());
            std::stable_sort(sorted.begin(), sorted.end(), [](const QJsonValue &a, const QJsonValue &b) {
                return a.toObject().value(QLatin1String("date")).toDouble() < b.toObject().value(QLatin1String("date")).toDouble();
            });
            msgs = QJsonArray();
            for (const QJsonValue &m : std::as_const(sorted)) msgs.append(m);
            QJsonObject merged = t.value().toObject();
            for (auto k = th.begin(); k != th.end(); ++k) if (!merged.contains(k.key())) merged.insert(k.key(), k.value());
            merged.insert(QStringLiteral("messages"), msgs);
            threads.insert(t.key(), merged);
        }
        disk.insert(QStringLiteral("threads"), threads);
        for (const char *k : {"names", "numbers", "counts"}) {
            QJsonObject o = disk.value(QLatin1String(k)).toObject();
            const QJsonObject add = mem.value(QLatin1String(k)).toObject();
            for (auto a = add.begin(); a != add.end(); ++a) o.insert(a.key(), a.value());
            disk.insert(QLatin1String(k), o);
        }
        QJsonArray calls = disk.value(QLatin1String("calls")).toArray();
        for (const QJsonValue &c : mem.value(QLatin1String("calls")).toArray()) calls.append(c);
        disk.insert(QStringLiteral("calls"), calls);
        *it = disk;
        m_dirty.insert(it.key());
    }
    flush();
}

void Store::flush()
{
    if (!persistent()) { m_dirty.clear(); return; }
    for (const QString &phone : std::as_const(m_dirty)) {
        if (!m_data.contains(phone)) continue;
        QByteArray plain = QJsonDocument(m_data.value(phone)).toJson(QJsonDocument::Compact);
        if (!m_vault->writeFile(path(phone), plain)) qWarning("zirah-phone-engine: couldn't keep a phone's messages");
        Vault::wipe(plain);
    }
    m_dirty.clear();
}

void Store::drop(const QString &phone)
{
    m_data.remove(phone);
    m_dirty.remove(phone);
    m_pictures.remove(phone);
    QFile::remove(path(phone));
    QDir(m_dir + u'/' + fileKey(phone)).removeRecursively();
}

int Store::prune(qint64 nowMs)
{
    if (m_keep != QLatin1String("30days")) return 0;
    int gone = 0;
    for (auto it = m_data.begin(); it != m_data.end(); ++it) gone += pruneOne(it.key(), *it, nowMs);
    flush();
    return gone;
}

// One phone's messages, calls and counts older than 30 days
int Store::pruneOne(const QString &phone, QJsonObject &o, qint64 nowMs)
{
    if (m_keep != QLatin1String("30days")) return 0;
    const qint64 cut = nowMs - kKeepMs;
    int gone = 0;
    bool touched = false;
    QJsonObject threads = o.value(QLatin1String("threads")).toObject();
    for (auto t = threads.begin(); t != threads.end();) {
        QJsonObject th = t->toObject();
        QJsonArray kept;
        const QJsonArray msgs = th.value(QLatin1String("messages")).toArray();
        for (const QJsonValue &m : msgs) {
            if (qint64(m.toObject().value(QLatin1String("date")).toDouble()) >= cut) { kept.append(m); continue; }
            ++gone;
            // Its pictures go with it
            for (const QJsonValue &part : m.toObject().value(QLatin1String("parts")).toArray()) {
                const QString key = part.toObject().value(QLatin1String("key")).toString();
                if (!key.isEmpty()) QFile::remove(m_dir + u'/' + fileKey(phone) + u'/' + fileKey(key) + QStringLiteral(".fxph"));
            }
        }
        if (kept.size() != msgs.size()) touched = true;
        if (kept.isEmpty()) { t = threads.erase(t); continue; }
        if (kept.size() != msgs.size()) {
            th.insert(QStringLiteral("messages"), kept);
            th.insert(QStringLiteral("olderGone"), true);
            *t = th;
        }
        ++t;
    }
    QJsonArray calls;
    const QJsonArray oldCalls = o.value(QLatin1String("calls")).toArray();
    for (const QJsonValue &c : oldCalls)
        if (qint64(c.toObject().value(QLatin1String("date")).toDouble()) >= cut) calls.append(c);
    if (calls.size() != oldCalls.size()) touched = true;
    QJsonObject counts = o.value(QLatin1String("counts")).toObject();
    const QString cutDay = QDateTime::fromMSecsSinceEpoch(cut).date().toString(Qt::ISODate);
    for (auto c = counts.begin(); c != counts.end();) {
        if (c.key() < cutDay) { c = counts.erase(c); touched = true; }
        else ++c;
    }
    if (touched) {
        o.insert(QStringLiteral("threads"), threads);
        o.insert(QStringLiteral("calls"), calls);
        o.insert(QStringLiteral("counts"), counts);
        m_dirty.insert(phone);
    }
    return gone;
}

bool Store::putPicture(const QString &phone, const QString &key, const QByteArray &bytes)
{
    if (!persistent()) {
        m_pictures[phone].insert(key, bytes);
        return true;
    }
    const QString dir = m_dir + u'/' + fileKey(phone);
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    return m_vault->writeFile(dir + u'/' + fileKey(key) + QStringLiteral(".fxph"), bytes);
}

QByteArray Store::picture(const QString &phone, const QString &key) const
{
    if (m_pictures.value(phone).contains(key)) return m_pictures.value(phone).value(key);
    QByteArray out;
    if (persistent()) m_vault->readFile(m_dir + u'/' + fileKey(phone) + u'/' + fileKey(key) + QStringLiteral(".fxph"), &out);
    return out;
}

QJsonObject Store::stats() const
{
    int messages = 0, pictures = 0, names = 0;
    qint64 oldest = 0;
    for (auto it = m_data.cbegin(); it != m_data.cend(); ++it) {
        names += it->value(QLatin1String("names")).toObject().size();
        const QJsonObject threads = it->value(QLatin1String("threads")).toObject();
        for (const QJsonValue &t : threads)
            for (const QJsonValue &m : t.toObject().value(QLatin1String("messages")).toArray()) {
                ++messages;
                pictures += m.toObject().value(QLatin1String("parts")).toArray().size();
                const qint64 d = qint64(m.toObject().value(QLatin1String("date")).toDouble());
                if (d > 0 && (oldest == 0 || d < oldest)) oldest = d;
            }
    }
    qint64 bytes = 0, pictureBytes = 0;
    QDirIterator it(m_dir, {QStringLiteral("*.fxph")}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString f = it.next();
        const qint64 n = QFileInfo(f).size();
        bytes += n;
        if (QFileInfo(f).dir().absolutePath() != QDir(m_dir).absolutePath()) pictureBytes += n;
    }
    return {{"messages", messages}, {"pictures", pictures}, {"names", names}, {"bytes", bytes}, {"pictureBytes", pictureBytes}, {"oldest", oldest}};
}
}
