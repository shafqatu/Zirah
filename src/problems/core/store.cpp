// SPDX-License-Identifier: GPL-3.0-or-later
#include "store.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimeZone>

#include <algorithm>

namespace problems
{
namespace
{
QString testHome() { return qEnvironmentVariable("ZIRAH_PROBLEMS_HOME"); }
QString stateFile() { return folder() + QStringLiteral("/state.json"); }
QString reportsDir() { return folder() + QStringLiteral("/reports"); }
QString asksDir() { return folder() + QStringLiteral("/asks"); }
QString reportFile(const QString &id) { return reportsDir() + '/' + id + QStringLiteral(".json"); }
bool safeId(const QString &id)
{
    static const QRegularExpression ok(QStringLiteral("^[0-9a-z-]{6,40}$"));
    return ok.match(id).hasMatch();
}
QJsonObject state() { return readJson(stateFile()); }
void saveState(const QJsonObject &s) { writeAtomically(stateFile(), QJsonDocument(s).toJson(QJsonDocument::Compact)); }
}   // namespace

QString receiver()
{
    // Tests point it elsewhere; the image's own file is root's, in /usr
    QString path = qEnvironmentVariable("ZIRAH_PROBLEMS_RECEIVER_FILE");
    if (path.isEmpty()) path = QStringLiteral("/usr/share/zirah/problems/receiver");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QString line = QString::fromUtf8(f.readLine(1024)).trimmed();
    // Only an address: https, or plain http to this computer or a private network (tests)
    static const QRegularExpression ok(QStringLiteral("^(https://[A-Za-z0-9.-]+(:[0-9]+)?|http://(127\\.[0-9.]+|10\\.[0-9.]+|192\\.168\\.[0-9.]+|localhost)(:[0-9]+)?)(/[A-Za-z0-9._~/-]*)?$"));
    return ok.match(line).hasMatch() ? line : QString();
}

QString folder()
{
    const QString home = testHome();
    return home.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/problems") : home;
}

bool makeFolders()
{
    constexpr QFileDevice::Permissions own = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;
    constexpr QFileDevice::Permissions others = QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup
                                              | QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;
    const QString top = folder();
    // The folders above it (~/.local/share/zirah) are shared with Zirah's other apps: as they are
    QDir().mkpath(QFileInfo(top).absolutePath());
    bool ok = true;
    for (const QString &dir : {top, reportsDir(), asksDir()}) {
        // Made 0700 at once, never open for a moment
        if (!QFileInfo(dir).isDir() && !QDir().mkdir(dir, own) && !QFileInfo(dir).isDir()) { ok = false; continue; }
        if (QFile::permissions(dir) & others) ok = QFile::setPermissions(dir, own) && ok;
    }
    return ok;
}

QString choiceFile()
{
    const QString home = testHome();
    return home.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/problems.json")
                          : home + QStringLiteral("/problems.json");
}

Choice choice()
{
    const QJsonObject o = readJson(choiceFile());
    Choice c;
    const QString mode = o.value(QLatin1String("mode")).toString();
    if (mode == QLatin1String("itself") || mode == QLatin1String("never")) c.mode = mode;
    c.since = QDateTime::fromString(o.value(QLatin1String("since")).toString(), Qt::ISODate);
    c.words = o.value(QLatin1String("words")).toInt();
    // "By themselves" counts only with the date and the words of the yes
    if (c.mode == QLatin1String("itself") && (!c.since.isValid() || c.words < 1)) c.mode = QStringLiteral("ask");
    return c;
}

bool setChoice(const QString &mode)
{
    if (mode != QLatin1String("ask") && mode != QLatin1String("itself") && mode != QLatin1String("never")) return false;
    const Choice before = choice();
    QJsonObject o{{"mode", mode}};
    if (mode == QLatin1String("itself")) {
        // Chosen again: the first yes stays, unless it was to older words
        const bool same = before.mode == QLatin1String("itself") && before.words == kWords;
        const QDateTime when = same ? before.since : QDateTime::currentDateTime();
        // With the offset from UTC, so the record says the local time it was said
        o["since"] = when.toTimeZone(QTimeZone::fromSecondsAheadOfUtc(when.offsetFromUtc())).toString(Qt::ISODate);
        o["words"] = kWords;
    }
    QDir().mkpath(QFileInfo(choiceFile()).path());
    if (!writeAtomically(choiceFile(), QJsonDocument(o).toJson(QJsonDocument::Indented))) return false;
    // No more by itself: what was waiting to go by itself goes nowhere
    if (mode != QLatin1String("itself"))
        for (const QJsonObject &r : waiting())
            if (r.value(QLatin1String("sentBy")).toString() == QLatin1String("itself")) remove(r.value(QLatin1String("id")).toString());
    return true;
}

bool ownProgram(const QString &exe, const QString &appId)
{
    if (exe.contains(QLatin1String("/windows/")) || exe.contains(QLatin1String("/flatpak/"))) return false;
    static const QRegularExpression ours(QStringLiteral("^(/usr/bin/zirah-[^/]+|/usr/libexec/zirah-[^/]+|/usr/libexec/zirah/[^/]+|/usr/lib/zirah/[^/]+(/[^/]+)?|/usr/bin/wayfire)$"));
    if (!exe.isEmpty()) return ours.match(exe).hasMatch();
    return appId.startsWith(QLatin1String("org.zirah.")) && !appId.contains(QLatin1String(".Web.")) && !appId.contains(QLatin1String(".Windows."));
}

// ---- Reports kept here ------------------------------------------------------------

QString newId()
{
    // The time it was made, then a little chance: sorts by age, never clashes
    return QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")) + '-'
         + QString::number(QRandomGenerator::global()->bounded(0x10000, 0xfffff), 16);
}

QJsonObject load(const QString &id) { return safeId(id) ? readJson(reportFile(id)) : QJsonObject(); }

bool save(const QJsonObject &report)
{
    const QString id = report.value(QLatin1String("id")).toString();
    if (!safeId(id)) return false;
    return writeAtomically(reportFile(id), QJsonDocument(report).toJson(QJsonDocument::Compact));
}

bool remove(const QString &id) { return safeId(id) && QFile::remove(reportFile(id)); }

QList<QJsonObject> all()
{
    QList<QJsonObject> out;
    const QStringList names = QDir(reportsDir()).entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name | QDir::Reversed);
    for (const QString &name : names) {
        const QJsonObject r = readJson(reportsDir() + '/' + name);
        if (!r.isEmpty()) out << r;
    }
    return out;
}

