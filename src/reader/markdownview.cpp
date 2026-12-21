#include "markdownview.h"

#include <QAbstractTextDocumentLayout>
#include <QClipboard>
#include <QCursor>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextLayout>
#include <QTextTable>

namespace
{
constexpr qreal kTopPad = 28;
constexpr qreal kBottomPad = 48;
constexpr qreal kSidePad = 32;
constexpr qreal kColumn = 760;
constexpr qint64 kMaxPicture = 25 * 1024 * 1024;

bool isRemote(const QUrl &u) { return u.scheme() == "http" || u.scheme() == "https"; }

QString slug(const QString &heading)
{
    QString s = heading.toLower().trimmed();
    s.remove(QRegularExpression(QStringLiteral("[^\\w\\- ]")));
    s.replace(' ', '-');
    return s;
}
}

// Pictures come from MarkdownView, which decides what may be loaded.
class MdDocument : public QTextDocument
{
  public:
    MdDocument(MarkdownView *view, QObject *parent) : QTextDocument(parent), m_view(view) {}

  protected:
    QVariant loadResource(int type, const QUrl &name) override
    {
        if (type == QTextDocument::ImageResource && m_view) return m_view->imageFor(name);
        return {};   // no style sheets or other files from anywhere
    }

  private:
    QPointer<MarkdownView> m_view;
};

MarkdownView::MarkdownView(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    setCursor(Qt::IBeamCursor);
    setAntialiasing(true);
    setFillColor(Qt::transparent);
}

MarkdownView::~MarkdownView() = default;

void MarkdownView::setSource(const QString &path)
{
    if (path == m_source) return;
    m_source = path;
    emit sourceChanged();
    reload();
}

void MarkdownView::reload()
{
    m_error.clear();
    m_markdown.clear();
    m_images.clear();
    QFile f(m_source);
    if (!f.open(QIODevice::ReadOnly)) {
        m_error = tr("“%1” couldn't be read.").arg(QFileInfo(m_source).fileName());
    } else {
        const QByteArray bytes = f.read(16 * 1024 * 1024);
        m_markdown = QString::fromUtf8(bytes);
    }
    m_base = QUrl::fromLocalFile(QFileInfo(m_source).absolutePath() + "/");
    m_anchor = m_position = 0;
    m_matches.clear();
    m_matchIndex = -1;
    restyle();
    // Title: the first heading, or the file's name
    m_title = QFileInfo(m_source).completeBaseName();
    if (!m_headings.isEmpty()) m_title = m_headings.first().toMap().value("title").toString();
    emit loaded();
    emit selectionChanged();
    emit matchesChanged();
}

qreal MarkdownView::columnWidth() const
{
    const qreal avail = width() - 2 * kSidePad;
    return qMax<qreal>(200, qMin(avail, kColumn * m_zoom / 100.0));
}

qreal MarkdownView::left() const { return qMax(kSidePad, (width() - columnWidth()) / 2); }

qreal MarkdownView::contentHeight() const
{
    return m_doc ? m_doc->size().height() + kTopPad + kBottomPad : 0;
}

void MarkdownView::setContentY(qreal y)
{
    if (qFuzzyCompare(y + 1, m_contentY + 1)) return;
    m_contentY = y;
    emit contentYChanged();
    update();
}

void MarkdownView::setZoom(int percent)
{
    percent = qBound(50, percent, 300);
    if (percent == m_zoom) return;
    m_zoom = percent;
    emit styleChanged();
    restyle();
}

#define STYLE_SETTER(name, member, type) \
    void MarkdownView::name(const type &v) { if (member == v) return; member = v; emit styleChanged(); restyle(); }
