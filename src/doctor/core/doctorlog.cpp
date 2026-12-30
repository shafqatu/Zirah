// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctorlog.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>

namespace doctor
{
namespace
{
// A text that counts calls QCoreApplication::translate itself: lupdate sees its %n only there
QString tr(const char *text, int n = -1) { return QCoreApplication::translate("DoctorLog", text, nullptr, n); }
constexpr int kMostEntries = 300;
constexpr qint64 kForgetAfter = 365LL * 24 * 3600;   // entries say what happened for a year

QString str(const QJsonObject &o, const char *k) { return o.value(QLatin1String(k)).toString(); }
qint64 num(const QJsonObject &o, const char *k) { return qint64(o.value(QLatin1String(k)).toDouble()); }

bool exists(const QString &path)
{
    struct stat st;
    return ::lstat(QFile::encodeName(path).constData(), &st) == 0;
}

/** A rename and nothing else: across file systems it fails (EXDEV), never copies. */
bool renameOnly(const QString &from, const QString &to, QString *why)
{
    if (::rename(QFile::encodeName(from).constData(), QFile::encodeName(to).constData()) == 0) return true;
    if (why) {
        *why = errno == EXDEV ? tr("It's on another drive, so it can't be held back here.")
                              : QString::fromLocal8Bit(std::strerror(errno));
    }
    return false;
}

bool removeAll(const QString &path)
{
    const QFileInfo fi(path);
    if (fi.isDir() && !fi.isSymLink()) return QDir(path).removeRecursively();
    return QFile::remove(path);
}
}

Log::Log(const QString &dir)
    : m_dir(dir.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/doctor") : dir)
{
}

QJsonArray Log::read() const
{
    QFile f(m_dir + QStringLiteral("/log.json"));
    if (!f.open(QIODevice::ReadOnly) || f.size() > 8 * 1024 * 1024) return {};
    return QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("entries")).toArray();
}

bool Log::write(const QJsonArray &all) const
{
    QDir().mkpath(m_dir);
    QSaveFile f(m_dir + QStringLiteral("/log.json"));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(QJsonDocument(QJsonObject{{QStringLiteral("entries"), all}}).toJson(QJsonDocument::Compact));
    return f.commit();
}

QJsonArray Log::entries() const { return read(); }

QJsonObject Log::entry(const QString &id) const
{
    for (const QJsonValue &v : read())
        if (str(v.toObject(), "id") == id) return v.toObject();
    return {};
}

QString Log::add(QJsonObject entry, const QDateTime &now)
{
    if (str(entry, "id").isEmpty()) entry.insert(QStringLiteral("id"), QUuid::createUuid().toString(QUuid::WithoutBraces).left(13));
    const qint64 when = num(entry, "when") > 0 ? num(entry, "when") : now.toSecsSinceEpoch();
    entry.insert(QStringLiteral("when"), when);
    if (!entry.contains(QLatin1String("until"))) entry.insert(QStringLiteral("until"), when + kKeepSeconds);
    QJsonArray all = read(), kept;
    kept.append(entry);
    for (const QJsonValue &v : std::as_const(all)) {
        const QJsonObject o = v.toObject();
        bool holds = false;
        for (const QJsonValue &i : o.value(QLatin1String("items")).toArray()) holds = holds || str(i.toObject(), "state") == QLatin1String("held");
        // A year on, an entry that holds nothing any more is forgotten; one that holds something never is
        if (!holds && (kept.size() >= kMostEntries || num(o, "when") < now.toSecsSinceEpoch() - kForgetAfter)) continue;
        kept.append(v);
    }
    write(kept);
    return str(entry, "id");
}

bool Log::update(const QJsonObject &entry)
{
    QJsonArray all = read();
    for (qsizetype i = 0; i < all.size(); ++i) {
        if (str(all.at(i).toObject(), "id") != str(entry, "id")) continue;
        all.replace(i, entry);
        return write(all);
    }
    return false;
}

qint64 Log::sizeOf(const QString &path)
{
    const QFileInfo fi(path);
    if (fi.isSymLink()) return 0;
    if (!fi.isDir()) return fi.size();
    qint64 n = 0;
    QDirIterator it(path, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo f = it.fileInfo();
        if (f.isFile() && !f.isSymLink()) n += f.size();
    }
    return n;
}

bool Log::hold(const QString &entryId, const QString &path, QJsonObject &item, QString *why)
{
    const QFileInfo fi(path);
    if (!exists(path)) { if (why) *why = tr("It isn't there any more."); return false; }
    const QString base = m_dir + QStringLiteral("/held/") + entryId;
    int n = 0;
    while (exists(base + u'/' + QString::number(n))) ++n;
    const QString box = base + u'/' + QString::number(n);
    if (!QDir().mkpath(box)) { if (why) *why = tr("The log's folder can't be written."); return false; }
    const QString kept = box + u'/' + fi.fileName();
    const qint64 bytes = sizeOf(path);
    if (!renameOnly(path, kept, why)) { QDir().rmdir(box); return false; }
    if (str(item, "name").isEmpty()) item.insert(QStringLiteral("name"), fi.fileName());
    item.insert(QStringLiteral("bytes"), bytes);
    item.insert(QStringLiteral("state"), QStringLiteral("held"));
    item.insert(QStringLiteral("path"), fi.absoluteFilePath());
    item.insert(QStringLiteral("kept"), kept);
    return true;
}

bool Log::trash(const QString &path, QJsonObject &item, QString *why)
{
    const QFileInfo fi(path);
    if (!exists(path)) { if (why) *why = tr("It isn't there any more."); return false; }
    const qint64 bytes = sizeOf(path);
    QString inTrash;
    if (!QFile::moveToTrash(path, &inTrash)) { if (why) *why = tr("It couldn’t be put in the Trash."); return false; }
    if (str(item, "name").isEmpty()) item.insert(QStringLiteral("name"), fi.fileName());
    item.insert(QStringLiteral("bytes"), bytes);
    item.insert(QStringLiteral("state"), QStringLiteral("trash"));
    item.insert(QStringLiteral("path"), fi.absoluteFilePath());
    item.insert(QStringLiteral("kept"), inTrash);
    return true;
}

int Log::undoItems(const QString &id, QString *why)
{
    QJsonObject e = entry(id);
    if (e.isEmpty()) { if (why) *why = tr("That's no longer in the log."); return 0; }
    QJsonArray items = e.value(QLatin1String("items")).toArray();
    int back = 0, stuck = 0;
    for (qsizetype i = 0; i < items.size(); ++i) {
        QJsonObject it = items.at(i).toObject();
        const QString state = str(it, "state"), path = str(it, "path"), kept = str(it, "kept");
        if (state != QLatin1String("held") && state != QLatin1String("trash")) continue;
        if (!exists(kept) || exists(path)) { ++stuck; continue; }
        QDir().mkpath(QFileInfo(path).absolutePath());
        QString no;
        if (!renameOnly(kept, path, &no)) { ++stuck; continue; }
        if (state == QLatin1String("trash")) {
            // Its note in the Trash (where it came from, when) goes with it
            const QFileInfo k(kept);
            QFile::remove(k.absolutePath() + QStringLiteral("/../info/") + k.fileName() + QStringLiteral(".trashinfo"));
        } else {
            QDir().rmdir(QFileInfo(kept).absolutePath());
        }
        it.insert(QStringLiteral("state"), QStringLiteral("back"));
        items.replace(i, it);
        ++back;
    }
    QDir().rmdir(m_dir + QStringLiteral("/held/") + id);
    e.insert(QStringLiteral("items"), items);
    if (back > 0 && stuck == 0) e.insert(QStringLiteral("undone"), QDateTime::currentSecsSinceEpoch());
    update(e);
    if (why && stuck > 0)
        *why = QCoreApplication::translate("DoctorLog", "%n thing(s) couldn’t come back: gone from the Trash, or something else is in the same place now.", nullptr, stuck);
    return back;
}

void Log::markUndone(const QString &id, const QDateTime &now)
{
    QJsonObject e = entry(id);
    if (e.isEmpty()) return;
    e.insert(QStringLiteral("undone"), now.toSecsSinceEpoch());
    update(e);
}

qint64 Log::heldBytes() const
{
    qint64 n = 0;
    for (const QJsonValue &v : read())
        for (const QJsonValue &i : v.toObject().value(QLatin1String("items")).toArray())
            if (str(i.toObject(), "state") == QLatin1String("held")) n += num(i.toObject(), "bytes");
    return n;
}

qint64 Log::letGo(const QDateTime &now, bool all)
{
    QJsonArray entries = read();
    qint64 bytes = 0;
    int things = 0;
    for (qsizetype i = 0; i < entries.size(); ++i) {
        QJsonObject e = entries.at(i).toObject();
        if (!all && num(e, "until") > now.toSecsSinceEpoch()) continue;
        QJsonArray items = e.value(QLatin1String("items")).toArray();
        bool changed = false;
        for (qsizetype j = 0; j < items.size(); ++j) {
            QJsonObject it = items.at(j).toObject();
            if (str(it, "state") != QLatin1String("held")) continue;
            const QString kept = str(it, "kept");
            // Only ever inside the log's own folder
            if (!QFileInfo(kept).absoluteFilePath().startsWith(m_dir + QStringLiteral("/held/"))) continue;
            if (exists(kept) && !removeAll(kept)) continue;
            QDir().rmdir(QFileInfo(kept).absolutePath());
            bytes += num(it, "bytes");
            ++things;
            it.insert(QStringLiteral("state"), QStringLiteral("let-go"));
            items.replace(j, it);
            changed = true;
        }
        if (!changed) continue;
        QDir().rmdir(m_dir + QStringLiteral("/held/") + str(e, "id"));
        e.insert(QStringLiteral("items"), items);
        entries.replace(i, e);
    }
    if (things == 0) return 0;
    write(entries);
    add(QJsonObject{{QStringLiteral("title"), things == 1 ? tr("Let go of 1 thing held in the log") : QCoreApplication::translate("DoctorLog", "Let go of %n things held in the log", nullptr, things)},
                    {QStringLiteral("text"), all ? tr("You let go of them before their 30 days were up.") : tr("Their 30 days were up.")},
                    {QStringLiteral("bytes"), bytes},
                    {QStringLiteral("undo"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("none")}}},
                    {QStringLiteral("until"), 0}}, now);
    return bytes;
}
}
