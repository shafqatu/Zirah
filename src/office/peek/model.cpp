// Reading office files into model.h's shapes. Zip files of XML (Office's
// .docx/.xlsx/.pptx and their macro kinds, OpenDocument's .odt/.ods/.odp)
// through libarchive from memory and Qt's streaming XML reader; old binary
// files (.doc, .xls, .ppt) only far enough to tell their kind, a password
// lock and macros. Every read is capped: entries, pictures, rows, slides.
#include "model.h"

#include <QBuffer>
#include <QImageReader>
#include <QJsonArray>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QXmlStreamReader>

#include <archive.h>
#include <archive_entry.h>

#include <algorithm>
#include <functional>

namespace office
{
namespace
{
constexpr qint64 kEntryCap = 24 * 1024 * 1024;     // one part inside (zip bombs stop here)
constexpr qint64 kTotalCap = 96 * 1024 * 1024;     // all parts read
constexpr qint64 kPictureCap = 8 * 1024 * 1024;    // one picture
constexpr qint64 kPicturesCap = 40 * 1024 * 1024;  // all pictures
// Enough to draw the first pages; readMore() raises them to compare two whole files
int kBlockCap = 2500;
int kTableRowCap = 120;
int kTableColCap = 12;
int kSlideCap = 60;
int kSheetCap = 8;
int kSheetRowCap = 60;
int kSheetColCap = 14;

using Parts = QMap<QString, QByteArray>;

// The parts of a zip file (in memory) whose names `want` accepts
Parts unzip(const QByteArray &zip, const std::function<bool(const QString &)> &want, QStringList *names = nullptr)
{
    Parts out;
    archive *a = archive_read_new();
    archive_read_support_format_zip(a);
    if (archive_read_open_memory(a, zip.constData(), size_t(zip.size())) != ARCHIVE_OK) {
        archive_read_free(a);
        return out;
    }
    qint64 total = 0, pictures = 0;
    archive_entry *e = nullptr;
    for (int rc; (rc = archive_read_next_header(a, &e)) == ARCHIVE_OK || rc == ARCHIVE_WARN;) {
        const char *raw = archive_entry_pathname_utf8(e);
        if (!raw) raw = archive_entry_pathname(e);
        const QString name = QString::fromUtf8(raw ? raw : "");
        if (names && names->size() < 4000) names->append(name);
        const bool picture = name.contains(QLatin1String("media/")) || name.startsWith(QLatin1String("Pictures/"));
        if (!want(name) || total >= kTotalCap || (picture && pictures >= kPicturesCap)) {
            archive_read_data_skip(a);
            continue;
        }
        const qint64 cap = picture ? kPictureCap : kEntryCap;
        QByteArray data;
        char buf[64 * 1024];
        for (la_ssize_t n; (n = archive_read_data(a, buf, sizeof buf)) > 0;) {
            data.append(buf, n);
            if (data.size() >= cap) break;
        }
        if (picture && data.size() >= cap) continue;   // too big to draw: left out
        total += data.size();
        if (picture) pictures += data.size();
        out.insert(name, data);
    }
    archive_read_free(a);
    return out;
}

bool isTrue(const QXmlStreamAttributes &at, const char *attr = "val")
{
    if (!at.hasAttribute(QLatin1String(attr))) {
        // w:val with its prefix: QXmlStreamReader keeps only the local name
        for (const auto &x : at)
            if (x.name() == QLatin1String(attr)) {
                const QString v = x.value().toString();
                return !(v == QLatin1String("0") || v == QLatin1String("false") || v == QLatin1String("none"));
            }
        return true;   // <w:b/> alone means on
    }
    const QString v = at.value(QLatin1String(attr)).toString();
    return !(v == QLatin1String("0") || v == QLatin1String("false") || v == QLatin1String("none"));
}

QString attr(const QXmlStreamAttributes &at, const char *localName)
{
    for (const auto &x : at)
        if (x.name() == QLatin1String(localName)) return x.value().toString();
    return {};
}
QString attrQ(const QXmlStreamAttributes &at, const char *qualified)
{
    for (const auto &x : at)
        if (x.qualifiedName() == QLatin1String(qualified)) return x.value().toString();
    return {};
}

// Fonts Office files ask for, as Zirah has them (same widths)
QString zirahFont(const QString &f)
{
    static const QHash<QString, QString> same{{"calibri", "Carlito"}, {"calibri light", "Carlito"}, {"cambria", "Caladea"},
                                              {"arial", "Liberation Sans"}, {"helvetica", "Liberation Sans"},
                                              {"times new roman", "Liberation Serif"}, {"times", "Liberation Serif"},
                                              {"courier new", "Liberation Mono"}, {"aptos", "Carlito"}, {"aptos display", "Carlito"}};
    const QString k = f.trimmed().toLower();
    if (k.isEmpty()) return QStringLiteral("Carlito");
    return same.value(k, f.trimmed());
}

bool external(const QString &target)
{
    return target.startsWith(QLatin1String("http:"), Qt::CaseInsensitive) || target.startsWith(QLatin1String("https:"), Qt::CaseInsensitive)
           || target.startsWith(QLatin1String("ftp:"), Qt::CaseInsensitive) || target.startsWith(QLatin1String("//"))
           || target.startsWith(QLatin1String("file:"), Qt::CaseInsensitive) || target.startsWith(QLatin1String("\\\\"));
}

// A part's relationships: id → {target, external}
struct Rel
{
    QString target;
    QString type;
    bool external = false;
};
QHash<QString, Rel> rels(const QByteArray &xml, const QString &base)
{
    QHash<QString, Rel> out;
    QXmlStreamReader r(xml);
    while (!r.atEnd()) {
        if (r.readNext() != QXmlStreamReader::StartElement || r.name() != QLatin1String("Relationship")) continue;
        const auto at = r.attributes();
        Rel rel;
        rel.target = at.value(QLatin1String("Target")).toString();
        rel.type = at.value(QLatin1String("Type")).toString();
        rel.external = at.value(QLatin1String("TargetMode")).toString().compare(QLatin1String("External"), Qt::CaseInsensitive) == 0
                       || external(rel.target);
        if (!rel.external) {
            // Relative to the part's folder ("media/image1.png", "../media/…", "/word/…")
            QString t = rel.target.startsWith(u'/') ? rel.target.mid(1) : base + rel.target;
            QStringList out2;
            for (const QString &seg : t.split(u'/')) {
                if (seg == QLatin1String("..")) { if (!out2.isEmpty()) out2.removeLast(); }
                else if (!seg.isEmpty() && seg != QLatin1String(".")) out2 << seg;
            }
            rel.target = out2.join(u'/');
        }
        out.insert(at.value(QLatin1String("Id")).toString(), rel);
    }
    return out;
}

QString relsName(const QString &part)
{
    const int slash = part.lastIndexOf(u'/');
    return part.left(slash + 1) + QStringLiteral("_rels/") + part.mid(slash + 1) + QStringLiteral(".rels");
}
QString folderOf(const QString &part) { return part.left(part.lastIndexOf(u'/') + 1); }

int trailingNumber(const QString &name)
{
    static const QRegularExpression re(QStringLiteral("(\\d+)\\.xml$"));
    const auto m = re.match(name);
    return m.hasMatch() ? m.captured(1).toInt() : 0;
}

int countWords(const QString &s)
{
    int n = 0;
    bool in = false;
    for (const QChar c : s) {
        const bool w = c.isLetterOrNumber();
        if (w && !in) ++n;
        in = w;
    }
    return n;
}

QString hostOf(const QString &url)
{
    const QUrl u(url);
    return u.host().isEmpty() ? url.left(60) : u.host();
}

void addOutsidePicture(Doc &d, const QString &url)
{
    if (!d.outsidePictures.contains(url) && d.outsidePictures.size() < 50) d.outsidePictures << url;
}
void addLink(Doc &d, const QString &url)
{
    if (!url.isEmpty() && !d.links.contains(url) && d.links.size() < 200) d.links << url;
}

QString plainText(const QList<Run> &runs)
{
    QString s;
    for (const Run &r : runs) s += r.text;
    return s;
}

// ---- Word (.docx, .docm, .dotx) ----------------------------------------------------------

struct WordStyle
{
    QString kind;   // title, subtitle, heading, list, ""
    int level = 1;
    bool bold = false, italic = false;
};

QHash<QString, WordStyle> wordStyles(const QByteArray &xml, QString *font, const QByteArray &theme)
{
    QHash<QString, WordStyle> out;
    QXmlStreamReader r(xml);
    QString id;
    WordStyle cur;
    bool inDefaults = false;
    QString defaultFont, defaultThemeFont;
    while (!r.atEnd()) {
        const auto t = r.readNext();
        if (t == QXmlStreamReader::StartElement) {
            const auto n = r.name();
            if (n == QLatin1String("docDefaults")) inDefaults = true;
            else if (n == QLatin1String("rFonts") && inDefaults) {
                defaultFont = attr(r.attributes(), "ascii");
                defaultThemeFont = attr(r.attributes(), "asciiTheme");
            } else if (n == QLatin1String("style")) {
                id = attr(r.attributes(), "styleId");
                cur = WordStyle();
            } else if (n == QLatin1String("name") && !id.isEmpty()) {
                const QString v = attr(r.attributes(), "val").toLower();
                static const QRegularExpression heading(QStringLiteral("^heading\\s*(\\d)$"));
                if (const auto m = heading.match(v); m.hasMatch()) {
                    cur.kind = QStringLiteral("heading");
                    cur.level = m.captured(1).toInt();
                } else if (v == QLatin1String("title")) cur.kind = QStringLiteral("title");
                else if (v == QLatin1String("subtitle")) cur.kind = QStringLiteral("subtitle");
                else if (v.startsWith(QLatin1String("list"))) cur.kind = QStringLiteral("list");
            } else if (n == QLatin1String("outlineLvl") && !id.isEmpty() && cur.kind.isEmpty()) {
                cur.kind = QStringLiteral("heading");
                cur.level = attr(r.attributes(), "val").toInt() + 1;
            } else if (n == QLatin1String("b") && !id.isEmpty()) cur.bold = isTrue(r.attributes());
            else if (n == QLatin1String("i") && !id.isEmpty()) cur.italic = isTrue(r.attributes());
        } else if (t == QXmlStreamReader::EndElement) {
            if (r.name() == QLatin1String("docDefaults")) inDefaults = false;
            else if (r.name() == QLatin1String("style") && !id.isEmpty()) {
                out.insert(id, cur);
                id.clear();
            }
        }
    }
    if (defaultFont.isEmpty() && !theme.isEmpty()) {
        // The theme's body ("minor") font
        QXmlStreamReader tr(theme);
        bool minor = false;
        while (!tr.atEnd()) {
            const auto t = tr.readNext();
            if (t == QXmlStreamReader::StartElement && tr.name() == QLatin1String("minorFont")) minor = true;
            else if (t == QXmlStreamReader::StartElement && tr.name() == QLatin1String("latin") && minor) {
                defaultFont = attr(tr.attributes(), "typeface");
                break;
            }
        }
    }
    *font = zirahFont(defaultFont.isEmpty() ? QStringLiteral("Calibri") : defaultFont);
    return out;
}

void readWord(Doc &d, const Parts &parts, const QStringList &names)
{
    d.kind = QStringLiteral("document");
    QString main = QStringLiteral("word/document.xml");
    // The main part from [Content_Types] isn't needed: Word always names it so
    if (!parts.contains(main)) {
        d.error = QStringLiteral("not a Word document");
        return;
    }
    const auto rel = rels(parts.value(QStringLiteral("word/_rels/document.xml.rels")), QStringLiteral("word/"));
    const auto styles = wordStyles(parts.value(QStringLiteral("word/styles.xml")), &d.font, parts.value(QStringLiteral("word/theme/theme1.xml")));
    for (const Rel &x : rel) {
        if (x.type.endsWith(QLatin1String("/vbaProject"))) d.macroKind = QStringLiteral("VBA");
        if (x.external && x.type.endsWith(QLatin1String("/attachedTemplate"))) d.outsideData++;   // a template fetched from elsewhere
    }
    for (const QString &n : names)
        if (n.endsWith(QLatin1String("vbaProject.bin"))) d.macroKind = QStringLiteral("VBA");

    QXmlStreamReader r(parts.value(main));
    QList<Block> &out = d.blocks;
    Block para;
    bool inPara = false, inRun = false, inText = false, inTable = false, inCell = false, inDeleted = false;
    int tableDepth = 0;
    Run run;
    QString styleKind;
    int styleLevel = 1;
    bool styleBold = false, styleItalic = false, listItem = false;
    QString link;
    Block table;
    QStringList row;
    QString cell;
    QList<Block> after;   // pictures found in a paragraph, put after it
    QSizeF extent;
    QString words;
    auto flushRun = [&] {
        if (!run.text.isEmpty()) {
            run.link = link;
            if (inCell) cell += run.text;
            else para.runs << run;
        }
        run = Run();
    };
    while (!r.atEnd() && out.size() < kBlockCap) {
        const auto t = r.readNext();
        if (t == QXmlStreamReader::StartElement) {
            const auto n = r.name();
            const auto at = r.attributes();
            if (n == QLatin1String("tbl")) {
                if (++tableDepth == 1) {
                    inTable = true;
                    table = Block();
                    table.kind = Block::Table;
                }
            } else if (n == QLatin1String("tr") && tableDepth == 1) row.clear();
            else if (n == QLatin1String("tc") && tableDepth == 1) {
                inCell = true;
                cell.clear();
            } else if (n == QLatin1String("p")) {
                if (inCell) {
                    if (!cell.isEmpty()) cell += u'\n';
                } else {
                    inPara = true;
                    para = Block();
                    styleKind.clear();
                    styleLevel = 1;
                    styleBold = styleItalic = listItem = false;
                }
            } else if (n == QLatin1String("pStyle")) {
                const WordStyle s = styles.value(attr(at, "val"));
                styleKind = s.kind;
                styleLevel = s.level;
                styleBold = s.bold;
                styleItalic = s.italic;
            } else if (n == QLatin1String("numPr")) listItem = true;
            else if (n == QLatin1String("jc") && inPara) {
                const QString v = attr(at, "val");
                para.align = v == QLatin1String("center") ? 1 : (v == QLatin1String("right") || v == QLatin1String("end")) ? 2 : 0;
            } else if (n == QLatin1String("hyperlink")) {
                const QString id = attrQ(at, "r:id");
                link = id.isEmpty() ? QString() : rel.value(id).target;
                if (!link.isEmpty() && rel.value(id).external) addLink(d, link);
            } else if (n == QLatin1String("del")) inDeleted = true;   // tracked deletions aren't shown
            else if (n == QLatin1String("r")) {
                inRun = true;
                run = Run();
                run.bold = styleBold;
                run.italic = styleItalic;
            } else if (n == QLatin1String("b") && inRun) run.bold = isTrue(at);
            else if (n == QLatin1String("i") && inRun) run.italic = isTrue(at);
            else if (n == QLatin1String("u") && inRun) run.underline = isTrue(at);
            else if (n == QLatin1String("t") && inRun && !inDeleted) inText = true;
            else if (n == QLatin1String("tab") && inRun) run.text += u'\t';
            else if ((n == QLatin1String("br") || n == QLatin1String("cr")) && inRun) run.text += u'\n';
            else if (n == QLatin1String("extent")) {
                // EMU: 914 400 to the inch, 9525 to a pixel at 96 dpi
                extent = QSizeF(attr(at, "cx").toDouble() / 9525.0, attr(at, "cy").toDouble() / 9525.0);
            } else if (n == QLatin1String("blip") || n == QLatin1String("imagedata")) {
                const QString embed = attrQ(at, "r:embed").isEmpty() ? attrQ(at, "r:id") : attrQ(at, "r:embed");
                const QString linked = attrQ(at, "r:link");
                Block pic;
                pic.size = extent;
                if (!linked.isEmpty() && rel.value(linked).external) {
                    pic.kind = Block::OutsidePicture;
                    pic.picture = rel.value(linked).target;
                    addOutsidePicture(d, pic.picture);
                } else if (!embed.isEmpty()) {
                    const Rel x = rel.value(embed);
                    if (x.external) {
                        pic.kind = Block::OutsidePicture;
                        pic.picture = x.target;
                        addOutsidePicture(d, pic.picture);
                    } else {
                        pic.kind = Block::Picture;
                        pic.picture = x.target;
                    }
                } else continue;
                if (!inCell) after << pic;
            } else if (n == QLatin1String("OLEObject")) {
                if (attr(at, "Type") == QLatin1String("Link")) d.outsideData++;
            } else if (n == QLatin1String("instrText") && inRun) {
                // Fields that fetch: INCLUDEPICTURE, INCLUDETEXT, LINK
                const QString f = r.readElementText().trimmed();
                if (f.startsWith(QLatin1String("INCLUDEPICTURE"), Qt::CaseInsensitive) || f.startsWith(QLatin1String("INCLUDETEXT"), Qt::CaseInsensitive)
                    || f.startsWith(QLatin1String("LINK"), Qt::CaseInsensitive)) {
                    static const QRegularExpression quoted(QStringLiteral("\"([^\"]+)\""));
                    const QString target = quoted.match(f).captured(1);
                    if (f.startsWith(QLatin1String("INCLUDEPICTURE"), Qt::CaseInsensitive) && external(target)) addOutsidePicture(d, target);
                    else d.outsideData++;
                } else if (f.startsWith(QLatin1String("HYPERLINK"), Qt::CaseInsensitive)) {
                    static const QRegularExpression quoted(QStringLiteral("\"([^\"]+)\""));
                    addLink(d, quoted.match(f).captured(1));
                }
            }
        } else if (t == QXmlStreamReader::Characters && inText) {
            run.text += r.text();
        } else if (t == QXmlStreamReader::EndElement) {
            const auto n = r.name();
            if (n == QLatin1String("t")) inText = false;
            else if (n == QLatin1String("del")) inDeleted = false;
            else if (n == QLatin1String("r")) {
                flushRun();
                inRun = false;
            } else if (n == QLatin1String("hyperlink")) link.clear();
            else if (n == QLatin1String("p") && !inCell && inPara) {
                inPara = false;
                if (styleKind == QLatin1String("title")) para.kind = Block::Title;
                else if (styleKind == QLatin1String("subtitle")) para.kind = Block::Subtitle;
                else if (styleKind == QLatin1String("heading")) {
                    para.kind = Block::Heading;
                    para.level = qBound(1, styleLevel, 6);
                } else if (listItem || styleKind == QLatin1String("list")) para.kind = Block::Bullet;
                words += plainText(para.runs) + u' ';
                out << para;
                for (const Block &p : std::as_const(after)) out << p;
                after.clear();
            } else if (n == QLatin1String("tc") && tableDepth == 1) {
                inCell = false;
                if (row.size() < kTableColCap) row << cell.trimmed();
                words += cell + u' ';
            } else if (n == QLatin1String("tr") && tableDepth == 1) {
                if (table.cells.size() < kTableRowCap) table.cells << row;
            } else if (n == QLatin1String("tbl")) {
                if (--tableDepth == 0) {
                    inTable = false;
                    out << table;
                    for (const Block &p : std::as_const(after)) out << p;
                    after.clear();
                }
            }
        }
    }
    Q_UNUSED(inTable);
    d.words = countWords(words);
    for (const QString &n : names)
        if (n.startsWith(QLatin1String("word/media/")) && !parts.contains(n)) {}
    // The title: the file's own, else the first heading
    const QString core = QString::fromUtf8(parts.value(QStringLiteral("docProps/core.xml")));
    static const QRegularExpression title(QStringLiteral("<dc:title>([^<]*)</dc:title>"));
    d.title = title.match(core).captured(1).trimmed();
    d.ok = true;
}

// ---- Excel (.xlsx, .xlsm) -------------------------------------------------------------------

int column(const QString &ref)
{
    int c = 0;
    for (const QChar ch : ref) {
        if (!ch.isLetter()) break;
        c = c * 26 + (ch.toUpper().unicode() - 'A' + 1);
    }
    return c - 1;
}

QString shortNumber(const QString &raw)
{
    bool ok = false;
    const double v = raw.toDouble(&ok);
    if (!ok) return raw;
    if (v == double(qint64(v)) && std::abs(v) < 1e15) return QString::number(qint64(v));
    return QString::number(v, 'f', std::abs(v) < 1 ? 3 : 2).remove(QRegularExpression(QStringLiteral("0+$"))).remove(QRegularExpression(QStringLiteral("\\.$")));
}

void readExcel(Doc &d, const Parts &parts, const QStringList &names)
{
    d.kind = QStringLiteral("sheet");
    d.font = QStringLiteral("Carlito");
    QStringList shared;
    {
        QXmlStreamReader r(parts.value(QStringLiteral("xl/sharedStrings.xml")));
        QString cur;
        bool in = false, inSi = false;
        while (!r.atEnd()) {
            const auto t = r.readNext();
            if (t == QXmlStreamReader::StartElement && r.name() == QLatin1String("si")) { inSi = true; cur.clear(); }
            else if (t == QXmlStreamReader::StartElement && r.name() == QLatin1String("t")) in = inSi;
            else if (t == QXmlStreamReader::StartElement && r.name() == QLatin1String("rPh")) r.skipCurrentElement();   // phonetic guides
            else if (t == QXmlStreamReader::Characters && in) cur += r.text();
            else if (t == QXmlStreamReader::EndElement && r.name() == QLatin1String("t")) in = false;
            else if (t == QXmlStreamReader::EndElement && r.name() == QLatin1String("si")) { shared << cur; inSi = false; }
        }
    }
    // The sheets in the workbook's order, with their names
    const auto wbRels = rels(parts.value(QStringLiteral("xl/_rels/workbook.xml.rels")), QStringLiteral("xl/"));
    QList<QPair<QString, QString>> order;   // name, part
    {
        QXmlStreamReader r(parts.value(QStringLiteral("xl/workbook.xml")));
        while (!r.atEnd()) {
            if (r.readNext() != QXmlStreamReader::StartElement) continue;
            if (r.name() == QLatin1String("sheet")) {
                const QString part = wbRels.value(attrQ(r.attributes(), "r:id")).target;
                if (!part.isEmpty()) order.append({attr(r.attributes(), "name"), part});
            } else if (r.name() == QLatin1String("externalReference")) d.outsideData++;
        }
    }
    if (order.isEmpty()) {
        QList<QPair<int, QString>> found;
        for (auto it = parts.cbegin(); it != parts.cend(); ++it)
            if (it.key().startsWith(QLatin1String("xl/worksheets/sheet"))) found.append({trailingNumber(it.key()), it.key()});
        std::sort(found.begin(), found.end());
        for (const auto &[n, part] : found) order.append({QStringLiteral("Sheet%1").arg(n), part});
    }
    for (const QString &n : names) {
        if (n.endsWith(QLatin1String("vbaProject.bin"))) d.macroKind = QStringLiteral("VBA");
        if (n.startsWith(QLatin1String("xl/externalLinks/externalLink"))) d.outsideData = std::max(d.outsideData, 1);
        if (n.startsWith(QLatin1String("xl/macrosheets/"))) d.macroKind = QStringLiteral("Excel 4.0 macros");
    }
    QString words;
    for (const auto &[sheetName, part] : order) {
        if (d.sheets.size() >= kSheetCap) break;
        Sheet s;
        s.name = sheetName;
        QXmlStreamReader r(parts.value(part));
        QStringList row;
        QList<bool> nums;
        int rowNumber = 0;
        QString type, ref, value, formula;
        bool inV = false, inF = false, inIs = false;
        while (!r.atEnd() && s.rows.size() <= kSheetRowCap) {
            const auto t = r.readNext();
            if (t == QXmlStreamReader::StartElement) {
                const auto n = r.name();
                if (n == QLatin1String("row")) {
                    row.clear();
                    nums.clear();
                    rowNumber = attr(r.attributes(), "r").toInt();
                } else if (n == QLatin1String("c")) {
                    type = attr(r.attributes(), "t");
                    ref = attr(r.attributes(), "r");
                    value.clear();
                    formula.clear();
                } else if (n == QLatin1String("v")) inV = true;
                else if (n == QLatin1String("f")) inF = true;
                else if (n == QLatin1String("is")) inIs = true;
                else if (n == QLatin1String("t") && inIs) inV = true;
            } else if (t == QXmlStreamReader::Characters) {
                if (inV) value += r.text();
                else if (inF) formula += r.text();
            } else if (t == QXmlStreamReader::EndElement) {
                const auto n = r.name();
                if (n == QLatin1String("v") || (n == QLatin1String("t") && inIs)) inV = false;
                else if (n == QLatin1String("is")) inIs = false;
                else if (n == QLatin1String("f")) inF = false;
                else if (n == QLatin1String("c")) {
                    if (formula.contains(QLatin1String("WEBSERVICE"), Qt::CaseInsensitive) || formula.contains(QLatin1String("FILTERXML"), Qt::CaseInsensitive)
                        || formula.contains(QLatin1String("HYPERLINK"), Qt::CaseInsensitive)) {
                        if (formula.contains(QLatin1String("HYPERLINK"), Qt::CaseInsensitive)) {
                            static const QRegularExpression quoted(QStringLiteral("\"([^\"]+)\""));
                            addLink(d, quoted.match(formula).captured(1));
                        } else d.outsideData++;
                    }
                    const int col = column(ref.isEmpty() ? QStringLiteral("A") : ref);
                    if (col >= 0 && col < kSheetColCap) {
                        while (row.size() < col) { row << QString(); nums << false; }
                        if (row.size() == col) {
                            QString shown = value;
                            bool num = false;
                            if (type == QLatin1String("s")) shown = shared.value(value.toInt());
                            else if (type == QLatin1String("b")) shown = value == QLatin1String("1") ? QStringLiteral("TRUE") : QStringLiteral("FALSE");
                            else if (type == QLatin1String("e")) shown = value;
                            else if (type.isEmpty() || type == QLatin1String("n")) {
                                shown = shortNumber(value);
                                num = !value.isEmpty();
                            }
                            row << shown;
                            nums << num;
                            words += shown + u' ';
                        }
                    }
                } else if (n == QLatin1String("row")) {
                    // Empty rows in between keep their places
                    while (s.rows.size() + 1 < rowNumber && s.rows.size() < kSheetRowCap) {
                        s.rows << QStringList();
                        s.numeric << QList<bool>();
                    }
                    if (s.rows.size() < kSheetRowCap) {
                        s.rows << row;
                        s.numeric << nums;
                    }
                }
            }
        }
        d.sheets << s;
    }
    d.words = countWords(words);
    const QString core = QString::fromUtf8(parts.value(QStringLiteral("docProps/core.xml")));
    static const QRegularExpression title(QStringLiteral("<dc:title>([^<]*)</dc:title>"));
    d.title = title.match(core).captured(1).trimmed();
    d.ok = !d.sheets.isEmpty();
    if (!d.ok) d.error = QStringLiteral("not a spreadsheet");
}

// ---- PowerPoint (.pptx, .pptm, .ppsx) --------------------------------------------------------

QString srgb(const QXmlStreamAttributes &at)
{
    const QString v = attr(at, "val");
    static const QRegularExpression hex(QStringLiteral("^[0-9A-Fa-f]{6}$"));
    return hex.match(v).hasMatch() ? u'#' + v.toUpper() : QString();
}

void readPowerPoint(Doc &d, const Parts &parts, const QStringList &names)
{
    d.kind = QStringLiteral("slides");
    d.font = QStringLiteral("Carlito");
    const auto presRels = rels(parts.value(QStringLiteral("ppt/_rels/presentation.xml.rels")), QStringLiteral("ppt/"));
    QStringList order;
    {
        QXmlStreamReader r(parts.value(QStringLiteral("ppt/presentation.xml")));
        while (!r.atEnd()) {
            if (r.readNext() != QXmlStreamReader::StartElement) continue;
            if (r.name() == QLatin1String("sldId")) {
                const QString part = presRels.value(attrQ(r.attributes(), "r:id")).target;
                if (!part.isEmpty()) order << part;
            } else if (r.name() == QLatin1String("sldSz")) {
                const double cx = attr(r.attributes(), "cx").toDouble(), cy = attr(r.attributes(), "cy").toDouble();
                if (cx > 0 && cy > 0) d.slideSize = QSizeF(cx / 9525.0, cy / 9525.0);
            }
        }
    }
    if (order.isEmpty()) {
        QList<QPair<int, QString>> found;
        for (auto it = parts.cbegin(); it != parts.cend(); ++it)
            if (it.key().startsWith(QLatin1String("ppt/slides/slide")) && it.key().endsWith(QLatin1String(".xml"))) found.append({trailingNumber(it.key()), it.key()});
        std::sort(found.begin(), found.end());
        for (const auto &f : found) order << f.second;
    }
    for (const QString &n : names)
        if (n.endsWith(QLatin1String("vbaProject.bin"))) d.macroKind = QStringLiteral("VBA");
    QString words;
    for (const QString &part : std::as_const(order)) {
        if (d.slides.size() >= kSlideCap) break;
        const auto rel = rels(parts.value(relsName(part)), folderOf(part));
        Slide s;
        QXmlStreamReader r(parts.value(part));
        QString ph;
        bool inShape = false, inText = false, inBg = false;
        Block para;
        Run run;
        QString link;
        QList<Block> body;
        QString titleText;
        while (!r.atEnd()) {
            const auto t = r.readNext();
            if (t == QXmlStreamReader::StartElement) {
                const auto n = r.name();
                const auto at = r.attributes();
                if (n == QLatin1String("sp")) {
                    inShape = true;
                    ph.clear();
                } else if (n == QLatin1String("bg")) inBg = true;
                else if (n == QLatin1String("srgbClr") && inBg && s.background.isEmpty()) s.background = srgb(at);
                else if (n == QLatin1String("ph") && inShape) ph = attr(at, "type").isEmpty() ? QStringLiteral("body") : attr(at, "type");
                else if (n == QLatin1String("p") && inShape) {
                    para = Block();
                    para.kind = Block::Bullet;
                    para.level = 1;
                } else if (n == QLatin1String("pPr") && inShape) para.level = attr(at, "lvl").toInt() + 1;
                else if (n == QLatin1String("buNone")) para.kind = Block::Para;
                else if (n == QLatin1String("r") && inShape) run = Run();
                else if (n == QLatin1String("rPr") && inShape) {
                    run.bold = attr(at, "b") == QLatin1String("1");
                    run.italic = attr(at, "i") == QLatin1String("1");
                } else if (n == QLatin1String("hlinkClick")) {
                    const Rel x = rel.value(attrQ(at, "r:id"));
                    if (x.external) {
                        link = x.target;
                        addLink(d, link);
                    }
                } else if (n == QLatin1String("t") && inShape) inText = true;
                else if (n == QLatin1String("blip")) {
                    const QString embed = attrQ(at, "r:embed"), linked = attrQ(at, "r:link");
                    const Rel x = rel.value(linked.isEmpty() ? embed : linked);
                    if (x.external || !linked.isEmpty()) addOutsidePicture(d, x.target);
                    else if (!x.target.isEmpty() && s.pictures.size() < 4) s.pictures << x.target;
                } else if (n == QLatin1String("videoFile") || n == QLatin1String("audioFile") || n == QLatin1String("media")) {
                    const Rel x = rel.value(attrQ(at, "r:link").isEmpty() ? attrQ(at, "r:embed") : attrQ(at, "r:link"));
                    if (x.external) d.outsideData++;
                }
            } else if (t == QXmlStreamReader::Characters && inText) {
                run.text += r.text();
            } else if (t == QXmlStreamReader::EndElement) {
                const auto n = r.name();
                if (n == QLatin1String("t")) inText = false;
                else if (n == QLatin1String("bg")) inBg = false;
                else if (n == QLatin1String("r") && inShape) {
                    run.link = link;
                    link.clear();
                    if (!run.text.isEmpty()) para.runs << run;
                } else if (n == QLatin1String("p") && inShape) {
                    const QString text = plainText(para.runs).trimmed();
                    if (!text.isEmpty()) {
                        words += text + u' ';
                        if (ph == QLatin1String("title") || ph == QLatin1String("ctrTitle")) {
                            titleText += (titleText.isEmpty() ? QString() : QStringLiteral(" ")) + text;
                            if (ph == QLatin1String("ctrTitle")) s.centred = true;
                        } else {
                            if (ph == QLatin1String("subTitle") || ph.isEmpty()) para.kind = Block::Para;
                            body << para;
                        }
                    }
                } else if (n == QLatin1String("sp")) inShape = false;
            }
        }
        s.title = titleText;
        s.body = body.mid(0, 14);
        d.slides << s;
    }
    d.words = countWords(words);
    const QString core = QString::fromUtf8(parts.value(QStringLiteral("docProps/core.xml")));
    static const QRegularExpression title(QStringLiteral("<dc:title>([^<]*)</dc:title>"));
    d.title = title.match(core).captured(1).trimmed();
    d.ok = !d.slides.isEmpty();
    if (!d.ok) d.error = QStringLiteral("not a presentation");
}

// ---- OpenDocument (.odt, .ods, .odp and their templates) -------------------------------------

struct OdfStyle
{
    bool bold = false, italic = false, underline = false;
    QString heading;   // "title", "subtitle", "heading"
    int level = 1;
    int align = 0;
};

QHash<QString, OdfStyle> odfStyles(const QByteArray &xml, QHash<QString, OdfStyle> base = {})
{
    QXmlStreamReader r(xml);
    QString name;
    OdfStyle cur;
    while (!r.atEnd()) {
        const auto t = r.readNext();
        if (t == QXmlStreamReader::StartElement) {
            const auto at = r.attributes();
            if (r.name() == QLatin1String("style") && r.namespaceUri().endsWith(QLatin1String(":style:1.0"))) {
                name = attr(at, "name");
                const QString parent = attr(at, "parent-style-name");
                cur = base.value(parent);
                const QString display = (attr(at, "display-name") + u' ' + name + u' ' + parent).toLower();
                static const QRegularExpression heading(QStringLiteral("heading(?:_20_|\\s)?(\\d)"));
                if (const auto m = heading.match(display); m.hasMatch()) {
                    cur.heading = QStringLiteral("heading");
                    cur.level = m.captured(1).toInt();
                } else if (display.contains(QLatin1String("subtitle"))) cur.heading = QStringLiteral("subtitle");
                else if (display.contains(QLatin1String("title"))) cur.heading = QStringLiteral("title");
            } else if (r.name() == QLatin1String("text-properties") && !name.isEmpty()) {
                if (attr(at, "font-weight") == QLatin1String("bold")) cur.bold = true;
                if (attr(at, "font-style") == QLatin1String("italic")) cur.italic = true;
                if (!attr(at, "text-underline-style").isEmpty() && attr(at, "text-underline-style") != QLatin1String("none")) cur.underline = true;
            } else if (r.name() == QLatin1String("paragraph-properties") && !name.isEmpty()) {
                const QString a = attr(at, "text-align");
                cur.align = a == QLatin1String("center") ? 1 : (a == QLatin1String("end") || a == QLatin1String("right")) ? 2 : 0;
            }
        } else if (t == QXmlStreamReader::EndElement && r.name() == QLatin1String("style") && !name.isEmpty()) {
            base.insert(name, cur);
            name.clear();
        }
    }
    return base;
}

// The words of one text:p or text:h (and what's inside it), with runs
void odfParagraph(QXmlStreamReader &r, const QHash<QString, OdfStyle> &styles, const OdfStyle &pstyle, Block &out, Doc &d, QList<Block> *pictures)
{
    QList<OdfStyle> stack{pstyle};
    QString link;
    auto addText = [&](const QString &text) {
        if (text.isEmpty()) return;
        const OdfStyle &s = stack.last();
        if (!out.runs.isEmpty()) {
            Run &last = out.runs.last();
            if (last.bold == s.bold && last.italic == s.italic && last.underline == s.underline && last.link == link) {
                last.text += text;
                return;
            }
        }
        out.runs << Run{text, s.bold, s.italic, s.underline, link};
    };
    int depth = 1;
    while (!r.atEnd() && depth > 0) {
        const auto t = r.readNext();
        if (t == QXmlStreamReader::StartElement) {
            ++depth;
            const auto n = r.name();
            const auto at = r.attributes();
            if (n == QLatin1String("span")) stack << styles.value(attr(at, "style-name"), stack.last());
            else if (n == QLatin1String("a")) {
                link = attr(at, "href");
                if (external(link)) addLink(d, link);
                stack << stack.last();
            } else if (n == QLatin1String("s")) {
                addText(QString(std::max(1, attr(at, "c").toInt()), u' '));
                stack << stack.last();
            } else if (n == QLatin1String("tab")) {
                addText(QStringLiteral("\t"));
                stack << stack.last();
            } else if (n == QLatin1String("line-break")) {
                addText(QStringLiteral("\n"));
                stack << stack.last();
            } else if (n == QLatin1String("note") || n == QLatin1String("annotation") || n == QLatin1String("tracked-changes")) {
                r.skipCurrentElement();
                --depth;
            } else if (n == QLatin1String("image")) {
                const QString href = attr(at, "href");
                Block pic;
                if (external(href)) {
                    pic.kind = Block::OutsidePicture;
                    addOutsidePicture(d, href);
                } else pic.kind = Block::Picture;
                pic.picture = href;
                if (pictures) pictures->append(pic);
                stack << stack.last();
            } else if (n == QLatin1String("frame")) {
                // Its size, for the picture inside
                auto cm = [](const QString &v) {
                    const double x = v.left(v.size() - 2).toDouble();
                    if (v.endsWith(QLatin1String("cm"))) return x * 96 / 2.54;
                    if (v.endsWith(QLatin1String("mm"))) return x * 96 / 25.4;
                    if (v.endsWith(QLatin1String("in"))) return x * 96;
                    if (v.endsWith(QLatin1String("pt"))) return x * 96 / 72;
                    return 0.0;
                };
                if (pictures) pictures->append(Block{Block::Para, 0, 0, {}, {}, QString(), QSizeF(cm(attr(at, "width")), cm(attr(at, "height")))});
                stack << stack.last();
            } else stack << stack.last();
        } else if (t == QXmlStreamReader::Characters) {
            addText(r.text().toString());
        } else if (t == QXmlStreamReader::EndElement) {
            --depth;
            if (r.name() == QLatin1String("a")) link.clear();
            if (stack.size() > 1) stack.removeLast();
        }
    }
    // A frame's size goes to the picture after it
    if (pictures) {
        QList<Block> kept;
        QSizeF size;
        for (const Block &b : std::as_const(*pictures)) {
            if (b.kind == Block::Para) { size = b.size; continue; }
            Block p = b;
            p.size = size;
            kept << p;
        }
        *pictures = kept;
    }
}

void readOdfText(Doc &d, const QByteArray &content, const QHash<QString, OdfStyle> &styles)
{
    QXmlStreamReader r(content);
    QString words;
    QList<int> listDepth;
    int depth = 0;
    bool inBody = false;
    while (!r.atEnd() && d.blocks.size() < kBlockCap) {
        const auto t = r.readNext();
        if (t == QXmlStreamReader::StartElement) {
            const auto n = r.name();
            const auto at = r.attributes();
            if (n == QLatin1String("text") && r.namespaceUri().endsWith(QLatin1String(":office:1.0"))) inBody = true;
            if (!inBody) continue;
            if (n == QLatin1String("list")) ++depth;
            else if (n == QLatin1String("h") || n == QLatin1String("p")) {
                OdfStyle s = styles.value(attr(at, "style-name"));
                Block b;
                if (n == QLatin1String("h")) {
                    b.kind = Block::Heading;
                    b.level = qBound(1, attr(at, "outline-level").toInt(), 6);
                    if (s.heading == QLatin1String("title")) b.kind = Block::Title;
                } else if (s.heading == QLatin1String("title")) b.kind = Block::Title;
                else if (s.heading == QLatin1String("subtitle")) b.kind = Block::Subtitle;
                else if (s.heading == QLatin1String("heading")) { b.kind = Block::Heading; b.level = s.level; }
                else if (depth > 0) { b.kind = Block::Bullet; b.level = depth; }
                b.align = s.align;
                QList<Block> pics;
                odfParagraph(r, styles, s, b, d, &pics);
                words += plainText(b.runs) + u' ';
                if (!plainText(b.runs).trimmed().isEmpty() || pics.isEmpty()) d.blocks << b;
                d.blocks << pics;
            } else if (n == QLatin1String("table") && r.namespaceUri().endsWith(QLatin1String(":table:1.0"))) {
                Block table;
                table.kind = Block::Table;
                QStringList row;
                QString cell;
                int tdepth = 1;
                while (!r.atEnd() && tdepth > 0) {
                    const auto tt = r.readNext();
                    if (tt == QXmlStreamReader::StartElement) {
                        ++tdepth;
                        if (r.name() == QLatin1String("table-row")) row.clear();
                        else if (r.name() == QLatin1String("table-cell")) cell.clear();
                        else if (r.name() == QLatin1String("p") || r.name() == QLatin1String("h")) {
                            Block b;
                            odfParagraph(r, styles, {}, b, d, nullptr);
                            --tdepth;
                            if (!cell.isEmpty()) cell += u'\n';
                            cell += plainText(b.runs);
                        }
                    } else if (tt == QXmlStreamReader::EndElement) {
                        --tdepth;
                        if (r.name() == QLatin1String("table-cell") && row.size() < kTableColCap) {
                            row << cell.trimmed();
                            words += cell + u' ';
                        } else if (r.name() == QLatin1String("table-row") && table.cells.size() < kTableRowCap) table.cells << row;
                    }
                }
                d.blocks << table;
            }
        } else if (t == QXmlStreamReader::EndElement) {
            if (r.name() == QLatin1String("list") && depth > 0) --depth;
            if (r.name() == QLatin1String("text") && r.namespaceUri().endsWith(QLatin1String(":office:1.0"))) inBody = false;
        }
    }
    d.words = countWords(words);
}

void readOdfSheet(Doc &d, const QByteArray &content)
{
    QXmlStreamReader r(content);
    QString words;
    while (!r.atEnd() && d.sheets.size() < kSheetCap) {
        if (r.readNext() != QXmlStreamReader::StartElement) continue;
        if (r.name() != QLatin1String("table") || !r.namespaceUri().endsWith(QLatin1String(":table:1.0"))) continue;
        Sheet s;
        s.name = attr(r.attributes(), "name");
        int depth = 1;
        QStringList row;
        QList<bool> nums;
        int rowRepeat = 1;
        while (!r.atEnd() && depth > 0) {
            const auto t = r.readNext();
            if (t == QXmlStreamReader::StartElement) {
                ++depth;
                const auto at = r.attributes();
                if (r.name() == QLatin1String("table-row")) {
                    row.clear();
                    nums.clear();
                    rowRepeat = qBound(1, attr(at, "number-rows-repeated").toInt(), kSheetRowCap);
                } else if (r.name() == QLatin1String("table-cell") || r.name() == QLatin1String("covered-table-cell")) {
                    const int repeat = qBound(1, attr(at, "number-columns-repeated").toInt(), kSheetColCap);
                    const QString type = attr(at, "value-type");
                    const QString value = attr(at, "value");
                    QString text;
                    int cdepth = 1;
                    while (!r.atEnd() && cdepth > 0) {
                        const auto ct = r.readNext();
                        if (ct == QXmlStreamReader::StartElement) {
                            ++cdepth;
                            if (r.name() == QLatin1String("p")) {
                                Block b;
                                odfParagraph(r, {}, {}, b, d, nullptr);
                                --cdepth;
                                if (!text.isEmpty()) text += u'\n';
                                text += plainText(b.runs);
                            }
                        } else if (ct == QXmlStreamReader::EndElement) --cdepth;
                    }
                    --depth;
                    const bool num = type == QLatin1String("float") || type == QLatin1String("currency") || type == QLatin1String("percentage");
                    if (num && text.isEmpty()) text = shortNumber(value);
                    for (int i = 0; i < repeat && row.size() < kSheetColCap; ++i) {
                        row << text;
                        nums << num;
                    }
                    words += text + u' ';
                }
            } else if (t == QXmlStreamReader::EndElement) {
                --depth;
                if (r.name() == QLatin1String("table-row")) {
                    // Trailing empty cells and rows repeated to the sheet's end aren't shown
                    while (!row.isEmpty() && row.last().isEmpty()) { row.removeLast(); nums.removeLast(); }
                    const bool empty = row.isEmpty();
                    for (int i = 0; i < (empty ? std::min(rowRepeat, 3) : rowRepeat) && s.rows.size() < kSheetRowCap; ++i) {
                        s.rows << row;
                        s.numeric << nums;
                    }
                }
            }
        }
        while (!s.rows.isEmpty() && s.rows.last().isEmpty()) { s.rows.removeLast(); s.numeric.removeLast(); }
        d.sheets << s;
    }
    d.words = countWords(words);
}

void readOdfSlides(Doc &d, const QByteArray &content, const QHash<QString, OdfStyle> &styles)
{
    QXmlStreamReader r(content);
    QString words;
    while (!r.atEnd() && d.slides.size() < kSlideCap) {
        if (r.readNext() != QXmlStreamReader::StartElement) continue;
        if (r.name() != QLatin1String("page") || !r.namespaceUri().endsWith(QLatin1String(":drawing:1.0"))) continue;
        Slide s;
        int depth = 1;
        QString cls;
        int list = 0;
        while (!r.atEnd() && depth > 0) {
            const auto t = r.readNext();
            if (t == QXmlStreamReader::StartElement) {
                ++depth;
                const auto at = r.attributes();
                if (r.name() == QLatin1String("frame")) cls = attr(at, "class");
                else if (r.name() == QLatin1String("list")) ++list;
                else if (r.name() == QLatin1String("image")) {
                    const QString href = attr(at, "href");
                    if (external(href)) addOutsidePicture(d, href);
                    else if (s.pictures.size() < 4) s.pictures << href;
                } else if (r.name() == QLatin1String("p")) {
                    Block b;
                    odfParagraph(r, styles, styles.value(attr(at, "style-name")), b, d, nullptr);
                    --depth;
                    const QString text = plainText(b.runs).trimmed();
                    if (text.isEmpty()) continue;
                    words += text + u' ';
                    if (cls == QLatin1String("title")) s.title += (s.title.isEmpty() ? QString() : QStringLiteral(" ")) + text;
                    else {
                        b.kind = list > 0 || cls == QLatin1String("outline") ? Block::Bullet : Block::Para;
                        b.level = std::max(1, list);
                        if (s.body.size() < 14) s.body << b;
                    }
                }
            } else if (t == QXmlStreamReader::EndElement) {
                --depth;
                if (r.name() == QLatin1String("frame")) cls.clear();
                else if (r.name() == QLatin1String("list") && list > 0) --list;
            }
        }
        s.centred = s.body.size() <= 2 && d.slides.isEmpty();
        d.slides << s;
    }
    d.words = countWords(words);
}

void readOdf(Doc &d, const Parts &parts, const QStringList &names)
{
    const QString mime = QString::fromLatin1(parts.value(QStringLiteral("mimetype"))).trimmed();
    const QByteArray content = parts.value(QStringLiteral("content.xml"));
    const QByteArray manifest = parts.value(QStringLiteral("META-INF/manifest.xml"));
    if (manifest.contains("encryption-data")) {
        d.locked = true;
        d.kind = mime.contains(QLatin1String("spreadsheet")) ? QStringLiteral("sheet") : mime.contains(QLatin1String("presentation")) ? QStringLiteral("slides") : QStringLiteral("document");
        d.ok = true;
        return;
    }
    if (content.isEmpty()) {
        d.error = QStringLiteral("not an OpenDocument file");
        return;
    }
    // Macros: Basic libraries and scripts inside, and events that start them
    QSet<QString> modules;
    for (const QString &n : names) {
        if (n.startsWith(QLatin1String("Basic/")) && n.endsWith(QLatin1String(".xml")) && !n.endsWith(QLatin1String("script-lb.xml"))
            && !n.endsWith(QLatin1String("script-lc.xml")))
            modules.insert(n);
        if (n.startsWith(QLatin1String("Scripts/")) && !n.endsWith(u'/')) modules.insert(n);
    }
    if (!modules.isEmpty()) {
        d.macros = int(modules.size());
        d.macroKind = QStringLiteral("Basic");
        for (const QString &m : modules)
            if (m.startsWith(QLatin1String("Scripts/"))) d.macroKind = QStringLiteral("scripts");
    }
    for (const QByteArray &part : {content, parts.value(QStringLiteral("styles.xml"))})
        d.macroHooks += int(part.count("<script:event-listener")) + int(part.count("vnd.sun.star.script:"));
    if (d.macroHooks > 0 && d.macros == 0) d.macros = 1, d.macroKind = QStringLiteral("Basic");
    // Linked sections and OLE objects that fetch
    d.outsideData += int(content.count("<text:section-source")) + int(content.count("<table:table-source"));
    const auto styles = odfStyles(content, odfStyles(parts.value(QStringLiteral("styles.xml"))));
    if (mime.contains(QLatin1String("spreadsheet"))) {
        d.kind = QStringLiteral("sheet");
        readOdfSheet(d, content);
    } else if (mime.contains(QLatin1String("presentation")) || mime.contains(QLatin1String("graphics"))) {
        d.kind = QStringLiteral("slides");
        readOdfSlides(d, content, styles);
    } else {
        d.kind = QStringLiteral("document");
        readOdfText(d, content, styles);
    }
    // The body font: the default style's
    {
        QXmlStreamReader r(parts.value(QStringLiteral("styles.xml")));
        bool inDefault = false;
        while (!r.atEnd()) {
            const auto t = r.readNext();
            if (t == QXmlStreamReader::StartElement && r.name() == QLatin1String("default-style") && attr(r.attributes(), "family") == QLatin1String("paragraph")) inDefault = true;
            else if (t == QXmlStreamReader::StartElement && inDefault && r.name() == QLatin1String("text-properties")) {
                d.font = zirahFont(attr(r.attributes(), "font-name"));
                break;
            }
        }
        if (d.font.isEmpty() || d.font == QLatin1String("Carlito")) d.font = QStringLiteral("Liberation Serif");
    }
    const QString meta = QString::fromUtf8(parts.value(QStringLiteral("meta.xml")));
    static const QRegularExpression title(QStringLiteral("<dc:title>([^<]*)</dc:title>"));
    d.title = title.match(meta).captured(1).trimmed();
    d.ok = true;
}

// ---- Old binary files (OLE compound files) ----------------------------------------------------

bool hasUtf16(const QByteArray &bytes, const char *name)
{
    QByteArray w;
    for (const char *p = name; *p; ++p) {
        w += *p;
        w += '\0';
    }
    return bytes.contains(w);
}

void readLegacy(Doc &d, const QByteArray &bytes, const QString &ext)
{
    d.legacy = true;
    d.ok = true;
    if (hasUtf16(bytes, "EncryptedPackage")) {
        // A .docx, .xlsx or .pptx locked with a password: Office wraps it so
        d.locked = true;
        d.legacy = false;
        d.format = ext == QLatin1String("xlsx") || ext == QLatin1String("pptx") ? ext : QStringLiteral("docx");
    } else if (hasUtf16(bytes, "WordDocument")) d.format = QStringLiteral("doc");
    else if (hasUtf16(bytes, "Workbook") || hasUtf16(bytes, "Book")) d.format = QStringLiteral("xls");
    else if (hasUtf16(bytes, "PowerPoint Document")) d.format = QStringLiteral("ppt");
    else d.format = ext.isEmpty() ? QStringLiteral("doc") : ext;
    d.kind = d.format.startsWith(QLatin1String("xl")) ? QStringLiteral("sheet") : d.format.startsWith(QLatin1String("pp")) ? QStringLiteral("slides") : QStringLiteral("document");
    if (hasUtf16(bytes, "_VBA_PROJECT_CUR") || hasUtf16(bytes, "_VBA_PROJECT") || hasUtf16(bytes, "Macros")) {
        d.macros = 1;
        d.macroKind = QStringLiteral("VBA");
    }
    // Encrypted binary Word and Excel files say so in their header; not read here
}
}   // namespace

Doc read(const QByteArray &bytes, const QString &name)
{
    Doc d;
    const QString ext = name.section(u'.', -1).toLower();
    if (bytes.startsWith("PK\x03\x04")) {
        QStringList names;
        const Parts parts = unzip(bytes, [](const QString &n) {
            if (n.endsWith(u'/')) return false;
            if (n.endsWith(QLatin1String(".xml")) || n.endsWith(QLatin1String(".rels")) || n == QLatin1String("mimetype")) {
                // Not the big parts nobody draws (custom XML, embedded workbooks' innards)
                return !n.startsWith(QLatin1String("customXml/"));
            }
            const QString l = n.toLower();
            if (l.startsWith(QLatin1String("docprops/thumbnail")) || l.startsWith(QLatin1String("thumbnails/"))) return true;
            const bool media = l.contains(QLatin1String("media/")) || l.startsWith(QLatin1String("pictures/"));
            return media && (l.endsWith(QLatin1String(".png")) || l.endsWith(QLatin1String(".jpg")) || l.endsWith(QLatin1String(".jpeg"))
                             || l.endsWith(QLatin1String(".gif")) || l.endsWith(QLatin1String(".bmp")) || l.endsWith(QLatin1String(".webp")));
        }, &names);
        const QString mime = QString::fromLatin1(parts.value(QStringLiteral("mimetype"))).trimmed();
        if (mime.startsWith(QLatin1String("application/vnd.oasis.opendocument"))) {
            d.format = mime.contains(QLatin1String("spreadsheet")) ? QStringLiteral("ods") : mime.contains(QLatin1String("presentation")) ? QStringLiteral("odp")
                     : mime.contains(QLatin1String("graphics")) ? QStringLiteral("odg") : QStringLiteral("odt");
            readOdf(d, parts, names);
            for (auto it = parts.cbegin(); it != parts.cend(); ++it)
                if (it.key().startsWith(QLatin1String("Pictures/"))) d.pictures.insert(it.key(), it.value());
            d.ownPicture = parts.value(QStringLiteral("Thumbnails/thumbnail.png"));
        } else if (parts.contains(QStringLiteral("word/document.xml"))) {
            d.format = names.contains(QStringLiteral("word/vbaProject.bin")) ? QStringLiteral("docm") : (ext == QLatin1String("dotx") ? ext : QStringLiteral("docx"));
            readWord(d, parts, names);
        } else if (parts.contains(QStringLiteral("xl/workbook.xml"))) {
            d.format = names.contains(QStringLiteral("xl/vbaProject.bin")) ? QStringLiteral("xlsm") : QStringLiteral("xlsx");
            readExcel(d, parts, names);
        } else if (parts.contains(QStringLiteral("ppt/presentation.xml"))) {
            d.format = names.contains(QStringLiteral("ppt/vbaProject.bin")) ? QStringLiteral("pptm") : QStringLiteral("pptx");
            readPowerPoint(d, parts, names);
        } else {
            d.error = QStringLiteral("a zip file, but not an office file");
            return d;
        }
        if (!d.format.startsWith(QLatin1String("od"))) {
            for (auto it = parts.cbegin(); it != parts.cend(); ++it) {
                const QString l = it.key().toLower();
                if (l.contains(QLatin1String("media/"))) d.pictures.insert(it.key(), it.value());
                if (l.startsWith(QLatin1String("docprops/thumbnail"))) d.ownPicture = it.value();
            }
            if (!d.macroKind.isEmpty() && d.macros == 0) d.macros = 1;   // VBA's modules are inside its binary part: counted as one
        }
    } else if (bytes.startsWith(QByteArray::fromHex("D0CF11E0A1B11AE1"))) {
        readLegacy(d, bytes, ext);
    } else if (bytes.startsWith("{\\rtf")) {
        d.format = QStringLiteral("rtf");
        d.kind = QStringLiteral("document");
        d.legacy = true;
        d.ok = true;
    } else {
        d.error = QStringLiteral("not an office file");
    }
    return d;
}

QJsonObject facts(const Doc &d)
{
    QJsonObject o{{"ok", d.ok}, {"format", d.format}, {"kind", d.kind}};
    if (!d.ok) {
        o["error"] = d.error;
        return o;
    }
    if (!d.title.isEmpty()) o["title"] = d.title.left(200);
    o["words"] = d.words;
    o["macros"] = d.macros;
    if (d.macros) o["macroKind"] = d.macroKind;
    if (d.macroHooks) o["macroHooks"] = d.macroHooks;
    o["outsidePictures"] = QJsonArray::fromStringList(d.outsidePictures);
    QStringList hosts;
    for (const QString &u : d.outsidePictures)
        if (!hosts.contains(hostOf(u))) hosts << hostOf(u);
    o["outsideHosts"] = QJsonArray::fromStringList(hosts);
    o["links"] = QJsonArray::fromStringList(d.links.mid(0, 40));
    o["linkCount"] = int(d.links.size());
    o["outsideData"] = d.outsideData;
    o["locked"] = d.locked;
    o["legacy"] = d.legacy;
    o["ownPicture"] = !d.ownPicture.isEmpty();
    o["canStrip"] = canStrip(d);
    if (d.kind == QLatin1String("slides")) o["slides"] = int(d.slides.size());
    if (d.kind == QLatin1String("sheet")) {
        QJsonArray names;
        for (const Sheet &s : d.sheets) names.append(s.name);
        o["sheets"] = names;
        // The first sheet's cells, for Search's and Quick Look's tables
        QJsonArray rows;
        if (!d.sheets.isEmpty())
            for (const QStringList &row : d.sheets.first().rows.mid(0, 40)) rows.append(QJsonArray::fromStringList(row));
        o["table"] = rows;
    }
    // The headings, for the viewer's outline
    QJsonArray heads;
    for (const Block &b : d.blocks)
        if ((b.kind == Block::Heading || b.kind == Block::Title) && heads.size() < 40) {
            QString t;
            for (const Run &r : b.runs) t += r.text;
            heads.append(QJsonObject{{"text", t.trimmed().left(120)}, {"level", b.kind == Block::Title ? 0 : b.level}});
        }
    o["headings"] = heads;
    if (!d.font.isEmpty()) o["font"] = d.font;
    return o;
}

bool canStrip(const Doc &d)
{
    return d.ok && d.macros > 0 && !d.locked && !d.legacy;
}

void readMore()
{
    kBlockCap = 20000;
    kTableRowCap = 2000;
    kTableColCap = 40;
    kSlideCap = 500;
    kSheetCap = 40;
    kSheetRowCap = 2000;
    kSheetColCap = 60;
}

QJsonObject words(const Doc &doc)
{
    constexpr qsizetype cap = 6 * 1024 * 1024;   // characters, all together
    qsizetype total = 0;
    const auto say = [&](const QString &text) {
        const QString t = total < cap ? text : QString();
        total += t.size();
        return t;
    };
    const auto table = [&](const QList<QStringList> &cells) {
        QJsonArray rows;
        for (const QStringList &cellsOfRow : cells) {
            QJsonArray row;
            for (const QString &cell : cellsOfRow) row += say(cell.left(2000));
            rows += row;
        }
        return rows;
    };
    QJsonArray blocks;
    const auto add = [&](const Block &b) {
        if (b.kind == Block::Table) {
            blocks += QJsonObject{{"k", "table"}, {"rows", table(b.cells)}};
            return;
        }
        if (b.kind == Block::Picture || b.kind == Block::OutsidePicture) {
            blocks += QJsonObject{{"k", "picture"}};
            return;
        }
        QString text;
        for (const Run &r : b.runs) text += r.text;
        text = say(text.trimmed());
        if (text.isEmpty()) return;
        const char *kind = b.kind == Block::Title ? "title" : b.kind == Block::Subtitle || b.kind == Block::Heading ? "head" : b.kind == Block::Bullet ? "item" : "p";
        blocks += QJsonObject{{"k", kind}, {"l", b.level}, {"t", text}};
    };
    for (const Block &b : doc.blocks) add(b);
    for (const Slide &s : doc.slides) {
        blocks += QJsonObject{{"k", "head"}, {"l", 1}, {"t", say(s.title)}};
        for (const Block &b : s.body) add(b);
        for (int i = 0; i < s.pictures.size(); ++i) blocks += QJsonObject{{"k", "picture"}};
    }
    QJsonArray sheets;
    for (const Sheet &s : doc.sheets) sheets += QJsonObject{{"name", s.name}, {"rows", table(s.rows)}};
    return {{"ok", doc.ok}, {"kind", doc.kind}, {"locked", doc.locked}, {"legacy", doc.legacy}, {"blocks", blocks}, {"sheets", sheets}};
}
}