STYLE_SETTER(setFontFamily, m_fontFamily, QString)
STYLE_SETTER(setMonoFamily, m_monoFamily, QString)
STYLE_SETTER(setTextColor, m_text, QColor)
STYLE_SETTER(setMutedColor, m_muted, QColor)
STYLE_SETTER(setLinkColor, m_link, QColor)
STYLE_SETTER(setCodeBackground, m_codeBg, QColor)
STYLE_SETTER(setRuleColor, m_rule, QColor)
#undef STYLE_SETTER

// ---- pictures ---------------------------------------------------------------------

QImage MarkdownView::placeholder(const QUrl &url, bool broken) const
{
    const qreal dpr = 2;
    QImage img(QSize(400, 84) * dpr, QImage::Format_ARGB32_Premultiplied);
    img.setDevicePixelRatio(dpr);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor("#64748B"), 1, Qt::DashLine));
    p.setBrush(QColor("#FFFFFF"));
    p.drawRoundedRect(QRectF(0.5, 0.5, 399, 83), 6, 6);
    // A small picture frame
    p.setPen(QPen(QColor("#334155"), 1.6));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(QRectF(18, 24, 36, 36), 4, 4);
    p.drawLine(QPointF(22, 54), QPointF(33, 42));
    p.drawLine(QPointF(33, 42), QPointF(41, 50));
    p.drawEllipse(QPointF(44, 33), 3, 3);
    QFont f(m_fontFamily);
    f.setPixelSize(13);
    f.setWeight(QFont::DemiBold);
    p.setFont(f);
    p.setPen(QColor("#0F172A"));
    const bool remote = url.scheme() == "http" || url.scheme() == "https";
    p.drawText(QRectF(68, 18, 320, 22), Qt::AlignLeft | Qt::AlignVCenter,
               !remote ? tr("Picture not found")
                       : (broken ? tr("Picture couldn't be loaded") : tr("Picture on %1, not fetched").arg(url.host())));
    f.setWeight(QFont::Normal);
    f.setPixelSize(12);
    p.setFont(f);
    p.setPen(QColor("#334155"));
    const QString where = remote ? url.host() : url.fileName();
    p.drawText(QRectF(68, 42, 320, 22), Qt::AlignLeft | Qt::AlignVCenter,
               QFontMetrics(f).elidedText(where, Qt::ElideMiddle, 320));
    p.end();
    return img;
}

QVariant MarkdownView::imageFor(const QUrl &name)
{
    const QUrl url = name.isRelative() ? m_base.resolved(name) : name;
    const QString key = url.toString();
    if (isRemote(url)) {
        m_remoteNames.insert(name.toString());
        if (m_fetched.contains(key)) return m_fetched.value(key);
        return placeholder(url, m_remoteState == "done");
    }
    if (m_images.contains(key)) return m_images.value(key);
    QImage image;
    if (url.isLocalFile()) {
        QImageReader reader(url.toLocalFile());
        reader.setAutoTransform(true);
        if (QFileInfo(url.toLocalFile()).size() <= kMaxPicture) image = reader.read();
    }
    if (image.isNull()) image = placeholder(url, true);
    m_images.insert(key, image);
    return image;
}

void MarkdownView::fitImages(QTextDocument *doc, qreal width)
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
            const QSizeF natural = img.deviceIndependentSize();
            const qreal w = qMin(natural.width(), width);
            const qreal h = natural.width() > 0 ? natural.height() * w / natural.width() : natural.height();
            if (qFuzzyCompare(fmt.width() + 1, w + 1) && qFuzzyCompare(fmt.height() + 1, h + 1)) continue;
            fmt.setWidth(w);
            fmt.setHeight(h);
            fixes << Fix{f.position(), f.length(), fmt};
        }
    }
    for (const Fix &fix : fixes) {
        QTextCursor c(doc);
        c.setPosition(fix.pos);
        c.setPosition(fix.pos + fix.len, QTextCursor::KeepAnchor);
        c.setCharFormat(fix.fmt);
    }
}

