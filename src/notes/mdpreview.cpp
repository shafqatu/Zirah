#include "mdpreview.h"
#include "textfold.h"

#include "picturehelper.h"
#include "printservice.h"

#include <QAbstractTextDocumentLayout>
#include <QBuffer>
#include <QClipboard>
#include <QCursor>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextLayout>
#include <QTextTable>

#include <utility>

namespace
{
constexpr qreal kTopPad = 22;
constexpr qreal kBottomPad = 64;
constexpr qreal kSidePad = 28;
constexpr qreal kColumn = 760;
constexpr qint64 kMaxPicture = 25 * 1024 * 1024;
constexpr qint64 kMaxText = 8 * 1024 * 1024;

bool isRemote(const QUrl &u) { return u.scheme() == "http" || u.scheme() == "https"; }

QString slug(const QString &heading)
{
    QString s = heading.toLower().trimmed();
    s.remove(QRegularExpression(QStringLiteral("[^\\w\\- ]")));
    s.replace(' ', '-');
    return s;
}

// Letters and digits only, for matching a heading's text with its line
QString plain(const QString &s)
{
    QString out;
    for (const QChar c : s)
        if (c.isLetterOrNumber()) out += c.toLower();
    return out;
}

QString homeShort(const QString &path)
{
    const QString home = QDir::homePath();
    return path.startsWith(home + "/") ? QStringLiteral("~") + path.mid(home.size()) : path;
}

// Where `code` spans are in a line: [start, end) pairs
QList<QPair<int, int>> codeSpans(const QString &line)
{
    QList<QPair<int, int>> out;
    int i = 0;
    while (i < line.size()) {
        if (line.at(i) != '`') { ++i; continue; }
        int n = 0;
        while (i + n < line.size() && line.at(i + n) == '`') ++n;
        // The closing run of the same length
        int j = i + n, close = -1;
        while (j < line.size()) {
            if (line.at(j) != '`') { ++j; continue; }
            int m = 0;
            while (j + m < line.size() && line.at(j + m) == '`') ++m;
            if (m == n) { close = j; break; }
            j += m;
        }
        if (close < 0) { i += n; continue; }
        out << qMakePair(i, close + n);
        i = close + n;
    }
    return out;
}

bool inSpans(const QList<QPair<int, int>> &spans, int at)
{
    for (const auto &s : spans)
        if (at >= s.first && at < s.second) return true;
    return false;
}

// <img src="…" width="…" alt="…"> → ![alt](<src#fxw=…>)
QString imgTag(const QString &attrs)
{
    static const QRegularExpression attrRe(QStringLiteral("([A-Za-z-]+)\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)'|([^\\s\"'>]+))"));
    QString src, alt;
    int width = 0;
    for (auto it = attrRe.globalMatch(attrs); it.hasNext();) {
        const auto m = it.next();
        const QString name = m.captured(1).toLower();
        QString value = !m.captured(2).isNull() ? m.captured(2) : !m.captured(3).isNull() ? m.captured(3) : m.captured(4);
        value.replace(QLatin1String("&amp;"), QLatin1String("&"));
        if (name == "src") src = value.trimmed();
        else if (name == "alt") alt = value;
        else if (name == "width" && !value.contains('%')) width = value.remove(QStringLiteral("px")).trimmed().toInt();
    }
    if (src.isEmpty() || src.contains('<') || src.contains('>')) return {};
    alt.replace('[', QStringLiteral("\\[")).replace(']', QStringLiteral("\\]"));
    if (width > 0 && !src.contains('#')) src += QStringLiteral("#fxw=%1").arg(width);
    return QStringLiteral("![%1](<%2>)").arg(alt, src);
}

struct Prepared
{
    QString markdown;
    QList<QPair<int, QString>> headings;     // line, text
    QList<int> tasks;
    QHash<QString, QString> mermaid;         // hash → text
    int lineCount = 1;
};

// The note's text, ready for Qt's Markdown reader: ```mermaid blocks become
// pictures, <img> tags become Markdown pictures, the tags that only wrap
// pictures in READMEs (<p align=…>, <div>, <a>, <picture>…) are dropped, and
// where the headings and tasks are is noted. Other HTML stays text.
Prepared prepare(const QString &text)
{
    Prepared out;
    QStringList lines = text.split('\n');
    for (QString &l : lines) if (l.endsWith('\r')) l.chop(1);
    out.lineCount = int(lines.size());
    static const QRegularExpression fenceRe(QStringLiteral("^ {0,3}(`{3,}|~{3,})\\s*([^\\s`]*)"));
    static const QRegularExpression atxRe(QStringLiteral("^ {0,3}(?:>\\s?)*(#{1,6})(?:\\s+(.*?))?\\s*#*\\s*$"));
    static const QRegularExpression setextRe(QStringLiteral("^ {0,3}(=+|-+)\\s*$"));
    static const QRegularExpression notPara(QStringLiteral("^\\s*(?:[-*+>|]|\\d+[.)]\\s|#|    )"));
    static const QRegularExpression taskRe(QStringLiteral("^\\s*(?:>\\s?)*(?:[-*+]|\\d{1,9}[.)])\\s+\\[( |x|X)\\](?:\\s|$)"));
    static const QRegularExpression imgRe(QStringLiteral("<img\\b([^>]*)>"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression wrapRe(QStringLiteral("</?(?:p|div|center|picture|a)\\b[^>]*>|<source\\b[^>]*>|<br\\s*/?>"),
                                           QRegularExpression::CaseInsensitiveOption);
    QStringList md;
    bool inFence = false, mermaid = false;
    QChar fenceChar;
    int fenceLen = 0;
    QStringList mm, fenceRaw;
    for (int i = 0; i < lines.size(); ++i) {
        QString line = lines.at(i);
        if (inFence) {
            int sp = 0;
            while (sp < line.size() && line.at(sp) == ' ') ++sp;
            bool closes = false;
            if (sp <= 3) {
                int k = sp;
                while (k < line.size() && line.at(k) == fenceChar) ++k;
                closes = k - sp >= fenceLen && line.mid(k).trimmed().isEmpty();
            }
            if (closes) {
                inFence = false;
                if (mermaid) {
                    const QString body = mm.join('\n');
                    const QString hash = QString::fromLatin1(QCryptographicHash::hash(body.toUtf8(), QCryptographicHash::Sha1).toHex().left(20));
                    out.mermaid.insert(hash, body);
                    md << QStringLiteral("![Diagram](fxmermaid:%1)").arg(hash);
                    mermaid = false;
                } else {
                    md << line;
                }
                continue;
            }
            if (mermaid) { mm << line; fenceRaw << line; }
            else md << line;
            continue;
        }
        const auto fm = fenceRe.match(line);
        if (fm.hasMatch()) {
            inFence = true;
            fenceChar = fm.captured(1).at(0);
            fenceLen = int(fm.capturedLength(1));
            if (fm.captured(2).toLower() == "mermaid") {
                mermaid = true;
                mm.clear();
                fenceRaw = QStringList{line};
            } else {
                md << line;
            }
            continue;
        }
        const auto am = atxRe.match(line);
        if (am.hasMatch()) {
            out.headings << qMakePair(i, am.captured(2));
        } else if (i + 1 < lines.size() && !line.trimmed().isEmpty() && !notPara.match(line).hasMatch()
                   && setextRe.match(lines.at(i + 1)).hasMatch()
                   && (lines.at(i + 1).trimmed().startsWith('=') || lines.at(i + 1).trimmed().size() >= 2)) {
            out.headings << qMakePair(i, line.trimmed());
        }
        if (taskRe.match(line).hasMatch()) out.tasks << i;
        if (line.contains('<')) {
            // Pictures in HTML tags, then the tags that only wrap them
            auto spans = codeSpans(line);
            QString next;
            int at = 0;
            for (auto it = imgRe.globalMatch(line); it.hasNext();) {
                const auto m = it.next();
                if (inSpans(spans, int(m.capturedStart()))) continue;
                const QString pic = imgTag(m.captured(1));
                if (pic.isEmpty()) continue;
                next += line.mid(at, m.capturedStart() - at) + pic;
                at = int(m.capturedEnd());
            }
            line = next + line.mid(at);
            spans = codeSpans(line);
            next.clear();
            at = 0;
            for (auto it = wrapRe.globalMatch(line); it.hasNext();) {
                const auto m = it.next();
                if (inSpans(spans, int(m.capturedStart()))) continue;
                next += line.mid(at, m.capturedStart() - at);
                if (m.captured(0).startsWith(QLatin1String("<br"), Qt::CaseInsensitive)) next += ' ';
                at = int(m.capturedEnd());
            }
            line = next + line.mid(at);
        }
        md << line;
    }
    // A ```mermaid block that never ends: shown as the text it is
    if (inFence && mermaid) md << fenceRaw;
    out.markdown = md.join('\n');
    return out;
}
}   // namespace

// Pictures come from MdPreview, which decides what may be loaded and how.
class NoteDocument : public QTextDocument
{
  public:
    NoteDocument(MdPreview *view, QObject *parent) : QTextDocument(parent), m_view(view) {}

  protected:
    QVariant loadResource(int type, const QUrl &name) override
    {
        if (type == QTextDocument::ImageResource && m_view) return m_view->imageFor(name);
        return {};   // no style sheets or other files from anywhere
    }

  private:
    QPointer<MdPreview> m_view;
};

MdPreview::MdPreview(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    setCursor(Qt::IBeamCursor);
    setAntialiasing(true);
    setFillColor(Qt::transparent);
    m_refresh.setSingleShot(true);
    m_refresh.setInterval(60);
    connect(&m_refresh, &QTimer::timeout, this, &MdPreview::refreshPictures);
    m_restyle.setSingleShot(true);
    m_restyle.setInterval(0);
    connect(&m_restyle, &QTimer::timeout, this, &MdPreview::rebuildAll);
}

MdPreview::~MdPreview()
{
    for (Chapter &c : m_chapters) delete c.doc;
}

// ---- chapters -----------------------------------------------------------------------

void MdPreview::loadSource(Chapter &c, const QVariantMap &entry)
{
    if (entry.contains("text")) {
        c.source = entry.value("text").toString();
        c.fromFile = false;
        return;
    }
    c.fromFile = true;
    const QFileInfo fi(c.path);
    c.mtime = fi.lastModified();
    c.size = fi.size();
    c.source.clear();
    if (c.draft || c.path.isEmpty()) return;
    QFile f(c.path);
    if (fi.isFile() && f.open(QIODevice::ReadOnly)) c.source = QString::fromUtf8(f.read(kMaxText));
    else c.source = QStringLiteral("*") + tr("“%1” couldn't be read.").arg(fi.fileName()) + QStringLiteral("*");
}

void MdPreview::setChapters(const QVariantList &list)
{
    m_chapterList = list;
    QList<Chapter> next;
    QList<bool> used(m_chapters.size(), false);
    for (const QVariant &v : list) {
        const QVariantMap e = v.toMap();
        Chapter c;
        c.path = e.value("path").toString();
        c.title = e.value("title").toString();
        c.number = e.value("number").toString();
        c.part = e.value("part").toString();
        c.draft = e.value("draft").toBool();
        c.isPart = c.path.isEmpty() && !c.part.isEmpty();
        if (c.isPart) { next << c; continue; }
        // The same chapter as before, unchanged: keep its laid-out page
        int old = -1;
        for (int j = 0; j < m_chapters.size(); ++j)
            if (!used[j] && m_chapters[j].doc && m_chapters[j].path == c.path && m_chapters[j].draft == c.draft) { old = j; break; }
        if (old >= 0 && !e.contains("text") && m_chapters[old].fromFile && QFileInfo(c.path).lastModified() == m_chapters[old].mtime
            && QFileInfo(c.path).size() == m_chapters[old].size) {
            c.source = m_chapters[old].source;
            c.fromFile = true;
            c.mtime = m_chapters[old].mtime;
            c.size = m_chapters[old].size;
        } else {
            loadSource(c, e);
        }
        if (old >= 0 && m_chapters[old].source == c.source) {
            Chapter &o = m_chapters[old];
            c.doc = o.doc;
            c.headingLines = o.headingLines;
            c.taskLines = o.taskLines;
            c.lineCount = o.lineCount;
            o.doc = nullptr;
            used[old] = true;
        } else {
            if (old >= 0) used[old] = true;
            c.doc = buildDoc(c, false, columnWidth());
        }
        next << c;
    }
    for (Chapter &c : m_chapters) delete c.doc;
    const bool sameShape = next.size() == m_chapters.size();
    m_chapters = next;
    if (!sameShape || m_selChapter >= m_chapters.size()) {
        m_selChapter = -1;
        emit selectionChanged();
    } else if (m_selChapter >= 0 && m_chapters[m_selChapter].doc) {
        const int last = qMax(0, m_chapters[m_selChapter].doc->characterCount() - 1);
        m_anchor = qMin(m_anchor, last);
        m_position = qMin(m_position, last);
    }
    if (!m_matches.isEmpty()) {
        m_matches.clear();
        m_matchIndex = -1;
        emit matchesChanged();
    }
    relayout();
    emit chaptersChanged();
}

void MdPreview::setBook(bool on)
{
    if (m_book == on) return;
    m_book = on;
    emit styleChanged();
    relayout();
}

void MdPreview::setLoadPictures(bool on)
{
    if (m_loadPictures == on) return;
    m_loadPictures = on;
    emit styleChanged();
    if (on && m_deferred) {
        m_deferred = false;
        rebuildAll();
    }
}

void MdPreview::rebuildAll()
{
    for (Chapter &c : m_chapters) {
        if (c.isPart) continue;
        delete c.doc;
        c.doc = buildDoc(c, false, columnWidth());
    }
    relayout();
}

qreal MdPreview::columnWidth() const
{
    const qreal avail = width() - 2 * kSidePad;
    return qMax<qreal>(160, qMin(avail, kColumn * m_zoom / 100.0));
}

qreal MdPreview::left() const { return qMax(kSidePad, (width() - columnWidth()) / 2); }

qreal MdPreview::dividerHeight(const Chapter &c) const
{
    if (!m_book) return 0;
    const qreal z = m_zoom / 100.0;
    return c.isPart ? 64 * z : 50 * z;
}

void MdPreview::relayout()
{
    const qreal w = columnWidth();
    const qreal z = m_zoom / 100.0;
    qreal y = kTopPad;
    for (Chapter &c : m_chapters) {
        c.head = dividerHeight(c);
        c.top = y + c.head;
        if (c.doc) {
            if (!qFuzzyCompare(c.doc->textWidth() + 1, w + 1)) {
                c.doc->setTextWidth(w);
                fitImages(c.doc, w);
            }
            c.height = c.doc->size().height();
        } else {
            c.height = 0;
        }
        y = c.top + c.height + (m_book && !c.isPart ? 30 * z : 0);
    }
    m_contentHeight = y + kBottomPad;
    updateHeadings();
    emit layoutChanged();
    update();
}

QTextDocument *MdPreview::buildDoc(Chapter &c, bool forPrint, qreal width)
{
    auto *doc = new NoteDocument(this, this);
    doc->setDocumentMargin(0);
    const QUrl base = QUrl::fromLocalFile(c.path.isEmpty() ? QDir::homePath() + "/" : QFileInfo(c.path).absolutePath() + "/");
    doc->setBaseUrl(base);
    const qreal fontPx = forPrint ? 14 : 15 * m_zoom / 100.0;
    const QColor text = forPrint ? QColor("#111827") : m_text;
    const QColor muted = forPrint ? QColor("#4B5563") : m_muted;
    const QColor link = forPrint ? QColor("#1D4ED8") : m_link;
    const QColor codeBg = forPrint ? QColor("#F1F5F9") : m_codeBg;
    const QColor rule = forPrint ? QColor("#CBD5E1") : m_rule;
    QFont font(m_fontFamily);
    font.setPixelSize(qRound(fontPx));
    doc->setDefaultFont(font);

    const Prepared p = prepare(c.source);
    for (auto it = p.mermaid.cbegin(); it != p.mermaid.cend(); ++it) m_mermaid.insert(it.key(), it.value());
    const QString markdown = c.draft ? QStringLiteral("*") + tr("This chapter isn't written yet.") + QStringLiteral("*") : p.markdown;
    doc->setMarkdown(markdown, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub | QTextDocument::MarkdownNoHTML));
    doc->setTextWidth(width);

    // Pictures and links as full addresses, from the file's own folder
    struct Change { int pos, len; QTextCharFormat fmt; };
    QList<Change> changes;
    auto absolute = [&base](const QString &name) {
        const QUrl u(name);
        if (name.startsWith('#') || !u.scheme().isEmpty()) return name;
        return base.resolved(u).toString();
    };
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        for (QTextBlock::iterator it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment f = it.fragment();
            QTextCharFormat cf = f.charFormat();
            bool changed = false;
            if (cf.isImageFormat()) {
                QTextImageFormat img = cf.toImageFormat();
                const QString name = absolute(img.name());
                if (name != img.name()) { img.setName(name); cf = img; changed = true; }
            } else if (cf.isAnchor() && !cf.anchorHref().isEmpty()) {
                const QString href = absolute(cf.anchorHref());
                if (href != cf.anchorHref()) { cf.setAnchorHref(href); changed = true; }
            }
            if (changed) changes << Change{f.position(), f.length(), cf};
        }
    }
    for (const Change &ch : std::as_const(changes)) {
        QTextCursor cur(doc);
        cur.setPosition(ch.pos);
        cur.setPosition(ch.pos + ch.len, QTextCursor::KeepAnchor);
        cur.setCharFormat(ch.fmt);
    }

