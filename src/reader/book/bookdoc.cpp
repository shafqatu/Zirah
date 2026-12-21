// MuPDF inside the sealed helper (bookdoc.h). MuPDF reports errors with
// setjmp/longjmp (fz_try, fz_catch), so every call into it sits in a small
// C-style block: only plain types live across fz_try, nothing returns from
// inside one, and the results become Qt values afterwards.
#include "bookdoc.h"
#include "wire.h"

extern "C" {
#include <mupdf/fitz.h>
#include <mupdf/ucdn.h>
}

#include <QCborValue>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QUrl>

#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
constexpr int kMaxChapters = 5000;
constexpr int kMaxPagesInChapter = 20000;
constexpr int kMaxTocItems = 4000;
constexpr qsizetype kMaxEntry = qsizetype(256) << 20;   // the largest file inside a book we read ourselves

// ---- fonts ---------------------------------------------------------------------------
// The type Look offers, from the image's own fonts (fonts-urw-base35,
// fonts-liberation, fonts-inter). MuPDF 1.25's book layout doesn't ask the
// system for fonts by name (only the PDF side does), so they are read into
// memory before sealing and put beside each book in an archive of their own,
// "zirah-fonts/", which Zirah's stylesheet names in @font-face rules. Books
// can't reach anything else that way: the fonts are all it holds.
struct Face
{
    const char *family;
    const char *files[4];   // regular, bold, italic, bold italic
};
const Face kFaces[] = {
    {"C059", {"/usr/share/fonts/opentype/urw-base35/C059-Roman.otf", "/usr/share/fonts/opentype/urw-base35/C059-Bold.otf",
              "/usr/share/fonts/opentype/urw-base35/C059-Italic.otf", "/usr/share/fonts/opentype/urw-base35/C059-BdIta.otf"}},
    {"P052", {"/usr/share/fonts/opentype/urw-base35/P052-Roman.otf", "/usr/share/fonts/opentype/urw-base35/P052-Bold.otf",
              "/usr/share/fonts/opentype/urw-base35/P052-Italic.otf", "/usr/share/fonts/opentype/urw-base35/P052-BoldItalic.otf"}},
    {"Liberation Serif", {"/usr/share/fonts/truetype/liberation/LiberationSerif-Regular.ttf", "/usr/share/fonts/truetype/liberation/LiberationSerif-Bold.ttf",
                          "/usr/share/fonts/truetype/liberation/LiberationSerif-Italic.ttf", "/usr/share/fonts/truetype/liberation/LiberationSerif-BoldItalic.ttf"}},
    {"Inter", {"/usr/share/fonts/opentype/inter/Inter-Regular.otf", "/usr/share/fonts/opentype/inter/Inter-Bold.otf",
               "/usr/share/fonts/opentype/inter/Inter-Italic.otf", "/usr/share/fonts/opentype/inter/Inter-BoldItalic.otf"}},
};

// The @font-face rules for the fonts that were there to read
QByteArray fontFaces(const QStringList &present)
{
    QByteArray css;
    static const char *weight[4] = {"normal", "bold", "normal", "bold"};
    static const char *style[4] = {"normal", "normal", "italic", "italic"};
    for (const Face &f : kFaces)
        for (int i = 0; i < 4; ++i) {
            const QString name = QFileInfo(QString::fromLatin1(f.files[i])).fileName();
            if (!present.contains(name)) continue;
            css += "@font-face { font-family: '" + QByteArray(f.family) + "'; font-weight: " + weight[i] + "; font-style: " + style[i]
                   + "; src: url('/zirah-fonts/" + name.toLatin1() + "'); }\n";
        }
    return css;
}