// Zirah Reader is sealed with no network at all (its walls), so pictures on
// the internet are never fetched here: Firefox can show them instead, and
// opening this file tells no website anything
QStringList MarkdownView::remoteImageUrls() const
{
    QStringList out;
    for (const QString &name : m_remoteNames) {
        const QUrl url = QUrl(name).isRelative() ? m_base.resolved(QUrl(name)) : QUrl(name);
        if (isRemote(url)) out << url.toString();
    }
    out.sort();
    return out;
}

// ---- building and styling ----------------------------------------------------------------

QTextDocument *MarkdownView::build(bool forPrint, qreal width)
{
    auto *doc = new MdDocument(this, this);
    doc->setBaseUrl(m_base);
    doc->setDocumentMargin(0);
    const qreal base = forPrint ? 14 : 15 * m_zoom / 100.0;
    const QColor text = forPrint ? QColor("#111827") : m_text;
    const QColor muted = forPrint ? QColor("#4B5563") : m_muted;
    const QColor link = forPrint ? QColor("#1D4ED8") : m_link;
    const QColor codeBg = forPrint ? QColor("#F1F5F9") : m_codeBg;
    const QColor rule = forPrint ? QColor("#CBD5E1") : m_rule;
    QFont font(m_fontFamily);
    font.setPixelSize(qRound(base));
    doc->setDefaultFont(font);
    doc->setMarkdown(m_markdown, QTextDocument::MarkdownDialectGitHub);
    doc->setTextWidth(width);

    // Type and colours, block by block
    struct Change { int pos, len; QTextCharFormat fmt; };
    QList<Change> changes;
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        QTextBlockFormat bf = b.blockFormat();
        const int level = bf.headingLevel();
        const bool code = bf.hasProperty(QTextFormat::BlockCodeFence) || bf.hasProperty(QTextFormat::BlockCodeLanguage)
                          || bf.nonBreakableLines();
        const bool quote = bf.hasProperty(QTextFormat::BlockQuoteLevel) && bf.intProperty(QTextFormat::BlockQuoteLevel) > 0;
        if (level > 0) {
            bf.setTopMargin(base * (level <= 2 ? 1.3 : 1.0));
            bf.setBottomMargin(base * 0.45);
            bf.setLineHeight(120, QTextBlockFormat::ProportionalHeight);
        } else if (code) {
            bf.setBackground(codeBg);
            bf.setLeftMargin(0);
            bf.setLineHeight(130, QTextBlockFormat::ProportionalHeight);
        } else {
            bf.setLineHeight(150, QTextBlockFormat::ProportionalHeight);
            if (bf.bottomMargin() < base * 0.6) bf.setBottomMargin(base * 0.6);
        }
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
                cf.setProperty(QTextFormat::FontPixelSize, qRound(base * sizes[qBound(1, level, 6)]));
                cf.setFontWeight(level <= 3 ? QFont::Bold : QFont::DemiBold);
            }
            if (cf.fontFixedPitch() || code) {
                cf.setFontFamilies({m_monoFamily});
                cf.setFontFixedPitch(true);
                cf.clearProperty(QTextFormat::FontSizeAdjustment);
                cf.setProperty(QTextFormat::FontPixelSize, qRound(base * 0.88));
                if (!code) cf.setBackground(codeBg);
            }
            if (cf.isAnchor() && forPrint && cf.anchorHref().startsWith('#')) {
                // Links to headings don't survive into a PDF: plain text there
                cf.setAnchor(false);
                cf.setAnchorHref(QString());
            } else if (cf.isAnchor()) {
                cf.setForeground(link);
                cf.setFontUnderline(true);
                cf.setUnderlineColor(link);
            }
            changes << Change{f.position(), f.length(), cf};
        }
    }
    for (const Change &c : changes) {
        QTextCursor cur(doc);
        cur.setPosition(c.pos);
        cur.setPosition(c.pos + c.len, QTextCursor::KeepAnchor);
        cur.setCharFormat(c.fmt);
    }
    // Tables: thin rules, some room in the cells
    for (QTextFrame *frame : doc->rootFrame()->childFrames()) {
        if (auto *table = qobject_cast<QTextTable *>(frame)) {
            QTextTableFormat tf = table->format();
            tf.setBorder(1);
            tf.setBorderBrush(rule);
            tf.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
            tf.setBorderCollapse(true);
            tf.setCellPadding(6);
            tf.setCellSpacing(0);
            tf.setTopMargin(base * 0.4);
            tf.setBottomMargin(base * 0.8);
            table->setFormat(tf);
        }
    }
    fitImages(doc, width);
    return doc;
}