    // Type and colours, block by block (as Zirah Reader shows Markdown)
    changes.clear();
    QList<QString> headingTexts;
    bool prevCode = false;
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        QTextBlockFormat bf = b.blockFormat();
        const int level = bf.headingLevel();
        const bool code = bf.hasProperty(QTextFormat::BlockCodeFence) || bf.hasProperty(QTextFormat::BlockCodeLanguage)
                          || bf.nonBreakableLines();
        const bool quote = bf.hasProperty(QTextFormat::BlockQuoteLevel) && bf.intProperty(QTextFormat::BlockQuoteLevel) > 0;
        if (level > 0) {
            bf.setTopMargin(fontPx * (level <= 2 ? 1.3 : 1.0));
            bf.setBottomMargin(fontPx * 0.45);
            bf.setLineHeight(120, QTextBlockFormat::ProportionalHeight);
            if (!b.text().trimmed().isEmpty()) headingTexts << b.text();
        } else if (code) {
            bf.setBackground(codeBg);
            bf.setLeftMargin(0);
            bf.setLineHeight(130, QTextBlockFormat::ProportionalHeight);
        } else if (QTextCursor(b).currentTable()) {
            // A table cell: one line high; the cell's own padding spaces the rows
            bf.setLineHeight(130, QTextBlockFormat::ProportionalHeight);
            bf.setTopMargin(0);
            bf.setBottomMargin(0);
        } else {
            // Lines with a picture: as tall as the picture, not half as tall again
            bool picture = false;
            for (QTextBlock::iterator it = b.begin(); !it.atEnd() && !picture; ++it) picture = it.fragment().charFormat().isImageFormat();
            if (picture) bf.setLineHeight(100, QTextBlockFormat::SingleHeight);
            else bf.setLineHeight(150, QTextBlockFormat::ProportionalHeight);
            if (bf.bottomMargin() < fontPx * 0.6) bf.setBottomMargin(fontPx * 0.6);
        }
        // Some room after a code block
        if (!code && prevCode && bf.topMargin() < fontPx * 0.6) bf.setTopMargin(fontPx * 0.6);
        prevCode = code;
        QTextCursor bc(b);
        bc.setBlockFormat(bf);
        for (QTextBlock::iterator it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment f = it.fragment();
            QTextCharFormat cf = f.charFormat();
            if (cf.isImageFormat()) continue;
            cf.setForeground(quote ? muted : text);
            if (level > 0) {
                static const qreal sizes[] = {1, 1.9, 1.5, 1.25, 1.1, 1.0, 0.95};
                cf.clearProperty(QTextFormat::FontSizeAdjustment);
                cf.setProperty(QTextFormat::FontPixelSize, qRound(fontPx * sizes[qBound(1, level, 6)]));
                cf.setFontWeight(level <= 3 ? QFont::Bold : QFont::DemiBold);
            }
            if (cf.fontFixedPitch() || code) {
                cf.setFontFamilies({m_monoFamily});
                cf.setFontFixedPitch(true);
                cf.clearProperty(QTextFormat::FontSizeAdjustment);
                cf.setProperty(QTextFormat::FontPixelSize, qRound(fontPx * 0.88));
                if (!code) cf.setBackground(codeBg);
            }
            if (cf.isAnchor()) {
                cf.setForeground(link);
                cf.setFontUnderline(true);
                cf.setUnderlineColor(link);
            }
            changes << Change{f.position(), f.length(), cf};
        }
    }
    for (const Change &ch : std::as_const(changes)) {
        QTextCursor cur(doc);
        cur.setPosition(ch.pos);
        cur.setPosition(ch.pos + ch.len, QTextCursor::KeepAnchor);
        cur.setCharFormat(ch.fmt);
    }
    // Tables: rules across only, a firmer one under the heading row (drawn as
    // cell borders: Qt draws a cell's borders only with collapsed borders)
    for (QTextFrame *frame : doc->rootFrame()->childFrames()) {
        if (auto *table = qobject_cast<QTextTable *>(frame)) {
            QTextTableFormat tf = table->format();
            tf.setBorder(0);
            tf.setBorderCollapse(true);
            tf.setCellPadding(0);
            tf.setCellSpacing(0);
            tf.setTopMargin(fontPx * 0.4);
            tf.setBottomMargin(fontPx * 0.9);
            table->setFormat(tf);
            const QColor headRule = forPrint ? QColor("#94A3B8") : m_muted;
            for (int r = 0; r < table->rows(); ++r) {
                for (int col = 0; col < table->columns(); ++col) {
                    QTextTableCell cell = table->cellAt(r, col);
                    QTextTableCellFormat cf = cell.format().toTableCellFormat();
                    cf.setTopBorder(0);
                    cf.setLeftBorder(0);
                    cf.setRightBorder(0);
                    cf.setBottomBorder(r == 0 ? 1.5 : 1);
                    cf.setBottomBorderBrush(r == 0 ? headRule : rule);
                    cf.setBottomBorderStyle(QTextFrameFormat::BorderStyle_Solid);
                    cf.setLeftPadding(col == 0 ? 2 : fontPx * 0.8);
                    cf.setRightPadding(fontPx * 0.8);
                    cf.setTopPadding(fontPx * 0.35);
                    cf.setBottomPadding(fontPx * 0.35);
                    cell.setFormat(cf);
                }
            }
        }
    }

    if (!forPrint) {
        // Each heading block's line in the text, matched by its words
        c.headingLines.clear();
        int from = 0;
        for (const QString &h : std::as_const(headingTexts)) {
            const QString want = plain(h);
            int line = -1;
            for (int k = from; k < p.headings.size(); ++k)
                if (plain(p.headings.at(k).second) == want) { line = p.headings.at(k).first; from = k + 1; break; }
            c.headingLines << line;
        }
        c.taskLines = p.tasks;
        c.lineCount = p.lineCount;
    }
    fitImages(doc, width);
    return doc;
}