// ---- other scripts -------------------------------------------------------------------
// Zirah's own MuPDF build carries no fonts for other scripts (scripts/build-mupdf.sh:
// no Noto, no CJK, only the Base-14 ones), so letters that neither the book's
// type nor Look's has come from the system's fonts: Noto Sans and Serif CJK
// from the Chinese, Japanese and Korean fonts add-on when it is installed,
// DejaVu (in every image) for Greek, Cyrillic, Hebrew, Arabic and symbols. Each
// is mapped read-only before sealing: shared with every other program through
// the page cache, never copied, and not counted in the helper's memory limit.
// Without them such letters show as boxes, as they do elsewhere on that
// computer. A MuPDF that still has its own font for a script (Debian's
// library, the fallback when Zirah's build is missing) keeps using it.
struct SystemFont
{
    const char *path;
    const unsigned char *data = nullptr;
    size_t size = 0;
    fz_buffer *buffer = nullptr;
};
SystemFont gSystemFonts[] = {
    {"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc"},
    {"/usr/share/fonts/opentype/noto/NotoSerifCJK-Regular.ttc"},
    {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"},
    {"/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf"},
};
enum { kSansCjk, kSerifCjk, kSans, kSerif };

void mapSystemFonts()
{
    for (SystemFont &f : gSystemFonts) {
        if (f.data) continue;
        const int fd = ::open(f.path, O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        struct stat st{};
        if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= (qint64(96) << 20)) {
            void *p = mmap(nullptr, size_t(st.st_size), PROT_READ, MAP_PRIVATE, fd, 0);
            if (p != MAP_FAILED) {
                f.data = static_cast<const unsigned char *>(p);
                f.size = size_t(st.st_size);
            }
        }
        ::close(fd);
    }
}

// Letters no font here has are drawn as boxes, never as nothing: MuPDF's last
// resort is the book font's own .notdef, which in most fonts is empty and has
// no width, so a Japanese book without the CJK fonts came out as two blank
// pages. "Zirah Boxes" is a TrueType font made here in memory: one hollow box,
// 1 em wide, for every letter (a cmap of format 13, many to one). The pages
// then keep their length, the words can still be found and chosen, and
// layout() tells the app how much of each chapter is boxes.
const char kBoxesName[] = "Zirah Boxes";
bool gBoxesUsed = false;

QByteArray boxesFont()
{
    auto u16 = [](QByteArray &b, int v) { b.append(char((v >> 8) & 0xff)); b.append(char(v & 0xff)); };
    auto u32 = [](QByteArray &b, quint32 v) { for (int sh = 24; sh >= 0; sh -= 8) b.append(char((v >> sh) & 0xff)); };
    // The box: an outer contour clockwise, an inner one the other way (units per em 1000)
    const int pts[8][2] = {{100, -50}, {100, 750}, {900, 750}, {900, -50}, {160, 10}, {840, 10}, {840, 690}, {160, 690}};
    QByteArray glyf;
    u16(glyf, 2); u16(glyf, 100); u16(glyf, -50); u16(glyf, 900); u16(glyf, 750);
    u16(glyf, 3); u16(glyf, 7);   // the last point of each contour
    u16(glyf, 0);                 // no instructions
    for (int i = 0; i < 8; ++i) glyf.append(char(0x01));   // on the curve; x and y as 16-bit steps
    for (int i = 0, x = 0; i < 8; x = pts[i][0], ++i) u16(glyf, pts[i][0] - x);
    for (int i = 0, y = 0; i < 8; y = pts[i][1], ++i) u16(glyf, pts[i][1] - y);
    while (glyf.size() % 4) glyf.append(char(0));
    QByteArray loca;                // short offsets: .notdef empty, then the box
    u16(loca, 0); u16(loca, 0); u16(loca, int(glyf.size() / 2));
    QByteArray head;
    u32(head, 0x00010000); u32(head, 0x00010000); u32(head, 0); u32(head, 0x5F0F3CF5);
    u16(head, 0x000B); u16(head, 1000);
    for (int i = 0; i < 4; ++i) u32(head, 0);   // created, modified
    u16(head, 100); u16(head, -50); u16(head, 900); u16(head, 750);
    u16(head, 0); u16(head, 8); u16(head, 2); u16(head, 0); u16(head, 0);
    QByteArray hhea;
    u32(hhea, 0x00010000); u16(hhea, 880); u16(hhea, -120); u16(hhea, 0); u16(hhea, 1000);
    u16(hhea, 0); u16(hhea, 100); u16(hhea, 900); u16(hhea, 1); u16(hhea, 0); u16(hhea, 0);
    for (int i = 0; i < 4; ++i) u16(hhea, 0);
    u16(hhea, 0); u16(hhea, 2);
    QByteArray hmtx;
    u16(hmtx, 1000); u16(hmtx, 0); u16(hmtx, 1000); u16(hmtx, 100);
    QByteArray maxp;
    u32(maxp, 0x00010000); u16(maxp, 2); u16(maxp, 8); u16(maxp, 2);
    for (int i = 0; i < 11; ++i) u16(maxp, i == 2 ? 2 : 0);   // maxZones 2, the rest none
    // Every letter outside the C0/C1 controls and the surrogates → the box
    const quint32 groups[3][2] = {{0x21, 0x7E}, {0xA1, 0xD7FF}, {0xE000, 0x10FFFF}};
    QByteArray cmap;
    u16(cmap, 0); u16(cmap, 1); u16(cmap, 3); u16(cmap, 10); u32(cmap, 12);
    u16(cmap, 13); u16(cmap, 0); u32(cmap, 16 + 12 * 3); u32(cmap, 0); u32(cmap, 3);
    for (const auto &g : groups) { u32(cmap, g[0]); u32(cmap, g[1]); u32(cmap, 1); }
    // The file: the table directory (tags in order), then the tables, 4-byte aligned
    const QList<QPair<QByteArray, QByteArray>> tables = {{"cmap", cmap}, {"glyf", glyf}, {"head", head}, {"hhea", hhea},
                                                         {"hmtx", hmtx}, {"loca", loca}, {"maxp", maxp}};
    QByteArray font;
    u32(font, 0x00010000); u16(font, int(tables.size())); u16(font, 64); u16(font, 2); u16(font, int(tables.size()) * 16 - 64);
    quint32 offset = quint32(12 + 16 * tables.size());
    QByteArray body;
    for (const auto &t : tables) {
        QByteArray data = t.second;
        while (data.size() % 4) data.append(char(0));
        quint32 sum = 0;
        for (int i = 0; i < data.size(); i += 4)
            sum += (quint32(uchar(data[i])) << 24) | (quint32(uchar(data[i + 1])) << 16) | (quint32(uchar(data[i + 2])) << 8) | quint32(uchar(data[i + 3]));
        font.append(t.first);
        u32(font, sum); u32(font, offset + quint32(body.size())); u32(font, quint32(t.second.size()));
        body.append(data);
    }
    return font + body;
}

fz_font *boxes(fz_context *ctx)
{
    static const QByteArray bytes = boxesFont();
    static fz_buffer *buffer = nullptr;
    if (!buffer) buffer = fz_new_buffer_from_shared_data(ctx, reinterpret_cast<const unsigned char *>(bytes.constData()), size_t(bytes.size()));
    gBoxesUsed = true;
    return fz_new_font_from_buffer(ctx, kBoxesName, buffer, 0, 0);
}

bool isCjk(int c)
{
    return (c >= 0x1100 && c <= 0x11FF) || (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xA960 && c <= 0xA97F) || (c >= 0xAC00 && c <= 0xD7FF)
           || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFE30 && c <= 0xFE4F) || (c >= 0xFF00 && c <= 0xFFEF) || (c >= 0x20000 && c <= 0x3FFFF);
}

// MuPDF asks this when a letter isn't in the font in use (fz_load_fallback_font,
// which keeps each answer). The faces in a CJK collection follow MuPDF's own
// table (font-table.h): Japanese 0, Korean 1, Simplified Chinese 2, Traditional
// Chinese 3, which is also its choice for Han in a book that doesn't say.
// Scripts DejaVu doesn't have, and CJK without the add-on, get the boxes.
fz_font *systemFallback(fz_context *ctx, int script, int language, int serif, int, int)
{
    int size = 0, subfont = 0;
    if (fz_lookup_noto_font(ctx, script, language, &size, &subfont)) return nullptr;
    int face = -1;
    switch (script) {
    case UCDN_SCRIPT_HIRAGANA:
    case UCDN_SCRIPT_KATAKANA: face = 0; break;
    case UCDN_SCRIPT_HANGUL: face = 1; break;
    case UCDN_SCRIPT_BOPOMOFO: face = 3; break;
    case UCDN_SCRIPT_HAN:
        face = language == FZ_LANG_ja ? 0 : language == FZ_LANG_ko ? 1 : language == FZ_LANG_zh_Hans ? 2 : 3;
        break;
    default: break;
    }
    const bool cjk = face >= 0;
    // DejaVu Serif has only Latin, Greek and Cyrillic; DejaVu Sans these too
    const bool serifCovers = script == UCDN_SCRIPT_LATIN || script == UCDN_SCRIPT_GREEK || script == UCDN_SCRIPT_CYRILLIC;
    bool dejaVu = false;
    switch (script) {
    case UCDN_SCRIPT_COMMON: case UCDN_SCRIPT_INHERITED: case UCDN_SCRIPT_LATIN: case UCDN_SCRIPT_GREEK:
    case UCDN_SCRIPT_CYRILLIC: case UCDN_SCRIPT_ARMENIAN: case UCDN_SCRIPT_HEBREW: case UCDN_SCRIPT_ARABIC:
    case UCDN_SCRIPT_GEORGIAN: case UCDN_SCRIPT_LAO: case UCDN_SCRIPT_OGHAM: case UCDN_SCRIPT_BRAILLE: dejaVu = true; break;
    default: break;
    }
    if (!cjk && !dejaVu) return boxes(ctx);
    SystemFont *f = &gSystemFonts[cjk ? (serif && gSystemFonts[kSerifCjk].data ? kSerifCjk : kSansCjk)
                                      : (serif && serifCovers && gSystemFonts[kSerif].data ? kSerif : kSans)];
    if (!f->data) return cjk ? boxes(ctx) : nullptr;
    if (!f->buffer) f->buffer = fz_new_buffer_from_shared_data(ctx, f->data, f->size);
    return fz_new_font_from_buffer(ctx, nullptr, f->buffer, cjk ? face : 0, 0);
}

// ---- the zip's names -----------------------------------------------------------------------

// A name inside the book from a link relative to `base` (a folder in the zip): %-escapes
// undone, "." and ".." resolved; empty if it climbs out of the book
QString resolve(const QString &base, const QString &href)
{
    QString h = href;
    const int hash = h.indexOf(u'#');
    if (hash >= 0) h.truncate(hash);
    h = QUrl::fromPercentEncoding(h.toUtf8());
    if (h.isEmpty() || h.contains(QLatin1String("://"))) return {};
    const QString joined = h.startsWith(u'/') ? h.mid(1) : (base.isEmpty() ? h : base + u'/' + h);
    QStringList out;
    for (const QString &part : joined.split(u'/', Qt::SkipEmptyParts)) {
        if (part == QLatin1String(".")) continue;
        if (part == QLatin1String("..")) {
            if (out.isEmpty()) return {};
            out.removeLast();
            continue;
        }
        out << part;
    }
    return out.join(u'/');
}

