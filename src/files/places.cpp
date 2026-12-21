// Files' places beyond the fixed ones: folders pinned to the sidebar (the
// freedesktop/GTK bookmarks file, ~/.config/gtk-3.0/bookmarks, so other
// apps' file pickers show them too), Recent, Open in Terminal and Open With.
#include "fileops.h"
#include "folder.h"
#include "opener.h"
#include "recent.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

namespace
{
QString bookmarksFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/gtk-3.0/bookmarks";
}

// "file:///path optional label" lines
QList<QPair<QString, QString>> readBookmarks()
{
    QList<QPair<QString, QString>> out;
    QFile f(bookmarksFile());
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return out;
    for (const QString &line : QString::fromUtf8(f.readAll()).split('\n', Qt::SkipEmptyParts)) {
        const int space = line.indexOf(' ');
        const QUrl url(space > 0 ? line.left(space) : line);
        if (!url.isLocalFile()) continue;   // (network places aren't pins)
        out << qMakePair(QDir::cleanPath(url.toLocalFile()), space > 0 ? line.mid(space + 1).trimmed() : QString());
    }
    return out;
}

bool writeBookmarks(const QList<QPair<QString, QString>> &list)
{
    QDir().mkpath(QFileInfo(bookmarksFile()).path());
    QSaveFile f(bookmarksFile());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
    for (const auto &b : list)
        f.write((QUrl::fromLocalFile(b.first).toString(QUrl::FullyEncoded) + (b.second.isEmpty() ? QString() : " " + b.second) + "\n").toUtf8());
    return f.commit();
}
}

void FileOps::watchPins()
{
    // Other apps (file pickers) may pin too: look again when the file changes.
    // The folder is watched as well, for a file that's new or renamed into place
    if (!m_pinsWired) {
        m_pinsWired = true;
        const auto changed = [this] { watchPins(); emit pinsChanged(); };
        connect(&m_pinWatch, &QFileSystemWatcher::fileChanged, this, changed);
        connect(&m_pinWatch, &QFileSystemWatcher::directoryChanged, this, changed);
    }
    const QString file = bookmarksFile();
    QDir().mkpath(QFileInfo(file).path());
    if (!m_pinWatch.directories().contains(QFileInfo(file).path())) m_pinWatch.addPath(QFileInfo(file).path());
    if (QFile::exists(file) && !m_pinWatch.files().contains(file)) m_pinWatch.addPath(file);
}

QVariantList FileOps::pins() const
{
    QVariantList out;
    for (const auto &b : readBookmarks()) {
        const QFileInfo info(b.first);
        out << QVariantMap{{"label", b.second.isEmpty() ? (info.fileName().isEmpty() ? b.first : info.fileName()) : b.second},
                           {"path", b.first}, {"fx", ""}, {"pinned", true}, {"missing", !info.isDir()},
                           {"icon", "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"},
                           {"fg", "#0284C7"}, {"bg", "#E0F2FE"}, {"section", "pinned"}};
    }
    return out;
}

QString FileOps::pin(const QString &path)
{
    const QString clean = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    if (!QFileInfo(clean).isDir()) return tr("Only folders can be pinned.");
    QList<QPair<QString, QString>> list = readBookmarks();
    for (const auto &b : list)
        if (b.first == clean) return tr("“%1” is pinned already.").arg(QFileInfo(clean).fileName());
    list << qMakePair(clean, QString());
    if (!writeBookmarks(list)) return tr("Couldn't pin “%1”.").arg(QFileInfo(clean).fileName());
    emit pinsChanged();
    return {};
}

QString FileOps::unpin(const QString &path)
{
    QList<QPair<QString, QString>> list = readBookmarks();
    const qsizetype before = list.size();
    list.erase(std::remove_if(list.begin(), list.end(), [&path](const auto &b) { return b.first == QDir::cleanPath(path); }), list.end());
    if (list.size() == before) return {};
    if (!writeBookmarks(list)) return tr("Couldn't change the sidebar.");
    emit pinsChanged();
    return {};
}

void FileOps::clearRecent()
{
    recent::clear();
}

QString FileOps::openInTerminal(const QString &dir)
{
    if (!QFileInfo(dir).isDir()) return tr("That isn’t a folder.");
    if (zirah::launchApp("org.zirah.Terminal", {"--working-directory", dir})) return {};
    const QString term = QStandardPaths::findExecutable("zirah-terminal");
    if (!term.isEmpty() && zirah::launchDetached({term, "--working-directory", dir}, "org.zirah.Terminal")) return {};
    return tr("Terminal didn’t start.");
}

bool FileOps::hasMarkdown(const QString &dir) const
{
    if (!QFileInfo(dir).isDir()) return false;
    static const QStringList kinds{"*.md", "*.markdown"};
    return !QDir(dir).entryList(kinds, QDir::Files | QDir::Readable).isEmpty()
        || !QDir(dir + "/src").entryList({"SUMMARY.md"}, QDir::Files | QDir::Readable).isEmpty();
}

QString FileOps::readInNotes(const QString &dir)
{
    if (!QFileInfo(dir).isDir()) return tr("That isn’t a folder.");
    if (zirah::launchApp("org.zirah.Notes", {dir})) return {};
    const QString notes = QStandardPaths::findExecutable("zirah-notes");
    if (!notes.isEmpty() && zirah::launchDetached({notes, dir}, "org.zirah.Notes")) return {};
    return tr("Notes didn’t start.");
}

QVariantMap FileOps::appsFor(const QString &path) const
{
    static QMimeDatabase mimes;
    const QMimeType mime = mimes.mimeTypeForFile(path);
    const QString chosen = zirah::defaultAppFor(path);
    // The apps for this type, then for the types it's a kind of (a .md file is text too)
    QStringList ids;
    QStringList types{mime.name()};
    types += mime.allAncestors();
    for (const QString &t : std::as_const(types))
        for (const QString &id : zirah::appsForType(t))
            if (!ids.contains(id)) ids << id;
    QVariantList apps;
    if (!chosen.isEmpty() && ids.contains(chosen)) { ids.removeAll(chosen); ids.prepend(chosen); }
    for (const QString &id : std::as_const(ids))
        apps << QVariantMap{{"id", id}, {"name", zirah::appName(id)}, {"icon", zirah::appIcon(id)}, {"isDefault", id == chosen}};
    return {{"mime", mime.name()}, {"kind", mime.comment()}, {"apps", apps}};
}

QString FileOps::openWith(const QString &path, const QString &appId, bool always)
{
    if (!QFileInfo::exists(path)) return tr("“%1” isn't there any more.").arg(QFileInfo(path).fileName());
    if (always) {
        static QMimeDatabase mimes;
        zirah::setDefaultApp(mimes.mimeTypeForFile(path).name(), appId);
    }
    if (!zirah::launchApp(appId, {path})) return tr("%1 didn’t start.").arg(zirah::appName(appId));
    recent::add(path);
    return {};
}