void MdPreview::fitImages(QTextDocument *doc, qreal width)
{
    struct Fix { int pos, len; QTextImageFormat fmt; };
    QList<Fix> fixes;
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        for (QTextBlock::iterator it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment f = it.fragment();
            QTextImageFormat fmt = f.charFormat().toImageFormat();
            if (!fmt.isValid()) continue;
            const QImage img = doc->resource(QTextDocument::ImageResource, QUrl(fmt.name())).value<QImage>();
            if (img.isNull()) continue;
            // <img width="…">: at most that wide
            qreal most = width;
            const QString frag = QUrl(fmt.name()).fragment();
            if (frag.startsWith(QLatin1String("fxw="))) {
                const int want = frag.mid(4).toInt();
                if (want > 0) most = qMin(most, qreal(want) * m_zoom / 100.0);
            }
            const QSizeF natural = img.deviceIndependentSize();
            const qreal w = qMin(natural.width(), most);
            const qreal h = natural.width() > 0 ? natural.height() * w / natural.width() : natural.height();
            if (qFuzzyCompare(fmt.width() + 1, w + 1) && qFuzzyCompare(fmt.height() + 1, h + 1)) continue;
            fmt.setWidth(w);
            fmt.setHeight(h);
            fixes << Fix{f.position(), f.length(), fmt};
        }
    }
    for (const Fix &fix : std::as_const(fixes)) {
        QTextCursor c(doc);
        c.setPosition(fix.pos);
        c.setPosition(fix.pos + fix.len, QTextCursor::KeepAnchor);
        c.setCharFormat(fix.fmt);
    }
}

