// Moved here from Zirah Reader's src/reader/pdfdocument.cpp largely as it was:
// opening, the layout, words, links, search, annotations (specOf, create,
// applySpec), form fields, the bytes with changes, and redaction's pictures.
#include "popplerdoc.h"
#include "qpdfops.h"
#include "wire.h"

#include <poppler-annotation.h>
#include <poppler-converter.h>
#include <poppler-form.h>
#include <poppler-link.h>

#include <QBuffer>
#include <QDateTime>
#include <QPainter>
#include <QTextStream>
#include <QUuid>

#include <cmath>
#include <functional>

namespace
{
const QString kRedactPrefix = QString::fromLatin1(pdfrender::kRedactPrefix);

QString newId() { return QStringLiteral("zirah-pdf-") + QUuid::createUuid().toString(QUuid::WithoutBraces); }

QString hex(const QColor &c) { return c.isValid() && c.alpha() > 0 ? c.name(QColor::HexRgb).toUpper() : QString(); }

QRectF rectFrom(const QVariantMap &m) { return QRectF(m.value("x").toReal(), m.value("y").toReal(), m.value("w").toReal(), m.value("h").toReal()); }

void putRect(QCborMap &m, const QRectF &r)
{
    m.insert(QLatin1String("x"), r.x());
    m.insert(QLatin1String("y"), r.y());
    m.insert(QLatin1String("w"), r.width());
    m.insert(QLatin1String("h"), r.height());
}

QCborMap rectMap(const QRectF &r)
{
    QCborMap m;
    putRect(m, r);
    return m;
}

QVector<QPointF> pointsFrom(const QVariantList &flat)
{
    QVector<QPointF> pts;
    for (int i = 0; i + 1 < flat.size(); i += 2) pts << QPointF(flat[i].toReal(), flat[i + 1].toReal());
    return pts;
}

QCborArray flatFrom(const QVector<QPointF> &pts)
{
    QCborArray flat;
    for (const QPointF &p : pts) flat << p.x() << p.y();
    return flat;
}

// The smallest box around points (which may all be on one line).
QRectF boundsOf(const QVector<QPointF> &pts)
{
    if (pts.isEmpty()) return {};
    qreal x1 = pts[0].x(), y1 = pts[0].y(), x2 = x1, y2 = y1;
    for (const QPointF &p : pts) {
        x1 = qMin(x1, p.x()); y1 = qMin(y1, p.y());
        x2 = qMax(x2, p.x()); y2 = qMax(y2, p.y());
    }
    return QRectF(QPointF(x1, y1), QPointF(x2, y2));
}

// Pages drawn as pictures for redaction: 300 dpi, less for pages so big that
// 300 dpi would pass the picture limit
double redactionDpi(const QSizeF &pt)
{
    const double inches = qMax(1e-6, pt.width() / 72.0) * qMax(1e-6, pt.height() / 72.0);
    double dpi = qMin(300.0, std::sqrt(double(pdfrender::kMaxPixels) / inches));
    dpi = qMin(dpi, pdfrender::kMaxSide * 72.0 / qMax(1.0, qMax(pt.width(), pt.height())));
    return qMax(1.0, dpi);
}
}

// ---- opening ---------------------------------------------------------------------

QString PopplerDoc::open(const QByteArray &pdf, const QByteArray &password)
{
    close();
    m_bytes = pdf;
    m_doc = Poppler::Document::loadFromData(m_bytes, password, password);
    if (!m_doc) {
        m_bytes.clear();
        return QStringLiteral("error");
    }
    if (m_doc->isLocked()) return QStringLiteral("password");
    m_password = password;
    prepare();
    return QStringLiteral("ok");
}

QString PopplerDoc::unlock(const QByteArray &password)
{
    if (!m_doc) return QStringLiteral("error");
    if (!m_doc->isLocked()) return QStringLiteral("ok");
    m_doc->unlock(password, password);
    if (m_doc->isLocked()) return QStringLiteral("password");
    m_password = password;
    prepare();
    return QStringLiteral("ok");
}

void PopplerDoc::close()
{
    m_doc.reset();
    m_bytes.clear();
    m_password.clear();
}