QString localName(const char *tag)
{
    if (!tag) return {};
    const char *colon = std::strrchr(tag, ':');
    return QString::fromUtf8(colon ? colon + 1 : tag);
}

QString textOf(fz_xml *node)
{
    QString out;
    for (fz_xml *c = fz_xml_down(node); c; c = fz_xml_next(c)) {
        if (const char *t = fz_xml_text(c)) out += QString::fromUtf8(t);
        else out += textOf(c);
        if (out.size() > 20000) break;
    }
    return out.simplified();
}

fz_xml *child(fz_xml *node, const char *name)
{
    for (fz_xml *c = fz_xml_down(node); c; c = fz_xml_next(c))
        if (fz_xml_tag(c) && localName(fz_xml_tag(c)) == QLatin1String(name)) return c;
    return nullptr;
}

QString attr(fz_xml *node, const char *name)
{
    const char *v = fz_xml_att(node, name);
    if (!v) {
        // Namespaced attributes (opf:role) under their local name
        const QByteArray alt = QByteArray("opf:") + name;
        v = fz_xml_att(node, alt.constData());
    }
    return v ? QString::fromUtf8(v) : QString();
}

// A non-space character: what places in a chapter count
inline bool counts(int c) { return !(c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0xA0 || c == 0x200B || c == 0xAD || (c >= 0x2000 && c <= 0x200A)); }

// The text page of a chapter's page, made by MuPDF; null on failure
fz_stext_page *textPage(fz_context *ctx, fz_document *doc, int chapter, int page)
{
    fz_stext_page *text = nullptr;
    fz_stext_options opts{};
    fz_try(ctx) text = fz_new_stext_page_from_chapter_page_number(ctx, doc, chapter, page, &opts);
    fz_catch(ctx) text = nullptr;
    return text;
}

// Non-space characters on a text page
qint64 countChars(fz_stext_page *text)
{
    qint64 n = 0;
    for (fz_stext_block *b = text->first_block; b; b = b->next) {
        if (b->type != FZ_STEXT_BLOCK_TEXT) continue;
        for (fz_stext_line *l = b->u.t.first_line; l; l = l->next)
            for (fz_stext_char *ch = l->first_char; ch; ch = ch->next)
                if (counts(ch->c)) ++n;
    }
    return n;
}

QCborArray boxOf(const fz_rect &r)
{
    auto round1 = [](float v) { return std::round(double(v) * 10.0) / 10.0; };
    return QCborArray{round1(r.x0), round1(r.y0), round1(r.x1 - r.x0), round1(r.y1 - r.y0)};
}

// The built-in book warmUp() and drawsText() lay out: a chapter of text in a
// font from the image, so fonts and layout are tried before (and after) sealing
QByteArray tinyBook()
{
    // An EPUB is a zip; this one is stored (no compression), made here byte by byte
    struct File { QByteArray name, data; };
    const QList<File> files{
        {"mimetype", "application/epub+zip"},
        {"META-INF/container.xml", "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
                                   "<rootfiles><rootfile full-path=\"book.opf\" media-type=\"application/oebps-package+xml\"/></rootfiles></container>"},
        {"book.opf", "<?xml version=\"1.0\"?><package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"id\">"
                     "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:identifier id=\"id\">zirah-warm-up</dc:identifier>"
                     "<dc:title>Warm-up</dc:title><dc:language>en</dc:language></metadata>"
                     "<manifest><item id=\"c\" href=\"c.xhtml\" media-type=\"application/xhtml+xml\"/></manifest>"
                     "<spine><itemref idref=\"c\"/></spine></package>"},
        {"c.xhtml", "<?xml version=\"1.0\"?><html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>W</title></head>"
                    "<body><h1>Warm-up</h1><p>The ferry left at ten, whether or not anyone was on it.</p>"
                    "<p><i>Mara</i> <b>counted</b> the cars as they rolled aboard.</p></body></html>"},
    };
    QByteArray zip, central;
    auto le16 = [](QByteArray &b, quint16 v) { b.append(char(v & 0xff)).append(char(v >> 8)); };
    auto le32 = [](QByteArray &b, quint32 v) { for (int i = 0; i < 4; ++i) b.append(char((v >> (8 * i)) & 0xff)); };
    // CRC-32 (zip's), small and slow: four short files
    auto crc32 = [](const QByteArray &d) {
        quint32 c = 0xffffffffu;
        for (const char ch : d) {
            c ^= quint8(ch);
            for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
        }
        return c ^ 0xffffffffu;
    };
    for (const File &f : files) {
        const quint32 offset = quint32(zip.size()), crc = crc32(f.data);
        le32(zip, 0x04034b50); le16(zip, 10); le16(zip, 0); le16(zip, 0); le16(zip, 0); le16(zip, 0);
        le32(zip, crc); le32(zip, quint32(f.data.size())); le32(zip, quint32(f.data.size()));
        le16(zip, quint16(f.name.size())); le16(zip, 0);
        zip += f.name;
        zip += f.data;
        le32(central, 0x02014b50); le16(central, 20); le16(central, 10); le16(central, 0); le16(central, 0); le16(central, 0); le16(central, 0);
        le32(central, crc); le32(central, quint32(f.data.size())); le32(central, quint32(f.data.size()));
        le16(central, quint16(f.name.size())); le16(central, 0); le16(central, 0); le16(central, 0); le16(central, 0); le32(central, 0);
        le32(central, offset);
        central += f.name;
    }
    const quint32 cdOffset = quint32(zip.size());
    zip += central;
    le32(zip, 0x06054b50); le16(zip, 0); le16(zip, 0); le16(zip, quint16(files.size())); le16(zip, quint16(files.size()));
    le32(zip, quint32(central.size())); le32(zip, cdOffset); le16(zip, 0);
    return zip;
}

// Draws a laid-out page: does any ink come out?
bool inked(fz_context *ctx, fz_document *doc)
{
    fz_page *page = nullptr;
    fz_pixmap *pix = nullptr;
    fz_device *dev = nullptr;
    bool ink = false;
    fz_var(page);
    fz_var(pix);
    fz_var(dev);
    fz_try(ctx) {
        page = fz_load_chapter_page(ctx, doc, 0, 0);
        pix = fz_new_pixmap_with_bbox(ctx, fz_device_gray(ctx), fz_make_irect(0, 0, 200, 120), nullptr, 0);
        fz_clear_pixmap_with_value(ctx, pix, 255);
        dev = fz_new_draw_device(ctx, fz_identity, pix);
        fz_run_page(ctx, page, dev, fz_identity, nullptr);
        fz_close_device(ctx, dev);
        const unsigned char *s = fz_pixmap_samples(ctx, pix);
        const int n = fz_pixmap_stride(ctx, pix) * fz_pixmap_height(ctx, pix);
        for (int i = 0; i < n && !ink; ++i) ink = s[i] < 128;
    }
    fz_always(ctx) {
        fz_drop_device(ctx, dev);
        fz_drop_pixmap(ctx, pix);
        fz_drop_page(ctx, page);
    }
    fz_catch(ctx) ink = false;
    return ink;
}
}

BookDoc::BookDoc() = default;