void MdPreview::updateHeadings()
{
    m_headings.clear();
    for (int i = 0; i < m_chapters.size(); ++i) {
        const Chapter &c = m_chapters.at(i);
        if (!c.doc) continue;
        QAbstractTextDocumentLayout *layout = c.doc->documentLayout();
        int k = 0;
        for (QTextBlock b = c.doc->begin(); b.isValid(); b = b.next()) {
            const int level = b.blockFormat().headingLevel();
            if (level <= 0 || b.text().trimmed().isEmpty()) continue;
            m_headings << QVariantMap{{"title", b.text().trimmed()}, {"level", level - 1},
                                      {"y", c.top + layout->blockBoundingRect(b).y()}, {"chapter", i},
                                      {"line", c.headingLines.value(k, -1)}};
            ++k;
        }
    }
}

QVariantList MdPreview::chapterTops() const
{
    QVariantList out;
    for (const Chapter &c : m_chapters) out << c.top - c.head;
    return out;
}

qreal MdPreview::chapterTop(int chapter) const
{
    if (chapter < 0 || chapter >= m_chapters.size()) return 0;
    return m_chapters.at(chapter).top - m_chapters.at(chapter).head;
}

void MdPreview::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if (!qFuzzyCompare(newGeometry.width(), oldGeometry.width())) relayout();
}

void MdPreview::setContentY(qreal y)
{
    if (qFuzzyCompare(y + 1, m_contentY + 1)) return;
    m_contentY = y;
    emit contentYChanged();
    update();
}

void MdPreview::setZoom(int percent)
{
    percent = qBound(50, percent, 300);
    if (percent == m_zoom) return;
    m_zoom = percent;
    emit styleChanged();
    rebuildAll();
}

#define STYLE_SETTER(name, member, type) \
    void MdPreview::name(const type &v) \
    { \
        if (member == v) return; \
        member = v; \
        emit styleChanged(); \
        m_restyle.start(); \
    }
STYLE_SETTER(setFontFamily, m_fontFamily, QString)
STYLE_SETTER(setMonoFamily, m_monoFamily, QString)
STYLE_SETTER(setTextColor, m_text, QColor)
STYLE_SETTER(setMutedColor, m_muted, QColor)
STYLE_SETTER(setLinkColor, m_link, QColor)
STYLE_SETTER(setAccentColor, m_accent, QColor)
STYLE_SETTER(setCodeBackground, m_codeBg, QColor)
STYLE_SETTER(setRuleColor, m_rule, QColor)
#undef STYLE_SETTER

// ---- pictures ------------------------------------------------------------------------------

QImage MdPreview::placeholder(const QUrl &url, const Picture &pic) const
{
    const qreal dpr = 2;
    QImage img(QSize(420, 76) * dpr, QImage::Format_ARGB32_Premultiplied);
    img.setDevicePixelRatio(dpr);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(m_muted, 1, Qt::DashLine));
    p.setBrush(m_codeBg);
    p.drawRoundedRect(QRectF(0.5, 0.5, 419, 75), 6, 6);
    p.setPen(QPen(m_muted, 1.6));
    p.setBrush(Qt::NoBrush);
    const bool diagram = url.scheme() == "fxmermaid";
    if (diagram) {
        p.drawRect(QRectF(16, 22, 14, 10));
        p.drawRect(QRectF(38, 44, 14, 10));
        p.drawLine(QPointF(23, 32), QPointF(23, 49));
        p.drawLine(QPointF(23, 49), QPointF(38, 49));
    } else {
        p.drawRoundedRect(QRectF(16, 20, 36, 36), 4, 4);
        p.drawLine(QPointF(20, 50), QPointF(31, 38));
        p.drawLine(QPointF(31, 38), QPointF(39, 46));
        p.drawEllipse(QPointF(42, 29), 3, 3);
    }
    QString title, detail;
    const QString host = url.host();
    const QString where = url.isLocalFile() ? homeShort(url.toLocalFile()) : (url.scheme() == "data" ? tr("A picture inside the note") : url.toString(QUrl::RemoveFragment));
    switch (pic.state) {
    case Picture::Loading: title = diagram ? tr("Drawing the diagram…") : tr("Loading the picture…"); detail = diagram ? QString() : where; break;
    case Picture::Missing: title = tr("Picture not found"); detail = where; break;
    case Picture::Blocked: title = tr("Picture on %1, not loaded").arg(host); detail = tr("Load it with the bar above the page"); break;
    case Picture::Offline: title = tr("Picture on %1 couldn't be fetched").arg(host); detail = where; break;
    case Picture::Failed:
    default:
        title = diagram ? tr("This diagram couldn't be drawn") : (pic.detail == "toobig" ? tr("Picture too big to show") : tr("Picture couldn't be shown"));
        detail = diagram ? tr("Zirah Whiteboard's Mermaid reader didn't understand it") : where;
        break;
    }
    QFont f(m_fontFamily);
    f.setPixelSize(13);
    f.setWeight(QFont::DemiBold);
    p.setFont(f);
    p.setPen(m_text);
    p.drawText(QRectF(66, 14, 340, 24), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(f).elidedText(title, Qt::ElideRight, 340));
    f.setWeight(QFont::Normal);
    f.setPixelSize(12);
    p.setFont(f);
    p.setPen(m_muted);
    p.drawText(QRectF(66, 38, 340, 22), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(f).elidedText(detail, Qt::ElideMiddle, 340));
    p.end();
    return img;
}

QVariant MdPreview::imageFor(const QUrl &url)
{
    const QString key = url.toString(QUrl::RemoveFragment);
    auto it = m_pictures.find(key);
    if (it == m_pictures.end() && !m_loadPictures) {
        m_deferred = true;
        return placeholder(url, Picture());
    }
    if (it == m_pictures.end()) {
        requestPicture(key, url);
        it = m_pictures.find(key);
    }
    if (it->state == Picture::Ready) return it->image;
    return placeholder(url, *it);
}

void MdPreview::requestPicture(const QString &key, const QUrl &url)
{
    Picture pic;
    auto local = [this](const QByteArray &bytes, const QString &key) {
        if (!m_localHelper) {
            m_localHelper = new PictureHelper(false, this);
            connect(m_localHelper, &PictureHelper::done, this, &MdPreview::pictureDone);
        }
        const int id = m_nextId++;
        m_requests.insert(id, key);
        m_localHelper->requestBytes(id, bytes);
    };
    if (url.scheme() == "fxmermaid") {
        if (m_mermaid.contains(url.path())) {
            m_mermaidQueue << url.path();
            QMetaObject::invokeMethod(this, &MdPreview::drawMermaid, Qt::QueuedConnection);
        } else {
            pic.state = Picture::Failed;
        }
    } else if (isRemote(url)) {
        if (m_allowed.contains(url.host().toLower())) {
            if (!m_webHelper) {
                m_webHelper = new PictureHelper(true, this);
                connect(m_webHelper, &PictureHelper::done, this, &MdPreview::pictureDone);
            }
            const int id = m_nextId++;
            m_requests.insert(id, key);
            m_webHelper->requestUrl(id, url);
        } else {
            pic.state = Picture::Blocked;
            QMetaObject::invokeMethod(this, &MdPreview::picturesChanged, Qt::QueuedConnection);
        }
    } else if (url.scheme() == "data") {
        // data:image/png;base64,…
        const QString s = url.toString(QUrl::RemoveFragment);
        const qsizetype comma = s.indexOf(',');
        const QByteArray bytes = comma > 0 && s.left(comma).contains(QLatin1String(";base64"))
                                     ? QByteArray::fromBase64(s.mid(comma + 1).toLatin1()) : QByteArray();
        if (bytes.isEmpty() || bytes.size() > kMaxPicture) pic.state = Picture::Failed;
        else local(bytes, key);
    } else if (url.isLocalFile()) {
        const QFileInfo fi(url.toLocalFile());
        QFile f(fi.absoluteFilePath());
        if (!fi.isFile()) {
            pic.state = Picture::Missing;
        } else if (fi.size() > kMaxPicture) {
            pic.state = Picture::Failed;
            pic.detail = QStringLiteral("toobig");
        } else if (!f.open(QIODevice::ReadOnly)) {
            pic.state = Picture::Failed;
        } else {
            local(f.read(kMaxPicture), key);
        }
    } else {
        pic.state = Picture::Failed;
    }
    m_pictures.insert(key, pic);
}