void PopplerDoc::prepare()
{
    m_doc->setRenderHint(Poppler::Document::Antialiasing);
    m_doc->setRenderHint(Poppler::Document::TextAntialiasing);
    m_doc->setRenderHint(Poppler::Document::ThinLineShape);
    m_doc->setPaperColor(Qt::white);
    ensureNames();
}

// Annotations are found again by their name (NM), so give the ones without one a name.
void PopplerDoc::ensureNames()
{
    for (int i = 0; i < m_doc->numPages(); ++i) {
        std::unique_ptr<Poppler::Page> p = m_doc->page(i);
        if (!p) continue;
        for (const std::unique_ptr<Poppler::Annotation> &a : p->annotations()) {
            if (a->subType() == Poppler::Annotation::ALink || a->subType() == Poppler::Annotation::AWidget) continue;
            if (a->uniqueName().isEmpty()) a->setUniqueName(newId());
        }
    }
}

QCborMap PopplerDoc::layout() const
{
    QCborMap out;
    if (!isOpen()) return out;
    Poppler::Document *doc = m_doc.get();
    const int n = doc->numPages();
    QCborArray pages;
    bool hasForms = false;
    for (int i = 0; i < n; ++i) {
        std::unique_ptr<Poppler::Page> p = doc->page(i);
        const QSizeF s = p ? p->pageSizeF() : QSizeF(612, 792);
        pages << QCborArray{s.width(), s.height(), p ? p->label().left(200) : QString()};
        // Fields on any page (an empty AcroForm doesn't count)
        if (!hasForms && p && doc->formType() != Poppler::Document::NoForm) hasForms = !p->formFields().empty();
    }
    QCborArray outline;
    std::function<void(const QVector<Poppler::OutlineItem> &, int)> walk = [&](const QVector<Poppler::OutlineItem> &items, int level) {
        for (const Poppler::OutlineItem &item : items) {
            if (outline.size() >= 20000) return;
            QCborMap row{{QLatin1String("title"), item.name().left(1000)}, {QLatin1String("level"), level},
                         {QLatin1String("page"), -1}, {QLatin1String("top"), 0.0}};
            if (QSharedPointer<const Poppler::LinkDestination> d = item.destination()) {
                row.insert(QLatin1String("page"), d->pageNumber() - 1);
                row.insert(QLatin1String("top"), d->isChangeTop() ? d->top() : 0.0);
            }
            outline << row;
            if (item.hasChildren() && level < 4) walk(item.children(), level + 1);
        }
    };
    walk(doc->outline(), 0);
    out.insert(QLatin1String("pages"), pages);
    out.insert(QLatin1String("outline"), outline);
    out.insert(QLatin1String("forms"), hasForms);
    out.insert(QLatin1String("encrypted"), doc->isEncrypted());
    out.insert(QLatin1String("signed"), !doc->signatures().empty());
    return out;
}

// ---- drawing ----------------------------------------------------------------------------

QImage PopplerDoc::render(int page, double scale, int x, int y, int w, int h, bool gray, Poppler::Page::ShouldAbortQueryFunc abort,
                          const QVariant &closure, QString *error) const
{
    if (!isOpen() || page < 0 || page >= m_doc->numPages()) {
        *error = QStringLiteral("no-page");
        return {};
    }
    std::unique_ptr<Poppler::Page> p = m_doc->page(page);
    if (!p) {
        *error = QStringLiteral("no-page");
        return {};
    }
    return draw(p.get(), scale, x, y, w, h, gray, abort, closure, error);
}

QImage PopplerDoc::draw(Poppler::Page *p, double scale, int x, int y, int w, int h, bool gray, Poppler::Page::ShouldAbortQueryFunc abort,
                        const QVariant &closure, QString *error)
{
    if (w < 1 || h < 1 || w > pdfrender::kMaxSide || h > pdfrender::kMaxSide || qint64(w) * h > pdfrender::kMaxPixels
        || !(scale > 0 && scale <= 64) || x < 0 || y < 0) {
        *error = QStringLiteral("too-big");
        return {};
    }
    const double dpi = 72.0 * scale;
    QImage image = p->renderToImage(dpi, dpi, x, y, w, h, Poppler::Page::Rotate0, nullptr, nullptr, abort, closure);
    if (image.isNull()) {
        *error = abort && abort(closure) ? QStringLiteral("cancelled") : QStringLiteral("failed");
        return {};
    }
    const QImage::Format format = gray ? QImage::Format_Grayscale8 : QImage::Format_RGB32;
    if (image.format() != format) image = image.convertToFormat(format);
    // Exactly the size asked for (Poppler's rounding can differ by a pixel)
    if (image.width() != w || image.height() != h) {
        QImage exact(w, h, format);
        exact.fill(Qt::white);
        QPainter painter(&exact);
        painter.drawImage(0, 0, image);
        painter.end();
        image = exact;
    }
    return image;
}