void MarkdownView::restyle()
{
    const int anchor = m_anchor, position = m_position;
    delete m_doc;
    m_remoteNames.clear();
    m_doc = build(false, columnWidth());
    // The first layout asks for every picture: remote ones are known now.
    m_doc->documentLayout();
    m_doc->size();
    const int last = qMax(0, m_doc->characterCount() - 1);
    m_anchor = qMin(anchor, last);
    m_position = qMin(position, last);
    updateHeadings();
    emit imagesChanged();
    emit layoutChanged();
    update();
}

void MarkdownView::relayout()
{
    if (!m_doc) return;
    m_doc->setTextWidth(columnWidth());
    fitImages(m_doc, columnWidth());
    updateHeadings();
    emit layoutChanged();
    update();
}

void MarkdownView::updateHeadings()
{
    m_headings.clear();
    if (!m_doc) return;
    QAbstractTextDocumentLayout *layout = m_doc->documentLayout();
    for (QTextBlock b = m_doc->begin(); b.isValid(); b = b.next()) {
        const int level = b.blockFormat().headingLevel();
        if (level <= 0 || b.text().trimmed().isEmpty()) continue;
        m_headings << QVariantMap{{"title", b.text().trimmed()}, {"level", level - 1},
                                  {"y", layout->blockBoundingRect(b).y() + kTopPad}};
    }
}

void MarkdownView::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if (!qFuzzyCompare(newGeometry.width(), oldGeometry.width())) relayout();
}

// ---- painting ------------------------------------------------------------------------------

void MarkdownView::paint(QPainter *painter)
{
    if (!m_doc) return;
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setRenderHint(QPainter::TextAntialiasing);
    painter->setRenderHint(QPainter::SmoothPixmapTransform);
    const qreal x0 = left(), y0 = kTopPad - m_contentY;
    painter->translate(x0, y0);
    QAbstractTextDocumentLayout::PaintContext ctx;
    ctx.clip = QRectF(-x0, -y0, width(), height());
    ctx.palette.setColor(QPalette::Text, m_text);
    ctx.palette.setColor(QPalette::Link, m_link);
    for (int i = 0; i < m_matches.size(); ++i) {
        QAbstractTextDocumentLayout::Selection s;
        s.cursor = QTextCursor(m_doc);
        s.cursor.setPosition(m_matches[i].first);
        s.cursor.setPosition(m_matches[i].first + m_matches[i].second, QTextCursor::KeepAnchor);
        s.format.setBackground(i == m_matchIndex ? m_currentMatch : m_match);
        s.format.setForeground(QColor("#111827"));
        ctx.selections << s;
    }
    if (m_anchor != m_position) {
        QAbstractTextDocumentLayout::Selection s;
        s.cursor = QTextCursor(m_doc);
        s.cursor.setPosition(m_anchor);
        s.cursor.setPosition(m_position, QTextCursor::KeepAnchor);
        s.format.setBackground(m_selection);
        if (m_selectedText.isValid() && m_selectedText.alpha() > 0) s.format.setForeground(m_selectedText);
        ctx.selections << s;
    }
    // A thin rule under first- and second-level headings, as GitHub draws them
    painter->save();
    painter->setPen(QPen(m_rule, 1));
    QAbstractTextDocumentLayout *layout = m_doc->documentLayout();
    for (QTextBlock b = m_doc->begin(); b.isValid(); b = b.next()) {
        const int level = b.blockFormat().headingLevel();
        if (level != 1 && level != 2) continue;
        const QRectF r = layout->blockBoundingRect(b);
        if (r.bottom() < -y0 - 4 || r.top() > -y0 + height() + 4) continue;
        const qreal y = r.bottom() - b.blockFormat().bottomMargin() + 6;
        painter->drawLine(QPointF(0, y), QPointF(m_doc->textWidth(), y));
    }
    painter->restore();
    layout->draw(painter, ctx);
}

