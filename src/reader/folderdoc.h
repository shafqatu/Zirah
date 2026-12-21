#pragma once
// A folder opened as ONE document: its Markdown and PDF files, one after
// another, as the user's macOS PDFMason does (FolderDocument.swift there).
//
// - Which files: the folder's own Markdown (.md, .markdown, …) and PDF files.
//   Not its subfolders (in what order would a tree read?) and not its pictures:
//   a docs folder's pictures are the ones its Markdown shows, and they would
//   come round a second time as pages of their own. Hidden files are skipped.
// - In what order: the order Files lists them, numbers compared as numbers, so
//   "2-…" comes before "10-…".
// - What happens to it: each Markdown file is laid out as Zirah Reader exports
//   it, the PDFs are taken as they are, and all of it becomes one new PDF with
//   a contents entry per file (a Markdown file's headings under it). Links from
//   one file to another become jumps inside the document. A file that can't be
//   read (a locked PDF) is left out and said.
// - The files are never touched. The document is new: saving asks where, as a
//   PDF named after the folder.
#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

namespace folderdoc
{
/** A folder Zirah Reader would open as one document (it has Markdown or PDF files in it). */
bool isFolderDocument(const QString &path);
/** The files the document is made of, in the order Files shows them. */
QStringList files(const QString &folder);

struct Entry
{
    QString name;
    qint64 size = 0;
    QDateTime modified;
};
/** What the document was made from: names, sizes and dates, to notice changes. */
QList<Entry> snapshot(const QString &folder);
/** A plain sentence about what changed between two snapshots, or "" when nothing did. */
QString describeChanges(const QList<Entry> &before, const QList<Entry> &after, const QString &folderName);

struct Built
{
    QByteArray pdf;
    QStringList used;         // file names that went in
    QStringList skipped;      // file names left out (couldn't be read)
    QString error;
};
/** The folder as one PDF. */
Built build(const QString &folder);
}