// ---- text ---------------------------------------------------------------------------------

QCborArray PopplerDoc::words(int page) const
{
    QCborArray list;
    if (!isOpen() || page < 0 || page >= m_doc->numPages()) return list;
    std::unique_ptr<Poppler::Page> p = m_doc->page(page);
    if (!p) return list;
    const QSizeF size = p->pageSizeF();
    if (size.isEmpty()) return list;
    for (const std::unique_ptr<Poppler::TextBox> &box : p->textList()) {
        if (list.size() >= 200000) break;
        const QRectF b = box->boundingBox();
        list << QCborArray{box->text().left(1000), b.x() / size.width(), b.y() / size.height(), b.width() / size.width(),
                           b.height() / size.height(), box->hasSpaceAfter()};
    }
    return list;
}

QString PopplerDoc::text(int page) const
{
    if (!isOpen() || page < 0 || page >= m_doc->numPages()) return {};
    std::unique_ptr<Poppler::Page> p = m_doc->page(page);
    return p ? p->text(QRectF()) : QString();
}

QString PopplerDoc::textIn(int page, const QRectF &r) const
{
    if (!isOpen() || page < 0 || page >= m_doc->numPages()) return {};
    std::unique_ptr<Poppler::Page> p = m_doc->page(page);
    if (!p) return {};
    const QSizeF s = p->pageSizeF();
    const QRectF pts(r.x() * s.width(), r.y() * s.height(), r.width() * s.width(), r.height() * s.height());
    return p->text(pts.adjusted(-1, -1, 1, 1));
}

QCborArray PopplerDoc::links(int page) const
{
    QCborArray out;
    if (!isOpen() || page < 0 || page >= m_doc->numPages()) return out;
    std::unique_ptr<Poppler::Page> p = m_doc->page(page);
    if (!p) return out;
    for (const std::unique_ptr<Poppler::Link> &link : p->links()) {
        if (out.size() >= 10000) break;
        QCborMap m = rectMap(link->linkArea().normalized());
        if (link->linkType() == Poppler::Link::Goto) {
            auto *go = static_cast<Poppler::LinkGoto *>(link.get());
            if (go->isExternal()) continue;
            const Poppler::LinkDestination d = go->destination();
            m.insert(QLatin1String("kind"), QLatin1String("page"));
            m.insert(QLatin1String("page"), d.pageNumber() - 1);
            m.insert(QLatin1String("top"), d.isChangeTop() ? d.top() : 0.0);
        } else if (link->linkType() == Poppler::Link::Browse) {
            m.insert(QLatin1String("kind"), QLatin1String("url"));
            m.insert(QLatin1String("url"), static_cast<Poppler::LinkBrowse *>(link.get())->url().left(8000));
        } else continue;
        out << m;
    }
    return out;
}

QCborArray PopplerDoc::search(int from, int to, const QString &text, bool matchCase, bool wholeWords) const
{
    QCborArray out;
    if (!isOpen() || text.isEmpty()) return out;
    Poppler::Page::SearchFlags flags = Poppler::Page::IgnoreDiacritics;
    if (!matchCase) flags |= Poppler::Page::IgnoreCase;
    if (wholeWords) flags |= Poppler::Page::WholeWords;
    for (int i = qMax(0, from); i <= to && i < m_doc->numPages(); ++i) {
        std::unique_ptr<Poppler::Page> p = m_doc->page(i);
        if (!p) continue;
        const QSizeF size = p->pageSizeF();
        if (size.isEmpty()) continue;
        for (const QRectF &r : p->search(text, flags)) {
            if (out.size() >= 20000) return out;
            out << QCborArray{i, r.x() / size.width(), r.y() / size.height(), r.width() / size.width(), r.height() / size.height()};
        }
    }
    return out;
}