BookDoc::~BookDoc()
{
    close();
    if (m_ctx && m_fonts) fz_drop_archive(m_ctx, m_fonts);
    if (m_ctx) fz_drop_context(m_ctx);
}

bool BookDoc::warmUp()
{
    // MuPDF's own store of decoded pictures and laid-out pages: 128 MB
    m_ctx = fz_new_context(nullptr, nullptr, 128 << 20);
    if (!m_ctx) return false;
    // Nothing to the terminal: a book's errors aren't the reader's business
    fz_set_warning_callback(m_ctx, [](void *, const char *) {}, nullptr);
    fz_set_error_callback(m_ctx, [](void *, const char *) {}, nullptr);
    bool ok = false;
    fz_try(m_ctx) fz_register_document_handlers(m_ctx);
    fz_catch(m_ctx) return false;
    mapSystemFonts();
    fz_install_load_system_font_funcs(m_ctx, nullptr, nullptr, systemFallback);
    // The type Look offers, read now (the walls let nothing be opened later
    // that matters, but these are kept in memory anyway: every book uses them)
    QStringList present;
    fz_try(m_ctx) m_fonts = fz_new_tree_archive(m_ctx, nullptr);
    fz_catch(m_ctx) return false;
    for (const Face &f : kFaces)
        for (const char *path : f.files) {
            QFile file(QString::fromLatin1(path));
            if (!file.open(QIODevice::ReadOnly) || file.size() > (8 << 20)) continue;
            const QByteArray data = file.readAll();
            const QByteArray name = QFileInfo(file.fileName()).fileName().toLatin1();
            bool added = true;
            fz_try(m_ctx) fz_tree_archive_add_data(m_ctx, m_fonts, name.constData(), data.constData(), size_t(data.size()));
            fz_catch(m_ctx) added = false;
            if (added) present << QString::fromLatin1(name);
        }
    m_fontCss = fontFaces(present);
    // A book, laid out and drawn with a font from the image: everything MuPDF
    // reads the first time (its CSS, the built-in fonts, the HTML parser) is
    // read now, before the walls go up
    const QCborMap r = open(tinyBook());
    if (r.value(QLatin1String("status")).toString() == QLatin1String("ok")) {
        QString error;
        layout(QCborMap{{QLatin1String("w"), 200}, {QLatin1String("h"), 120}, {QLatin1String("em"), 12},
                        {QLatin1String("css"), QLatin1String("body { font-family: 'P052', serif; }")}}, &error);
        ok = inked(m_ctx, m_doc);
    }
    close();
    return ok;
}

bool BookDoc::drawsText()
{
    const QCborMap r = open(tinyBook());
    if (r.value(QLatin1String("status")).toString() != QLatin1String("ok")) return false;
    QString error;
    // A font not used before sealing
    layout(QCborMap{{QLatin1String("w"), 200}, {QLatin1String("h"), 120}, {QLatin1String("em"), 13},
                    {QLatin1String("css"), QLatin1String("body { font-family: 'Liberation Serif', serif; }")}}, &error);
    const bool ok = inked(m_ctx, m_doc);
    close();
    return ok;
}

QString BookDoc::fontFor(uint codepoint, int language)
{
    if (!m_ctx) return {};
    fz_font *base = nullptr, *used = nullptr;
    int gid = 0;
    char name[128] = {0};
    fz_try(m_ctx)
    {
        base = fz_new_base14_font(m_ctx, "Times-Roman");
        gid = fz_encode_character_with_fallback(m_ctx, base, int(codepoint), 0, language, &used);
        if (gid > 0 && used) fz_strlcpy(name, fz_font_name(m_ctx, used), sizeof name);
    }
    fz_always(m_ctx) fz_drop_font(m_ctx, base);
    fz_catch(m_ctx) name[0] = 0;
    return QString::fromUtf8(name);
}

void BookDoc::close()
{
    if (!m_ctx) return;
    if (m_doc) fz_drop_document(m_ctx, m_doc);
    if (m_zip) fz_drop_archive(m_ctx, m_zip);
    m_doc = nullptr;
    m_zip = nullptr;
    m_css.clear();
    m_bookCss = true;
    m_bytes.clear();
    m_chapters.clear();
    m_spine.clear();
    m_opfDir.clear();
    m_coverHref.clear();
    m_coverType.clear();
    m_laidOut = false;
}

QByteArray BookDoc::entry(const QString &name)
{
    if (!m_zip || name.isEmpty()) return {};
    QByteArray out;
    const QByteArray n = name.toUtf8();
    fz_buffer *buf = nullptr;
    fz_var(buf);
    fz_try(m_ctx) {
        if (fz_has_archive_entry(m_ctx, m_zip, n.constData())) buf = fz_read_archive_entry(m_ctx, m_zip, n.constData());
    }
    fz_catch(m_ctx) buf = nullptr;
    if (buf) {
        unsigned char *data = nullptr;
        const size_t len = fz_buffer_storage(m_ctx, buf, &data);
        if (len <= size_t(kMaxEntry)) out = QByteArray(reinterpret_cast<const char *>(data), qsizetype(len));
        fz_drop_buffer(m_ctx, buf);
    }
    return out;
}

