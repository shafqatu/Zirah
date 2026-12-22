// What zirah-search-read finds in a file (extract.h). Every reader here
// works on files it may only read, in a sealed process (sandbox.h): Poppler
// for PDFs, libarchive and Qt's XML reader for Office, LibreOffice and EPUB
// files (zip files of XML), Exiv2 for photo details, TagLib for songs, Qt's
// picture decoders for previews and Tesseract for words in pictures.
#include "extract.h"

#include <QBuffer>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonArray>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QStringDecoder>
#include <QXmlStreamReader>

#include <archive.h>
#include <archive_entry.h>
#include <exiv2/exiv2.hpp>
#include <poppler-qt6.h>
#include <taglib/fileref.h>
#include <taglib/tag.h>
#include <tesseract/baseapi.h>

#include <algorithm>
#include <cstdio>
#include <functional>
#include <memory>

namespace
{
// How much of one file goes into the index: enough for any letter, report or
// book; a 400-page manual keeps its first 2 MB of words
constexpr qsizetype kTextCap = 2 * 1024 * 1024;
constexpr qint64 kPlainFileCap = 4 * 1024 * 1024;      // text files read
constexpr qint64 kZipEntryCap = 24 * 1024 * 1024;      // one XML file inside a document (zip bombs stop here)
constexpr qint64 kZipTotalCap = 64 * 1024 * 1024;
constexpr int kPdfPageCap = 600;
constexpr int kPartCap = 600;
// A spreadsheet's shared strings kept: past these there is nothing more to index (strings come
// in the order cells first use them), and millions of empty ones only cost memory
constexpr qsizetype kSharedCap = 1000 * 1000;
constexpr qsizetype kSharedTextCap = 2 * kTextCap;
constexpr qsizetype kCellCap = 500;                    // one cell of the preview's table (shown elided)

QJsonObject fail(const QString &why) { return {{"ok", false}, {"error", why}}; }

// Runs of white space become one, and lines stay lines
QString tidy(QString s)
{
    static const QRegularExpression spaces(QStringLiteral("[ \\t\\x{00A0}\\r\\f\\x{000B}]+"));
    static const QRegularExpression lines(QStringLiteral("\\n\\s*\\n+"));
    s.replace(spaces, QStringLiteral(" "));
    s.replace(lines, QStringLiteral("\n\n"));
    return s.trimmed();
}

struct Parts
{
    QJsonArray list;
    qsizetype total = 0;
    bool add(QString text)
    {
        if (total >= kTextCap || list.size() >= kPartCap) return false;
        text = tidy(text);
        if (total + text.size() > kTextCap) text.truncate(kTextCap - total);
        total += text.size();
        list.append(text);
        return true;
    }
};

// ---- text, Markdown and code --------------------------------------------------------------

QJsonObject readPlain(const QString &path, const QString &kind)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return fail(QStringLiteral("can't open"));
    const QByteArray bytes = f.read(kPlainFileCap);
    if (bytes.left(8192).contains('\0')) return fail(QStringLiteral("not text"));
    QStringDecoder utf8(QStringDecoder::Utf8);
    QString text = utf8.decode(bytes);
    if (utf8.hasError()) text = QString::fromLatin1(bytes);
    QJsonObject out{{"ok", true}};
    if (kind == QLatin1String("markdown")) {
        static const QRegularExpression heading(QStringLiteral("^#\\s+(.+)$"), QRegularExpression::MultilineOption);
        const auto m = heading.match(text.left(4000));
        if (m.hasMatch()) out["title"] = m.captured(1).trimmed().left(200);
    }
    Parts p;
    p.add(text);
    out["parts"] = p.list;
    return out;
}

// ---- PDF -------------------------------------------------------------------------------------