void MdPreview::pictureDone(int id, const QImage &image, const QString &error)
{
    const QString key = m_requests.take(id);
    if (key.isEmpty() || !m_pictures.contains(key)) return;
    Picture &pic = m_pictures[key];
    if (!image.isNull()) {
        pic.state = Picture::Ready;
        pic.image = image;
    } else {
        pic.state = error == "offline" ? Picture::Offline : Picture::Failed;
        pic.detail = error;
    }
    m_changed.insert(key);
    scheduleRefresh();
}

void MdPreview::scheduleRefresh()
{
    if (!m_refresh.isActive()) m_refresh.start();
}

// Pictures that arrived (or changed state): into the pages that show them
void MdPreview::refreshPictures()
{
    if (m_changed.isEmpty()) return;
    const QSet<QString> changed = std::exchange(m_changed, {});
    const qreal w = columnWidth();
    for (Chapter &c : m_chapters) {
        if (!c.doc) continue;
        bool touched = false;
        for (QTextBlock b = c.doc->begin(); b.isValid(); b = b.next()) {
            for (QTextBlock::iterator it = b.begin(); !it.atEnd(); ++it) {
                const QTextImageFormat fmt = it.fragment().charFormat().toImageFormat();
                if (!fmt.isValid()) continue;
                const QUrl url(fmt.name());
                const QString key = url.toString(QUrl::RemoveFragment);
                if (!changed.contains(key)) continue;
                const Picture &pic = m_pictures.value(key);
                c.doc->addResource(QTextDocument::ImageResource, url, pic.state == Picture::Ready ? QVariant(pic.image) : QVariant(placeholder(url, pic)));
                touched = true;
            }
        }
        if (touched) {
            fitImages(c.doc, w);
            c.doc->markContentsDirty(0, c.doc->characterCount());
        }
    }
    relayout();
    emit picturesChanged();
}

void MdPreview::setAllowedSites(const QStringList &sites)
{
    QStringList lower;
    for (const QString &s : sites) lower << s.toLower();
    if (lower == m_allowed) return;
    m_allowed = lower;
    // Pictures waiting for one of these sites: fetch them now
    for (auto it = m_pictures.begin(); it != m_pictures.end(); ++it) {
        if (it->state != Picture::Blocked) continue;
        const QUrl url(it.key());
        if (!m_allowed.contains(url.host().toLower())) continue;
        it->state = Picture::Loading;
        if (!m_webHelper) {
            m_webHelper = new PictureHelper(true, this);
            connect(m_webHelper, &PictureHelper::done, this, &MdPreview::pictureDone);
        }
        const int id = m_nextId++;
        m_requests.insert(id, it.key());
        m_webHelper->requestUrl(id, url);
        m_changed.insert(it.key());
    }
    scheduleRefresh();
    emit picturesChanged();
}

QStringList MdPreview::blockedSites() const
{
    QSet<QString> hosts;
    for (auto it = m_pictures.cbegin(); it != m_pictures.cend(); ++it)
        if (it->state == Picture::Blocked) hosts.insert(QUrl(it.key()).host().toLower());
    QStringList out(hosts.begin(), hosts.end());
    out.sort();
    return out;
}

// ```mermaid blocks: Zirah Whiteboard's own reader draws them (two at a time)
void MdPreview::drawMermaid()
{
    while (m_mermaidRunning < 2 && !m_mermaidQueue.isEmpty()) {
        const QString hash = m_mermaidQueue.takeFirst();
        const QString key = QStringLiteral("fxmermaid:") + hash;
        Picture &pic = m_pictures[key];
        auto failed = [this, &pic, &key] {
            pic.state = Picture::Failed;
            m_changed.insert(key);
            scheduleRefresh();
        };
        const QString program = QStandardPaths::findExecutable(QStringLiteral("zirah-whiteboard"));
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/zirah-notes");
        if (program.isEmpty() || !QDir().mkpath(dir)) { failed(); continue; }
        QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        const QString stem = QStringLiteral("%1/%2-%3").arg(dir, hash).arg(quintptr(this), 0, 16);
        const QString in = stem + QStringLiteral(".mmd"), out = stem + QStringLiteral(".png");
        QSaveFile f(in);
        if (!f.open(QIODevice::WriteOnly) || f.write(m_mermaid.value(hash).toUtf8()) < 0 || !f.commit()) { failed(); continue; }
        auto *proc = new QProcess(this);
        proc->setStandardOutputFile(QProcess::nullDevice());
        proc->setStandardErrorFile(QProcess::nullDevice());
        ++m_mermaidRunning;
        connect(proc, &QProcess::finished, this, [this, proc, key, in, out] {
            QImage drawn(out);
            QFile::remove(in);
            QFile::remove(out);
            Picture &p = m_pictures[key];
            if (drawn.isNull()) {
                p.state = Picture::Failed;
            } else {
                // On a white card, so it reads on dark pages too
                QImage card(drawn.size() + QSize(32, 32), QImage::Format_ARGB32_Premultiplied);
                card.fill(Qt::white);
                QPainter painter(&card);
                painter.drawImage(16, 16, drawn);
                painter.end();
                p.state = Picture::Ready;
                p.image = card;
            }
            m_changed.insert(key);
            scheduleRefresh();
            --m_mermaidRunning;
            proc->deleteLater();
            drawMermaid();
        });
        QTimer::singleShot(20000, proc, [proc] { if (proc->state() != QProcess::NotRunning) proc->kill(); });
        proc->start(program, {QStringLiteral("--mermaid-png"), in, out, QStringLiteral("--normal")});
    }
}

// ---- painting ------------------------------------------------------------------------------

void MdPreview::drawDivider(QPainter *p, const Chapter &c, int index, qreal y, qreal width, bool forPrint) const
{
    Q_UNUSED(index)
    const qreal z = forPrint ? 1 : m_zoom / 100.0;
    const QColor accent = forPrint ? QColor("#1D4ED8") : m_accent;
    const QColor muted = forPrint ? QColor("#4B5563") : m_muted;
    p->save();
    if (c.isPart) {
        QFont f(m_fontFamily);
        f.setPixelSize(qRound(21 * z));
        f.setWeight(QFont::Bold);
        p->setFont(f);
        p->setPen(muted);
        p->drawText(QRectF(0, y + 18 * z, width, 34 * z), Qt::AlignLeft | Qt::AlignVCenter,
                    QFontMetrics(f).elidedText(c.part, Qt::ElideRight, int(width)));
        p->restore();
        return;
    }
    p->fillRect(QRectF(0, y + 10 * z, width, 2), accent);
    QFont f(m_fontFamily);
    f.setPixelSize(qRound(12.5 * z));
    f.setWeight(QFont::DemiBold);
    QFont g = f;
    g.setWeight(QFont::Normal);
    g.setPixelSize(qRound(12 * z));
    const QString file = c.path.isEmpty() ? QString() : QFileInfo(c.path).fileName();
    const qreal fileW = file.isEmpty() ? 0 : qMin(width * 0.45, QFontMetricsF(g).horizontalAdvance(file) + 4);
    QString label = c.number.isEmpty() ? c.title : c.number + QStringLiteral(" · ") + c.title;
    if (c.draft) label += QStringLiteral(" · ") + tr("planned");
    p->setFont(f);
    p->setPen(accent);
    p->drawText(QRectF(0, y + 18 * z, width - fileW - 12, 22 * z), Qt::AlignLeft | Qt::AlignVCenter,
                QFontMetrics(f).elidedText(label, Qt::ElideRight, int(width - fileW - 12)));
    if (!file.isEmpty()) {
        p->setFont(g);
        p->setPen(muted);
        p->drawText(QRectF(width - fileW, y + 18 * z, fileW, 22 * z), Qt::AlignRight | Qt::AlignVCenter,
                    QFontMetrics(g).elidedText(file, Qt::ElideMiddle, int(fileW)));
    }
    p->restore();
}

