// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
/*  The apps that start when you sign in (XDG autostart), read and switched
    one way: Control Panel › Software › "Start when you log in" and Zirah
    Doctor's Start-up page flip the same switches. Header only, Qt Core.

    An entry of the system's (/etc/xdg/autostart) is switched off by a copy
    of it in ~/.config/autostart with Hidden=true, which shadows it; on again
    by taking Hidden out of that copy. Entries for other desktops
    (OnlyShowIn, NotShowIn) aren't listed, nor xdg-user-dirs, which is part
    of the session.  */
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QList>
#include <QLocale>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QString>
#include <QStringList>

namespace zirah::autostart
{
struct Entry
{
    QString file;                // the .desktop file's name, the entry's id
    QString name, comment, icon, exec;
    bool on = true;
    bool system = false;         // the system has it too (a copy of yours may shadow it)
};

enum class Done { Ok, NotAnEntry, CantRead, CantSave };

inline QString userFolder() { return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/autostart"); }

/** A desktop entry's [Desktop Entry] keys (a file over 256 KB is not one). */
inline QHash<QString, QString> readEntry(const QString &file)
{
    QHash<QString, QString> kv;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text) || f.size() > 256 * 1024) return kv;
    bool inside = false;
    for (const QString &raw : QString::fromUtf8(f.readAll()).split(u'\n')) {
        const QString line = raw.trimmed();
        if (line.startsWith(u'[')) { inside = line == QLatin1String("[Desktop Entry]"); continue; }
        const int eq = line.indexOf(u'=');
        if (inside && eq > 0 && !line.startsWith(u'#')) kv.insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
    }
    return kv;
}

/** A key in the person's language, if the entry has it. */
inline QString localized(const QHash<QString, QString> &kv, const QString &key)
{
    const QString lang = QLocale::system().name(), shortLang = lang.section(u'_', 0, 0);
    for (const QString &k : {key + u'[' + lang + u']', key + u'[' + shortLang + u']', key})
        if (kv.contains(k)) return kv.value(k);
    return {};
}

/** The folders, yours first: an entry in an earlier one shadows the same file in a later one. */
inline QStringList folders()
{
    QStringList dirs{userFolder()};
    for (const QString &d : QStandardPaths::standardLocations(QStandardPaths::GenericConfigLocation))
        if (!dirs.contains(d + QStringLiteral("/autostart"))) dirs << d + QStringLiteral("/autostart");
    return dirs;
}

inline QList<Entry> list()
{
    QList<Entry> out;
    const QStringList dirs = folders();
    QSet<QString> seen;
    for (int i = 0; i < dirs.size(); ++i) {
        for (const QFileInfo &fi : QDir(dirs.at(i)).entryInfoList({QStringLiteral("*.desktop")}, QDir::Files, QDir::Name)) {
            if (seen.contains(fi.fileName())) continue;
            seen.insert(fi.fileName());
            if (fi.fileName() == QLatin1String("xdg-user-dirs.desktop")) continue;   // part of the session
            const auto kv = readEntry(fi.filePath());
            if (kv.contains(QStringLiteral("OnlyShowIn")) && !kv.value(QStringLiteral("OnlyShowIn")).split(u';', Qt::SkipEmptyParts).contains(QLatin1String("Zirah"))) continue;
            if (kv.value(QStringLiteral("NotShowIn")).split(u';', Qt::SkipEmptyParts).contains(QLatin1String("Zirah"))) continue;
            Entry e;
            e.file = fi.fileName();
            e.system = i > 0 || (dirs.size() > 1 && QFileInfo::exists(dirs.at(1) + u'/' + fi.fileName()));
            e.on = kv.value(QStringLiteral("Hidden")) != QLatin1String("true") && kv.value(QStringLiteral("X-GNOME-Autostart-enabled")) != QLatin1String("false");
            e.name = localized(kv, QStringLiteral("Name"));
            if (e.name.isEmpty()) e.name = fi.completeBaseName();
            e.comment = localized(kv, QStringLiteral("Comment"));
            e.icon = kv.value(QStringLiteral("Icon"));
            e.exec = kv.value(QStringLiteral("Exec"));
            out << e;
        }
    }
    return out;
}

/** Switches an entry on or off for this person. */
inline Done setOn(const QString &file, bool on)
{
    if (file.contains(u'/') || !file.endsWith(QLatin1String(".desktop"))) return Done::NotAnEntry;
    const QString mine = userFolder() + u'/' + file;
    QString source = mine;
    if (!QFileInfo::exists(mine)) {
        for (const QString &d : QStandardPaths::standardLocations(QStandardPaths::GenericConfigLocation))
            if (QFileInfo::exists(d + QStringLiteral("/autostart/") + file)) { source = d + QStringLiteral("/autostart/") + file; break; }
    }
    QStringList lines;
    {
        QFile f(source);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return Done::CantRead;
        lines = QString::fromUtf8(f.readAll()).split(u'\n');
    }
    // Hidden=true turns it off (a copy in your folder shadows the system's)
    const int entry = lines.indexOf(QStringLiteral("[Desktop Entry]"));
    if (entry < 0) return Done::CantRead;
    int end = entry + 1;
    while (end < lines.size() && !lines.at(end).startsWith(u'[')) ++end;
    for (int i = end - 1; i > entry; --i)
        if (lines.at(i).startsWith(QLatin1String("Hidden=")) || lines.at(i).startsWith(QLatin1String("X-GNOME-Autostart-enabled="))) { lines.removeAt(i); --end; }
    if (!on) lines.insert(entry + 1, QStringLiteral("Hidden=true"));
    QDir().mkpath(userFolder());
    QSaveFile f(mine);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return Done::CantSave;
    f.write(lines.join(u'\n').toUtf8());
    return f.commit() ? Done::Ok : Done::CantSave;
}
}