QJsonObject readPdf(const QString &path)
{
    std::unique_ptr<Poppler::Document> doc = Poppler::Document::load(path);
    if (!doc) return fail(QStringLiteral("not a PDF Poppler can read"));
    if (doc->isLocked()) return fail(QStringLiteral("locked with a password"));
    QJsonObject out{{"ok", true}};
    const QString title = doc->info(QStringLiteral("Title")).trimmed();
    if (!title.isEmpty()) out["title"] = title.left(200);
    const int pages = doc->numPages();
    out["meta"] = QJsonObject{{"pages", pages}};
    Parts p;
    for (int i = 0; i < pages && i < kPdfPageCap; ++i) {
        std::unique_ptr<Poppler::Page> page = doc->page(i);
        if (!p.add(page ? page->text(QRectF()) : QString())) break;
    }
    out["parts"] = p.list;
    return out;
}

// ---- zip files of XML: Office, LibreOffice, EPUB ---------------------------------------------

// The entries of a zip file whose names `want` accepts, each read up to the caps
QMap<QString, QByteArray> unzip(const QString &path, const std::function<bool(const QString &)> &want)
{
    QMap<QString, QByteArray> out;
    archive *a = archive_read_new();
    archive_read_support_format_zip(a);
    if (archive_read_open_filename(a, QFile::encodeName(path).constData(), 64 * 1024) != ARCHIVE_OK) {
        archive_read_free(a);
        return out;
    }
    qint64 total = 0;
    archive_entry *e = nullptr;
    while (archive_read_next_header(a, &e) == ARCHIVE_OK) {
        const char *raw = archive_entry_pathname_utf8(e);
        if (!raw) raw = archive_entry_pathname(e);
        const QString name = QString::fromUtf8(raw ? raw : "");
        if (!want(name) || total >= kZipTotalCap) {
            archive_read_data_skip(a);
            continue;
        }
        QByteArray data;
        char buf[64 * 1024];
        for (la_ssize_t n; (n = archive_read_data(a, buf, sizeof buf)) > 0;) {
            data.append(buf, n);
            if (data.size() >= kZipEntryCap) break;
        }
        total += data.size();
        out.insert(name, data);
    }
    archive_read_free(a);
    return out;
}

// The words in an XML file: element ends that are paragraphs, rows or cells
// become line breaks or spaces
QString xmlText(const QByteArray &xml, const QSet<QString> &textOnlyIn = {})
{
    static const QSet<QString> lineEnds{"p", "br", "h", "h1", "h2", "h3", "h4", "h5", "h6", "li", "tr", "row", "si", "div", "title",
                                        "table-row", "list-item", "section", "blockquote", "pre", "dd", "dt"};
    static const QSet<QString> spaceEnds{"tab", "s", "tc", "c", "td", "th", "table-cell", "span", "a", "t", "v"};
    QXmlStreamReader r(xml);
    QString out;
    int inside = 0;   // inside an element whose text counts (when only some do)
    while (!r.atEnd()) {
        switch (r.readNext()) {
        case QXmlStreamReader::StartElement:
            if (!textOnlyIn.isEmpty() && textOnlyIn.contains(r.name().toString())) ++inside;
            if (r.name() == QLatin1String("script") || r.name() == QLatin1String("style")) r.skipCurrentElement();
            break;
        case QXmlStreamReader::EndElement: {
            const QString n = r.name().toString();
            if (!textOnlyIn.isEmpty() && textOnlyIn.contains(n)) --inside;
            if (lineEnds.contains(n)) out += QLatin1Char('\n');
            else if (spaceEnds.contains(n)) out += QLatin1Char(' ');
            break;
        }
        case QXmlStreamReader::Characters:
            if (textOnlyIn.isEmpty() || inside > 0) out += r.text();
            break;
        default:
            break;
        }
        if (out.size() > kTextCap) break;
    }
    return out;
}

int trailingNumber(const QString &name)
{
    static const QRegularExpression re(QStringLiteral("(\\d+)\\.x?ml$"));
    const auto m = re.match(name);
    return m.hasMatch() ? m.captured(1).toInt() : 0;
}