QCborArray PopplerDoc::textless() const
{
    QCborArray out;
    for (int i = 0; i < pageCount(); ++i)
        if (std::unique_ptr<Poppler::Page> p = m_doc->page(i); p && p->text(QRectF()).trimmed().isEmpty()) out << i;
    return out;
}

// ---- annotations ------------------------------------------------------------------------

std::unique_ptr<Poppler::Annotation> PopplerDoc::findAnnot(Poppler::Page *page, const QString &id) const
{
    if (!page) return nullptr;
    for (std::unique_ptr<Poppler::Annotation> &a : page->annotations())
        if (a->uniqueName() == id) return std::move(a);
    return nullptr;
}

// What Zirah Reader needs of one annotation. It adds the label and the date as
// people read them itself.
QCborMap PopplerDoc::specOf(Poppler::Annotation *a, int page) const
{
    QCborMap m = rectMap(a->boundary().normalized());
    m.insert(QLatin1String("id"), a->uniqueName().left(200));
    m.insert(QLatin1String("page"), page);
    const Poppler::Annotation::Style style = a->style();
    m.insert(QLatin1String("color"), hex(style.color()));
    m.insert(QLatin1String("opacity"), style.opacity());
    m.insert(QLatin1String("width"), style.width());
    m.insert(QLatin1String("contents"), a->contents().left(100000));
    m.insert(QLatin1String("author"), a->author().left(500));
    const QDateTime when = a->modificationDate().isValid() ? a->modificationDate() : a->creationDate();
    if (when.isValid()) m.insert(QLatin1String("date"), when.toMSecsSinceEpoch());
    QString type = QStringLiteral("other");
    switch (a->subType()) {
    case Poppler::Annotation::AInk: {
        type = QStringLiteral("ink");
        QCborArray paths;
        for (const QVector<QPointF> &path : static_cast<Poppler::InkAnnotation *>(a)->inkPaths()) paths << flatFrom(path);
        m.insert(QLatin1String("paths"), paths);
        break;
    }
    case Poppler::Annotation::AGeom:
        type = a->uniqueName().startsWith(kRedactPrefix) ? QStringLiteral("redact")
             : (static_cast<Poppler::GeomAnnotation *>(a)->geomType() == Poppler::GeomAnnotation::InscribedCircle ? QStringLiteral("oval")
                                                                                                                     : QStringLiteral("rect"));
        break;
    case Poppler::Annotation::ALine: {
        auto *line = static_cast<Poppler::LineAnnotation *>(a);
        const bool arrow = line->lineEndStyle() != Poppler::LineAnnotation::None || line->lineStartStyle() != Poppler::LineAnnotation::None;
        type = line->lineType() == Poppler::LineAnnotation::StraightLine ? (arrow ? QStringLiteral("arrow") : QStringLiteral("line"))
                                                                         : QStringLiteral("other");
        m.insert(QLatin1String("points"), flatFrom(line->linePoints()));
        break;
    }
    case Poppler::Annotation::AHighlight: {
        auto *h = static_cast<Poppler::HighlightAnnotation *>(a);
        switch (h->highlightType()) {
        case Poppler::HighlightAnnotation::Highlight: type = QStringLiteral("highlight"); break;
        case Poppler::HighlightAnnotation::Underline: type = QStringLiteral("underline"); break;
        case Poppler::HighlightAnnotation::StrikeOut: type = QStringLiteral("strike"); break;
        case Poppler::HighlightAnnotation::Squiggly: type = QStringLiteral("squiggly"); break;
        }
        QCborArray quads;
        for (const Poppler::HighlightAnnotation::Quad &q : h->highlightQuads())
            quads << rectMap(boundsOf({q.points[0], q.points[1], q.points[2], q.points[3]}));
        m.insert(QLatin1String("quads"), quads);
        break;
    }
    case Poppler::Annotation::AText: {
        auto *t = static_cast<Poppler::TextAnnotation *>(a);
        type = t->textType() == Poppler::TextAnnotation::Linked ? QStringLiteral("note") : QStringLiteral("text");
        if (type == QLatin1String("text")) {
            m.insert(QLatin1String("color"), hex(t->textColor()).isEmpty() ? QStringLiteral("#000000") : hex(t->textColor()));
            m.insert(QLatin1String("fontSize"), t->textFont().pointSizeF() > 0 ? t->textFont().pointSizeF() : 12.0);
        }
        break;
    }
    case Poppler::Annotation::AStamp: type = QStringLiteral("stamp"); break;
    default: break;
    }
    m.insert(QLatin1String("type"), type);
    return m;
}

