#pragma once
// Taking a part of Windows (parts.h) out of the file of Microsoft's it comes in: a
// cabinet (.cab, also at the end of a self-extracting .exe, where libarchive finds
// it), in which the library is a cabinet of its own ("msvbvm60.dl_"). Only after the
// file's size and SHA-256 were found to be Microsoft's; the library's are checked
// after. Header only; needs libarchive (ZIRAH_HAVE_ARCHIVE), else nothing comes out.
#include "parts.h"

#include <QByteArray>
#include <QFile>
#include <QString>

#ifdef ZIRAH_HAVE_ARCHIVE
#include <archive.h>
#include <archive_entry.h>
#endif

namespace zirahwindows
{
#ifdef ZIRAH_HAVE_ARCHIVE
// One file out of an opened cabinet, by its name in it ("" = the first), or "" when it
// isn't there or is bigger than cap
inline QByteArray fromCabinet(archive *a, const QString &name, qint64 cap)
{
    archive_entry *e = nullptr;
    while (archive_read_next_header(a, &e) == ARCHIVE_OK) {
        const char *raw = archive_entry_pathname(e);
        const QString n = QString::fromUtf8(raw ? raw : "").replace(u'\\', u'/');
        if (!name.isEmpty() && n.compare(name, Qt::CaseInsensitive) != 0) continue;
        const la_int64_t size = archive_entry_size(e);
        if (size <= 0 || size > cap) return {};
        QByteArray out(qsizetype(size), Qt::Uninitialized);
        qsizetype got = 0;
        while (got < out.size()) {
            const la_ssize_t n = archive_read_data(a, out.data() + got, size_t(out.size() - got));
            if (n <= 0) return {};
            got += n;
        }
        return out;
    }
    return {};
}
#endif

// The library, out of Microsoft's file (its path); "" when it can't be had
inline QByteArray unpackPart(const QString &file, const Part &p)
{
#ifdef ZIRAH_HAVE_ARCHIVE
    QByteArray inner;
    {
        archive *a = archive_read_new();
        archive_read_support_format_cab(a);
        if (archive_read_open_filename(a, QFile::encodeName(file).constData(), 1 << 16) == ARCHIVE_OK)
            inner = fromCabinet(a, p.inner, 64 * 1024 * 1024);
        archive_read_free(a);
    }
    if (inner.isEmpty()) return {};
    if (!inner.startsWith("MSCF")) return inner;   // kept as it is, not compressed
    archive *a = archive_read_new();
    archive_read_support_format_cab(a);
    QByteArray dll;
    if (archive_read_open_memory(a, inner.constData(), size_t(inner.size())) == ARCHIVE_OK) dll = fromCabinet(a, p.dll, p.dllSize);
    archive_read_free(a);
    return dll;
#else
    Q_UNUSED(file)
    Q_UNUSED(p)
    return {};
#endif
}
}   // namespace zirahwindows