// A spreadsheet's first sheet as rows of cells (for the preview's table), from
// xlsx's shared strings and sheet1.xml
QJsonArray xlsxTable(const QByteArray &sheet, const QStringList &shared)
{
    QJsonArray rows;
    QXmlStreamReader r(sheet);
    QJsonArray row;
    int lastRow = 0;
    QString cellType, cellRef, value;
    bool inValue = false;
    auto column = [](const QString &ref) {
        int c = 0;
        for (const QChar ch : ref) {
            if (!ch.isLetter()) break;
            c = c * 26 + (ch.toUpper().unicode() - 'A' + 1);
            if (c > 100000) return -1;   // far past the table's 12 columns (and before int overflows)
        }
        return c - 1;
    };
    while (!r.atEnd() && rows.size() < 40) {
        const auto t = r.readNext();
        if (t == QXmlStreamReader::StartElement) {
            if (r.name() == QLatin1String("row")) {
                row = {};
                lastRow = r.attributes().value(QLatin1String("r")).toInt();
            } else if (r.name() == QLatin1String("c")) {
                cellType = r.attributes().value(QLatin1String("t")).toString();
                cellRef = r.attributes().value(QLatin1String("r")).toString();
                value.clear();
            } else if (r.name() == QLatin1String("v") || r.name() == QLatin1String("t")) {
                inValue = true;
            }
        } else if (t == QXmlStreamReader::Characters && inValue) {
            value += r.text();
        } else if (t == QXmlStreamReader::EndElement) {
            if (r.name() == QLatin1String("v") || r.name() == QLatin1String("t")) inValue = false;
            else if (r.name() == QLatin1String("c")) {
                const int col = column(cellRef);
                if (col >= 0 && col < 12) {
                    while (row.size() < col) row.append(QString());
                    QString shown = value;
                    if (cellType == QLatin1String("s")) shown = shared.value(value.toInt());
                    // Each cell is a copy: one huge shared string in every cell would be copied 480 times
                    row.append(shown.left(kCellCap));
                }
            } else if (r.name() == QLatin1String("row")) {
                while (rows.size() + 1 < lastRow && rows.size() < 40) rows.append(QJsonArray());
                rows.append(row);
            }
        }
    }
    return rows;
}