QCborArray PopplerDoc::annotations(int page) const
{
    QCborArray list;
    if (!isOpen() || page < 0 || page >= m_doc->numPages()) return list;
    std::unique_ptr<Poppler::Page> p = m_doc->page(page);
    if (!p) return list;
    for (const std::unique_ptr<Poppler::Annotation> &a : p->annotations()) {
        if (a->subType() == Poppler::Annotation::ALink || a->subType() == Poppler::Annotation::AWidget) continue;
        if (a->flags() & Poppler::Annotation::Hidden) continue;
        if (list.size() >= 5000) break;
        list << specOf(a.get(), page);
    }
    return list;
}

std::unique_ptr<Poppler::Annotation> PopplerDoc::create(const QVariantMap &spec, const QImage &stamp) const
{
    const QString type = spec.value("type").toString();
    std::unique_ptr<Poppler::Annotation> a;
    if (type == "ink") a = std::make_unique<Poppler::InkAnnotation>();
    else if (type == "rect" || type == "oval" || type == "redact") {
        auto g = std::make_unique<Poppler::GeomAnnotation>();
        g->setGeomType(type == "oval" ? Poppler::GeomAnnotation::InscribedCircle : Poppler::GeomAnnotation::InscribedSquare);
        a = std::move(g);
    } else if (type == "line" || type == "arrow") {
        auto l = std::make_unique<Poppler::LineAnnotation>(Poppler::LineAnnotation::StraightLine);
        if (type == "arrow") l->setLineEndStyle(Poppler::LineAnnotation::OpenArrow);
        a = std::move(l);
    } else if (type == "highlight" || type == "underline" || type == "strike" || type == "squiggly") {
        auto h = std::make_unique<Poppler::HighlightAnnotation>();
        h->setHighlightType(type == "underline" ? Poppler::HighlightAnnotation::Underline
                          : type == "strike"  ? Poppler::HighlightAnnotation::StrikeOut
                          : type == "squiggly" ? Poppler::HighlightAnnotation::Squiggly
                                              : Poppler::HighlightAnnotation::Highlight);
        a = std::move(h);
    } else if (type == "note") {
        auto t = std::make_unique<Poppler::TextAnnotation>(Poppler::TextAnnotation::Linked);
        t->setTextIcon(QStringLiteral("Comment"));
        a = std::move(t);
    } else if (type == "text") {
        a = std::make_unique<Poppler::TextAnnotation>(Poppler::TextAnnotation::InPlace);
    } else if (type == "stamp") {
        auto s = std::make_unique<Poppler::StampAnnotation>();
        if (!stamp.isNull()) s->setStampCustomImage(stamp);
        a = std::move(s);
    }
    if (!a) return nullptr;
    a->setUniqueName(spec.value("id").toString());
    a->setAuthor(spec.value("author").toString());
    a->setCreationDate(QDateTime::currentDateTime());
    a->setModificationDate(QDateTime::currentDateTime());
    applySpec(a.get(), spec);
    return a;
}