QList<QJsonObject> waiting()
{
    QList<QJsonObject> out;
    for (const QJsonObject &r : all())
        if (r.value(QLatin1String("state")).toString() == QLatin1String("waiting")) out << r;
    std::reverse(out.begin(), out.end());   // the oldest goes first
    return out;
}

int sentEver() { return state().value(QLatin1String("sentEver")).toInt(); }

void countSent()
{
    QJsonObject s = state();
    s["sentEver"] = s.value(QLatin1String("sentEver")).toInt() + 1;
    saveState(s);
}

bool itselfAllowed(const QString &signature)
{
    const QJsonObject day = state().value(QLatin1String("itself")).toObject();
    if (day.value(QLatin1String("day")).toString() != QDate::currentDate().toString(Qt::ISODate)) return true;
    if (day.value(QLatin1String("count")).toInt() >= kItselfPerDay) return false;
    return !day.value(QLatin1String("signatures")).toArray().contains(signature);
}

void itselfSent(const QString &signature)
{
    QJsonObject s = state();
    QJsonObject day = s.value(QLatin1String("itself")).toObject();
    const QString today = QDate::currentDate().toString(Qt::ISODate);
    if (day.value(QLatin1String("day")).toString() != today) day = QJsonObject{{"day", today}, {"count", 0}, {"signatures", QJsonArray()}};
    day["count"] = day.value(QLatin1String("count")).toInt() + 1;
    QJsonArray sigs = day.value(QLatin1String("signatures")).toArray();
    sigs.append(signature);
    day["signatures"] = sigs;
    s["itself"] = day;
    saveState(s);
}

