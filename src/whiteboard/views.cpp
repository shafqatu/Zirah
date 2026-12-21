#include "views.h"
#include "parts.h"
#include <QJsonDocument>
#include <QJsonValue>

#include "mermaidboard.h"

#include "roughpen.h"
#include "sketch.h"

#include <QQuickWindow>

#include <QCursor>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <cmath>

namespace Wb
{
// ---- thumbnails -------------------------------------------------------------------------

BoardThumb::BoardThumb(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    connect(this, &BoardThumb::changed, this, [this] { polish(); update(); });
}

void BoardThumb::setBoard(Board *b)
{
    if (m_board == b) return;
    if (m_board) disconnect(m_board, nullptr, this, nullptr);
    m_board = b;
    m_drawn = 0;
    if (m_board)
        connect(m_board, &Board::changed, this, [this] {
            // A page's thumbnail, beside others: drawn again only when that page changed
            if (m_page != Board::kHere && !m_frameId && m_only.isEmpty() && m_template.isEmpty() && m_mermaid.isEmpty()) {
                const quint64 stamp = m_board->pageStamp(m_page);
                if (stamp == m_drawn) return;
                m_drawn = stamp;
            }
            update();
        });
    emit changed();
}

void BoardThumb::setTemplateName(const QString &name)
{
    if (m_template == name) return;
    m_template = name;
    delete m_own;
    m_own = nullptr;
    emit changed();
}

void BoardThumb::setMermaid(const QString &text)
{
    if (m_mermaid == text) return;
    m_mermaid = text;
    emit changed();
}

// The thumbnail's own board, made before the frame and on the app's thread:
// with a GPU paint() runs on Qt's render thread, where a Board can't be our child
void BoardThumb::updatePolish()
{
    if (!m_mermaid.isEmpty()) {
        // Drawn again when the text, the style or the type changes
        const QString key = m_mermaid + QChar(0) + (m_sketchy ? "s" : "n") + m_handFont + m_normalFont;
        if (!m_own || m_ownKey != key) {
            delete m_own;
            m_own = new Board(this);
            m_ownKey = key;
            Mermaid::Options o;
            o.hand = m_sketchy;
            o.handFont = m_handFont;
            o.normalFont = m_normalFont;
            DiagramStyle st;
            st.sketchy = m_sketchy;
            st.rough = m_sketchy ? 1 : 0;
            st.hand = m_sketchy;
            placeDiagram(*m_own, m_mermaid, Mermaid::parse(m_mermaid.left(200000), o), QPointF(), st);
        }
    } else if (!m_item.isEmpty()) {
        const QString key = m_item + QChar(0) + (m_sketchy ? "s" : "n") + (m_hand ? "h" : "t") + m_ink.name()
                            + QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(m_itemSettings)).toJson(QJsonDocument::Compact));
        if (!m_own || m_ownKey != key) {
            delete m_own;
            m_own = new Board(this);
            m_ownKey = key;
            Parts::Item it;
            if (const Parts::Item *known = Parts::item(m_item)) it = *known;
            else it = Parts::quick(m_item);
            for (auto i = m_itemSettings.begin(); i != m_itemSettings.end(); ++i) it.settings.insert(i.key(), QJsonValue::fromVariant(i.value()));
            Element style;
            style.sketchy = m_sketchy;
            style.hand = m_hand;
            style.stroke = m_ink;
            style.width = 2;
            if (!it.id.isEmpty()) {
                Element e = Parts::make(it, QPointF(), style);
                e.seed = 400 + quint32(qHash(m_item) % 97);
                m_own->add(e);
            }
        }
    } else if (!m_template.isEmpty()) {
        // Drawn again when the style or the type changes
        const QString key = m_template + QChar(0) + (m_sketchy ? "s" : "n") + (m_hand ? "h" : "t");
        if (!m_own || m_ownKey != key) {
            delete m_own;
            m_own = new Board(this);
            m_ownKey = key;
            Element style;
            style.sketchy = m_sketchy;
            style.hand = m_hand;
            m_own->applyTemplate(m_template, style);
        }
    }
}