void PopplerDoc::applySpec(Poppler::Annotation *a, const QVariantMap &spec) const
{
    const QString type = spec.value("type").toString();
    a->setBoundary(rectFrom(spec));
    if (type == "ink") {
        QList<QVector<QPointF>> paths;
        for (const QVariant &p : spec.value("paths").toList()) paths << pointsFrom(p.toList());
        static_cast<Poppler::InkAnnotation *>(a)->setInkPaths(paths);
    } else if (type == "line" || type == "arrow") {
        static_cast<Poppler::LineAnnotation *>(a)->setLinePoints(pointsFrom(spec.value("points").toList()));
    } else if (type == "highlight" || type == "underline" || type == "strike" || type == "squiggly") {
        QList<Poppler::HighlightAnnotation::Quad> quads;
        for (const QVariant &v : spec.value("quads").toList()) {
            const QRectF r = rectFrom(v.toMap());
            Poppler::HighlightAnnotation::Quad q;
            // Clockwise, as poppler-qt wants them (it swaps them into PDF order itself)
            q.points[0] = r.topLeft();
            q.points[1] = r.topRight();
            q.points[2] = r.bottomRight();
            q.points[3] = r.bottomLeft();
            q.capStart = q.capEnd = false;
            q.feather = 0;
            quads << q;
        }
        static_cast<Poppler::HighlightAnnotation *>(a)->setHighlightQuads(quads);
    }

    Poppler::Annotation::Style style = a->style();
    const QColor color(spec.value("color").toString());
    if (type == "text") {
        auto *t = static_cast<Poppler::TextAnnotation *>(a);
        QFont font(QStringLiteral("Helvetica"));
        font.setPointSizeF(spec.value("fontSize", 12).toReal() > 0 ? spec.value("fontSize", 12).toReal() : 12);
        t->setTextFont(font);
        t->setTextColor(color.isValid() ? color : QColor(Qt::black));
        style.setColor(QColor(Qt::transparent));
        style.setWidth(0);
    } else if (type == "redact") {
        style.setColor(QColor("#DC2626"));
        style.setWidth(1.5);
    } else {
        if (color.isValid()) style.setColor(color);
        if (spec.contains("width")) style.setWidth(qBound(0.25, spec.value("width").toReal(), 24.0));
    }
    if (spec.contains("opacity")) style.setOpacity(qBound(0.05, spec.value("opacity").toReal(), 1.0));
    a->setStyle(style);
    if (spec.contains("contents")) a->setContents(spec.value("contents").toString());
    a->setModificationDate(QDateTime::currentDateTime());
}

bool PopplerDoc::addAnnotation(int page, const QVariantMap &spec, const QImage &stamp)
{
    if (!isOpen() || page < 0 || page >= m_doc->numPages()) return false;
    std::unique_ptr<Poppler::Page> p = m_doc->page(page);
    std::unique_ptr<Poppler::Annotation> a = create(spec, stamp);
    if (!p || !a) return false;
    p->addAnnotation(a.get());
    return true;
}

bool PopplerDoc::changeAnnotation(int page, const QString &id, const QVariantMap &spec)
{
    if (!isOpen() || page < 0 || page >= m_doc->numPages()) return false;
    std::unique_ptr<Poppler::Page> p = m_doc->page(page);
    std::unique_ptr<Poppler::Annotation> a = findAnnot(p.get(), id);
    if (!a) return false;
    applySpec(a.get(), spec);
    return true;
}

bool PopplerDoc::removeAnnotation(int page, const QString &id)
{
    if (!isOpen() || page < 0 || page >= m_doc->numPages()) return false;
    std::unique_ptr<Poppler::Page> p = m_doc->page(page);
    std::unique_ptr<Poppler::Annotation> a = findAnnot(p.get(), id);
    if (!a) return false;
    p->removeAnnotation(a.release());   // Poppler deletes it
    return true;
}

// ---- forms ----------------------------------------------------------------------------------

