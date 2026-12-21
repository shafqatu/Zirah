// Taking macros out of a zip office file (strip.h), with libarchive from
// memory to memory.
#include "strip.h"

#include <QRegularExpression>

#include <cstdio>

#include <archive.h>
#include <archive_entry.h>

namespace office
{
namespace
{
constexpr qint64 kEntryCap = 64 * 1024 * 1024;
constexpr qint64 kOutCap = 400 * 1024 * 1024;

bool dropped(const QString &name, bool odf)
{
    if (odf)
        return name.startsWith(QLatin1String("Basic/")) || name.startsWith(QLatin1String("Scripts/")) || name.startsWith(QLatin1String("Dialogs/"));
    return name.endsWith(QLatin1String("vbaProject.bin")) || name.endsWith(QLatin1String("vbaData.xml"))
           || name.endsWith(QLatin1String("vbaProject.bin.rels")) || name.contains(QLatin1String("/activeX/"));
}

QByteArray fixOoxml(const QString &name, QByteArray data)
{
    if (name == QLatin1String("[Content_Types].xml")) {
        QString s = QString::fromUtf8(data);
        static const QList<QPair<QString, QString>> types{
            {"application/vnd.ms-word.document.macroEnabled.main+xml", "application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"},
            {"application/vnd.ms-word.template.macroEnabledTemplate.main+xml", "application/vnd.openxmlformats-officedocument.wordprocessingml.template.main+xml"},
            {"application/vnd.ms-excel.sheet.macroEnabled.main+xml", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml"},
            {"application/vnd.ms-excel.template.macroEnabled.main+xml", "application/vnd.openxmlformats-officedocument.spreadsheetml.template.main+xml"},
            {"application/vnd.ms-powerpoint.presentation.macroEnabled.main+xml", "application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml"},
            {"application/vnd.ms-powerpoint.slideshow.macroEnabled.main+xml", "application/vnd.openxmlformats-officedocument.presentationml.slideshow.main+xml"},
            {"application/vnd.ms-powerpoint.template.macroEnabled.main+xml", "application/vnd.openxmlformats-officedocument.presentationml.template.main+xml"}};
        for (const auto &[from, to] : types) s.replace(from, to);
        static const QRegularExpression vba(QStringLiteral("<(Default|Override)\\b[^>]*(vbaProject|vbaData|activeX)[^>]*/>"));
        s.remove(vba);
        return s.toUtf8();
    }
    if (name.endsWith(QLatin1String(".rels"))) {
        QString s = QString::fromUtf8(data);
        static const QRegularExpression rel(QStringLiteral("<Relationship\\b[^>]*(/vbaProject\"|/wordVbaData\"|vbaProject\\.bin|vbaData\\.xml|/activeX[^\"]*\")[^>]*/>"));
        s.remove(rel);
        return s.toUtf8();
    }
    return data;
}

QByteArray fixOdf(const QString &name, QByteArray data)
{
    if (name == QLatin1String("META-INF/manifest.xml")) {
        QString s = QString::fromUtf8(data);
        static const QRegularExpression entry(QStringLiteral("<manifest:file-entry\\b[^>]*manifest:full-path=\"(Basic|Scripts|Dialogs)/[^\"]*\"[^>]*/>"));
        s.remove(entry);
        return s.toUtf8();
    }
    if (name == QLatin1String("content.xml") || name == QLatin1String("styles.xml") || name == QLatin1String("settings.xml")) {
        QString s = QString::fromUtf8(data);
        static const QRegularExpression scripts(QStringLiteral("<office:scripts\\b[^>]*/>|<office:scripts\\b.*?</office:scripts>"),
                                                QRegularExpression::DotMatchesEverythingOption);
        static const QRegularExpression listeners(QStringLiteral("<office:event-listeners\\b[^>]*/>|<office:event-listeners\\b.*?</office:event-listeners>"),
                                                  QRegularExpression::DotMatchesEverythingOption);
        static const QRegularExpression one(QStringLiteral("<script:event-listener\\b[^>]*/>|<script:event-listener\\b.*?</script:event-listener>"),
                                            QRegularExpression::DotMatchesEverythingOption);
        static const QRegularExpression macroLink(QStringLiteral("xlink:href=\"(vnd\\.sun\\.star\\.script|macro):[^\"]*\""));
        s.remove(scripts);
        s.remove(listeners);
        s.remove(one);
        s.replace(macroLink, QStringLiteral("xlink:href=\"#\""));
        return s.toUtf8();
    }
    return data;
}

la_ssize_t appendTo(archive *, void *client, const void *buf, size_t n)
{
    auto *out = static_cast<QByteArray *>(client);
    if (out->size() + qint64(n) > kOutCap) return -1;
    out->append(static_cast<const char *>(buf), qsizetype(n));
    return la_ssize_t(n);
}
}   // namespace

QByteArray stripMacros(const QByteArray &bytes, const Doc &doc, QString *format)
{
    if (!canStrip(doc) || doc.macroKind == QLatin1String("Excel 4.0 macros")) return {};
    const bool odf = doc.format.startsWith(QLatin1String("od"));
    QString fmt = doc.format;
    if (fmt == QLatin1String("docm")) fmt = QStringLiteral("docx");
    else if (fmt == QLatin1String("xlsm")) fmt = QStringLiteral("xlsx");
    else if (fmt == QLatin1String("pptm")) fmt = QStringLiteral("pptx");
    if (format) *format = fmt;

    archive *in = archive_read_new();
    archive_read_support_format_zip(in);
    if (archive_read_open_memory(in, bytes.constData(), size_t(bytes.size())) != ARCHIVE_OK) {
        fprintf(stderr, "zirah-office-peek: strip: reading: %s\n", archive_error_string(in));
        archive_read_free(in);
        return {};
    }
    QByteArray out;
    archive *w = archive_write_new();
    archive_write_set_format_zip(w);
    archive_write_set_bytes_in_last_block(w, 1);
    archive_write_set_options(w, "zip:hdrcharset=UTF-8");
    if (archive_write_open2(w, &out, nullptr, appendTo, nullptr, nullptr) != ARCHIVE_OK) {
        fprintf(stderr, "zirah-office-peek: strip: %s\n", archive_error_string(w));
        archive_read_free(in);
        archive_write_free(w);
        return {};
    }
    bool ok = true;
    archive_entry *e = nullptr;
    for (int rc; ok && ((rc = archive_read_next_header(in, &e)) == ARCHIVE_OK || rc == ARCHIVE_WARN);) {
        const char *raw = archive_entry_pathname_utf8(e);
        if (!raw) raw = archive_entry_pathname(e);
        const QString name = QString::fromUtf8(raw ? raw : "");
        if (dropped(name, odf) || name.endsWith(u'/')) {
            archive_read_data_skip(in);
            continue;
        }
        QByteArray data;
        char buf[64 * 1024];
        la_ssize_t n;
        while ((n = archive_read_data(in, buf, sizeof buf)) > 0) {
            data.append(buf, n);
            if (data.size() > kEntryCap) { ok = false; break; }
        }
        if (n < 0) {
            fprintf(stderr, "zirah-office-peek: strip: reading %s: %s\n", name.toUtf8().constData(), archive_error_string(in));
            ok = false;
        }
        if (!ok) break;
        data = odf ? fixOdf(name, data) : fixOoxml(name, data);
        // OpenDocument's "mimetype" comes first and is stored as it is. (Per entry with
        // these two calls: archive_write_set_options only works before the archive is
        // open, and refused every entry, so no copy was ever made; found on sealed 0.22.1.)
        if (name == QLatin1String("mimetype")) archive_write_zip_set_compression_store(w);
        else archive_write_zip_set_compression_deflate(w);
        archive_entry *o = archive_entry_new();
        archive_entry_set_pathname_utf8(o, name.toUtf8().constData());
        archive_entry_set_filetype(o, AE_IFREG);
        archive_entry_set_perm(o, 0644);
        archive_entry_set_size(o, data.size());
        archive_entry_set_mtime(o, archive_entry_mtime(e), 0);
        // (a warning, such as a name libarchive can't put in the locale's
        // characters, still writes the entry)
        const int hrc = archive_write_header(w, o);
        if (hrc != ARCHIVE_OK) fprintf(stderr, "zirah-office-peek: strip: %s: %s\n", name.toUtf8().constData(), archive_error_string(w));
        ok = (hrc == ARCHIVE_OK || hrc == ARCHIVE_WARN) && archive_write_data(w, data.constData(), size_t(data.size())) == la_ssize_t(data.size());
        if (!ok) fprintf(stderr, "zirah-office-peek: strip: writing %s: %s\n", name.toUtf8().constData(), archive_error_string(w));
        archive_entry_free(o);
    }
    archive_read_free(in);
    if (archive_write_close(w) != ARCHIVE_OK) {
        fprintf(stderr, "zirah-office-peek: strip: closing: %s\n", archive_error_string(w));
        ok = false;
    }
    archive_write_free(w);
    return ok ? out : QByteArray();
}
}