// The container, the package and the locks: what the book says about itself
bool BookDoc::loadPackage(QCborMap *meta, QString *status)
{
    auto parse = [this](const QByteArray &xml) -> fz_xml * {
        if (xml.isEmpty()) return nullptr;
        fz_xml *doc = nullptr;
        fz_buffer *buf = nullptr;
        fz_var(buf);
        fz_try(m_ctx) {
            buf = fz_new_buffer_from_copied_data(m_ctx, reinterpret_cast<const unsigned char *>(xml.constData()), size_t(xml.size()));
            doc = fz_parse_xml(m_ctx, buf, 0);
        }
        fz_always(m_ctx) fz_drop_buffer(m_ctx, buf);
        fz_catch(m_ctx) doc = nullptr;
        return doc;
    };

    // META-INF/container.xml names the package
    fz_xml *container = parse(entry(QStringLiteral("META-INF/container.xml")));
    if (!container) { *status = QStringLiteral("not-epub"); return false; }
    QString opfPath;
    if (fz_xml *root = fz_xml_root(container))
        if (fz_xml *rootfiles = child(root, "rootfiles"))
            for (fz_xml *rf = fz_xml_down(rootfiles); rf && opfPath.isEmpty(); rf = fz_xml_next(rf))
                if (localName(fz_xml_tag(rf)) == QLatin1String("rootfile")) opfPath = resolve(QString(), attr(rf, "full-path"));
    fz_drop_xml(m_ctx, container);
    if (opfPath.isEmpty()) { *status = QStringLiteral("not-epub"); return false; }
    m_opfDir = opfPath.contains(u'/') ? opfPath.left(opfPath.lastIndexOf(u'/')) : QString();

    fz_xml *opf = parse(entry(opfPath));
    fz_xml *package = opf ? fz_xml_root(opf) : nullptr;
    if (!package) { if (opf) fz_drop_xml(m_ctx, opf); *status = QStringLiteral("damaged"); return false; }
    const QString uidName = attr(package, "unique-identifier");
    fz_xml *metadata = child(package, "metadata");
    QString identifier, coverId;
    QCborArray authors;
    QCborMap m;
    for (fz_xml *e = metadata ? fz_xml_down(metadata) : nullptr; e; e = fz_xml_next(e)) {
        const QString tag = localName(fz_xml_tag(e));
        const QString text = textOf(e).left(2000);
        if (tag == QLatin1String("title") && !m.contains(QLatin1String("title"))) m.insert(QLatin1String("title"), text);
        else if (tag == QLatin1String("creator") && authors.size() < 20 && !text.isEmpty()) authors.append(text);
        else if (tag == QLatin1String("language") && !m.contains(QLatin1String("language"))) m.insert(QLatin1String("language"), text.left(40));
        else if (tag == QLatin1String("publisher") && !m.contains(QLatin1String("publisher"))) m.insert(QLatin1String("publisher"), text);
        else if (tag == QLatin1String("date") && !m.contains(QLatin1String("date"))) m.insert(QLatin1String("date"), text.left(40));
        else if (tag == QLatin1String("description") && !m.contains(QLatin1String("description"))) m.insert(QLatin1String("description"), text);
        else if (tag == QLatin1String("identifier")) {
            if (identifier.isEmpty() || (!uidName.isEmpty() && attr(e, "id") == uidName)) identifier = text.left(500);
        } else if (tag == QLatin1String("meta") && attr(e, "name") == QLatin1String("cover")) coverId = attr(e, "content");
    }
    m.insert(QLatin1String("authors"), authors);
    m.insert(QLatin1String("identifier"), identifier);
    m.insert(QLatin1String("version"), attr(package, "version").left(10));

    // The manifest (id → file and kind) and the reading order
    struct Item { QString href, type, props; };
    QHash<QString, Item> manifest;
    if (fz_xml *man = child(package, "manifest"))
        for (fz_xml *it = fz_xml_down(man); it && manifest.size() < 50000; it = fz_xml_next(it))
            if (localName(fz_xml_tag(it)) == QLatin1String("item"))
                manifest.insert(attr(it, "id"), Item{resolve(m_opfDir, attr(it, "href")), attr(it, "media-type"), attr(it, "properties")});
    if (fz_xml *spine = child(package, "spine"))
        for (fz_xml *ir = fz_xml_down(spine); ir && m_spine.size() < kMaxChapters; ir = fz_xml_next(ir))
            if (localName(fz_xml_tag(ir)) == QLatin1String("itemref")) m_spine << manifest.value(attr(ir, "idref")).href;
    fz_drop_xml(m_ctx, opf);

    // The cover: EPUB 3's cover-image, EPUB 2's <meta name="cover">, else an image called cover
    for (auto it = manifest.cbegin(); it != manifest.cend() && m_coverHref.isEmpty(); ++it)
        if (it->props.split(u' ').contains(QLatin1String("cover-image"))) { m_coverHref = it->href; m_coverType = it->type; }
    if (m_coverHref.isEmpty() && manifest.contains(coverId)) { m_coverHref = manifest[coverId].href; m_coverType = manifest[coverId].type; }
    for (auto it = manifest.cbegin(); it != manifest.cend() && m_coverHref.isEmpty(); ++it)
        if (it->type.startsWith(QLatin1String("image/")) && (it.key().contains(QLatin1String("cover"), Qt::CaseInsensitive)
                                                             || it->href.contains(QLatin1String("cover"), Qt::CaseInsensitive))) {
            m_coverHref = it->href;
            m_coverType = it->type;
        }
    m.insert(QLatin1String("cover"), !m_coverHref.isEmpty());

    // Locks (DRM). EPUB's own font scrambling isn't one: every reader undoes it.
    // Anything else in encryption.xml, or a shop's rights file, is a lock Zirah
    // doesn't open: the book is refused, not unlocked.
    QString lockedBy;
    bool locked = false;
    if (!entry(QStringLiteral("META-INF/rights.xml")).isEmpty()) { locked = true; lockedBy = QStringLiteral("Adobe"); }
    if (!entry(QStringLiteral("META-INF/sinf.xml")).isEmpty()) { locked = true; lockedBy = QStringLiteral("Apple"); }
    const QByteArray enc = entry(QStringLiteral("META-INF/encryption.xml"));
    if (!enc.isEmpty()) {
        fz_xml *e = parse(enc);
        fz_xml *root = e ? fz_xml_root(e) : nullptr;
        int scrambled = 0;
        for (fz_xml *d = root ? fz_xml_down(root) : nullptr; d; d = fz_xml_next(d)) {
            if (localName(fz_xml_tag(d)) != QLatin1String("EncryptedData")) continue;
            fz_xml *method = child(d, "EncryptionMethod");
            const QString algorithm = method ? attr(method, "Algorithm") : QString();
            if (algorithm == QLatin1String("http://www.idpf.org/2008/embedding") || algorithm == QLatin1String("http://ns.adobe.com/pdf/enc#RC")) {
                ++scrambled;
                continue;
            }
            locked = true;
            if (lockedBy.isEmpty()) lockedBy = algorithm.contains(QLatin1String("adobe")) ? QStringLiteral("Adobe") : QString();
        }
        if (!root) locked = true;   // a lock list we can't read: treat it as a lock
        if (e) fz_drop_xml(m_ctx, e);
        m.insert(QLatin1String("scrambledFonts"), scrambled);
    }
    if (locked) {
        m.insert(QLatin1String("lockedBy"), lockedBy);
        *meta = m;
        *status = QStringLiteral("drm");
        return false;
    }
    *meta = m;
    return true;
}

QCborMap BookDoc::open(const QByteArray &epub)
{
    close();
    QCborMap out;
    if (epub.size() < 22 || !epub.startsWith("PK")) {
        out.insert(QLatin1String("status"), QLatin1String("not-epub"));
        return out;
    }
    m_bytes = epub;
    fz_buffer *buf = nullptr;
    fz_stream *stm = nullptr;
    fz_var(buf);
    fz_var(stm);
    bool zipped = true;
    fz_try(m_ctx) {
        buf = fz_new_buffer_from_shared_data(m_ctx, reinterpret_cast<const unsigned char *>(m_bytes.constData()), size_t(m_bytes.size()));
        stm = fz_open_buffer(m_ctx, buf);
        m_zip = fz_open_zip_archive_with_stream(m_ctx, stm);
    }
    fz_always(m_ctx) {
        fz_drop_stream(m_ctx, stm);
        fz_drop_buffer(m_ctx, buf);
    }
    fz_catch(m_ctx) zipped = false;
    if (!zipped || !m_zip) {
        close();
        out.insert(QLatin1String("status"), QLatin1String("not-epub"));
        return out;
    }
    QCborMap meta;
    QString status;
    const bool ok = loadPackage(&meta, &status);
    out.insert(QLatin1String("meta"), meta);
    if (!ok) {
        close();
        out.insert(QLatin1String("status"), status);
        return out;
    }

    // MuPDF opens it for layout, from the same zip with Zirah's fonts beside it
    if (!openDoc(QByteArray(), true)) {
        close();
        out.insert(QLatin1String("status"), QLatin1String("damaged"));
        return out;
    }
    int chapters = 0;
    fz_try(m_ctx) chapters = fz_count_chapters(m_ctx, m_doc);
    fz_catch(m_ctx) chapters = 0;
    if (chapters < 1 || chapters > kMaxChapters) {
        close();
        out.insert(QLatin1String("status"), QLatin1String("damaged"));
        return out;
    }
    // MuPDF's chapters are the spine's items when it counts the same; the
    // names are what notes keep, so a book re-cut differently still finds them
    QCborArray names;
    for (int i = 0; i < chapters; ++i) {
        Chapter c;
        c.href = chapters == m_spine.size() ? m_spine.at(i) : QString();
        m_chapters << c;
        names.append(c.href);
    }
    out.insert(QLatin1String("status"), QLatin1String("ok"));
    out.insert(QLatin1String("chapters"), names);
    return out;
}