QDate lastChecked() { return QDate::fromString(state().value(QLatin1String("checked")).toString(), Qt::ISODate); }

void checked()
{
    QJsonObject s = state();
    s["checked"] = QDate::currentDate().toString(Qt::ISODate);
    saveState(s);
}

void tidy(const QDateTime &now)
{
    for (const QJsonObject &r : all()) {
        const QDateTime made = QDateTime::fromString(r.value(QLatin1String("made")).toString(), Qt::ISODate);
        const QString st = r.value(QLatin1String("state")).toString();
        const int days = made.isValid() ? int(made.daysTo(now)) : kKeepDays + 1;
        // A check sent for the public list keeps its key here: a shown row stays on the list
        // after its report is gone, until it is removed with this key (CONTRACT.md)
        const bool listed = st == QLatin1String("sent") && r.value(QLatin1String("kind")).toString() == QLatin1String("check")
                            && r.value(QLatin1String("body")).toObject().value(QLatin1String("check")).toObject().value(QLatin1String("list")).toBool();
        if ((st == QLatin1String("waiting") && days > kKeepWaitingDays) || (days > kKeepDays && !listed))
            remove(r.value(QLatin1String("id")).toString());
    }
    // Asks nobody took (the agent didn't run): a day is enough
    for (const QFileInfo &fi : QDir(asksDir()).entryInfoList({QStringLiteral("*.json")}, QDir::Files))
        if (fi.lastModified().secsTo(now) > 86400) QFile::remove(fi.filePath());
}

// ---- A crash the desktop noticed ------------------------------------------------------

QString ask(qint64 pid, const QString &appId, const QString &appName, bool desktop)
{
    const QJsonObject o{{"pid", pid}, {"appId", appId.left(200)}, {"appName", appName.left(200)}, {"sentBy", "itself"},
                        {"desktop", desktop}, {"when", QDateTime::currentDateTime().toString(Qt::ISODate)}};
    const QString id = newId();
    return writeAtomically(asksDir() + '/' + id + QStringLiteral(".json"), QJsonDocument(o).toJson(QJsonDocument::Compact)) ? id : QString();
}

QList<QJsonObject> asksWaiting()
{
    QList<QJsonObject> out;
    for (const QFileInfo &fi : QDir(asksDir()).entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        QJsonObject o = readJson(fi.filePath());
        if (o.isEmpty() || !safeId(fi.completeBaseName())) { QFile::remove(fi.filePath()); continue; }
        o[QStringLiteral("ask")] = fi.completeBaseName();
        out << o;
    }
    return out;
}

void doneAsk(const QString &id)
{
    if (safeId(id)) QFile::remove(asksDir() + '/' + id + QStringLiteral(".json"));
}

QList<QJsonObject> takeAsks()
{
    const QList<QJsonObject> out = asksWaiting();
    for (const QJsonObject &o : out) doneAsk(o.value(QLatin1String("ask")).toString());
    return out;
}

QString askState(const QString &id)
{
    if (!safeId(id)) return {};
    if (QFileInfo::exists(asksDir() + '/' + id + QStringLiteral(".json"))) return QStringLiteral("waiting");
    for (const QJsonObject &r : all())
        if (r.value(QLatin1String("ask")).toString() == id) return r.value(QLatin1String("state")).toString();
    return {};
}

bool writeAtomically(const QString &path, const QByteArray &data)
{
    // Reports, asks and the state: their folders only the person's (0700)
    if (path.startsWith(folder() + u'/')) makeFolders();
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(data);
    return f.commit();
}

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 4 * 1024 * 1024) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}
}