QJsonObject readOffice(const QString &path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    QJsonObject out{{"ok", true}};
    Parts p;
    if (ext == QLatin1String("docx") || ext == QLatin1String("docm") || ext == QLatin1String("dotx")) {
        const auto files = unzip(path, [](const QString &n) { return n == QLatin1String("word/document.xml") || n == QLatin1String("docProps/core.xml"); });
        if (!files.contains(QStringLiteral("word/document.xml"))) return fail(QStringLiteral("not a Word document"));
        p.add(xmlText(files.value(QStringLiteral("word/document.xml")), {"t"}));
        const QString title = tidy(xmlText(files.value(QStringLiteral("docProps/core.xml")), {"title"}));
        if (!title.isEmpty()) out["title"] = title.left(200);
    } else if (ext == QLatin1String("xlsx") || ext == QLatin1String("xlsm")) {
        const auto files = unzip(path, [](const QString &n) {
            return n == QLatin1String("xl/sharedStrings.xml") || (n.startsWith(QLatin1String("xl/worksheets/sheet")) && n.endsWith(QLatin1String(".xml")));
        });
        QStringList shared;
        {
            QXmlStreamReader r(files.value(QStringLiteral("xl/sharedStrings.xml")));
            QString cur;
            qsizetype kept = 0;
            bool in = false, inSi = false;
            while (!r.atEnd() && shared.size() < kSharedCap && kept < kSharedTextCap) {
                const auto t = r.readNext();
                if (t == QXmlStreamReader::StartElement && r.name() == QLatin1String("si")) { inSi = true; cur.clear(); }
                else if (t == QXmlStreamReader::StartElement && r.name() == QLatin1String("t")) in = inSi;
                else if (t == QXmlStreamReader::Characters && in && cur.size() < kTextCap) cur += r.text();
                else if (t == QXmlStreamReader::EndElement && r.name() == QLatin1String("t")) in = false;
                else if (t == QXmlStreamReader::EndElement && r.name() == QLatin1String("si")) {
                    shared << cur;
                    kept += cur.size();
                    inSi = false;
                }
            }
        }
        QList<QPair<int, QString>> sheets;
        for (auto it = files.cbegin(); it != files.cend(); ++it)
            if (it.key().startsWith(QLatin1String("xl/worksheets/"))) sheets.append({trailingNumber(it.key()), it.key()});
        std::sort(sheets.begin(), sheets.end());
        if (sheets.isEmpty() && shared.isEmpty()) return fail(QStringLiteral("not a spreadsheet"));
        for (const auto &[n, name] : sheets) {
            const QJsonArray table = xlsxTable(files.value(name), shared);
            if (n == sheets.first().first) out["table"] = table;
            QString text;
            // Every cell of the sheet (shared strings by number), not only the first rows
            QXmlStreamReader r(files.value(name));
            QString type;
            bool inV = false;
            while (!r.atEnd() && text.size() < kTextCap) {
                const auto t = r.readNext();
                if (t == QXmlStreamReader::StartElement && r.name() == QLatin1String("c")) type = r.attributes().value(QLatin1String("t")).toString();
                else if (t == QXmlStreamReader::StartElement && (r.name() == QLatin1String("v") || r.name() == QLatin1String("t"))) inV = true;
                else if (t == QXmlStreamReader::EndElement && (r.name() == QLatin1String("v") || r.name() == QLatin1String("t"))) inV = false;
                else if (t == QXmlStreamReader::EndElement && r.name() == QLatin1String("row")) text += QLatin1Char('\n');
                else if (t == QXmlStreamReader::Characters && inV) {
                    text += (type == QLatin1String("s") ? shared.value(r.text().toInt()) : r.text().toString()) + QLatin1Char('\t');
                }
            }
            if (!p.add(text)) break;
        }
    } else if (ext == QLatin1String("pptx") || ext == QLatin1String("ppsx")) {
        const auto files = unzip(path, [](const QString &n) { return n.startsWith(QLatin1String("ppt/slides/slide")) && n.endsWith(QLatin1String(".xml")); });
        QList<QPair<int, QString>> slides;
        for (auto it = files.cbegin(); it != files.cend(); ++it) slides.append({trailingNumber(it.key()), it.key()});
        std::sort(slides.begin(), slides.end());
        if (slides.isEmpty()) return fail(QStringLiteral("not a presentation"));
        for (const auto &[n, name] : slides)
            if (!p.add(xmlText(files.value(name), {"t"}))) break;
        out["meta"] = QJsonObject{{"pages", int(slides.size())}};
    } else if (ext == QLatin1String("odt") || ext == QLatin1String("ods") || ext == QLatin1String("odp") || ext == QLatin1String("fodt")) {
        const auto files = unzip(path, [](const QString &n) { return n == QLatin1String("content.xml") || n == QLatin1String("meta.xml"); });
        if (!files.contains(QStringLiteral("content.xml"))) return fail(QStringLiteral("not an OpenDocument file"));
        p.add(xmlText(files.value(QStringLiteral("content.xml")), {"body"}));
        const QString title = tidy(xmlText(files.value(QStringLiteral("meta.xml")), {"title"}));
        if (!title.isEmpty()) out["title"] = title.left(200);
    } else {
        return fail(QStringLiteral("not a document kind the reader knows"));
    }
    out["parts"] = p.list;
    return out;
}