// ---- selecting, links ------------------------------------------------------------------------

int MarkdownView::hit(const QPointF &p) const
{
    if (!m_doc) return 0;
    const QPointF docPoint(p.x() - left(), p.y() + m_contentY - kTopPad);
    const int pos = m_doc->documentLayout()->hitTest(docPoint, Qt::FuzzyHit);
    return pos < 0 ? 0 : pos;
}

QString MarkdownView::anchorAt(const QPointF &p) const
{
    if (!m_doc) return {};
    return m_doc->documentLayout()->anchorAt(QPointF(p.x() - left(), p.y() + m_contentY - kTopPad));
}

void MarkdownView::mousePressEvent(QMouseEvent *event)
{
    forceActiveFocus();
    m_pressAt = event->position();
    m_pressLink = anchorAt(event->position());
    m_dragging = false;
    if (event->modifiers() & Qt::ShiftModifier) m_position = hit(event->position());
    else m_anchor = m_position = hit(event->position());
    emit selectionChanged();
    update();
    event->accept();
}

void MarkdownView::mouseMoveEvent(QMouseEvent *event)
{
    if ((event->position() - m_pressAt).manhattanLength() > 4) m_dragging = true;
    m_position = hit(event->position());
    emit selectionChanged();
    update();
}

void MarkdownView::mouseReleaseEvent(QMouseEvent *event)
{
    if (!m_dragging && !m_pressLink.isEmpty() && anchorAt(event->position()) == m_pressLink) {
        const QString href = m_pressLink;
        if (href.startsWith('#')) {
            const QString want = href.mid(1).toLower();
            for (const QVariant &h : std::as_const(m_headings)) {
                const QVariantMap m = h.toMap();
                if (slug(m.value("title").toString()) == want) { emit jumpRequested(m.value("y").toReal() - 12); break; }
            }
        } else {
            const QUrl url = QUrl(href).isRelative() ? m_base.resolved(QUrl(href)) : QUrl(href);
            emit linkActivated(url.isLocalFile() ? url.toLocalFile() : url.toString());
        }
    }
    m_dragging = false;
}

void MarkdownView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (!m_doc) return;
    QTextCursor c(m_doc);
    c.setPosition(hit(event->position()));
    c.select(QTextCursor::WordUnderCursor);
    m_anchor = c.anchor();
    m_position = c.position();
    emit selectionChanged();
    update();
}

void MarkdownView::hoverMoveEvent(QHoverEvent *event)
{
    setCursor(anchorAt(event->position()).isEmpty() ? Qt::IBeamCursor : Qt::PointingHandCursor);
}

void MarkdownView::copy()
{
    if (!m_doc || m_anchor == m_position) return;
    QTextCursor c(m_doc);
    c.setPosition(m_anchor);
    c.setPosition(m_position, QTextCursor::KeepAnchor);
    QString text = c.selectedText();
    text.replace(QChar::ParagraphSeparator, '\n');
    text.replace(QChar::LineSeparator, '\n');
    text.remove(QChar::ObjectReplacementCharacter);
    QGuiApplication::clipboard()->setText(text);
}

void MarkdownView::selectAll()
{
    if (!m_doc) return;
    m_anchor = 0;
    m_position = m_doc->characterCount() - 1;
    emit selectionChanged();
    update();
}

// ---- find ----------------------------------------------------------------------------------------

