#pragma once

// A file handed to a Zirah Store app, told to the locker diary
// (src/diary/CONTRACT.md). Such an app has no home folder of its own accord:
// it gets the file through the document portal, so the diary can't see by
// itself which app opened it. `zirah-diary file` passes it on, for this
// person only. Nothing waits for it, and nothing depends on it.
//
// And before an app in a locker opens: a putting back that was left in the middle
// is finished first (`zirah-diary ready`), and what can't be finished stays closed.
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStringList>
#include <QUrl>

namespace zirah
{
/** Is a putting back of this locker still in the middle? `locker`: "windows_ID", "box_NAME" or "flatpak_ID". */
inline bool putBackLeft(const QString &locker, const QString &home = QDir::homePath())
{
    return !locker.contains(u'/') && QFileInfo::exists(home + QStringLiteral("/.local/share/zirah/ways/") + locker + QStringLiteral("/doing.json"));
}

/** The command an app is started with. A Store app with a putting back left in the middle starts through `zirah-diary ready`. */
inline QStringList readyFirst(const QStringList &argv, const QString &home = QDir::homePath())
{
    for (int i = 0; i + 1 < argv.size(); ++i) {   // (in a terminal, the terminal comes first)
        if (argv.at(i + 1) != QLatin1String("run") || QFileInfo(argv.at(i)).fileName() != QLatin1String("flatpak")) continue;
        for (const QString &a : argv.mid(i + 2)) {
            if (a.startsWith(u'-')) continue;
            if (!putBackLeft(QStringLiteral("flatpak_") + a, home)) return argv;
            return argv.mid(0, i) + QStringList{QStringLiteral("/usr/bin/zirah-diary"), QStringLiteral("ready"), QStringLiteral("flatpak:") + a, QStringLiteral("--")} + argv.mid(i);
        }
    }
    return argv;
}

/** The command that tells it, {} when there's nothing to tell. */
inline QStringList diaryWord(const QString &flatpakId, const QStringList &paths)
{
    const QString tool = QStringLiteral("/usr/bin/zirah-diary");
    if (flatpakId.isEmpty() || paths.isEmpty() || !QFileInfo::exists(tool)) return {};
    return QStringList{tool, QStringLiteral("file"), QStringLiteral("flatpak:") + flatpakId} + paths.mid(0, 200);
}

/** The same for the command an app is started with: a Store app handed files ("flatpak run … ID @@ FILE @@"). */
inline QStringList diaryWord(const QStringList &argv)
{
    if (QFileInfo(argv.value(0)).fileName() != QLatin1String("flatpak") || argv.value(1) != QLatin1String("run")) return {};
    QString id;
    QStringList files;
    bool handed = false;
    for (int i = 2; i < argv.size(); ++i) {
        const QString &a = argv.at(i);
        if (id.isEmpty()) {
            if (!a.startsWith(u'-')) id = a;
        } else if (a == QLatin1String("@@") || a == QLatin1String("@@u")) {
            handed = !handed;
        } else if (handed) {
            if (a.startsWith(u'/')) files << a;
            else if (const QUrl u(a); u.isLocalFile()) files << u.toLocalFile();
        }
    }
    return diaryWord(id, files);
}

inline void diaryTell(const QStringList &word)
{
    if (word.isEmpty()) return;
    QProcess p;
    p.setProgram(word.first());
    p.setArguments(word.mid(1));
    p.setStandardOutputFile(QProcess::nullDevice());
    p.startDetached();
}
}