QJsonObject readEbook(const QString &path)
{
    // Chapters in the book's own order (its package file's spine), else by name
    const auto files = unzip(path, [](const QString &n) {
        const QString l = n.toLower();
        return l.endsWith(QLatin1String(".xhtml")) || l.endsWith(QLatin1String(".html")) || l.endsWith(QLatin1String(".htm"))
               || l.endsWith(QLatin1String(".opf")) || l == QLatin1String("meta-inf/container.xml");
    });
    if (files.isEmpty()) return fail(QStringLiteral("not an e-book"));
    QJsonObject out{{"ok", true}};
    QStringList order;
    for (auto it = files.cbegin(); it != files.cend(); ++it) {
        if (!it.key().toLower().endsWith(QLatin1String(".opf"))) continue;
        const QString base = it.key().contains(QLatin1Char('/')) ? it.key().left(it.key().lastIndexOf(QLatin1Char('/')) + 1) : QString();
        QHash<QString, QString> items;
        QStringList spine;
        QXmlStreamReader r(it.value());
        bool inTitle = false;
        QString title;
        while (!r.atEnd()) {
            const auto t = r.readNext();
            if (t == QXmlStreamReader::StartElement) {
                if (r.name() == QLatin1String("item")) items.insert(r.attributes().value(QLatin1String("id")).toString(), r.attributes().value(QLatin1String("href")).toString());
                else if (r.name() == QLatin1String("itemref")) spine << r.attributes().value(QLatin1String("idref")).toString();
                else if (r.name() == QLatin1String("title")) inTitle = true;
            } else if (t == QXmlStreamReader::Characters && inTitle) title += r.text();
            else if (t == QXmlStreamReader::EndElement && r.name() == QLatin1String("title")) inTitle = false;
        }
        if (!title.trimmed().isEmpty()) out["title"] = title.trimmed().left(200);
        for (const QString &id : spine)
            if (items.contains(id)) order << QUrl::fromPercentEncoding((base + items.value(id)).toUtf8());
        break;
    }
    if (order.isEmpty())
        for (auto it = files.cbegin(); it != files.cend(); ++it)
            if (!it.key().toLower().endsWith(QLatin1String(".opf")) && !it.key().toLower().endsWith(QLatin1String("container.xml"))) order << it.key();
    Parts p;
    for (const QString &name : std::as_const(order)) {
        if (!files.contains(name)) continue;
        // XHTML is XML; an HTML chapter that isn't gives what it can
        if (!p.add(xmlText(files.value(name), {"body"}))) break;
    }
    out["parts"] = p.list;
    out["meta"] = QJsonObject{{"pages", p.list.size()}};
    return out;
}

// ---- photos, songs ------------------------------------------------------------------------------

QString exifValue(Exiv2::ExifData &exif, const char *key)
{
    try {
        const auto it = exif.findKey(Exiv2::ExifKey(key));
        if (it != exif.end()) return QString::fromStdString(it->toString()).trimmed();
    } catch (const Exiv2::Error &) {
    }
    return {};
}

double gpsDegrees(Exiv2::ExifData &exif, const char *key, const char *refKey)
{
    try {
        const auto it = exif.findKey(Exiv2::ExifKey(key));
        if (it == exif.end() || it->count() < 3) return qQNaN();
        double v = it->toFloat(0) + it->toFloat(1) / 60.0 + it->toFloat(2) / 3600.0;
        const QString ref = exifValue(exif, refKey);
        if (ref == QLatin1String("S") || ref == QLatin1String("W")) v = -v;
        return v;
    } catch (const Exiv2::Error &) {
        return qQNaN();
    }
}

