#pragma once
// Zirah's safe PDF reader: what its client (client.h, in Zirah Reader and
// Files) and the reader itself (src/reader/render, /usr/libexec/zirah-pdf-render)
// both need to know. QtCore only. Zirah Reader's safe book reader
// (src/reader/book, /usr/libexec/zirah-reader-book) speaks the same wire.
//
// The reader is a child process with one socket, fd 3. Each message is a
// 4-byte big-endian length, then that many bytes of CBOR, always a map:
//
//   request   { "id": uint, "op": text, "limit": seconds, …arguments }
//   reply     { "id": uint, "ok": true,  "result": any }
//             { "id": uint, "ok": false, "error": code, "detail": text }
//   cancel    { "op": "cancel", "target": id }   no reply of its own: the
//             request it names answers "cancelled" if it was still drawing
//
// One request at a time; the reply has the request's id. PDF bytes and
// pixels travel as CBOR byte strings. Both sides refuse a message longer than
// they expect, and the client checks every field of a reply (the reader is
// never trusted: a PDF may have taken it over).
//
// Pictures are { "w", "h", "format", "pixels" }: format "rgb32" (4 bytes a
// pixel, 0xffRRGGBB in native order, rows tightly packed) or "gray8".
#include <QByteArray>
#include <QtGlobal>

namespace pdfrender
{
// The biggest PDF handed to a reader, and so the biggest one Zirah PDF opens
constexpr qint64 kMaxPdfBytes = qint64(1) << 30;
// A picture's widest side, and the most pixels in one (256 MB as rgb32)
constexpr int kMaxSide = 16384;
constexpr qint64 kMaxPixels = qint64(64) << 20;
// Annotations Zirah PDF marks for redaction carry this in their name (NM)
inline constexpr char kRedactPrefix[] = "zirah-pdf-redact-";

// Memory a reader may use (RLIMIT_DATA): a base for Qt, Poppler, fonts and
// the largest picture Zirah PDF asks for, plus room for the document itself
// several times over (its bytes as sent, as Poppler holds them, as qpdf
// rewrites them, and the reply). How it was measured: src/reader/render/main.cpp.
constexpr qint64 kBaseDataMB = 1024;
constexpr qint64 kDataPerDocumentByte = 6;
inline qint64 dataLimitMB(qint64 documentBytes)
{
    const qint64 mb = (qMax<qint64>(0, documentBytes) + (1 << 20) - 1) >> 20;
    return kBaseDataMB + kDataPerDocumentByte * mb;
}

namespace wire
{
inline QByteArray header(qint64 length)
{
    const quint32 n = quint32(length);
    const char h[4] = {char(n >> 24), char(n >> 16), char(n >> 8), char(n)};
    return QByteArray(h, 4);
}
inline quint32 length(const char *h)
{
    return (quint32(uchar(h[0])) << 24) | (quint32(uchar(h[1])) << 16) | (quint32(uchar(h[2])) << 8) | quint32(uchar(h[3]));
}
}
}
