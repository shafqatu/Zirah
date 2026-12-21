// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Where one once-locker's state, scratch folder and diary are (CONTRACT.md),
// for zirah-once and its windows. Header only, Qt Core only.
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QString>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace zirah::once
{
inline bool validId(const QString &id)
{
    static const QRegularExpression form(QStringLiteral("^[0-9a-f]{8}$"));
    return form.match(id).hasMatch();
}

inline QString runFolder()
{
    if (const QString dev = qEnvironmentVariable("ZIRAH_ONCE_DIR"); !dev.isEmpty()) return dev;   // samples, for pictures
    return QStringLiteral("/run/user/%1/zirah-once").arg(::getuid());
}
inline QString statePath(const QString &id) { return runFolder() + u'/' + id + QStringLiteral(".json"); }
inline QString socketPath(const QString &id) { return runFolder() + u'/' + id + QStringLiteral(".sock"); }
inline QString lockPath(const QString &id) { return runFolder() + u'/' + id + QStringLiteral(".lock"); }
inline QString unitName(const QString &id) { return QStringLiteral("app-zirah-once-") + id + QStringLiteral(".service"); }
inline QString dataFolder() { return QDir::homePath() + QStringLiteral("/.local/share/zirah/once"); }
inline QString scratch(const QString &id) { return dataFolder() + u'/' + id; }
inline QString madeFolder(const QString &id) { return scratch(id) + QStringLiteral("/made"); }
inline QString diaryPath() { return dataFolder() + QStringLiteral("/diary.json"); }

inline bool makeFolders()
{
    for (const QString &f : {runFolder(), dataFolder()}) {
        if (!QDir().mkpath(f)) return false;
        QFile::setPermissions(f, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    }
    return true;
}

inline QJsonDocument readJson(const QString &path, qint64 most = 4 * 1024 * 1024)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > most) return {};
    return QJsonDocument::fromJson(f.readAll());
}
inline bool writeJson(const QString &path, const QJsonDocument &doc)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(doc.toJson(QJsonDocument::Indented));
    return f.commit();
}
inline QJsonObject readState(const QString &id) { return readJson(statePath(id), 256 * 1024).object(); }
inline bool writeState(const QJsonObject &o) { return writeJson(statePath(o.value(QLatin1String("id")).toString()), QJsonDocument(o)); }

/** Held by whoever looks after a once-locker (its keeper, then its "Gone" card): tidy leaves it alone. */
class Hold
{
public:
    explicit Hold(const QString &id, int seconds = 0)
    {
        m_fd = ::open(QFile::encodeName(lockPath(id)).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        for (int i = 0; m_fd >= 0; ++i) {
            if (::flock(m_fd, LOCK_EX | LOCK_NB) == 0) return;
            if (i >= seconds * 10) break;
            ::usleep(100 * 1000);
        }
        if (m_fd >= 0) ::close(m_fd);
        m_fd = -1;
    }
    ~Hold() { if (m_fd >= 0) ::close(m_fd); }
    Hold(const Hold &) = delete;
    Hold &operator=(const Hold &) = delete;
    bool held() const { return m_fd >= 0; }

private:
    int m_fd = -1;
};

// ---- The diary: what each one did, 30 days ------------------------------------------------

inline constexpr int kDiaryDays = 30;

/** Changes the diary while nobody else does; older than 30 days goes at each write. */
template <typename Change>
bool changeDiary(Change change)
{
    QDir().mkpath(dataFolder());
    const int lock = ::open(QFile::encodeName(dataFolder() + QStringLiteral("/.diary.lock")).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lock >= 0) ::flock(lock, LOCK_EX);
    QJsonArray list = readJson(diaryPath()).array();
    change(list);
    const double oldest = double(QDateTime::currentSecsSinceEpoch() - kDiaryDays * 24 * 3600);
    QJsonArray kept;
    for (const QJsonValue &v : std::as_const(list))
        if (v.isObject() && v.toObject().value(QLatin1String("ended")).toDouble() >= oldest && kept.size() < 2000) kept << v;
    const bool ok = writeJson(diaryPath(), QJsonDocument(kept));
    if (lock >= 0) ::close(lock);
    return ok;
}
inline bool addToDiary(const QJsonObject &entry)
{
    return changeDiary([&](QJsonArray &list) { list.prepend(entry); });
}
inline bool noteKept(const QString &id, const QString &name)
{
    return changeDiary([&](QJsonArray &list) {
        for (qsizetype i = 0; i < list.size(); ++i) {
            QJsonObject o = list.at(i).toObject();
            if (o.value(QLatin1String("id")).toString() != id) continue;
            QJsonArray kept = o.value(QLatin1String("kept")).toArray();
            kept << name;
            o.insert(QLatin1String("kept"), kept);
            list[i] = o;
            return;
        }
    });
}
}   // namespace zirah::once
