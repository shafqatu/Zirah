#pragma once
// The standard folders in the home folder (xdg-user-dirs: Desktop, Documents,
// Downloads, Music, Pictures, Public, Templates, Videos) after the person's
// language changes: the professor offers once to give them the new
// language's names (GuideHost.qml, "folders"; decided 14 Dec 2026, "Professor
// asks at sign-in"). docs/design.md, "Many languages".
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

namespace homefolders
{
struct Folder
{
    QString key;      // DOCUMENTS (XDG_DOCUMENTS_DIR)
    QString from;     // its name now, "Dokument"
    QString to;       // its name in this language, "Documents"
};

/** The language the folders' names should be in: "sv_SE" (LANG's). */
QString language();

/** The folders whose names are a standard name in another language (the one
 *  in ~/.config/user-dirs.locale, or English) and not this language's.
 *  Folders the person named themselves never count. Empty: nothing to ask. */
QList<Folder> outOfLanguage();

/** Renames them (what's inside goes with them), writes user-dirs.dirs and
 *  user-dirs.locale, and puts the new paths in Files' pins and Zirah's own
 *  settings (not the shell's: moves, old path → new, is for it). Returns the
 *  names that stayed: a folder with the new name already had files in it. */
QStringList rename(const QList<Folder> &folders, QMap<QString, QString> *moves = nullptr);

/** A path (full, "~/…" or a file:// address) after these moves. */
QString movedPath(const QString &path, const QMap<QString, QString> &moves);

/** "Keep these names": not asked again until the language changes again
 *  (~/.config/zirah/folder-names-kept; user-dirs.locale stays the language
 *  they're named in, so the next language's names can still be offered). */
void keep();
}
