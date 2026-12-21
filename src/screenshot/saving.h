#pragma once
// Names and files for pictures: "Screenshot 2026-12-01 at 14.22.05.png" in the
// chosen folder, never over an existing file, written whole or not at all.
#include <QDateTime>
#include <QImage>
#include <QString>

namespace shots
{
/** "Screenshot 2026-12-01 at 14.22.05" (no extension). */
QString baseName(const QDateTime &when, const QString &kind = QStringLiteral("Screenshot"));

/** The file extension for a settings format: png, jpg, webp. */
QString extensionFor(const QString &format);

/** folder/base.ext, or "base (2).ext", "base (3).ext"… when taken. */
QString uniquePath(const QString &folder, const QString &base, const QString &ext);

/**
 * Write the picture (format png, jpeg or webp) to path, atomically. JPEG has
 * no transparency, so a window's see-through shadow is laid on white. The
 * picture's scale goes into the file's resolution (144 dpi at 2×), so viewers
 * can show it at its real size. Returns "" or what went wrong, in words.
 */
QString writeImage(const QImage &image, const QString &path, const QString &format);

/** Whether this Qt can write the format (WebP needs qt6-image-formats-plugins). */
bool canWrite(const QString &format);

/** A private folder for pictures that aren't kept ($XDG_RUNTIME_DIR/zirah-screenshot, 0700). */
QString privateFolder();
}