QCborArray PopplerDoc::formFields(int page) const
{
    QCborArray out;
    if (!isOpen() || page < 0 || page >= m_doc->numPages()) return out;
    std::unique_ptr<Poppler::Page> p = m_doc->page(page);
    if (!p) return out;
    for (const std::unique_ptr<Poppler::FormField> &f : p->formFields()) {
        if (!f->isVisible()) continue;
        if (out.size() >= 5000) break;
        QCborMap m = rectMap(f->rect().normalized());
        m.insert(QLatin1String("id"), f->id());
        m.insert(QLatin1String("name"), (f->uiName().isEmpty() ? f->name() : f->uiName()).left(500));
        m.insert(QLatin1String("readOnly"), f->isReadOnly());
        switch (f->type()) {
        case Poppler::FormField::FormButton: {
            auto *b = static_cast<Poppler::FormFieldButton *>(f.get());
            if (b->buttonType() == Poppler::FormFieldButton::Push) continue;
            m.insert(QLatin1String("kind"), b->buttonType() == Poppler::FormFieldButton::Radio ? QLatin1String("radio") : QLatin1String("check"));
            m.insert(QLatin1String("checked"), b->state());
            break;
        }
        case Poppler::FormField::FormText: {
            auto *t = static_cast<Poppler::FormFieldText *>(f.get());
            if (t->textType() == Poppler::FormFieldText::FileSelect) continue;
            m.insert(QLatin1String("kind"), QLatin1String("text"));
            m.insert(QLatin1String("value"), t->text().left(100000));
            m.insert(QLatin1String("multiline"), t->textType() == Poppler::FormFieldText::Multiline);
            m.insert(QLatin1String("password"), t->isPassword());
            m.insert(QLatin1String("maxLength"), t->maximumLength());
            m.insert(QLatin1String("fontSize"), t->getFontSize());
            break;
        }
        case Poppler::FormField::FormChoice: {
            auto *c = static_cast<Poppler::FormFieldChoice *>(f.get());
            m.insert(QLatin1String("kind"), QLatin1String("choice"));
            QCborArray choices;
            for (const QString &choice : c->choices().mid(0, 5000)) choices << choice.left(1000);
            m.insert(QLatin1String("choices"), choices);
            const QList<int> cur = c->currentChoices();
            m.insert(QLatin1String("current"), cur.isEmpty() ? -1 : cur.first());
            m.insert(QLatin1String("value"), (c->isEditable() && !c->editChoice().isEmpty() ? c->editChoice()
                                              : (cur.isEmpty() ? QString() : c->choices().value(cur.first()))).left(100000));
            break;
        }
        case Poppler::FormField::FormSignature:
            m.insert(QLatin1String("kind"), QLatin1String("signature"));
            break;
        }
        out << m;
    }
    return out;
}

QCborValue PopplerDoc::setField(int page, int fieldId, const QCborValue &value)
{
    if (!isOpen() || page < 0 || page >= m_doc->numPages()) return QCborValue();
    std::unique_ptr<Poppler::Page> p = m_doc->page(page);
    if (!p) return QCborValue();
    for (const std::unique_ptr<Poppler::FormField> &f : p->formFields()) {
        if (f->id() != fieldId || f->isReadOnly()) continue;
        if (f->type() == Poppler::FormField::FormText) {
            auto *t = static_cast<Poppler::FormFieldText *>(f.get());
            const QString before = t->text();
            if (before != value.toString()) t->setText(value.toString());
            return before;
        }
        if (f->type() == Poppler::FormField::FormButton) {
            auto *b = static_cast<Poppler::FormFieldButton *>(f.get());
            const bool before = b->state();
            if (before != value.toBool()) b->setState(value.toBool());
            return before;
        }
        if (f->type() == Poppler::FormField::FormChoice) {
            auto *c = static_cast<Poppler::FormFieldChoice *>(f.get());
            const int before = c->currentChoices().value(0, -1);
            const int now = int(value.toInteger(-1));
            if (before != now) c->setCurrentChoices(now >= 0 ? QList<int>{now} : QList<int>{});
            return before;
        }
        return QCborValue();
    }
    return QCborValue();
}

// ---- saving -----------------------------------------------------------------------------------

// Free-text boxes get their drawn appearance when Poppler draws them; draw
// changed pages (tiny) so that appearance is in the file.
void PopplerDoc::drawAppearances(const QList<int> &pages)
{
    if (!isOpen()) return;
    for (int page : pages)
        if (page >= 0 && page < m_doc->numPages())
            if (std::unique_ptr<Poppler::Page> p = m_doc->page(page)) p->renderToImage(4, 4);
}

QByteArray PopplerDoc::bytes() const
{
    if (!isOpen()) return {};
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    std::unique_ptr<Poppler::PDFConverter> conv = m_doc->pdfConverter();
    conv->setOutputDevice(&buffer);
    conv->setPDFOptions(Poppler::PDFConverter::WithChanges);
    if (!conv->convert()) return {};
    return buffer.data();
}