void MdPreview::drawDoc(QPainter *p, QTextDocument *doc, const QRectF &clip, int chapter, bool selections) const
{
    QAbstractTextDocumentLayout *layout = doc->documentLayout();
    QAbstractTextDocumentLayout::PaintContext ctx;
    ctx.clip = clip;
    ctx.palette.setColor(QPalette::Text, selections ? m_text : QColor("#111827"));
    ctx.palette.setColor(QPalette::Link, selections ? m_link : QColor("#1D4ED8"));
    if (selections) {
        for (int i = 0; i < m_matches.size(); ++i) {
            if (m_matches.at(i).chapter != chapter) continue;
            QAbstractTextDocumentLayout::Selection s;
            s.cursor = QTextCursor(doc);
            s.cursor.setPosition(m_matches.at(i).pos);
            s.cursor.setPosition(m_matches.at(i).pos + m_matches.at(i).len, QTextCursor::KeepAnchor);
            s.format.setBackground(i == m_matchIndex ? m_currentMatch : m_match);
            s.format.setForeground(QColor("#111827"));
            ctx.selections << s;
        }
        if (m_selChapter == chapter && m_anchor != m_position) {
            QAbstractTextDocumentLayout::Selection s;
            s.cursor = QTextCursor(doc);
            s.cursor.setPosition(m_anchor);
            s.cursor.setPosition(m_position, QTextCursor::KeepAnchor);
            s.format.setBackground(m_selection);
            if (m_selectedText.isValid() && m_selectedText.alpha() > 0) s.format.setForeground(m_selectedText);
            ctx.selections << s;
        }
    }
    // A thin rule under first- and second-level headings, as GitHub draws them
    p->save();
    p->setPen(QPen(selections ? m_rule : QColor("#CBD5E1"), 1));
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        const int level = b.blockFormat().headingLevel();
        if (level != 1 && level != 2) continue;
        const QRectF r = layout->blockBoundingRect(b);
        if (r.bottom() < clip.top() - 4 || r.top() > clip.bottom() + 4) continue;
        const qreal y = r.bottom() - b.blockFormat().bottomMargin() + 6;
        p->drawLine(QPointF(0, y), QPointF(doc->textWidth(), y));
    }
    p->restore();
    layout->draw(p, ctx);
}

void MdPreview::paint(QPainter *painter)
{
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setRenderHint(QPainter::TextAntialiasing);
    painter->setRenderHint(QPainter::SmoothPixmapTransform);
    const qreal x0 = left();
    const qreal w = columnWidth();
    for (int i = 0; i < m_chapters.size(); ++i) {
        const Chapter &c = m_chapters.at(i);
        const qreal headTop = c.top - c.head - m_contentY;
        const qreal bottom = c.top + c.height - m_contentY;
        if (bottom < -40 || headTop > height() + 40) continue;
        if (m_book) {
            painter->save();
            painter->translate(x0, 0);
            drawDivider(painter, c, i, headTop, w, false);
            painter->restore();
        }
        if (!c.doc) continue;
        const qreal y0 = c.top - m_contentY;
        painter->save();
        painter->translate(x0, y0);
        drawDoc(painter, c.doc, QRectF(-x0, -y0, width(), height()), i, true);
        painter->restore();
    }
}

// ---- where things are ------------------------------------------------------------------------

int MdPreview::chapterIndexAt(qreal y) const
{
    int found = -1;
    for (int i = 0; i < m_chapters.size(); ++i) {
        if (!m_chapters.at(i).doc) continue;
        if (found < 0 || m_chapters.at(i).top - m_chapters.at(i).head <= y) found = i;
        if (m_chapters.at(i).top - m_chapters.at(i).head > y) break;
    }
    return found;
}

int MdPreview::chapterAt(qreal y) const { return chapterIndexAt(y); }

QPointF MdPreview::docPoint(int chapter, const QPointF &p) const
{
    return QPointF(p.x() - left(), p.y() + m_contentY - m_chapters.at(chapter).top);
}

int MdPreview::hit(int chapter, const QPointF &p) const
{
    if (chapter < 0 || chapter >= m_chapters.size() || !m_chapters.at(chapter).doc) return 0;
    const int pos = m_chapters.at(chapter).doc->documentLayout()->hitTest(docPoint(chapter, p), Qt::FuzzyHit);
    return pos < 0 ? 0 : pos;
}

QString MdPreview::anchorAt(const QPointF &p, int *chapter) const
{
    const int ch = chapterIndexAt(p.y() + m_contentY);
    if (chapter) *chapter = ch;
    if (ch < 0) return {};
    return m_chapters.at(ch).doc->documentLayout()->anchorAt(docPoint(ch, p));
}

bool MdPreview::taskAt(const QPointF &p, int *chapter, int *index, bool *checked) const
{
    const int ch = chapterIndexAt(p.y() + m_contentY);
    if (ch < 0) return false;
    QTextDocument *doc = m_chapters.at(ch).doc;
    const QPointF dp = docPoint(ch, p);
    const int pos = doc->documentLayout()->hitTest(dp, Qt::FuzzyHit);
    if (pos < 0) return false;
    const QTextBlock b = doc->findBlock(pos);
    const auto marker = b.blockFormat().marker();
    if (marker == QTextBlockFormat::MarkerType::NoMarker || !b.layout() || b.layout()->lineCount() == 0) return false;
    const QRectF r = doc->documentLayout()->blockBoundingRect(b);
    const QTextLine first = b.layout()->lineAt(0);
    const qreal textX = r.x() + first.x(), lineTop = r.y() + first.y();
    if (dp.y() < lineTop || dp.y() > lineTop + first.height()) return false;
    if (dp.x() > textX + 2 || dp.x() < textX - first.height() * 2) return false;
    int k = 0;
    for (QTextBlock x = doc->begin(); x.isValid() && x != b; x = x.next())
        if (x.blockFormat().marker() != QTextBlockFormat::MarkerType::NoMarker) ++k;
    *chapter = ch;
    *index = k;
    *checked = marker == QTextBlockFormat::MarkerType::Unchecked;
    return true;
}

// Side by side: a line of the text ↔ a height on the page, through the
// headings (whose places are known on both sides), evenly between them
qreal MdPreview::yForLine(int chapter, qreal line) const
{
    if (chapter < 0 || chapter >= m_chapters.size() || !m_chapters.at(chapter).doc) return 0;
    const Chapter &c = m_chapters.at(chapter);
    QList<QPointF> anchors{{0, 0}};
    QAbstractTextDocumentLayout *layout = c.doc->documentLayout();
    int k = 0;
    for (QTextBlock b = c.doc->begin(); b.isValid(); b = b.next()) {
        if (b.blockFormat().headingLevel() <= 0 || b.text().trimmed().isEmpty()) continue;
        const int l = c.headingLines.value(k++, -1);
        const qreal y = layout->blockBoundingRect(b).y();
        if (l > anchors.last().x() && y >= anchors.last().y()) anchors << QPointF(l, y);
    }
    if (c.lineCount > anchors.last().x()) anchors << QPointF(c.lineCount, c.height);
    for (int i = 1; i < anchors.size(); ++i) {
        if (line > anchors.at(i).x()) continue;
        const QPointF a = anchors.at(i - 1), b = anchors.at(i);
        const qreal f = b.x() > a.x() ? (line - a.x()) / (b.x() - a.x()) : 0;
        return c.top + a.y() + f * (b.y() - a.y());
    }
    return c.top + c.height;
}

QVariantMap MdPreview::lineForY(qreal y) const
{
    const int chapter = chapterIndexAt(y);
    if (chapter < 0) return {{"chapter", -1}, {"line", 0}};
    const Chapter &c = m_chapters.at(chapter);
    const qreal local = qBound<qreal>(0, y - c.top, c.height);
    QList<QPointF> anchors{{0, 0}};
    QAbstractTextDocumentLayout *layout = c.doc->documentLayout();
    int k = 0;
    for (QTextBlock b = c.doc->begin(); b.isValid(); b = b.next()) {
        if (b.blockFormat().headingLevel() <= 0 || b.text().trimmed().isEmpty()) continue;
        const int l = c.headingLines.value(k++, -1);
        const qreal by = layout->blockBoundingRect(b).y();
        if (l > anchors.last().x() && by >= anchors.last().y()) anchors << QPointF(l, by);
    }
    if (c.lineCount > anchors.last().x()) anchors << QPointF(c.lineCount, c.height);
    qreal line = 0;
    for (int i = 1; i < anchors.size(); ++i) {
        if (local > anchors.at(i).y()) { line = anchors.at(i).x(); continue; }
        const QPointF a = anchors.at(i - 1), b = anchors.at(i);
        const qreal f = b.y() > a.y() ? (local - a.y()) / (b.y() - a.y()) : 0;
        line = a.x() + f * (b.x() - a.x());
        break;
    }
    return {{"chapter", chapter}, {"line", line}};
}

// ---- selecting, links, checkboxes -------------------------------------------------------------