qreal MarkdownView::find(const QString &text, bool backward, bool matchCase, bool fromStart)
{
    if (!m_doc) return -1;
    const int previous = m_matchIndex >= 0 && m_matchIndex < m_matches.size() ? m_matches[m_matchIndex].first : -1;
    m_matches.clear();
    m_matchIndex = -1;
    if (!text.isEmpty()) {
        QTextDocument::FindFlags flags;
        if (matchCase) flags |= QTextDocument::FindCaseSensitively;
        QTextCursor c(m_doc);
        while (m_matches.size() < 5000) {
            c = m_doc->find(text, c, flags);
            if (c.isNull()) break;
            m_matches << qMakePair(c.selectionStart(), c.selectionEnd() - c.selectionStart());
        }
    }
    if (!m_matches.isEmpty()) {
        if (fromStart || previous < 0) {
            // The first match below the top of the view
            m_matchIndex = 0;
            for (int i = 0; i < m_matches.size(); ++i) {
                const QTextBlock b = m_doc->findBlock(m_matches[i].first);
                if (m_doc->documentLayout()->blockBoundingRect(b).y() + kTopPad >= m_contentY) { m_matchIndex = i; break; }
            }
        } else {
            int at = -1;
            for (int i = 0; i < m_matches.size(); ++i)
                if (m_matches[i].first == previous) { at = i; break; }
            if (at < 0) at = 0;
            else at = backward ? (at - 1 + int(m_matches.size())) % int(m_matches.size()) : (at + 1) % int(m_matches.size());
            m_matchIndex = at;
        }
    }
    emit matchesChanged();
    update();
    if (m_matchIndex < 0) return -1;
    const int pos = m_matches[m_matchIndex].first;
    const QTextBlock b = m_doc->findBlock(pos);
    const QRectF br = m_doc->documentLayout()->blockBoundingRect(b);
    qreal y = br.y();
    if (QTextLayout *l = b.layout()) {
        const QTextLine line = l->lineForTextPosition(pos - b.position());
        if (line.isValid()) y += line.y();
    }
    return y + kTopPad;
}

void MarkdownView::clearFind()
{
    m_matches.clear();
    m_matchIndex = -1;
    emit matchesChanged();
    update();
}

// ---- export ----------------------------------------------------------------------------------------

QVariantMap MarkdownView::exportPdf(const QString &path)
{
    if (m_markdown.isEmpty() && !m_error.isEmpty()) return {{"ok", false}, {"error", m_error}};
    QPdfWriter writer(path);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageMargins(QMarginsF(18, 18, 18, 20), QPageLayout::Millimeter);
    writer.setTitle(m_title);
    writer.setCreator(QStringLiteral("Zirah Reader"));
    writer.setResolution(300);
    const QRectF paint = writer.pageLayout().paintRectPixels(writer.resolution());
    // Laid out 620 units wide, which comes to about 11-point text on A4
    const qreal w = 620;
    const qreal h = w * paint.height() / paint.width();
    QTextDocument *doc = build(true, w);
    doc->setPageSize(QSizeF(w, h));
    fitImages(doc, w);
    // Where each heading lands, for a contents (a folder opened as one document)
    QVariantList headings;
    QAbstractTextDocumentLayout *layout = doc->documentLayout();
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        const int level = b.blockFormat().headingLevel();
        if (level <= 0 || b.text().trimmed().isEmpty()) continue;
        headings << QVariantMap{{"title", b.text().trimmed()}, {"level", level},
                                {"page", int(layout->blockBoundingRect(b).top() / h)}};
    }
    doc->print(&writer);
    delete doc;
    if (!QFileInfo(path).isFile() || QFileInfo(path).size() == 0)
        return {{"ok", false}, {"error", tr("“%1” couldn't be written.").arg(QFileInfo(path).fileName())}};
    return {{"ok", true}, {"title", m_title}, {"headings", headings}};
}