QByteArray PopplerDoc::redacted(QString *code, QString *detail, int *failedPage)
{
    QMap<int, qpdfops::PagePicture> pictures;
    if (!isOpen()) {
        *code = QStringLiteral("no-document");
        return {};
    }
    for (int i = 0; i < m_doc->numPages(); ++i) {
        std::unique_ptr<Poppler::Page> p = m_doc->page(i);
        if (!p) continue;
        std::vector<std::unique_ptr<Poppler::Annotation>> all = p->annotations();
        QList<Poppler::Annotation *> marks;
        for (const std::unique_ptr<Poppler::Annotation> &a : all)
            if (a->uniqueName().startsWith(kRedactPrefix)) marks << a.get();
        if (marks.isEmpty()) continue;
        QList<QRectF> boxes;
        for (Poppler::Annotation *m : marks) {
            boxes << m->boundary().normalized();
            m->setFlags(m->flags() | Poppler::Annotation::Hidden);
        }
        // Everything else on the page (text, pictures, comments, fields) is drawn in.
        const double dpi = redactionDpi(p->pageSizeF());
        QImage image = p->renderToImage(dpi, dpi);
        for (Poppler::Annotation *m : marks) m->setFlags(m->flags() & ~Poppler::Annotation::Flags(Poppler::Annotation::Hidden));
        if (image.isNull()) {
            *code = QStringLiteral("page-failed");
            *failedPage = i;
            return {};
        }
        image = image.convertToFormat(QImage::Format_RGB888);
        QPainter painter(&image);
        for (const QRectF &b : boxes)
            painter.fillRect(QRectF(b.x() * image.width() - 1, b.y() * image.height() - 1, b.width() * image.width() + 2,
                                    b.height() * image.height() + 2), Qt::black);
        painter.end();
        pictures.insert(i, qpdfops::pagePicture(image, p->pageSizeF()));
    }
    if (pictures.isEmpty()) {
        *code = QStringLiteral("nothing-marked");
        return {};
    }
    const qpdfops::Result r = qpdfops::replaceWithImages(bytes(), m_password, pictures);
    if (!r.ok()) {
        *code = r.code;
        *detail = r.detail;
    }
    return r.bytes;
}

// ---- tests ----------------------------------------------------------------------------------------

QString PopplerDoc::describe() const
{
    if (!m_doc) return QStringLiteral("not a PDF\n");
    if (m_doc->isLocked()) return QStringLiteral("encrypted: yes (locked, needs a password)\n");
    QString out;
    QTextStream s(&out);
    Poppler::Document *doc = m_doc.get();
    s << "pages: " << doc->numPages() << "\n";
    s << "encrypted: " << (doc->isEncrypted() ? "yes" : "no") << "\n";
    s << "title: " << doc->title() << " | author: " << doc->author() << " | producer: " << doc->producer() << "\n";
    s << "forms: " << (doc->formType() != Poppler::Document::NoForm ? "yes" : "no") << "\n";
    for (int i = 0; i < doc->numPages(); ++i) {
        std::unique_ptr<Poppler::Page> p = doc->page(i);
        if (!p) continue;
        const QSizeF size = p->pageSizeF();
        s << "page " << i + 1 << ": " << size.width() << "x" << size.height();
        QStringList kinds;
        for (const std::unique_ptr<Poppler::Annotation> &a : p->annotations()) kinds << QString::number(int(a->subType())) + (a->contents().isEmpty() ? QString() : "(" + a->contents().left(30) + ")");
        s << " annots[" << kinds.join(", ") << "]";
        QStringList fields;
        for (const std::unique_ptr<Poppler::FormField> &f : p->formFields()) {
            QString v;
            if (f->type() == Poppler::FormField::FormText) v = static_cast<Poppler::FormFieldText *>(f.get())->text();
            else if (f->type() == Poppler::FormField::FormButton) v = static_cast<Poppler::FormFieldButton *>(f.get())->state() ? "on" : "off";
            else if (f->type() == Poppler::FormField::FormChoice) v = QString::number(static_cast<Poppler::FormFieldChoice *>(f.get())->currentChoices().value(0, -1));
            fields << f->name() + "=" + v;
        }
        if (!fields.isEmpty()) s << " fields[" << fields.join(", ") << "]";
        s << " text: " << p->text(QRectF()).simplified().left(100) << "\n";
        if (out.size() > 1 << 20) break;
    }
    return out;
}