void MdPreview::mousePressEvent(QMouseEvent *event)
{
    forceActiveFocus();
    m_pressAt = event->position();
    m_dragging = false;
    int ch = -1, index = 0;
    bool checked = false;
    if (taskAt(event->position(), &ch, &index, &checked)) {
        emit taskToggled(ch, index, checked);
        m_pressLink.clear();
        m_pressImage.clear();
        event->accept();
        return;
    }
    m_pressLink = anchorAt(event->position(), &m_pressLinkChapter);
    m_pressImage.clear();
    ch = chapterIndexAt(event->position().y() + m_contentY);
    if (ch >= 0) m_pressImage = m_chapters.at(ch).doc->documentLayout()->imageAt(docPoint(ch, event->position()));
    if (ch >= 0) {
        if ((event->modifiers() & Qt::ShiftModifier) && ch == m_selChapter) {
            m_position = hit(ch, event->position());
        } else {
            m_selChapter = ch;
            m_anchor = m_position = hit(ch, event->position());
        }
    }
    emit selectionChanged();
    update();
    event->accept();
}

void MdPreview::mouseMoveEvent(QMouseEvent *event)
{
    if ((event->position() - m_pressAt).manhattanLength() > 4) m_dragging = true;
    if (m_selChapter < 0) return;
    m_position = hit(m_selChapter, event->position());
    emit selectionChanged();
    update();
}

void MdPreview::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_dragging) { m_dragging = false; return; }
    int ch = -1;
    if (!m_pressLink.isEmpty() && anchorAt(event->position(), &ch) == m_pressLink && ch == m_pressLinkChapter) {
        const QString href = m_pressLink;
        auto headingIn = [this](int chapter, const QString &fragment) -> qreal {
            const QString want = fragment.toLower();
            for (const QVariant &h : std::as_const(m_headings)) {
                const QVariantMap m = h.toMap();
                if (m.value("chapter").toInt() == chapter && slug(m.value("title").toString()) == want) return m.value("y").toReal();
            }
            return -1;
        };
        if (href.startsWith('#')) {
            const qreal y = headingIn(ch, href.mid(1));
            if (y >= 0) emit jumpRequested(y - 12);
        } else {
            const QUrl url(href);
            if (url.isLocalFile()) {
                // A chapter of the book: go there
                const QString path = QDir::cleanPath(url.toLocalFile());
                for (int i = 0; i < m_chapters.size(); ++i) {
                    if (m_chapters.at(i).path.isEmpty() || QDir::cleanPath(m_chapters.at(i).path) != path) continue;
                    const qreal y = url.hasFragment() ? headingIn(i, url.fragment()) : -1;
                    emit jumpRequested(y >= 0 ? y - 12 : chapterTop(i));
                    return;
                }
                emit linkActivated(path);
            } else {
                emit linkActivated(url.toString());
            }
        }
        return;
    }
    if (!m_pressImage.isEmpty()) {
        const int c2 = chapterIndexAt(event->position().y() + m_contentY);
        if (c2 >= 0 && m_chapters.at(c2).doc->documentLayout()->imageAt(docPoint(c2, event->position())) == m_pressImage) {
            const QUrl url(m_pressImage);
            if (url.isLocalFile() && m_pictures.value(url.toString(QUrl::RemoveFragment)).state == Picture::Ready)
                emit pictureActivated(url.toLocalFile());
        }
    }
}

void MdPreview::mouseDoubleClickEvent(QMouseEvent *event)
{
    const int ch = chapterIndexAt(event->position().y() + m_contentY);
    if (ch < 0) return;
    QTextCursor c(m_chapters.at(ch).doc);
    c.setPosition(hit(ch, event->position()));
    c.select(QTextCursor::WordUnderCursor);
    m_selChapter = ch;
    m_anchor = c.anchor();
    m_position = c.position();
    emit selectionChanged();
    update();
}

void MdPreview::hoverMoveEvent(QHoverEvent *event)
{
    int ch = -1, index = 0;
    bool checked = false;
    const bool pointer = !anchorAt(event->position()).isEmpty() || taskAt(event->position(), &ch, &index, &checked);
    setCursor(pointer ? Qt::PointingHandCursor : Qt::IBeamCursor);
}

QString MdPreview::selectedText() const
{
    if (!hasSelection() || !m_chapters.at(m_selChapter).doc) return {};
    QTextCursor c(m_chapters.at(m_selChapter).doc);
    c.setPosition(m_anchor);
    c.setPosition(m_position, QTextCursor::KeepAnchor);
    QString text = c.selectedText();
    text.replace(QChar::ParagraphSeparator, '\n');
    text.replace(QChar::LineSeparator, '\n');
    text.remove(QChar::ObjectReplacementCharacter);
    return text;
}

void MdPreview::copy()
{
    const QString text = selectedText();
    if (!text.isEmpty()) QGuiApplication::clipboard()->setText(text);
}

void MdPreview::selectAll()
{
    // The chapter in view (all of a single file)
    const int ch = chapterIndexAt(m_contentY + 1);
    if (ch < 0) return;
    m_selChapter = ch;
    m_anchor = 0;
    m_position = m_chapters.at(ch).doc->characterCount() - 1;
    emit selectionChanged();
    update();
}

// ---- find ------------------------------------------------------------------------------------------

qreal MdPreview::find(const QString &text, bool backward, bool matchCase, bool fromStart)
{
    const Match previous = m_matchIndex >= 0 && m_matchIndex < m_matches.size() ? m_matches.at(m_matchIndex) : Match{-1, -1, 0};
    m_matches.clear();
    m_matchIndex = -1;
    if (!text.isEmpty()) {
        QTextDocument::FindFlags flags;
        if (matchCase) flags |= QTextDocument::FindCaseSensitively;
        const QString folded = zirah::fold(text);
        for (int i = 0; i < m_chapters.size() && m_matches.size() < 5000; ++i) {
            QTextDocument *doc = m_chapters.at(i).doc;
            if (!doc) continue;
            if (!matchCase) {
                // As search compares text (textfold.h): Urdu and Arabic letter forms alike
                QList<int> from;
                const QString hay = zirah::fold(doc->toRawText(), &from);
                for (qsizetype at = folded.isEmpty() ? -1 : hay.indexOf(folded); at >= 0 && m_matches.size() < 5000;
                     at = hay.indexOf(folded, at + folded.size()))
                    m_matches << Match{i, from.at(at), from.at(at + folded.size()) - from.at(at)};
                continue;
            }
            QTextCursor c(doc);
            while (m_matches.size() < 5000) {
                c = doc->find(text, c, flags);
                if (c.isNull()) break;
                m_matches << Match{i, c.selectionStart(), c.selectionEnd() - c.selectionStart()};
            }
        }
    }
    auto yOf = [this](const Match &m) {
        const Chapter &c = m_chapters.at(m.chapter);
        const QTextBlock b = c.doc->findBlock(m.pos);
        qreal y = c.doc->documentLayout()->blockBoundingRect(b).y();
        if (QTextLayout *l = b.layout()) {
            const QTextLine line = l->lineForTextPosition(m.pos - b.position());
            if (line.isValid()) y += line.y();
        }
        return c.top + y;
    };
    if (!m_matches.isEmpty()) {
        int at = -1;
        if (!fromStart && previous.chapter >= 0) {
            for (int i = 0; i < m_matches.size(); ++i)
                if (m_matches.at(i).chapter == previous.chapter && m_matches.at(i).pos == previous.pos) { at = i; break; }
        }
        if (at >= 0) {
            at = backward ? (at - 1 + int(m_matches.size())) % int(m_matches.size()) : (at + 1) % int(m_matches.size());
        } else {
            // The first match below the top of the view
            at = 0;
            for (int i = 0; i < m_matches.size(); ++i)
                if (yOf(m_matches.at(i)) >= m_contentY) { at = i; break; }
        }
        m_matchIndex = at;
    }
    emit matchesChanged();
    update();
    return m_matchIndex < 0 ? -1 : yOf(m_matches.at(m_matchIndex));
}

void MdPreview::clearFind()
{
    if (m_matches.isEmpty()) return;
    m_matches.clear();
    m_matchIndex = -1;
    emit matchesChanged();
    update();
}

// ---- export ----------------------------------------------------------------------------------------

namespace
{
QString escape(const QString &s) { return s.toHtmlEscaped(); }
}

