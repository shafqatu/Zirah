#include "installedpackages.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

namespace zirah
{
namespace
{
constexpr qint64 kADay = 24 * 60 * 60;

QString stateFile()
{
    QString base = qEnvironmentVariable("XDG_STATE_HOME");
    if (base.isEmpty()) base = QDir::homePath() + QStringLiteral("/.local/state");
    return base + QStringLiteral("/zirah/installed-packages.json");
}

QList<InstalledPackage> load()
{
    QList<InstalledPackage> out;
    QFile f(stateFile());
    if (!f.open(QIODevice::ReadOnly)) return out;
    for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array()) {
        const QJsonObject o = v.toObject();
        InstalledPackage p;
        p.path = o.value(QLatin1String("path")).toString();
        p.name = o.value(QLatin1String("name")).toString();
        p.appId = o.value(QLatin1String("appId")).toString();
        p.size = o.value(QLatin1String("size")).toInteger();
        p.mtime = o.value(QLatin1String("mtime")).toInteger();
        p.installedAt = o.value(QLatin1String("installedAt")).toInteger();
        p.offered = o.value(QLatin1String("offered")).toBool();
        p.kept = o.value(QLatin1String("kept")).toBool();
        if (!p.path.isEmpty()) out << p;
    }
    return out;
}

void save(const QList<InstalledPackage> &list)
{
    QJsonArray a;
    for (const InstalledPackage &p : list)
        a.append(QJsonObject{{"path", p.path}, {"name", p.name}, {"appId", p.appId}, {"size", p.size}, {"mtime", p.mtime},
                             {"installedAt", p.installedAt}, {"offered", p.offered}, {"kept", p.kept}});
    QDir().mkpath(QFileInfo(stateFile()).path());
    QSaveFile f(stateFile());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(a).toJson(QJsonDocument::Compact));
    if (f.commit()) QFile::setPermissions(stateFile(), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}

bool same(const InstalledPackage &p, const QFileInfo &fi)
{
    return fi.isFile() && fi.size() == p.size && fi.lastModified().toSecsSinceEpoch() == p.mtime;
}
}   // namespace

void rememberInstalled(const QString &path, const QString &name, const QString &appId)
{
    const QFileInfo fi(path);
    if (!fi.isFile()) return;
    QList<InstalledPackage> list = load();
    list.erase(std::remove_if(list.begin(), list.end(), [&](const InstalledPackage &p) { return p.path == fi.absoluteFilePath() || !QFileInfo::exists(p.path); }),
               list.end());
    InstalledPackage p;
    p.path = fi.absoluteFilePath();
    p.name = name;
    p.appId = appId;
    p.size = fi.size();
    p.mtime = fi.lastModified().toSecsSinceEpoch();
    p.installedAt = QDateTime::currentSecsSinceEpoch();
    list << p;
    save(list);
}

bool wasInstalled(const QString &path)
{
    const QFileInfo fi(path);
    for (const InstalledPackage &p : load())
        if (p.path == fi.absoluteFilePath() && same(p, fi)) return true;
    return false;
}

QList<InstalledPackage> packagesToOffer(qint64 now)
{
    QList<InstalledPackage> out;
    for (const InstalledPackage &p : load())
        if (!p.offered && !p.kept && now - p.installedAt >= kADay && same(p, QFileInfo(p.path))) out << p;
    return out;
}

void markOffered(const QString &path)
{
    QList<InstalledPackage> list = load();
    for (InstalledPackage &p : list) if (p.path == path) p.offered = true;
    save(list);
}

void markKept(const QString &path)
{
    QList<InstalledPackage> list = load();
    for (InstalledPackage &p : list) if (p.path == path) { p.kept = true; p.offered = true; }
    save(list);
}

void forgetInstalled(const QString &path)
{
    QList<InstalledPackage> list = load();
    list.erase(std::remove_if(list.begin(), list.end(), [&](const InstalledPackage &p) { return p.path == path; }), list.end());
    save(list);
}
}