void BoardThumb::paint(QPainter *p)
{
    p->setRenderHint(QPainter::Antialiasing);
    const QRectF room = QRectF(0, 0, width(), height()).adjusted(m_padding, m_padding, -m_padding, -m_padding);
    if (m_paper) p->fillRect(QRectF(0, 0, width(), height()), Renderer::paperColour(m_dark));
    // A library shape
    if (!m_symbol.isEmpty()) {
        QPainterPath path;
        Rough::symbol(path, m_symbol, room, 400 + quint32(qHash(m_symbol) % 97), m_sketchy ? 0.6 : 0);
        p->setPen(QPen(m_ink, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(path);
        return;
    }
    const Board *board = !m_mermaid.isEmpty() || !m_template.isEmpty() || !m_item.isEmpty() ? m_own : m_board.data();
    if (!board) return;
    Look look;
    look.darkPaper = m_dark;
    look.normalFont = m_normalFont;
    look.handFont = m_handFont;
    QRectF area;
    if (m_frameId) {
        const Element *f = board->find(m_frameId);
        if (!f) return;
        area = f->box;
        look.frameChrome = false;
        look.hidden.insert(m_frameId);
        look.page = board->pageOf(*f);
    } else {
        QSet<int> only;
        for (const QVariant &v : m_only) only.insert(v.toInt());
        look.only = only;
        look.page = m_page;
        area = board->contentBounds(only, m_page);
    }
    if (area.isNull() || area.isEmpty()) return;
    qreal z = std::min(room.width() / area.width(), room.height() / area.height());
    if (m_maxScale > 0) z = std::min(z, m_maxScale);
    p->save();
    p->setClipRect(room.adjusted(-m_padding, -m_padding, m_padding, m_padding));
    p->translate(room.center());
    p->scale(z, z);
    p->translate(-area.center());
    if (m_frameId) p->setClipRect(area);
    look.zoom = z;
    m_renderer.paint(p, *board, look);
    p->restore();
}

// ---- presenting -----------------------------------------------------------------------------

namespace
{
// A see-through pointer picture: Qt 6.8 on Wayfire (cursor-shape-v1) shows
// the arrow for Qt::BlankCursor, but honours a picture
QCursor invisiblePointer()
{
    QPixmap empty(16, 16);
    empty.fill(Qt::transparent);
    return QCursor(empty, 0, 0);
}
}


PresentView::PresentView(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    setOpaquePainting(true);
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    setCursor(invisiblePointer());   // the laser is the pointer
    m_clock.start();
    m_fade.setInterval(16);
    connect(&m_fade, &QTimer::timeout, this, [this] {
        const qint64 now = m_clock.elapsed();
        while (!m_trail.isEmpty() && now - m_trail.first().ms > 700) m_trail.removeFirst();
        if (m_trail.isEmpty()) m_fade.stop();
        update();
    });
}

PresentView::~PresentView()
{
    hidePointer(false);
}

// The whole app's pointer, over the slide (not over the bar)
void PresentView::hidePointer(bool hide)
{
    if (hide == m_pointerHidden) return;
    m_pointerHidden = hide;
    if (!hide) {
        QGuiApplication::restoreOverrideCursor();
        return;
    }
    QGuiApplication::setOverrideCursor(invisiblePointer());
    m_reapplied = 0;
    m_reapplyClock.start();
}

// A window just opened under the pointer may not have its pointer focus yet,
// and the compositor then ignores the change: it's set again a few times
// while the pointer first moves
void PresentView::reapplyPointer()
{
    if (!m_pointerHidden || m_reapplied >= 6 || m_reapplyClock.elapsed() < 150) return;
    ++m_reapplied;
    m_reapplyClock.restart();
    QGuiApplication::changeOverrideCursor(QCursor(Qt::ArrowCursor));
    QGuiApplication::changeOverrideCursor(invisiblePointer());
}

void PresentView::setBoard(Board *b)
{
    if (m_board == b) return;
    m_board = b;
    m_renderer.clear();
    emit boardChanged();
    emit slideChanged();
    update();
}

int PresentView::slideCount() const
{
    if (!m_board) return 0;
    return int(m_board->presentation().size());
}

Board::Slide PresentView::current() const
{
    if (!m_board) return {};
    const QList<Board::Slide> all = m_board->presentation();
    return all.value(std::clamp(m_slide, 0, int(all.size()) - 1));
}

int PresentView::slidePage() const
{
    return current().page;
}

void PresentView::setSlide(int s)
{
    s = std::clamp(s, 0, std::max(0, slideCount() - 1));
    if (s == m_slide) return;
    m_slide = s;
    m_ink.clear();
    m_trail.clear();
    emit slideChanged();
    update();
}

QString PresentView::slideName() const
{
    if (!m_board) return {};
    const Board::Slide s = current();
    if (const Element *f = m_board->find(s.frame)) return f->name;
    return m_board->pageCount() > 1 ? m_board->pageName(s.page) : m_board->name();
}

void PresentView::setMode(const QString &m)
{
    if (m_mode == m) return;
    m_mode = m;
    m_showDot = false;
    setCursor(m == "pen" ? QCursor(Qt::CrossCursor) : invisiblePointer());
    if (m == "pen") hidePointer(false);
    emit modeChanged();
    update();
}

void PresentView::clearInk()
{
    m_ink.clear();
    update();
}

QRectF PresentView::slideArea() const
{
    if (!m_board) return {};
    const Board::Slide s = current();
    if (s.frame) {
        const Element *f = m_board->find(s.frame);
        return f ? f->box : QRectF();
    }
    const QRectF r = m_board->contentBounds({}, s.page);
    return r.isNull() ? QRectF(0, 0, 320, 200) : r.adjusted(-24, -24, 24, 24);
}

QTransform PresentView::toScreen() const
{
    const QRectF a = slideArea();
    QTransform t;
    if (a.isEmpty()) return t;
    const QRectF room = QRectF(0, 0, width(), height()).adjusted(width() * 0.04, height() * 0.05, -width() * 0.04, -height() * 0.1);
    const qreal z = std::min(room.width() / a.width(), room.height() / a.height());
    t.translate(room.center().x(), room.center().y());
    t.scale(z, z);
    t.translate(-a.center().x(), -a.center().y());
    return t;
}

void PresentView::paint(QPainter *p)
{
    if (!m_board) {
        p->fillRect(QRectF(0, 0, width(), height()), Renderer::paperColour(m_dark));
        return;
    }
    p->setRenderHint(QPainter::Antialiasing);
    const QTransform t = toScreen();
    const QRectF a = slideArea();
    // The slide itself is drawn once, then reused while the laser and pen move over it
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1;
    const QString key = QStringLiteral("%1/%2/%3x%4/%5/%6/%7").arg(m_slide).arg(m_board->revision()).arg(width()).arg(height())
                            .arg(m_dark).arg(m_normalFont).arg(dpr);
    if (key != m_cacheKey) {
        m_cacheKey = key;
        m_slideCache = QImage(QSize(int(std::ceil(width() * dpr)), int(std::ceil(height() * dpr))), QImage::Format_ARGB32_Premultiplied);
        m_slideCache.setDevicePixelRatio(dpr);
        m_slideCache.fill(Renderer::paperColour(m_dark));
        QPainter c(&m_slideCache);
        c.setRenderHint(QPainter::Antialiasing);
        Look look;
        look.darkPaper = m_dark;
        look.normalFont = m_normalFont;
        look.handFont = m_handFont;
        look.frameChrome = false;
        look.zoom = t.m11();
        look.visible = a;
        look.page = slidePage();
        c.setTransform(t, true);
        c.setClipRect(a);
        m_renderer.paint(&c, *m_board, look);
    }
    p->drawImage(QPointF(0, 0), m_slideCache);
    p->save();
    p->setTransform(t, true);
    p->setClipRect(a);
    // The presenter's pen
    QPen pen(m_laser, 3.5 / std::max(0.1, t.m11()), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p->setPen(pen);
    p->setBrush(Qt::NoBrush);
    for (const QList<QPointF> &line : m_ink) p->drawPath(ZirahDraw::Sketch::smoothPath(line));
    p->restore();
    // The laser's trail, fading behind it
    const qint64 now = m_clock.elapsed();
    for (int i = 0; i + 1 < m_trail.size(); ++i) {
        const qreal age = std::clamp((now - m_trail[i + 1].ms) / 700.0, 0.0, 1.0);
        const qreal u = 1 - age;
        QColor c = m_laser;
        c.setAlphaF(float(std::pow(u, 1.6) * 0.9));
        p->setPen(QPen(c, 2 + 5 * u, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(m_trail[i].at, m_trail[i + 1].at);
    }
    if (m_showDot && m_mode == "laser") {
        QColor halo = m_laser;
        halo.setAlphaF(0.25f);
        p->setPen(Qt::NoPen);
        p->setBrush(halo);
        p->drawEllipse(m_dot, 16, 16);
        p->setBrush(m_laser);
        p->drawEllipse(m_dot, 7, 7);
    }
}

void PresentView::pointAt(QPointF screen)
{
    bool ok = false;
    const QPointF b = toScreen().inverted(&ok).map(screen);
    if (ok) emit pointerMoved(b.x(), b.y());
}

void PresentView::addTrail(QPointF at)
{
    pointAt(at);
    m_dot = at;
    m_showDot = true;
    m_trail << TrailPoint{at, m_clock.elapsed()};
    if (m_trail.size() > 200) m_trail.removeFirst();
    if (!m_fade.isActive()) m_fade.start();
    update();
}

void PresentView::hoverMoveEvent(QHoverEvent *e)
{
    const bool overBar = m_barArea.contains(e->position());
    hidePointer(m_mode == "laser" && !overBar);
    reapplyPointer();
    if (m_mode == "laser" && !overBar) {
        addTrail(e->position());
        return;
    }
    pointAt(e->position());
    if (m_showDot) {
        m_showDot = false;   // the real pointer is back over the bar
        update();
    }
}

void PresentView::hoverLeaveEvent(QHoverEvent *)
{
    emit pointerLeft();
    hidePointer(false);
    m_showDot = false;
    update();
}

void PresentView::mousePressEvent(QMouseEvent *e)
{
    if (m_mode == "pen") {
        bool ok = false;
        const QTransform inv = toScreen().inverted(&ok);
        if (!ok) return;
        m_ink << QList<QPointF>{inv.map(e->position())};
        m_inking = true;
        update();
    } else {
        addTrail(e->position());
    }
    e->accept();
}

void PresentView::mouseMoveEvent(QMouseEvent *e)
{
    if (m_mode == "pen" && m_inking && !m_ink.isEmpty()) {
        bool ok = false;
        const QTransform inv = toScreen().inverted(&ok);
        if (ok) m_ink.last() << inv.map(e->position());
        update();
    } else if (m_mode == "laser") {
        addTrail(e->position());
    } else {
        pointAt(e->position());
    }
}

void PresentView::mouseReleaseEvent(QMouseEvent *)
{
    m_inking = false;
}
}