// MuPDF reads the stylesheets (the book's and Zirah's) when it opens a
// book, not when it lays one out, so a new Look opens the book again from the
// same bytes: quick, and the zip isn't read twice
bool BookDoc::openDoc(const QByteArray &css, bool bookCss)
{
    if (m_doc) fz_drop_document(m_ctx, m_doc);
    m_doc = nullptr;
    m_laidOut = false;
    const QByteArray all = m_fontCss + css;
    fz_archive *multi = nullptr;
    bool ok = true;
    fz_var(multi);
    fz_try(m_ctx) {
        fz_set_user_css(m_ctx, all.constData());
        fz_set_use_document_css(m_ctx, bookCss ? 1 : 0);
        multi = fz_new_multi_archive(m_ctx);
        fz_mount_multi_archive(m_ctx, multi, m_zip, nullptr);
        if (m_fonts) fz_mount_multi_archive(m_ctx, multi, m_fonts, "zirah-fonts");
        m_doc = fz_open_document_with_stream_and_dir(m_ctx, "application/epub+zip", nullptr, multi);
    }
    fz_always(m_ctx) fz_drop_archive(m_ctx, multi);
    fz_catch(m_ctx) ok = false;
    if (!ok || !m_doc) {
        m_doc = nullptr;
        return false;
    }
    m_css = css;
    m_bookCss = bookCss;
    return true;
}

QCborArray BookDoc::tocOf()
{
    QCborArray out;
    fz_outline *outline = nullptr;
    fz_try(m_ctx) outline = fz_load_outline(m_ctx, m_doc);
    fz_catch(m_ctx) outline = nullptr;
    // Depth first, at most kMaxTocItems entries and 6 levels. A book's
    // contents name places by link ("ch07.xhtml#start"); MuPDF leaves those
    // unresolved in the outline, so each is looked up in this layout here
    struct Walk
    {
        fz_context *ctx;
        fz_document *doc;
        void go(fz_outline *o, int level, QCborArray &out)
        {
            for (; o && out.size() < kMaxTocItems; o = o->next) {
                fz_location loc = o->page;
                if (loc.chapter < 0 && o->uri) {
                    float x = 0, y = 0;
                    fz_try(ctx) loc = fz_resolve_link(ctx, doc, o->uri, &x, &y);
                    fz_catch(ctx) loc = fz_make_location(-1, -1);
                }
                const QString title = QString::fromUtf8(o->title ? o->title : "").simplified().left(300);
                out.append(QCborMap{{QLatin1String("title"), title}, {QLatin1String("level"), level},
                                    {QLatin1String("chapter"), loc.chapter}, {QLatin1String("page"), loc.page}});
                if (o->down && level < 5) go(o->down, level + 1, out);
            }
        }
    };
    Walk{m_ctx, m_doc}.go(outline, 0, out);
    if (outline) fz_drop_outline(m_ctx, outline);
    return out;
}

QCborMap BookDoc::layout(const QCborMap &a, QString *error)
{
    if (!m_doc) { *error = QStringLiteral("no-book"); return {}; }
    const double w = qBound(80.0, a.value(QLatin1String("w")).toDouble(), 4000.0);
    const bool scroll = a.value(QLatin1String("scroll")).toBool();
    // Scrolling: each chapter one long page (MuPDF cuts one even longer in two)
    const double h = scroll ? 200000.0 : qBound(80.0, a.value(QLatin1String("h")).toDouble(), 6000.0);
    const double em = qBound(6.0, a.value(QLatin1String("em")).toDouble(), 96.0);
    const QByteArray css = a.value(QLatin1String("css")).toString().left(20000).toUtf8();
    const bool bookCss = a.value(QLatin1String("bookCss")).toBool(true);
    if ((css != m_css || bookCss != m_bookCss) && !openDoc(css, bookCss)) {
        *error = QStringLiteral("layout");
        return {};
    }
    bool ok = true;
    fz_try(m_ctx) fz_layout_document(m_ctx, m_doc, float(w), float(h), float(em));
    fz_catch(m_ctx) ok = false;
    if (!ok) { *error = QStringLiteral("layout"); return {}; }
    m_w = float(w);
    m_h = float(h);
    m_em = float(em);
    m_scroll = scroll;
    m_laidOut = true;
    QCborArray pages;
    qint64 total = 0;
    for (int i = 0; i < m_chapters.size(); ++i) {
        int n = 0;
        fz_try(m_ctx) n = fz_count_chapter_pages(m_ctx, m_doc, i);
        fz_catch(m_ctx) n = 0;
        n = qBound(0, n, kMaxPagesInChapter);
        m_chapters[i].pages = n;
        m_chapters[i].starts.clear();
        pages.append(n);
        total += n;
    }
    QCborMap out{{QLatin1String("chapters"), pages}, {QLatin1String("total"), total}, {QLatin1String("toc"), tocOf()},
                 {QLatin1String("w"), w}, {QLatin1String("h"), h}};
    // Letters drawn as boxes (no font for them here): how much of each chapter,
    // and whether they're Chinese, Japanese or Korean. Only looked for once
    // MuPDF has asked for the boxes in this helper at all.
    if (gBoxesUsed) {
        QCborArray shares;
        qint64 all = 0, boxed = 0;
        bool cjk = false, other = false;
        for (int i = 0; i < m_chapters.size(); ++i) {
            qint64 n = 0, b = 0;
            for (int p = 0; p < m_chapters[i].pages; ++p) {
                fz_stext_page *t = textPage(m_ctx, m_doc, i, p);
                if (!t) continue;
                for (fz_stext_block *bl = t->first_block; bl; bl = bl->next) {
                    if (bl->type != FZ_STEXT_BLOCK_TEXT) continue;
                    for (fz_stext_line *l = bl->u.t.first_line; l; l = l->next)
                        for (fz_stext_char *ch = l->first_char; ch; ch = ch->next) {
                            if (!counts(ch->c)) continue;
                            ++n;
                            if (ch->font && !std::strcmp(fz_font_name(m_ctx, ch->font), kBoxesName)) {
                                ++b;
                                (isCjk(ch->c) ? cjk : other) = true;
                            }
                        }
                }
                fz_drop_stext_page(m_ctx, t);
            }
            shares.append(n ? double(b) / double(n) : 0.0);
            all += n;
            boxed += b;
        }
        if (boxed > 0)
            out.insert(QLatin1String("missing"), QCborMap{{QLatin1String("share"), all ? double(boxed) / double(all) : 0.0},
                                                          {QLatin1String("chapters"), shares},
                                                          {QLatin1String("cjk"), cjk}, {QLatin1String("other"), other}});
    }
    // Scrolling: how tall each chapter's text really is
    if (scroll) {
        QCborArray heights;
        for (int i = 0; i < m_chapters.size(); ++i) {
            double bottom = 0;
            for (int p = 0; p < m_chapters[i].pages; ++p) {
                fz_stext_page *t = textPage(m_ctx, m_doc, i, p);
                double low = 0;
                if (t) {
                    for (fz_stext_block *b = t->first_block; b; b = b->next) low = qMax(low, double(b->bbox.y1));
                    fz_drop_stext_page(m_ctx, t);
                }
                bottom = p + 1 < m_chapters[i].pages ? bottom + h : bottom + low;
            }
            heights.append(std::ceil(bottom + em));
        }
        out.insert(QLatin1String("heights"), heights);
    }
    return out;
}