QByteArray preview(const QString &path, QImage *full = nullptr)
{
    QImageReader r(path);
    r.setAutoTransform(true);
    const QSize size = r.size();
    if (size.isValid() && (size.width() > 360 || size.height() > 360)) r.setScaledSize(size.scaled(360, 360, Qt::KeepAspectRatio));
    QImage img = r.read();
    if (img.isNull()) return {};
    if (img.width() > 360 || img.height() > 360) img = img.scaled(360, 360, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (full) *full = img;
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    QImageWriter w(&buf, "jpeg");
    w.setQuality(82);
    if (!w.write(img.convertToFormat(QImage::Format_RGB32))) return {};
    return bytes;
}

// Tesseract's languages for a request's flags: English, and Urdu (U) and
// Pashto (P) where their data is installed (Ask Professor asks for the
// person's own; the search service asks for English only)
QByteArray ocrLanguages(const QString &flags)
{
    QByteArray langs("eng");
    const auto has = [](const char *code) {
        for (const char *dir : {"/usr/share/tesseract-ocr/5/tessdata/", "/usr/share/tesseract-ocr/4.00/tessdata/"})
            if (QFileInfo::exists(QString::fromLatin1(dir) + QLatin1String(code) + QStringLiteral(".traineddata"))) return true;
        return false;
    };
    if (flags.contains(QLatin1Char('U')) && has("urd")) langs += "+urd";
    if (flags.contains(QLatin1Char('P')) && has("pus")) langs += "+pus";
    return langs;
}

QString ocr(const QString &path, const QString &flags)
{
    QImageReader r(path);
    r.setAutoTransform(true);
    const QSize size = r.size();
    if (size.isValid() && (size.width() > 3000 || size.height() > 3000)) r.setScaledSize(size.scaled(3000, 3000, Qt::KeepAspectRatio));
    QImage img = r.read();
    if (img.isNull()) return {};
    img = img.convertToFormat(QImage::Format_Grayscale8);
    tesseract::TessBaseAPI api;
    if (api.Init(nullptr, ocrLanguages(flags).constData()) != 0) return {};
    api.SetImage(img.constBits(), img.width(), img.height(), 1, int(img.bytesPerLine()));
    std::unique_ptr<char[]> text(api.GetUTF8Text());
    api.End();
    return text ? QString::fromUtf8(text.get()) : QString();
}

QJsonObject readPhoto(const QString &path, const QString &flags)
{
    QJsonObject out{{"ok", true}};
    QJsonObject meta;
    try {
        auto image = Exiv2::ImageFactory::open(QFile::encodeName(path).toStdString());
        image->readMetadata();
        Exiv2::ExifData &exif = image->exifData();
        const QString make = exifValue(exif, "Exif.Image.Make"), model = exifValue(exif, "Exif.Image.Model");
        const QString camera = model.startsWith(make, Qt::CaseInsensitive) || make.isEmpty() ? model : make + QLatin1Char(' ') + model;
        if (!camera.isEmpty()) meta["camera"] = camera.left(80);
        QString taken = exifValue(exif, "Exif.Photo.DateTimeOriginal");
        if (taken.size() >= 19) {   // "2025:06:01 10:22:00"
            taken[4] = QLatin1Char('-');
            taken[7] = QLatin1Char('-');
            taken[10] = QLatin1Char('T');
            meta["taken"] = taken.left(19);
        }
        if (flags.contains(QLatin1Char('p'))) {
            const double lat = gpsDegrees(exif, "Exif.GPSInfo.GPSLatitude", "Exif.GPSInfo.GPSLatitudeRef");
            const double lon = gpsDegrees(exif, "Exif.GPSInfo.GPSLongitude", "Exif.GPSInfo.GPSLongitudeRef");
            if (!qIsNaN(lat) && !qIsNaN(lon)) meta["place"] = QJsonArray{qRound(lat * 1000) / 1000.0, qRound(lon * 1000) / 1000.0};
        }
        if (image->pixelWidth() > 0) meta["size"] = QStringLiteral("%1 × %2").arg(image->pixelWidth()).arg(image->pixelHeight());
    } catch (const Exiv2::Error &) {
        // No details: the picture itself may still be fine
    }
    if (flags.contains(QLatin1Char('t'))) {
        const QByteArray jpg = preview(path);
        if (!jpg.isEmpty()) out["thumb"] = QString::fromLatin1(jpg.toBase64());
    }
    if (flags.contains(QLatin1Char('o'))) {
        Parts p;
        p.add(ocr(path, flags));
        out["parts"] = p.list;
    }
    out["meta"] = meta;
    return out;
}

QString tagString(const TagLib::String &s) { return QString::fromStdString(s.to8Bit(true)).trimmed(); }

QJsonObject readMusic(const QString &path)
{
    TagLib::FileRef f(QFile::encodeName(path).constData(), true, TagLib::AudioProperties::Fast);
    if (f.isNull() || !f.tag()) return fail(QStringLiteral("no tags"));
    const TagLib::Tag *tag = f.tag();
    QJsonObject meta;
    if (const QString v = tagString(tag->artist()); !v.isEmpty()) meta["artist"] = v.left(120);
    if (const QString v = tagString(tag->album()); !v.isEmpty()) meta["album"] = v.left(120);
    if (const QString v = tagString(tag->genre()); !v.isEmpty()) meta["genre"] = v.left(60);
    if (tag->year()) meta["year"] = int(tag->year());
    if (f.audioProperties()) meta["seconds"] = f.audioProperties()->lengthInSeconds();
    QJsonObject out{{"ok", true}, {"meta", meta}};
    if (const QString title = tagString(tag->title()); !title.isEmpty()) out["title"] = title.left(200);
    Parts p;
    p.add(QStringList{meta.value("artist").toString(), meta.value("album").toString(), meta.value("genre").toString()}.join(QLatin1Char('\n')));
    out["parts"] = p.list;
    return out;
}
}

