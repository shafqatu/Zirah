#pragma once
// What zirah-open agrees to open, apart from starting anything (so the tests
// can ask it): which links, and which files and folders from where.
//
// Zirah Reader and Mail read files from anyone, so they run confined (AppArmor)
// and ask zirah-open to start other apps for them. Whatever they ask is
// checked here as if a stranger had asked: a taken-over app may ask for
// anything.
#include <QString>

namespace zirahopen
{
/** Where files may come from. Built from the password database and the user's
 *  number, never from the environment (the caller chooses that). */
struct Places
{
    QString home;      // the home folder (its visible folders and files)
    QString media;     // /media/<user>: removable drives
    QString mailRun;   // /run/user/<uid>/zirah-mail: attachments Mail opened
    QString scanOut;   // /run/user/<uid>/zirah-scan-out: pages Zirah Scan hands to Zirah Reader
    static Places forUser();
};

enum class Place { None, Home, Media, Mail };

/** Which allowed place holds this real path (symlinks already resolved), if any.
 *  Hidden files and folders (a name starting with ".") are never in one, except
 *  inside Mail's own folder. */
Place placeOf(const QString &realPath, const Places &places);

/** A request's outcome: what to pass on (the real path, or the link as it will
 *  be passed), or why not, in plain words for the person. */
struct Verdict
{
    QString target;
    QString error;
    bool ok() const { return error.isEmpty(); }
};

/** http, https and mailto links only, written correctly. */
Verdict checkUrl(const QString &url);

/** An existing document in an allowed place, that isn't a program. */
Verdict checkFile(const QString &path, const Places &places);

/** The same, and text (for Notes). */
Verdict checkTextFile(const QString &path, const Places &places);

/** An existing folder in an allowed place. */
Verdict checkFolder(const QString &path, const Places &places);

/** Something directly inside an already checked folder (for Files to select). */
Verdict checkFolderItem(const QString &folderReal, const QString &item, const Places &places);

/** Why this file is a program (or a package, or something that runs) and so
 *  isn't handed on, or "". @p removable: on a drive whose file system marks
 *  every file runnable, so that mark means nothing there. */
QString programReason(const QString &realPath, bool removable);

// ---- Scanning (Zirah Scan and Zirah Reader, through zirah-open) ----------------

/** The number Zirah Reader gives a scan it waits for: 16 to 64 letters and digits. */
bool plausibleScanToken(const QString &token);

/** A plain whole number from 1 to @p most (digits only, no sign, no leading
 *  zero), or 0. */
int plainNumber(const QString &text, int most);

/** A document's title for Zirah Scan to show: trimmed, 1 to 300 characters,
 *  no line breaks or other control characters. The title, or why not. */
Verdict checkScanTitle(const QString &title);

/** A finished scan Zirah Scan hands back: a PDF (by its name) directly in
 *  places.scanOut, itself a real folder of the person's, the file theirs too
 *  and not a link, at most 2 GiB. Its path, or why not. */
Verdict checkScanned(const QString &path, const Places &places);
}