bool BookDoc::render(const QCborMap &a, QByteArray *pixels, int *outW, int *outH, QString *error)
{
    const int chapter = int(a.value(QLatin1String("chapter")).toInteger(-1));
    const int pageNo = int(a.value(QLatin1String("page")).toInteger(-1));
    if (!m_doc || !m_laidOut || chapter < 0 || chapter >= m_chapters.size() || pageNo < 0 || pageNo >= m_chapters[chapter].pages) {
        *error = QStringLiteral("no-page");
        return false;
    }
    const double scale = qBound(0.05, a.value(QLatin1String("scale")).toDouble(), 12.0);
    const int x = int(a.value(QLatin1String("x")).toInteger()), y = int(a.value(QLatin1String("y")).toInteger());
    const int w = int(a.value(QLatin1String("w")).toInteger()), h = int(a.value(QLatin1String("h")).toInteger());
    if (w < 1 || h < 1 || w > pdfrender::kMaxSide || h > pdfrender::kMaxSide || qint64(w) * h > pdfrender::kMaxPixels) {
        *error = QStringLiteral("too-big");
        return false;
    }
    const quint32 bg = quint32(a.value(QLatin1String("bg")).toInteger(0xffffff));
    float colour[3] = {float((bg >> 16) & 0xff) / 255.f, float((bg >> 8) & 0xff) / 255.f, float(bg & 0xff) / 255.f};
    fz_page *page = nullptr;
    fz_pixmap *pix = nullptr;
    fz_device *dev = nullptr;
    bool ok = true;
    fz_var(page);
    fz_var(pix);
    fz_var(dev);
    fz_try(m_ctx) {
        page = fz_load_chapter_page(m_ctx, m_doc, chapter, pageNo);
        // BGRA in memory is 0xAARRGGBB read as a little-endian word: rgb32
        pix = fz_new_pixmap_with_bbox(m_ctx, fz_device_bgr(m_ctx), fz_make_irect(x, y, x + w, y + h), nullptr, 1);
        fz_fill_pixmap_with_color(m_ctx, pix, fz_device_rgb(m_ctx), colour, fz_default_color_params);
        dev = fz_new_draw_device(m_ctx, fz_scale(float(scale), float(scale)), pix);
        fz_run_page(m_ctx, page, dev, fz_identity, nullptr);
        fz_close_device(m_ctx, dev);
    }
    fz_always(m_ctx) {
        fz_drop_device(m_ctx, dev);
        fz_drop_page(m_ctx, page);
    }
    fz_catch(m_ctx) ok = false;
    if (!ok || !pix || fz_pixmap_stride(m_ctx, pix) != w * 4) {
        if (pix) fz_drop_pixmap(m_ctx, pix);
        *error = QStringLiteral("render");
        return false;
    }
    const unsigned char *s = fz_pixmap_samples(m_ctx, pix);
    pixels->resize(qsizetype(w) * h * 4);
    std::memcpy(pixels->data(), s, size_t(pixels->size()));
    // Opaque, whatever a picture with holes left behind
    for (qsizetype i = 3; i < pixels->size(); i += 4) (*pixels)[i] = char(0xff);
    fz_drop_pixmap(m_ctx, pix);
    *outW = w;
    *outH = h;
    return true;
}

// Characters before each page of a chapter, so places can be found on pages
bool BookDoc::ensureStarts(int chapter, QString *error)
{
    if (!m_doc || !m_laidOut || chapter < 0 || chapter >= m_chapters.size()) {
        *error = QStringLiteral("no-page");
        return false;
    }
    Chapter &c = m_chapters[chapter];
    if (c.starts.size() == c.pages) return true;
    QList<qint64> starts;
    qint64 n = 0;
    for (int p = 0; p < c.pages; ++p) {
        starts << n;
        fz_stext_page *t = textPage(m_ctx, m_doc, chapter, p);
        if (!t) continue;
        n += countChars(t);
        fz_drop_stext_page(m_ctx, t);
    }
    c.starts = starts;
    return true;
}

QCborMap BookDoc::words(int chapter, int page, QString *error)
{
    if (!ensureStarts(chapter, error)) return {};
    if (page < 0 || page >= m_chapters[chapter].pages) { *error = QStringLiteral("no-page"); return {}; }
    fz_stext_page *t = textPage(m_ctx, m_doc, chapter, page);
    if (!t) { *error = QStringLiteral("text"); return {}; }
    qint64 at = m_chapters[chapter].starts.value(page);
    const qint64 first = at;
    QCborArray words;
    int lineNo = 0;
    for (fz_stext_block *b = t->first_block; b; b = b->next) {
        if (b->type != FZ_STEXT_BLOCK_TEXT) continue;
        for (fz_stext_line *l = b->u.t.first_line; l; l = l->next, ++lineNo) {
            QString word;
            fz_rect box = fz_empty_rect;
            qint64 start = at;
            auto flush = [&] {
                if (!word.isEmpty() && words.size() < 20000)
                    words.append(QCborArray{boxOf(box).at(0), boxOf(box).at(1), boxOf(box).at(2), boxOf(box).at(3), start, at - start, word, lineNo});
                word.clear();
                box = fz_empty_rect;
            };
            for (fz_stext_char *ch = l->first_char; ch; ch = ch->next) {
                if (!counts(ch->c)) {
                    flush();
                    continue;
                }
                if (word.isEmpty()) start = at;
                char32_t cp = char32_t(ch->c);
                word += QString::fromUcs4(&cp, 1);
                box = fz_union_rect(box, fz_rect_from_quad(ch->quad));
                ++at;
            }
            flush();
        }
    }
    fz_drop_stext_page(m_ctx, t);
    return QCborMap{{QLatin1String("chars"), first}, {QLatin1String("end"), at}, {QLatin1String("words"), words}};
}

QCborMap BookDoc::locate(int chapter, qint64 character, QString *error)
{
    if (!ensureStarts(chapter, error)) return {};
    const QList<qint64> &starts = m_chapters[chapter].starts;
    int page = 0;
    for (int p = 0; p < starts.size(); ++p)
        if (starts[p] <= character) page = p;
    return QCborMap{{QLatin1String("page"), page}};
}

QCborArray BookDoc::links(int chapter, int pageNo, QString *error)
{
    QCborArray out;
    if (!m_doc || !m_laidOut || chapter < 0 || chapter >= m_chapters.size() || pageNo < 0 || pageNo >= m_chapters[chapter].pages) {
        *error = QStringLiteral("no-page");
        return out;
    }
    fz_page *page = nullptr;
    fz_link *links = nullptr;
    fz_var(page);
    fz_var(links);
    fz_try(m_ctx) {
        page = fz_load_chapter_page(m_ctx, m_doc, chapter, pageNo);
        links = fz_load_links(m_ctx, page);
    }
    fz_catch(m_ctx) links = nullptr;
    for (fz_link *l = links; l && out.size() < 2000; l = l->next) {
        if (!l->uri) continue;
        const QCborArray box = boxOf(l->rect);
        QCborMap m{{QLatin1String("x"), box.at(0)}, {QLatin1String("y"), box.at(1)}, {QLatin1String("w"), box.at(2)}, {QLatin1String("h"), box.at(3)}};
        if (fz_is_external_link(m_ctx, l->uri)) {
            m.insert(QLatin1String("uri"), QString::fromUtf8(l->uri).left(4000));
        } else {
            fz_location loc = fz_make_location(-1, -1);
            float lx = 0, ly = 0;
            fz_try(m_ctx) loc = fz_resolve_link(m_ctx, m_doc, l->uri, &lx, &ly);
            fz_catch(m_ctx) loc = fz_make_location(-1, -1);
            if (loc.chapter < 0) continue;
            m.insert(QLatin1String("chapter"), loc.chapter);
            m.insert(QLatin1String("page"), loc.page);
        }
        out.append(m);
    }
    if (links) fz_drop_link(m_ctx, links);
    if (page) fz_drop_page(m_ctx, page);
    return out;
}

