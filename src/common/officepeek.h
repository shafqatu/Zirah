#pragma once
// Office files (Word, Excel, PowerPoint, OpenDocument) seen through Zirah's
// sealed reader, zirah-office-peek (src/office/peek): its facts (macros,
// outside pictures, links, a password lock), pages drawn from the words, a
// thumbnail, and a copy without macros. Files, the file picker and Zirah
// Office use this; none of them parses an office file itself. The file's
// bytes go to the reader on its stdin (it opens nothing), the answer comes
// back on its stdout. Blocking: call it off the window's thread.
#include <QByteArray>
#include <QImage>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>

namespace officepeek
{
// The biggest file handed to the reader
constexpr qint64 kMaxBytes = qint64(300) << 20;

/** "document", "sheet" or "slides" for an office file (by its name), else "". */
QString kindOf(const QString &path);

/** The reader: $ZIRAH_OFFICE_PEEK (tests), else /usr/libexec/zirah-office-peek; "" if it isn't there. */
QString program();

struct Result
{
    bool ok = false;          // the reader answered
    QJsonObject facts;        // model.h's facts ("ok" false: it couldn't read the file)
    QList<QImage> pages;      // pages, or the thumbnail
    QByteArray file;          // strip's copy
    QString error;            // why there's no answer (timeout, crash, too big)
};

/** Run the reader: mode is facts, words, pages, thumbnail or strip. */
Result run(const QString &mode, const QString &path, const QStringList &args = {}, int timeoutMs = 20000,
           const std::atomic_bool *cancel = nullptr);

/** A thumbnail fitted in an `edge` px square (null if none). */
QImage thumbnail(const QString &path, int edge, const std::atomic_bool *cancel = nullptr);
}