namespace extract
{
void warmUp()
{
    // Each picture decoder is loaded now: sealed, the reader can't load a
    // library (no executable memory)
    QImageReader::setAllocationLimit(256);
    const bool debug = qEnvironmentVariableIsSet("ZIRAH_SEARCH_DEBUG_WARM");
    auto threadCount = [] { return QDir(QStringLiteral("/proc/self/task")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(); };
    for (const QByteArray &format : QImageReader::supportedImageFormats()) {
        // OpenEXR's plugin starts a pool of threads as it loads (sealing needs
        // one thread); EXR files aren't among the pictures search reads
        if (format == "exr") continue;
        QByteArray nothing;
        QBuffer buf(&nothing);
        buf.open(QIODevice::ReadOnly);
        QImageReader r(&buf, format);
        r.canRead();
        if (debug) fprintf(stderr, "warm %s: %lld threads\n", format.constData(), qlonglong(threadCount()));
    }
    QImage tiny(16, 16, QImage::Format_RGB32);
    tiny.fill(QColor(90, 120, 160));
    for (const char *kind : {"jpeg", "png", "webp"}) {
        QByteArray bytes;
        QBuffer buf(&bytes);
        buf.open(QIODevice::WriteOnly);
        QImageWriter(&buf, kind).write(tiny);
        QImage back;
        back.loadFromData(bytes, kind);
    }
    // Exiv2, libarchive, Poppler and TagLib: their libraries are linked, so loaded;
    // Exiv2 reads a small JPEG it made itself to set up its tables
    try {
        QByteArray bytes;
        QBuffer buf(&bytes);
        buf.open(QIODevice::WriteOnly);
        QImageWriter(&buf, "jpeg").write(tiny);
        auto image = Exiv2::ImageFactory::open(reinterpret_cast<const Exiv2::byte *>(bytes.constData()), bytes.size());
        image->readMetadata();
    } catch (const Exiv2::Error &) {
    }
}

bool decodesPicture()
{
    QImage img(600, 400, QImage::Format_ARGB32);
    img.fill(QColor(30, 80, 140, 200));
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    if (!QImageWriter(&buf, "jpeg").write(img)) return false;
    QImage back;
    if (!back.loadFromData(bytes, "jpeg")) return false;
    return !back.scaled(120, 80, Qt::KeepAspectRatio, Qt::SmoothTransformation).isNull();
}

QJsonObject read(const QString &kind, const QString &flags, const QString &path)
{
    QFileInfo fi(path);
    if (!fi.isFile()) return fail(QStringLiteral("not a file"));
    if (kind == QLatin1String("text") || kind == QLatin1String("markdown") || kind == QLatin1String("code")) return readPlain(path, kind);
    if (kind == QLatin1String("pdf")) return readPdf(path);
    if (kind == QLatin1String("office")) return readOffice(path);
    if (kind == QLatin1String("ebook")) return readEbook(path);
    if (kind == QLatin1String("photo")) return readPhoto(path, flags);
    if (kind == QLatin1String("music")) return readMusic(path);
    return fail(QStringLiteral("names only"));
}
}