QCborMap BookDoc::search(const QString &text, int maxHits, QString *error)
{
    const QString needle = text.simplified();
    if (!m_doc || !m_laidOut || needle.isEmpty()) { *error = QStringLiteral("no-book"); return {}; }
    const QString folded = needle.toCaseFolded();
    QCborArray hits;
    bool more = false;
    for (int c = 0; c < m_chapters.size() && !more; ++c) {
        if (!ensureStarts(c, error)) break;
        for (int p = 0; p < m_chapters[c].pages && !more; ++p) {
            fz_stext_page *t = textPage(m_ctx, m_doc, c, p);
            if (!t) continue;
            // The page's text as one string with a place for each character
            QString all;
            QList<fz_rect> boxes;
            QList<qint64> places;
            qint64 at = m_chapters[c].starts.value(p);
            for (fz_stext_block *b = t->first_block; b; b = b->next) {
                if (b->type != FZ_STEXT_BLOCK_TEXT) continue;
                for (fz_stext_line *l = b->u.t.first_line; l; l = l->next) {
                    for (fz_stext_char *ch = l->first_char; ch; ch = ch->next) {
                        const bool real = counts(ch->c);
                        char32_t cp = real ? char32_t(ch->c) : U' ';
                        const QString s = QString::fromUcs4(&cp, 1);
                        for (int k = 0; k < s.size(); ++k) {
                            all += s.at(k);
                            boxes << fz_rect_from_quad(ch->quad);
                            places << at;
                        }
                        if (real) ++at;
                    }
                    all += u' ';
                    boxes << fz_empty_rect;
                    places << at;
                }
            }
            fz_drop_stext_page(m_ctx, t);
            const QString hay = all.toCaseFolded();
            // Case-folding keeps lengths for the scripts books mostly use; when it
            // doesn't, positions are only near (the snippet still shows the words)
            int from = 0;
            for (;;) {
                const int i = hay.indexOf(folded, from);
                if (i < 0) break;
                from = i + qMax(1, int(folded.size()));
                if (hits.size() >= maxHits) { more = true; break; }
                const int end = qMin(int(all.size()), i + int(needle.size()));
                QCborArray rects;
                fz_rect line = fz_empty_rect;
                for (int k = i; k < end && k < boxes.size(); ++k) {
                    if (fz_is_empty_rect(boxes[k])) continue;
                    if (!fz_is_empty_rect(line) && std::fabs(boxes[k].y0 - line.y0) > 2) {
                        rects.append(boxOf(line));
                        line = fz_empty_rect;
                    }
                    line = fz_union_rect(line, boxes[k]);
                }
                if (!fz_is_empty_rect(line)) rects.append(boxOf(line));
                const int a0 = qMax(0, i - 60), b1 = qMin(int(all.size()), end + 80);
                // Runs of spaces as one, the spaces next to the match kept
                auto collapse = [](QString t) {
                    static const QRegularExpression runs(QStringLiteral("\\s+"));
                    return t.replace(runs, QStringLiteral(" "));
                };
                hits.append(QCborMap{{QLatin1String("chapter"), c}, {QLatin1String("page"), p},
                                     {QLatin1String("char"), places.value(i)}, {QLatin1String("before"), collapse(all.mid(a0, i - a0))},
                                     {QLatin1String("match"), all.mid(i, end - i)}, {QLatin1String("after"), collapse(all.mid(end, b1 - end))},
                                     {QLatin1String("boxes"), rects}});
            }
        }
    }
    return QCborMap{{QLatin1String("hits"), hits}, {QLatin1String("more"), more}};
}

bool BookDoc::cover(int boxW, int boxH, QByteArray *pixels, int *outW, int *outH, QString *error)
{
    if (!m_doc) { *error = QStringLiteral("no-book"); return false; }
    boxW = qBound(16, boxW, 2048);
    boxH = qBound(16, boxH, 2048);
    fz_image *image = nullptr;
    const QByteArray bytes = entry(m_coverHref);
    if (!bytes.isEmpty()) {
        fz_buffer *buf = nullptr;
        fz_var(buf);
        const bool svg = m_coverType == QLatin1String("image/svg+xml") || m_coverHref.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive);
        fz_try(m_ctx) {
            buf = fz_new_buffer_from_copied_data(m_ctx, reinterpret_cast<const unsigned char *>(bytes.constData()), size_t(bytes.size()));
            image = svg ? fz_new_image_from_svg(m_ctx, buf, nullptr, m_zip) : fz_new_image_from_buffer(m_ctx, buf);
        }
        fz_always(m_ctx) fz_drop_buffer(m_ctx, buf);
        fz_catch(m_ctx) image = nullptr;
    }
    if (image) {
        // The picture fitted in the box, drawn as a page is
        const double iw = qMax(1, image->w), ih = qMax(1, image->h);
        const double s = qMin(boxW / iw, boxH / ih);
        const int w = qBound(1, int(iw * s + 0.5), boxW), h = qBound(1, int(ih * s + 0.5), boxH);
        fz_pixmap *pix = nullptr;
        fz_device *dev = nullptr;
        bool ok = true;
        float white[3] = {1, 1, 1};
        fz_var(pix);
        fz_var(dev);
        fz_try(m_ctx) {
            pix = fz_new_pixmap_with_bbox(m_ctx, fz_device_bgr(m_ctx), fz_make_irect(0, 0, w, h), nullptr, 1);
            fz_fill_pixmap_with_color(m_ctx, pix, fz_device_rgb(m_ctx), white, fz_default_color_params);
            dev = fz_new_draw_device(m_ctx, fz_identity, pix);
            fz_fill_image(m_ctx, dev, image, fz_scale(float(w), float(h)), 1.0f, fz_default_color_params);
            fz_close_device(m_ctx, dev);
        }
        fz_always(m_ctx) {
            fz_drop_device(m_ctx, dev);
            fz_drop_image(m_ctx, image);
        }
        fz_catch(m_ctx) ok = false;
        if (ok && pix && fz_pixmap_stride(m_ctx, pix) == w * 4) {
            pixels->resize(qsizetype(w) * h * 4);
            std::memcpy(pixels->data(), fz_pixmap_samples(m_ctx, pix), size_t(pixels->size()));
            for (qsizetype i = 3; i < pixels->size(); i += 4) (*pixels)[i] = char(0xff);
            fz_drop_pixmap(m_ctx, pix);
            *outW = w;
            *outH = h;
            return true;
        }
        if (pix) fz_drop_pixmap(m_ctx, pix);
    }
    // No cover picture: the book's first page, laid out at the box's shape
    *error = QStringLiteral("no-cover");
    return false;
}