QVariantMap MdPreview::exportPdf(const QString &path, const QString &title, const QString &paper, bool landscape)
{
    const QVariantMap options{{"paper", paper.isEmpty() ? QStringLiteral("A4") : paper}, {"landscape", landscape}};
    QPdfWriter writer(path);
    writer.setPageLayout(PrintService::pageLayout(options, 18));
    writer.setTitle(title);
    writer.setCreator(QStringLiteral("Zirah Notes"));
    writer.setResolution(300);
    const QRectF paint = writer.pageLayout().paintRectPixels(writer.resolution());
    // Laid out 620 units wide, which comes to about 11-point text on A4
    const qreal w = 620;
    const qreal scale = paint.width() / w;
    const qreal h = paint.height() / scale - 24;      // room for the page number
    QPainter painter;
    if (!painter.begin(&writer))
        return {{"ok", false}, {"error", tr("“%1” couldn't be written.").arg(QFileInfo(path).fileName())}};
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    int pageNo = 0;
    bool first = true;
    QFont small(m_fontFamily);
    small.setPixelSize(10);
    auto newPage = [&] {
        if (!first) writer.newPage();
        first = false;
        ++pageNo;
    };
    auto footer = [&] {
        painter.setFont(small);
        painter.setPen(QColor("#6B7280"));
        painter.drawText(QRectF(0, h + 6, w, 16), Qt::AlignHCenter | Qt::AlignVCenter, QString::number(pageNo));
    };
    auto pages = [&](QTextDocument *doc) {
        doc->setPageSize(QSizeF(w, h));
        const int count = doc->pageCount();
        for (int i = 0; i < count; ++i) {
            newPage();
            painter.save();
            painter.scale(scale, scale);
            painter.save();
            painter.translate(0, -i * h);
            drawDoc(&painter, doc, QRectF(0, i * h, w, h), -1, false);
            painter.restore();
            footer();
            painter.restore();
        }
    };

    QList<QTextDocument *> docs;
    if (m_book) {
        // Contents
        QString md = QStringLiteral("# ") + title + QStringLiteral("\n\n## ") + tr("Contents") + QStringLiteral("\n\n");
        for (const Chapter &c : std::as_const(m_chapters)) {
            if (c.isPart) md += QStringLiteral("\n**") + c.part + QStringLiteral("**\n\n");
            else md += QStringLiteral("- ") + (c.number.isEmpty() ? QString() : c.number + QStringLiteral(" ")) + c.title
                       + (c.draft ? QStringLiteral(" *(") + tr("planned") + QStringLiteral(")*") : QString()) + QStringLiteral("\n");
        }
        Chapter contents;
        contents.source = md;
        QTextDocument *doc = buildDoc(contents, true, w);
        pages(doc);
        delete doc;
    }
    for (int i = 0; i < m_chapters.size(); ++i) {
        Chapter c = m_chapters.at(i);
        c.doc = nullptr;
        if (c.isPart) {
            newPage();
            painter.save();
            painter.scale(scale, scale);
            QFont f(m_fontFamily);
            f.setPixelSize(26);
            f.setWeight(QFont::Bold);
            painter.setFont(f);
            painter.setPen(QColor("#111827"));
            painter.drawText(QRectF(0, h / 3, w, 60), Qt::AlignHCenter | Qt::AlignVCenter, c.part);
            footer();
            painter.restore();
            continue;
        }
        QTextDocument *doc = buildDoc(c, true, w);
        if (m_book) {
            // The chapter's number and title over its first page
            QTextCursor cur(doc);
            cur.movePosition(QTextCursor::Start);
            cur.insertBlock();
            cur.movePosition(QTextCursor::Start);
            QTextCharFormat cf;
            cf.setForeground(QColor("#1D4ED8"));
            cf.setFontWeight(QFont::DemiBold);
            cf.setProperty(QTextFormat::FontPixelSize, 11);
            QTextBlockFormat bf;
            bf.setBottomMargin(10);
            cur.setBlockFormat(bf);
            cur.insertText((c.number.isEmpty() ? QString() : c.number + QStringLiteral(" · ")) + c.title, cf);
        }
        pages(doc);
        docs << doc;
    }
    painter.end();
    qDeleteAll(docs);
    if (!QFileInfo(path).isFile() || QFileInfo(path).size() == 0)
        return {{"ok", false}, {"error", tr("“%1” couldn't be written.").arg(QFileInfo(path).fileName())}};
    return {{"ok", true}, {"pages", pageNo}};
}

QVariantMap MdPreview::exportHtml(const QString &path, const QString &title)
{
    const qreal w = 720;
    QString body;
    if (m_book) {
        body += QStringLiteral("<nav class=\"contents\"><h2>%1</h2><ol>").arg(escape(tr("Contents")));
        for (int i = 0; i < m_chapters.size(); ++i) {
            const Chapter &c = m_chapters.at(i);
            if (c.isPart) body += QStringLiteral("</ol><p class=\"part\">%1</p><ol>").arg(escape(c.part));
            else body += QStringLiteral("<li><a href=\"#chapter-%1\">%2</a></li>").arg(i).arg(escape((c.number.isEmpty() ? QString() : c.number + QStringLiteral(" ")) + c.title));
        }
        body += QStringLiteral("</ol></nav>");
    }
    for (int i = 0; i < m_chapters.size(); ++i) {
        Chapter c = m_chapters.at(i);
        c.doc = nullptr;
        if (c.isPart) {
            body += QStringLiteral("<h1 class=\"part\">%1</h1>").arg(escape(c.part));
            continue;
        }
        QTextDocument *doc = buildDoc(c, true, w);
        // Headings can be linked to (#slug), as on GitHub
        for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
            if (b.blockFormat().headingLevel() <= 0 || b.text().trimmed().isEmpty()) continue;
            QTextCursor cur(b);
            cur.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            QTextCharFormat cf;
            cf.setAnchor(true);
            cf.setAnchorNames({slug(b.text())});
            cur.mergeCharFormat(cf);
        }
        QString html = doc->toHtml();
        // Pictures go inside the file
        for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
            for (QTextBlock::iterator it = b.begin(); !it.atEnd(); ++it) {
                const QTextImageFormat fmt = it.fragment().charFormat().toImageFormat();
                if (!fmt.isValid()) continue;
                const Picture pic = m_pictures.value(QUrl(fmt.name()).toString(QUrl::RemoveFragment));
                if (pic.state != Picture::Ready) continue;
                QByteArray png;
                QBuffer buf(&png);
                buf.open(QIODevice::WriteOnly);
                pic.image.save(&buf, "PNG");
                html.replace(QStringLiteral("src=\"%1\"").arg(fmt.name().toHtmlEscaped()),
                             QStringLiteral("src=\"data:image/png;base64,%1\"").arg(QString::fromLatin1(png.toBase64())));
            }
        }
        delete doc;
        const qsizetype open = html.indexOf(QLatin1String("<body"));
        const qsizetype start = open >= 0 ? html.indexOf('>', open) + 1 : 0;
        const qsizetype end = html.lastIndexOf(QLatin1String("</body>"));
        const QString inner = html.mid(start, end > start ? end - start : -1);
        if (m_book)
            body += QStringLiteral("<section id=\"chapter-%1\"><p class=\"chapter\">%2</p>").arg(i).arg(escape((c.number.isEmpty() ? QString() : c.number + QStringLiteral(" · ")) + c.title));
        else
            body += QStringLiteral("<section>");
        body += inner + QStringLiteral("</section>");
    }
    const QString page = QStringLiteral(
        "<!doctype html>\n<html><head><meta charset=\"utf-8\">\n<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
        "<meta name=\"generator\" content=\"Zirah Notes\">\n<title>%1</title>\n<style>\n"
        "body{max-width:760px;margin:2.5rem auto;padding:0 1.2rem;font-family:system-ui,sans-serif;line-height:1.55;color:#111827;background:#fff}\n"
        "img{max-width:100%;height:auto}\ntable{border-collapse:collapse}td,th{border:1px solid #CBD5E1;padding:4px 8px}\n"
        "pre{background:#F1F5F9;padding:.6rem .8rem;overflow-x:auto}\n.contents{border-bottom:1px solid #CBD5E1;margin-bottom:2rem}\n"
        ".part{font-weight:700;color:#4B5563}\n.chapter{border-top:2px solid #1D4ED8;padding-top:.5rem;margin-top:3rem;color:#1D4ED8;font-weight:600;font-size:.85rem}\n"
        "</style></head><body>\n%2\n</body></html>\n").arg(escape(title), body);
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(page.toUtf8()) < 0 || !f.commit())
        return {{"ok", false}, {"error", tr("“%1” couldn't be written.").arg(QFileInfo(path).fileName())}};
    return {{"ok", true}};
}
