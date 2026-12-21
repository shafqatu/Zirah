#pragma once
// What zirah-search-read finds in one file: its words (in parts: a PDF's
// pages, a deck's slides, a book's chapters), a title, a few details (a
// photo's camera and date, a song's artist and album) and, for pictures, a
// small preview. The search service writes all of it into the index; nothing
// here writes anything.
//
// Request (one line on stdin):  KIND <tab> FLAGS <tab> PATH
//   KIND   text, markdown, code, pdf, office, ebook, photo, music
//   FLAGS  letters: t = make a picture preview, o = read words in pictures
//          (Tesseract: English, and with U Urdu, with P Pashto where installed),
//          p = keep where a photo was taken
// Answer (one JSON line on stdout):
//   {"ok":true,"title":"…","parts":["page 1's words","page 2's",…],
//    "meta":{"camera":"…","taken":"2025-06-01T10:22:00","artist":"…",…},
//    "table":[["A1","B1"],…],      (a spreadsheet's first sheet, for the preview)
//    "thumb":"<PNG, base64>"}
//   {"ok":false,"error":"…"}        (locked, damaged, too big: names only)
#include <QJsonObject>
#include <QString>

namespace extract
{
/** Before sealing: load every decoder and library a file could need later (sealed, nothing can load). */
void warmUp();
/** After sealing, for --check-sandbox: decoding and scaling a picture still works. */
bool decodesPicture();
/** Read one file. */
QJsonObject read(const QString &kind, const QString &flags, const QString &path);
}
