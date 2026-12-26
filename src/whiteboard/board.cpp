#include "board.h"
#include "parts.h"
#include "mermaidboard.h"
#include "oldnames.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <utility>

namespace Wb
{
namespace
{
constexpr int kUndoLimit = 200;
constexpr qint64 kMaxBoardFile = 512LL * 1024 * 1024;
constexpr int kMaxPictureSide = 4096;
constexpr int kScreenSide = 2048;

QString cleanName(QString name)
{
    name.replace(QLatin1Char('/'), QLatin1Char('-'));
    name.replace(QChar(0), QLatin1Char(' '));
    name = name.simplified();
    while (name.startsWith(QLatin1Char('.'))) name.remove(0, 1);
    if (name.size() > 120) name.truncate(120);
    return name;
}
}

Board::Board(QObject *parent) : QObject(parent)
{
    m_seedState = QRandomGenerator::global()->generate();
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(1200);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { save(); });
    m_name = tr("Untitled board");
}

Board::~Board()
{
    if (m_autoSave && m_dirty) save();
}

bool Board::isBoardFormat(const QString &format)
{
    return format == pngKey() || format == QLatin1String(OldNames::kBoardFormat);
}

QString Board::boardsFolder()
{
    QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (docs.isEmpty()) docs = QDir::homePath() + QStringLiteral("/Documents");
    return docs + QStringLiteral("/Boards");
}

QString Board::uniquePath(const QString &folder, const QString &name, const QString &ext)
{
    const QString base = cleanName(name).isEmpty() ? tr("Untitled board") : cleanName(name);
    QString path = folder + QLatin1Char('/') + base + QLatin1Char('.') + ext;
    for (int n = 2; QFileInfo::exists(path) && n < 10000; ++n)
        path = folder + QLatin1Char('/') + base + QStringLiteral(" %1.").arg(n) + ext;
    return path;
}

// ---- elements ------------------------------------------------------------------

void Board::reindex() const
{
    m_index.clear();
    m_pageIds.clear();
    m_pageKeys.clear();
    QList<const Element *> pages;
    for (int i = 0; i < m_elements.size(); ++i) {
        const Element &e = m_elements[i];
        m_index.insert(e.id, i);
        // Two Page elements for one number (two people made the first page at once): the first counts
        if (e.type == Type::Page && !m_pageIds.contains(e.page)) {
            m_pageIds.insert(e.page, e.id);
            pages << &e;
        }
    }
    std::stable_sort(pages.begin(), pages.end(), [](const Element *a, const Element *b) { return a->order < b->order; });
    for (const Element *e : pages) m_pageKeys << e->page;
    if (m_pageKeys.isEmpty()) m_pageKeys << 0;
    m_indexStale = false;
}

int Board::indexOf(int id) const
{
    if (m_indexStale) reindex();
    return m_index.value(id, -1);
}

const Element *Board::find(int id) const
{
    const int i = indexOf(id);
    return i < 0 ? nullptr : &m_elements[i];
}

QList<int> Board::ids() const
{
    QList<int> out;
    for (const Element &e : m_elements) out << e.id;
    return out;
}

void Board::touched()
{
    m_dirty = true;
    m_stepChanged = true;
    ++m_revision;
    setSaveState(QStringLiteral("edited"));
    scheduleSave();
    // Told once per turn of the event loop, however many elements a drag changed
    if (!m_notifyPending) {
        m_notifyPending = true;
        QMetaObject::invokeMethod(this, [this] {
            m_notifyPending = false;
            emitChanged();
        }, Qt::QueuedConnection);
    }
}

void Board::begin()
{
    if (m_depth++ == 0) {
        m_before = m_elements;
        m_stepChanged = false;
    }
}

void Board::commit()
{
    if (m_depth == 0) return;
    if (--m_depth > 0) return;
    const QString key = m_mergeKey;
    m_mergeKey.clear();
    const QString label = m_stepLabel;
    m_stepLabel.clear();
    if (!m_stepChanged || m_readOnly) {
        if (m_stepChanged) {
            m_elements = m_before;
            m_indexStale = true;
            ++m_revision;
            emitChanged();
        }
        m_before.clear();
        emit stepEnded();
        return;
    }
    refresh();
    Step step = diff(m_before, m_elements);
    step.label = label;
    m_before.clear();
    // What it changed carries this step's stamp: undo knows its own by it
    const quint64 stamp = ++m_stamp;
    for (auto it = step.after.begin(); it != step.after.end(); ++it) {
        it->stamp = stamp;
        m_elements[indexOf(it.key())].stamp = stamp;
    }
    const bool merge = !key.isEmpty() && key == m_lastMergeKey && m_mergeClock.isValid() && m_mergeClock.elapsed() < 2500
                       && !m_undo.isEmpty() && m_redo.isEmpty();
    if (!step.isEmpty()) {
        if (merge) {
            Board::merge(m_undo.last(), step);
            if (!label.isEmpty()) m_undo.last().label = label;
        } else {
            m_undo << step;
            if (m_undo.size() > kUndoLimit) m_undo.removeFirst();
        }
    }
    m_lastMergeKey = key;
    m_mergeClock.restart();
    m_redo.clear();
    emit undoChanged();
    emitChanged();
    if (m_shared && !step.isEmpty()) emit stepped(changeOf(step));
    emit stepEnded();
}

void Board::cancel()
{
    if (m_depth == 0) return;
    m_depth = 0;
    m_mergeKey.clear();
    m_stepLabel.clear();
    if (m_stepChanged) {
        m_elements = m_before;
        m_indexStale = true;
        ++m_revision;
        emitChanged();
    }
    m_before.clear();
    emit stepEnded();
}

int Board::add(Element e, int index)
{
    const bool own = m_depth == 0;
    if (own) begin();
    e.id = m_nextId++;
    if (e.seed <= 1) e.seed = newSeed();
    e.rev = ++m_rev;
    if (!isBoxType(e.type)) fitBoxToPoints(e);
    // On the page shown here; a new page stands for its own id
    if (e.type != Type::Page) e.page = m_page;
    else if (e.page < 0) e.page = e.id;
    if (index < 0 || index > m_elements.size()) m_elements << e;
    else m_elements.insert(index, e);
    m_indexStale = true;
    touched();
    if (own) commit();
    return e.id;
}

Element *Board::edit(int id)
{
    const int i = indexOf(id);
    if (i < 0) return nullptr;
    Element &e = m_elements[i];
    e.rev = ++m_rev;
    if (e.type == Type::Page) m_indexStale = true;   // its place may change
    touched();
    return &e;
}

void Board::remove(const QList<int> &ids)
{
    if (ids.isEmpty()) return;
    const bool own = m_depth == 0;
    if (own) begin();
    const QSet<int> gone(ids.begin(), ids.end());
    const auto before = m_elements.size();
    m_elements.removeIf([&](const Element &e) { return gone.contains(e.id); });
    if (m_elements.size() != before) {
        m_indexStale = true;
        touched();
    }
    if (own) commit();
}

void Board::setElements(const QList<Element> &list)
{
    m_elements = list;
    m_indexStale = true;
    for (Element &e : m_elements) {
        m_nextId = std::max(m_nextId, e.id + 1);
        m_nextGroup = std::max(m_nextGroup, e.group + 1);
        e.rev = ++m_rev;
    }
    touched();
}

namespace
{
QList<Element> takeOut(QList<Element> &list, const QSet<int> &ids)
{
    QList<Element> out;
    for (int i = 0; i < list.size();) {
        if (ids.contains(list[i].id)) out << list.takeAt(i);
        else ++i;
    }
    return out;
}
}

void Board::toFront(const QList<int> &ids)
{
    const QList<Element> moved = takeOut(m_elements, QSet<int>(ids.begin(), ids.end()));
    if (moved.isEmpty()) return;
    m_elements << moved;
    m_indexStale = true;
    touched();
}

void Board::toBack(const QList<int> &ids)
{
    QList<Element> moved = takeOut(m_elements, QSet<int>(ids.begin(), ids.end()));
    if (moved.isEmpty()) return;
    // Frames stay under everything else
    int at = 0;
    for (const Element &e : moved)
        if (e.type == Type::Frame) m_elements.insert(at++, e);
    for (const Element &e : moved)
        if (e.type != Type::Frame) {
            while (at < m_elements.size() && m_elements[at].type == Type::Frame) ++at;
            m_elements.insert(at++, e);
        }
    m_indexStale = true;
    touched();
}

void Board::forward(const QList<int> &ids)
{
    const QSet<int> sel(ids.begin(), ids.end());
    bool any = false;
    for (int i = m_elements.size() - 2; i >= 0; --i)
        if (sel.contains(m_elements[i].id) && !sel.contains(m_elements[i + 1].id)) {
            m_elements.swapItemsAt(i, i + 1);
            any = true;
        }
    if (!any) return;
    m_indexStale = true;
    touched();
}

void Board::backward(const QList<int> &ids)
{
    const QSet<int> sel(ids.begin(), ids.end());
    bool any = false;
    for (int i = 1; i < m_elements.size(); ++i)
        if (sel.contains(m_elements[i].id) && !sel.contains(m_elements[i - 1].id)) {
            m_elements.swapItemsAt(i, i - 1);
            any = true;
        }
    if (!any) return;
    m_indexStale = true;
    touched();
}

void Board::refresh()
{
    if (m_indexStale) reindex();
    for (int i = 0; i < m_elements.size(); ++i) {
        Element &e = m_elements[i];
        if (e.parent && (e.parent == e.id || !m_index.contains(e.parent))) {
            e.parent = 0;
            e.rev = ++m_rev;
        }
        if (!isLinear(e.type) || e.points.size() < 2) continue;
        bool moved = false;
        auto follow = [&](Bind &b, QPointF &point, QPointF &normal) {
            if (!b.id) {
                if (!normal.isNull()) { normal = QPointF(); moved = true; }
                return;
            }
            const int t = m_index.value(b.id, -1);
            if (t < 0 || t == i || !canBind(m_elements[t].type)) {
                b = Bind();
                normal = QPointF();
                moved = true;
                return;
            }
            const Element &target = m_elements[t];
            // A file that only named the shape: the spot is where the end is now, from here on
            if (!b.placed()) {
                b.at = spotNear(target, point);
                moved = true;
            }
            const QPointF n = anchorNormal(target, b.at);
            const QPointF p = anchorPoint(target, b.at) + n * joinGap(target, b.at, e);
            if ((p - point).manhattanLength() > 0.01 || n != normal) {
                point = p;
                normal = n;
                moved = true;
            }
        };
        follow(e.start, e.points.first(), e.startNormal);
        follow(e.end, e.points.last(), e.endNormal);
        if (moved) {
            e.rev = ++m_rev;
            fitBoxToPoints(e);
        }
    }
    // A file, a paste or someone sharing the board can join ideas in a loop (a's
    // parent b, b's parent a): laying the mind map out went round it until the
    // stack ran out and Whiteboard crashed (subtreeHeight). The link that closes
    // a loop comes loose, as one to an idea that's gone does (25 Dec 2026)
    // (ids are one each: fromJson drops a second, a change replaces in place)
    QList<char> upward(m_elements.size(), 0);   // 1: on the way up being walked; 2: its way up ends
    QList<int> path;
    for (int i = 0; i < m_elements.size(); ++i) {
        path.clear();
        for (int at = i; at >= 0 && !upward[at];) {
            upward[at] = 1;
            path << at;
            const int up = m_elements[at].parent ? m_index.value(m_elements[at].parent, -1) : -1;
            if (up >= 0 && upward[up] == 1) {
                m_elements[at].parent = 0;
                m_elements[at].rev = ++m_rev;
                break;
            }
            at = up;
        }
        for (int k : std::as_const(path)) upward[k] = 2;
    }
    refreshJumps();
}

// Wire jumps: a line or arrow with jumps on hops over every line and arrow
// under it (earlier in the list, on its page) that it crosses
namespace
{
// Whether the segment a-b passes through r (Liang-Barsky)
bool crosses(QPointF a, QPointF b, const QRectF &r)
{
    qreal t0 = 0, t1 = 1;
    const qreal dx = b.x() - a.x(), dy = b.y() - a.y();
    const qreal p[4] = {-dx, dx, -dy, dy};
    const qreal q[4] = {a.x() - r.left(), r.right() - a.x(), a.y() - r.top(), r.bottom() - a.y()};
    for (int k = 0; k < 4; ++k) {
        if (std::abs(p[k]) < 1e-9) {
            if (q[k] < 0) return false;
            continue;
        }
        const qreal t = q[k] / p[k];
        if (p[k] < 0) t0 = std::max(t0, t);
        else t1 = std::min(t1, t);
        if (t0 > t1) return false;
    }
    return true;
}

int hitsOf(const QList<QPointF> &path, const QList<QRectF> &in)
{
    int n = 0;
    for (const QRectF &r : in)
        for (int k = 1; k < path.size(); ++k)
            if (crosses(path[k - 1], path[k], r)) { ++n; break; }
    return n;
}

qreal segmentGap(QPointF p, QPointF a, QPointF b, qreal *along = nullptr)
{
    const QPointF ab = b - a;
    const qreal l2 = ab.x() * ab.x() + ab.y() * ab.y();
    const qreal t = l2 < 1e-9 ? 0 : std::clamp(((p.x() - a.x()) * ab.x() + (p.y() - a.y()) * ab.y()) / l2, 0.0, 1.0);
    if (along) *along = t;
    const QPointF q = a + t * ab;
    return std::hypot(p.x() - q.x(), p.y() - q.y());
}
}

// Worked out from the elements around them, never saved: right-angle wires'
// courses clear of the shapes in their way, where lines hop over others, and
// junction dots where a wire's end meets another wire part way along (or two
// wires share a pin)
void Board::refreshJumps()
{
    // ---- right-angle wires: the middle run moved clear of shapes in the way ----
    QList<int> shapesAt;
    bool wires = false;
    for (int i = 0; i < m_elements.size(); ++i) {
        const Element &e = m_elements[i];
        if (isLinear(e.type) && e.elbow && e.bend == 0 && e.points.size() >= 2) wires = true;
        // (a picture isn't a step to go round: wires keep their course while one passes over them)
        else if (isBoxType(e.type) && e.type != Type::Frame && e.type != Type::Mermaid && e.type != Type::Text && e.type != Type::Page
                 && e.type != Type::Picture)
            shapesAt << i;
    }
    if (wires) {
        for (Element &e : m_elements) {
            if (!isLinear(e.type) || !e.elbow || e.bend != 0 || e.points.size() < 2) continue;
            qreal best = -1, bestAt = 0;
            char bestAxis = 0;
            if (!e.extra.contains(QStringLiteral("mid"))) {
                const int page = pageOf(e);
                const QPointF a = e.points.first(), z = e.points.last();
                QList<QRectF> inWay;
                for (int k : shapesAt) {
                    const Element &s = m_elements[k];
                    if (s.id == e.start.id || s.id == e.end.id || pageOf(s) != page) continue;
                    const QRectF r = bounds(s).adjusted(2, 2, -2, -2);
                    if (r.width() <= 0 || r.height() <= 0 || r.contains(a) || r.contains(z)) continue;   // (one it runs inside)
                    inWay << r;
                }
                if (!inWay.isEmpty()) {
                    // The shortest course that's clear: the middle run moved, or a way round
                    // (over, under, left or right of everything it would cross)
                    auto cost = [&](const Element &t) {
                        const QList<QPointF> path = linearPath(t, 24);
                        qreal length = 0, turnsBack = 0;
                        for (int k = 1; k < path.size(); ++k) {
                            length += std::hypot(path[k].x() - path[k - 1].x(), path[k].y() - path[k - 1].y());
                            if (k >= 2) {
                                const QPointF u = path[k - 1] - path[k - 2], v = path[k] - path[k - 1];
                                if (u.x() * v.x() + u.y() * v.y() < 0) turnsBack += 1;
                            }
                        }
                        return hitsOf(path, inWay) * 100000.0 + length + turnsBack * 400 + path.size() * 8;
                    };
                    Element trial = e;
                    trial.autoMid = 0.5;
                    trial.autoAxis = 0;
                    const qreal plain = cost(trial);
                    if (plain >= 100000) {
                        qreal bestCost = plain;
                        auto tryIt = [&](qreal mid, char axis, qreal at) {
                            trial.autoMid = mid;
                            trial.autoAxis = axis;
                            trial.autoAt = at;
                            const qreal c = cost(trial);
                            if (c < bestCost) {
                                bestCost = c;
                                best = mid;
                                bestAxis = axis;
                                bestAt = at;
                            }
                        };
                        for (qreal m : {0.3, 0.7, 0.15, 0.85, 0.0, 1.0}) tryIt(m, 0, 0);
                        // (from the course it would take midway, not the one it has now)
                        Element midway = e;
                        midway.autoMid = 0.5;
                        midway.autoAxis = 0;
                        const QList<QPointF> straight = linearPath(midway, 24);
                        QRectF all;
                        for (const QRectF &r : inWay)
                            if (hitsOf(straight, {r})) all = all.isNull() ? r : all.united(r);
                        if (!all.isNull()) {
                            const qreal gap = 18;
                            tryIt(0.5, 'y', all.top() - gap);
                            tryIt(0.5, 'y', all.bottom() + gap);
                            tryIt(0.5, 'x', all.left() - gap);
                            tryIt(0.5, 'x', all.right() + gap);
                        }
                    }
                }
            }
            if (best == 0.5 && bestAxis == 0) best = -1;
            if (best != e.autoMid || bestAxis != e.autoAxis || (bestAxis && bestAt != e.autoAt)) {
                e.autoMid = best;
                e.autoAxis = bestAxis;
                e.autoAt = bestAt;
                e.rev = ++m_rev;
            }
        }
    }

    bool any = wires;
    for (const Element &e : m_elements) any = any || (e.jumps && isLinear(e.type)) || !e.hops.isEmpty() || !e.dots.isEmpty();
    if (!any) return;
    QList<QList<QPointF>> paths(m_elements.size());
    QList<QRectF> reach(m_elements.size());
    QList<int> pageAt(m_elements.size());
    for (int i = 0; i < m_elements.size(); ++i) {
        const Element &e = m_elements[i];
        if (!isLinear(e.type) || e.points.size() < 2) continue;
        paths[i] = linearPath(e, 24);
        reach[i] = QPolygonF(paths[i]).boundingRect().adjusted(-3, -3, 3, 3);
        pageAt[i] = pageOf(e);
    }
    // Wires sharing a pin: a dot there, on the first of them
    QHash<QString, int> onPin;
    for (int i = 0; i < m_elements.size(); ++i) {
        const Element &e = m_elements[i];
        if (paths[i].isEmpty()) continue;
        for (const Bind *bd : {&e.start, &e.end}) {
            if (!bd->id) continue;
            const Element *t = find(bd->id);
            if (!t || !isPin(*t, bd->at)) continue;
            const QString key = QStringLiteral("%1:%2,%3").arg(bd->id).arg(bd->at.x(), 0, 'f', 3).arg(bd->at.y(), 0, 'f', 3);
            onPin[key] += 1;
        }
    }
    QSet<QString> dotted;
    for (int i = 0; i < m_elements.size(); ++i) {
        Element &e = m_elements[i];
        QList<QPointF> spans;
        if (e.jumps && !paths[i].isEmpty()) {
            QList<QList<QPointF>> under;
            for (int j = 0; j < i; ++j)
                if (!paths[j].isEmpty() && pageAt[j] == pageAt[i] && reach[j].intersects(reach[i])) under << paths[j];
            spans = hopSpans(e, paths[i], under);
        }
        if (spans != e.hops) {
            e.hops = spans;
            e.rev = ++m_rev;
        }
        QList<QPointF> dots;
        if (!paths[i].isEmpty()) {
            const QList<QPointF> &mine = paths[i];
            for (int end = 0; end < 2; ++end) {
                const QPointF p = end ? mine.last() : mine.first();
                const Bind &bd = end ? e.end : e.start;
                if (bd.id) {
                    const Element *t = find(bd.id);
                    const QString key = QStringLiteral("%1:%2,%3").arg(bd.id).arg(bd.at.x(), 0, 'f', 3).arg(bd.at.y(), 0, 'f', 3);
                    if (t && onPin.value(key) >= 2 && !dotted.contains(key)) {
                        dotted.insert(key);
                        dots << p;
                    }
                    continue;
                }
                // An end on another wire, part way along it (a T)
                for (int j = 0; j < m_elements.size(); ++j) {
                    if (j == i || paths[j].isEmpty() || pageAt[j] != pageAt[i] || !reach[j].contains(p)) continue;
                    const Element &o = m_elements[j];
                    if (!e.elbow && !o.elbow) continue;
                    const QList<QPointF> &theirs = paths[j];
                    if (std::hypot(p.x() - theirs.first().x(), p.y() - theirs.first().y()) < 4
                        || std::hypot(p.x() - theirs.last().x(), p.y() - theirs.last().y()) < 4)
                        continue;
                    bool on = false;
                    for (int k = 1; k < theirs.size() && !on; ++k) on = segmentGap(p, theirs[k - 1], theirs[k]) < 2.5;
                    if (on) {
                        dots << p;
                        break;
                    }
                }
            }
        }
        if (dots != e.dots) {
            e.dots = dots;
            e.rev = ++m_rev;
        }
    }
}

int Board::newGroupId() { return m_nextGroup++; }

quint32 Board::newSeed()
{
    // xorshift: any spread of numbers will do, kept clear of 0 and 1
    m_seedState ^= m_seedState << 13;
    m_seedState ^= m_seedState >> 17;
    m_seedState ^= m_seedState << 5;
    return (m_seedState % 2000000) + 2;
}

// ---- pictures --------------------------------------------------------------------

QString Board::addPicture(const QByteArray &bytes)
{
    QByteArray data = bytes;
    QBuffer buffer(&data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    const QByteArray format = reader.format();
    const QSize size = reader.size();
    if (!reader.canRead() || format.isEmpty()) return {};
    // Keep the file's own bytes when they're a common picture of sensible size
    const bool keep = (format == "png" || format == "jpeg" || format == "jpg" || format == "webp" || format == "gif")
                   && size.isValid() && std::max(size.width(), size.height()) <= kMaxPictureSide
                   && data.size() <= 16 * 1024 * 1024 && format != "gif";
    if (!keep) {
        reader.setAutoTransform(true);
        QImage image = reader.read();
        if (image.isNull()) return {};
        return addImage(image);
    }
    const QString id = QStringLiteral("p") + QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex().left(16));
    if (!m_pictures.contains(id)) {
        Picture p;
        p.data = data;
        p.mime = format == "png" ? "image/png" : format == "webp" ? "image/webp" : "image/jpeg";
        p.size = size;
        // Pictures turned by their camera: read it the way it shows
        buffer.seek(0);
        QImageReader again(&buffer);
        again.setAutoTransform(true);
        if (again.transformation() & QImageIOHandler::TransformationRotate90) p.size.transpose();
        m_pictures.insert(id, p);
    }
    return id;
}

QString Board::addImage(const QImage &source)
{
    if (source.isNull()) return {};
    QImage image = source;
    if (std::max(image.width(), image.height()) > kMaxPictureSide)
        image = image.scaled(kMaxPictureSide, kMaxPictureSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    const bool photo = !image.hasAlphaChannel() && image.width() * image.height() > 1500 * 1000;
    image.save(&buffer, photo ? "JPEG" : "PNG", photo ? 90 : -1);
    buffer.close();
    const QString id = QStringLiteral("p") + QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex().left(16));
    if (!m_pictures.contains(id)) {
        Picture p;
        p.data = data;
        p.mime = photo ? "image/jpeg" : "image/png";
        p.size = image.size();
        p.image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        m_pictures.insert(id, p);
    }
    return id;
}

const Board::Picture *Board::picture(const QString &id) const
{
    auto it = m_pictures.constFind(id);
    return it == m_pictures.constEnd() ? nullptr : &it.value();
}

QImage Board::pictureImage(const QString &id) const
{
    const Picture *p = picture(id);
    if (!p) return {};
    if (p->image.isNull()) {
        QByteArray data = p->data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer);
        reader.setAutoTransform(true);
        p->image = reader.read().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }
    return p->image;
}

QImage Board::screenImage(const QString &id) const
{
    const Picture *p = picture(id);
    if (!p) return {};
    if (p->screen.isNull()) {
        const QImage full = pictureImage(id);
        p->screen = std::max(full.width(), full.height()) > kScreenSide
            ? full.scaled(kScreenSide, kScreenSide, Qt::KeepAspectRatio, Qt::SmoothTransformation) : full;
    }
    return p->screen;
}

QSize Board::pictureSize(const QString &id) const
{
    const Picture *p = picture(id);
    return p ? p->size : QSize();
}

void Board::dropUnusedPictures()
{
    // Pictures stay while undo might bring them back; a fresh load starts clean
    QSet<QString> used;
    for (const Element &e : m_elements)
        if (!e.picture.isEmpty()) used.insert(e.picture);
    for (const QList<Step> *stack : {&m_undo, &m_redo})
        for (const Step &step : *stack)
            for (const QHash<int, Element> *side : {&step.before, &step.after})
                for (const Element &e : *side)
                    if (!e.picture.isEmpty()) used.insert(e.picture);
    for (auto it = m_pictures.begin(); it != m_pictures.end();) {
        if (used.contains(it.key())) ++it;
        else it = m_pictures.erase(it);
    }
}

// ---- undo -------------------------------------------------------------------------

void Board::undo()
{
    if (m_depth || m_readOnly) return;
    m_lastMergeKey.clear();
    // While shared, a step others have since changed all of is passed over
    while (!m_undo.isEmpty()) {
        const Step taken = m_undo.takeLast();
        Step done = revert(taken);
        done.label = taken.label;
        if (done.isEmpty() && m_shared) continue;
        m_redo << done;
        afterRevert(done);
        return;
    }
    emit undoChanged();
}

void Board::redo()
{
    if (m_depth || m_readOnly) return;
    m_lastMergeKey.clear();
    while (!m_redo.isEmpty()) {
        const Step taken = m_redo.takeLast();
        Step done = revert(taken);
        done.label = taken.label;
        if (done.isEmpty() && m_shared) continue;
        m_undo << done;
        afterRevert(done);
        return;
    }
    emit undoChanged();
}

void Board::afterRevert(const Step &done)
{
    refresh();
    m_dirty = true;
    ++m_revision;
    setSaveState(QStringLiteral("edited"));
    scheduleSave();
    emit undoChanged();
    emitChanged();
    // Undone (or redone) on another page: that page is shown, to see it happen
    bool here = false;
    int other = INT_MIN;
    auto note = [&](const Element &e) {
        if (e.type == Type::Page || !hasPage(e.page)) return;   // pages, and what went with one
        const int p = e.page;
        if (p == m_page) here = true;
        else other = p;
    };
    for (const Element &e : done.after) note(e);
    for (auto it = done.before.cbegin(); it != done.before.cend(); ++it)
        if (!done.after.contains(it.key())) note(*it);
    if (!here && other != INT_MIN) setPage(other);
    emit loaded();
    if (m_shared && !done.isEmpty()) emit stepped(changeOf(done));
}

namespace
{
// The order once a step is played back: just as it was, when nothing else
// happened since. Otherwise what others did stays: the step's own order comes
// back only if the step changed it, and whatever has no place yet goes just
// above what it sat on, in `target` (the order wanted) or else `now`.
QList<int> settle(const QList<int> &now, const QList<int> &left, const QList<int> &target, const QSet<int> &exists)
{
    auto kept = [&](const QList<int> &list, const QSet<int> &in) {
        QList<int> out;
        for (int id : list)
            if (in.contains(id)) out << id;
        return out;
    };
    QList<int> base;
    if (now == left) {
        base = kept(target, exists);
    } else {
        const QSet<int> wasLeft(left.begin(), left.end());
        QSet<int> both;
        for (int id : target)
            if (wasLeft.contains(id)) both.insert(id);
        base = kept(left, both) != kept(target, both) ? kept(target, exists) : kept(now, exists);
    }
    QSet<int> placed(base.begin(), base.end());
    for (const QList<int> *ref : {&target, &now})
        for (int i = 0; i < ref->size(); ++i) {
            const int id = ref->at(i);
            if (placed.contains(id) || !exists.contains(id)) continue;
            int at = 0;
            for (int j = i - 1; j >= 0; --j)
                if (const int k = int(base.indexOf(ref->at(j))); k >= 0) {
                    at = k + 1;
                    break;
                }
            base.insert(at, id);
            placed.insert(id);
        }
    return base;
}
}

Board::Step Board::diff(const QList<Element> &from, const QList<Element> &to) const
{
    Step s;
    QHash<int, int> at;
    at.reserve(from.size());
    for (int i = 0; i < from.size(); ++i) {
        at.insert(from[i].id, i);
        s.orderBefore << from[i].id;
    }
    QSet<int> seen;
    for (const Element &e : to) {
        s.orderAfter << e.id;
        seen.insert(e.id);
        const int i = at.value(e.id, -1);
        if (i < 0) {
            s.after.insert(e.id, e);
        } else if (from[i].rev != e.rev) {
            s.before.insert(e.id, from[i]);
            s.after.insert(e.id, e);
        }
    }
    for (const Element &e : from)
        if (!seen.contains(e.id)) s.before.insert(e.id, e);
    return s;
}

// Two steps as one (typing in the Mermaid editor): the first's before, the second's after
void Board::merge(Step &into, const Step &next)
{
    QSet<int> ids;
    for (auto it = next.before.cbegin(); it != next.before.cend(); ++it) ids.insert(it.key());
    for (auto it = next.after.cbegin(); it != next.after.cend(); ++it) ids.insert(it.key());
    for (int id : ids) {
        const bool had = into.before.contains(id) || into.after.contains(id);
        if (!had && next.before.contains(id)) into.before.insert(id, next.before.value(id));
        if (next.after.contains(id)) into.after.insert(id, next.after.value(id));
        else into.after.remove(id);
    }
    into.orderAfter = next.orderAfter;
}

// Undo (and redo, which undoes an undo): each element the step touched goes
// back to how it was, if it is still as the step left it; one that someone
// else has changed since stays as they made it. Returns what it did, as a step.
Board::Step Board::revert(const Step &step)
{
    Step done;
    done.orderBefore = ids();
    const quint64 stamp = ++m_stamp;
    QList<int> touchedIds = step.before.keys();
    for (auto it = step.after.cbegin(); it != step.after.cend(); ++it)
        if (!step.before.contains(it.key())) touchedIds << it.key();
    for (int id : touchedIds) {
        const Element *now = find(id);
        const auto left = step.after.constFind(id);
        const bool still = left != step.after.cend() ? (now && now->stamp == left->stamp) : !now;
        if (!still) continue;
        if (now) done.before.insert(id, *now);
        const auto was = step.before.constFind(id);
        if (was != step.before.cend()) {
            Element e = *was;
            e.rev = ++m_rev;
            e.stamp = stamp;
            if (now) {
                m_elements[indexOf(id)] = e;
            } else {
                m_elements << e;
                m_indexStale = true;
            }
            done.after.insert(id, e);
        } else {
            m_elements.removeAt(indexOf(id));
            m_indexStale = true;
        }
    }
    QSet<int> exists;
    for (const Element &e : m_elements) exists.insert(e.id);
    reorder(settle(done.orderBefore, step.orderAfter, step.orderBefore, exists));
    done.orderAfter = ids();
    return done;
}

void Board::reorder(const QList<int> &order)
{
    QHash<int, Element> byId;
    for (const Element &e : m_elements) byId.insert(e.id, e);
    QList<Element> out;
    out.reserve(m_elements.size());
    for (int id : order)
        if (auto it = byId.find(id); it != byId.end()) {
            out << *it;
            byId.erase(it);
        }
    for (const Element &e : m_elements)
        if (byId.contains(e.id)) out << e;
    m_elements = out;
    m_indexStale = true;
}

// ---- sharing ---------------------------------------------------------------------

void Board::setShared(bool on)
{
    m_shared = on;
    m_sharedPictures.clear();
    if (on)
        for (auto it = m_pictures.cbegin(); it != m_pictures.cend(); ++it) m_sharedPictures.insert(it.key());
}

void Board::setNextIds(int id, int group)
{
    m_nextId = id;
    m_nextGroup = group;
}

void Board::setNextIdsAfterAll()
{
    int id = 0, group = 0;
    for (const Element &e : m_elements) {
        id = std::max(id, e.id);
        group = std::max(group, e.group);
    }
    m_nextId = std::max(m_nextId, id + 1);
    m_nextGroup = std::max(m_nextGroup, group + 1);
}

void Board::setGuest(bool on, bool keep)
{
    if (on && !m_guest) {
        m_autoSaveBeforeGuest = m_autoSave;
        m_autoSave = false;
        m_saveTimer.stop();
    } else if (!on && m_guest) {
        m_autoSave = m_autoSaveBeforeGuest;
    }
    m_guest = on;
    m_guestKeep = on && keep;
}

void Board::setReadOnly(bool on)
{
    if (m_readOnly == on) return;
    m_readOnly = on;
    emit undoChanged();
    emit readOnlyChanged();
}

QJsonObject Board::changeOf(const Step &step)
{
    QJsonArray set, remove;
    QJsonObject stamps, pictures;
    QList<int> added;
    for (int id : step.orderAfter) {
        const auto it = step.after.constFind(id);
        if (it == step.after.cend()) continue;
        if (!step.before.contains(id)) added << id;
        set.append(Wb::toJson(*it));
        stamps.insert(QString::number(id), QString::number(it->stamp));
        if (!it->picture.isEmpty() && !m_sharedPictures.contains(it->picture))
            if (const Picture *p = picture(it->picture)) {
                pictures.insert(it->picture, QJsonObject{{"type", p->mime}, {"data", QString::fromLatin1(p->data.toBase64())}});
                m_sharedPictures.insert(it->picture);
            }
    }
    QSet<int> gone;
    for (auto it = step.before.cbegin(); it != step.before.cend(); ++it)
        if (!step.after.contains(it.key())) {
            remove.append(it.key());
            gone.insert(it.key());
        }
    QJsonObject c{{"set", set}, {"remove", remove}, {"stamps", stamps}};
    // The order when the step added, took away or moved something up or down:
    // the host sends its own on, so every board ends up stacked the same
    QList<int> plain;
    for (int id : step.orderBefore)
        if (!gone.contains(id)) plain << id;
    if (!added.isEmpty() || !gone.isEmpty() || plain != step.orderAfter) {
        QJsonArray order;
        for (int id : step.orderAfter) order.append(id);
        c.insert("order", order);
    }
    if (!pictures.isEmpty()) c.insert("pictures", pictures);
    return c;
}

void Board::putPicture(const QString &id, const QByteArray &data, const QString &mime)
{
    if (id.isEmpty() || m_pictures.contains(id)) return;
    Picture pic;
    pic.data = data;
    pic.mime = mime;
    QBuffer buffer(&pic.data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    reader.setAutoTransform(true);
    pic.size = reader.size();
    if (!pic.size.isValid()) return;
    if (reader.transformation() & QImageIOHandler::TransformationRotate90) pic.size.transpose();
    m_pictures.insert(id, pic);
}

void Board::applyChange(const QJsonObject &change, const QHash<int, quint64> &keep)
{
    const QJsonObject pics = change.value("pictures").toObject();
    for (auto it = pics.begin(); it != pics.end(); ++it) {
        const QJsonObject p = it.value().toObject();
        putPicture(it.key(), QByteArray::fromBase64(p.value("data").toString().toLatin1()), p.value("type").toString());
        m_sharedPictures.insert(it.key());
    }
    const QList<int> now = ids();
    const quint64 stamp = ++m_stamp;
    for (const QJsonValue &v : change.value("set").toArray()) {
        Element e;
        if (!Wb::fromJson(v.toObject(), &e) || e.id <= 0) continue;
        if (e.type == Type::Picture && !m_pictures.contains(e.picture)) continue;
        e.rev = ++m_rev;
        e.stamp = keep.value(e.id, stamp);
        if (const int i = indexOf(e.id); i >= 0) {
            m_elements[i] = e;
        } else {
            m_elements << e;
        }
        m_indexStale = true;   // a page may have come, gone or moved
    }
    QSet<int> remove;
    for (const QJsonValue &v : change.value("remove").toArray()) remove.insert(v.toInt());
    const auto count = m_elements.size();
    if (!remove.isEmpty()) {
        m_elements.removeIf([&](const Element &e) { return remove.contains(e.id); });
        m_indexStale = true;
    }
    if (change.contains("order")) {
        QList<int> order;
        for (const QJsonValue &v : change.value("order").toArray()) order << v.toInt();
        QSet<int> exists;
        for (const Element &e : m_elements) exists.insert(e.id);
        reorder(settle(now, now, order, exists));
    }
    refresh();
    touched();
    if (m_elements.size() < count) emit loaded();
}

void Board::dropLastUndo()
{
    if (m_undo.isEmpty()) return;
    m_undo.removeLast();
    emit undoChanged();
}

// ---- geometry ----------------------------------------------------------------------

QRectF Board::contentBounds(const QSet<int> &only, int page) const
{
    QRectF r;
    for (const Element &e : m_elements) {
        if (!only.isEmpty() ? !only.contains(e.id) : !onPage(e, page)) continue;
        r = r.isNull() ? bounds(e) : r.united(bounds(e));
    }
    return r;
}

QList<int> Board::frameContents(int frameId) const
{
    const Element *f = find(frameId);
    QList<int> out;
    if (!f || f->type != Type::Frame) return out;
    const int page = pageOf(*f);
    for (const Element &e : m_elements) {
        if (e.type == Type::Frame || pageOf(e) != page) continue;
        if (f->box.contains(e.box.center())) out << e.id;
    }
    return out;
}

QList<int> Board::slides() const
{
    QList<int> out;
    for (int key : pageKeys()) out << slidesOn(key);
    return out;
}

QList<int> Board::slidesOn(int page) const
{
    if (page == kHere) page = m_page;
    QList<const Element *> frames;
    for (const Element &e : m_elements)
        if (e.type == Type::Frame && pageOf(e) == page) frames << &e;
    std::stable_sort(frames.begin(), frames.end(), [](const Element *a, const Element *b) { return a->order < b->order; });
    QList<int> out;
    for (const Element *e : frames) out << e->id;
    return out;
}

QList<Board::Slide> Board::presentation() const
{
    QList<Slide> out;
    const QList<int> keys = pageKeys();
    for (int key : keys) {
        const QList<int> frames = slidesOn(key);
        for (int f : frames) out << Slide{key, f};
        if (frames.isEmpty() && (keys.size() == 1 || !contentBounds({}, key).isNull())) out << Slide{key, 0};
    }
    if (out.isEmpty()) out << Slide{keys.first(), 0};   // every page empty
    return out;
}

int Board::slideFor(int frame) const
{
    const QList<Slide> all = presentation();
    for (int i = 0; i < all.size(); ++i)
        if (frame && all[i].frame == frame) return i;
    for (int i = 0; i < all.size(); ++i)
        if (all[i].page == m_page) return i;
    return 0;
}

QVariantList Board::frames() const
{
    QVariantList out;
    const QList<int> all = slides();
    for (int id : slidesOn(m_page)) {
        const Element *e = find(id);
        out << QVariantMap{{"id", id}, {"name", e->name}, {"order", e->order}, {"number", int(all.indexOf(id)) + 1}};
    }
    return out;
}

// ---- pages ----------------------------------------------------------------------------

QList<int> Board::pageKeys() const
{
    if (m_indexStale) reindex();
    return m_pageKeys;
}

bool Board::hasPage(int key) const
{
    return pageKeys().contains(key);
}

int Board::pageOf(const Element &e) const
{
    if (e.type == Type::Page) return -1;
    if (m_indexStale) reindex();
    // On a page that isn't there (from a board before pages, or one someone just took away): the first
    if (m_pageIds.isEmpty()) return 0;
    return m_pageIds.contains(e.page) ? e.page : m_pageKeys.first();
}

bool Board::onPage(const Element &e, int key) const
{
    return pageOf(e) == (key == kHere ? m_page : key);
}

QList<int> Board::idsOn(int key) const
{
    QList<int> out;
    for (const Element &e : m_elements)
        if (onPage(e, key)) out << e.id;
    return out;
}

quint64 Board::pageStamp(int key) const
{
    quint64 stamp = 1469598103934665603ULL;
    for (const Element &e : m_elements)
        if (onPage(e, key)) stamp = (stamp ^ (e.rev * 2654435761ULL + quint64(e.id))) * 1099511628211ULL;
    return stamp;
}

QString Board::pageName(int key) const
{
    if (const Element *p = find(pageElement(key)); p && !p->name.isEmpty()) return p->name;
    const int i = int(m_pageKeys.indexOf(key));
    return tr("Page %1").arg(i < 0 ? 1 : i + 1);
}

QVariantList Board::pages() const
{
    const QList<int> keys = pageKeys();
    QHash<int, int> count;
    for (const Element &e : m_elements)
        if (e.type != Type::Page && !e.owner) ++count[pageOf(e)];   // a diagram counts once, not each of its shapes
    QVariantList out;
    for (int i = 0; i < keys.size(); ++i) {
        const Element *p = find(pageElement(keys[i]));
        out << QVariantMap{{"key", keys[i]}, {"name", pageName(keys[i])}, {"named", p && !p->name.isEmpty()},
                           {"number", i + 1}, {"count", count.value(keys[i])}};
    }
    return out;
}

void Board::setPage(int key)
{
    if (key == m_page || !hasPage(key)) return;
    m_page = key;
    m_pageAt = pageIndex();
    emit pageChanged();
    emit changed();
}

void Board::showPageAt(int index)
{
    const QList<int> keys = pageKeys();
    if (index >= 0 && index < keys.size()) setPage(keys[index]);
}

// The page shown went (someone took it away, or undid it): the one now in its place
void Board::checkPage()
{
    const QList<int> keys = pageKeys();
    if (keys.contains(m_page)) {
        m_pageAt = int(keys.indexOf(m_page));
        return;
    }
    m_pageAt = std::clamp(m_pageAt, 0, int(keys.size()) - 1);
    m_page = keys[m_pageAt];
    emit pageChanged();
}

void Board::emitChanged()
{
    checkPage();
    emit changed();
}

int Board::pageElement(int key) const
{
    if (m_indexStale) reindex();
    return m_pageIds.value(key, -1);
}

// A board with one page has no Page element; a second page needs one for the
// first. Inside a step. Returns the first page's number.
int Board::ensurePages()
{
    if (m_indexStale) reindex();
    if (!m_pageIds.isEmpty()) return m_pageKeys.first();
    Element p;
    p.type = Type::Page;
    p.page = 0;
    p.order = 1;
    add(p);
    return 0;
}

namespace
{
void putInOrder(Board &board, const QList<int> &keys, const QHash<int, int> ids)
{
    for (int i = 0; i < keys.size(); ++i)
        if (const Element *p = board.find(ids.value(keys[i], -1)); p && p->order != i + 1) board.edit(p->id)->order = i + 1;
}
}

int Board::addPage(int index)
{
    if (m_readOnly) return -1;
    const bool own = m_depth == 0;
    if (own) begin();
    ensurePages();
    QList<int> keys = pageKeys();
    if (index < 0 || index > keys.size()) index = int(keys.indexOf(m_page)) + 1;
    Element p;
    p.type = Type::Page;
    p.page = -1;
    const int key = find(add(p))->page;
    keys.insert(index, key);
    pageKeys();
    putInOrder(*this, keys, m_pageIds);   // a copy: edits make the index again
    if (own) commit();
    setPage(key);
    return key;
}

int Board::duplicatePage(int key)
{
    if (m_readOnly || !hasPage(key)) return -1;
    const QList<int> ids = idsOn(key);
    const Element *was = find(pageElement(key));
    const QString name = was ? was->name : QString();
    begin();
    const int copy = addPage(int(pageKeys().indexOf(key)) + 1);
    if (!name.isEmpty()) edit(pageElement(copy))->name = tr("%1 copy").arg(name).left(80);
    if (!ids.isEmpty()) paste(toJson(QSet<int>(ids.begin(), ids.end())), QPointF(), nullptr, true);
    commit();
    return copy;
}

bool Board::removePage(int key)
{
    const QList<int> keys = pageKeys();
    if (m_readOnly || keys.size() < 2 || !keys.contains(key)) return false;
    QList<int> gone = idsOn(key);
    gone << pageElement(key);
    if (key == m_page) m_pageAt = int(keys.indexOf(key));   // the next one, or the one before the last
    remove(gone);
    return true;
}

void Board::renamePage(int key, const QString &name)
{
    if (m_readOnly || !hasPage(key)) return;
    const QString n = name.simplified().left(80);
    const Element *p = find(pageElement(key));
    if (p ? p->name == n : n.isEmpty()) return;
    begin();
    ensurePages();
    edit(pageElement(key))->name = n;
    commit();
}

void Board::movePage(int key, int toIndex)
{
    QList<int> keys = pageKeys();
    const int from = int(keys.indexOf(key));
    if (m_readOnly || from < 0) return;
    toIndex = std::clamp(toIndex, 0, int(keys.size()) - 1);
    if (from == toIndex) return;
    keys.move(from, toIndex);
    begin();
    putInOrder(*this, keys, m_pageIds);
    commit();
}

QList<int> Board::children(int id) const
{
    QList<int> out;
    if (!id) return out;
    for (const Element &e : m_elements)
        if (e.parent == id && e.id != id) out << e.id;
    return out;
}

QList<int> Board::descendants(int id) const
{
    QList<int> out, queue = children(id);
    QSet<int> seen{id};
    while (!queue.isEmpty()) {
        const int c = queue.takeFirst();
        if (seen.contains(c)) continue;
        seen.insert(c);
        out << c;
        queue << children(c);
    }
    return out;
}

int Board::mindRoot(int id) const
{
    int at = id;
    for (int guard = 0; guard < 1000; ++guard) {
        const Element *e = find(at);
        if (!e || !e->parent || !find(e->parent)) return at;
        at = e->parent;
    }
    return id;
}

int Board::mindLevel(int id) const
{
    int level = 0, at = id;
    for (int guard = 0; guard < 1000; ++guard) {
        const Element *e = find(at);
        if (!e || !e->parent || !find(e->parent)) return level;
        at = e->parent;
        ++level;
    }
    return level;
}

namespace
{
constexpr qreal kSiblingGap = 18;
qreal sideGap(int level) { return level <= 1 ? 96 : 64; }
}

qreal Board::subtreeHeight(int id, int level) const
{
    const Element *e = find(id);
    if (!e) return 0;
    const QList<int> kids = children(id);
    qreal sum = 0;
    for (int k : kids) sum += subtreeHeight(k, level + 1);
    if (!kids.isEmpty()) sum += kSiblingGap * (kids.size() - 1);
    return std::max(e->box.height(), sum);
}

void Board::layoutSide(int id, bool right, qreal x, qreal centreY, int level)
{
    Element *e = edit(id);
    if (!e) return;
    QRectF b = e->box;
    if (right) b.moveLeft(x);
    else b.moveRight(x);
    b.moveTop(centreY - b.height() / 2);
    e->box = b;
    const QList<int> kids = children(id);
    qreal total = 0;
    for (int k : kids) total += subtreeHeight(k, level + 1);
    total += kSiblingGap * std::max<qsizetype>(0, kids.size() - 1);
    qreal y = centreY - total / 2;
    for (int k : kids) {
        const qreal h = subtreeHeight(k, level + 1);
        layoutSide(k, right, right ? b.right() + sideGap(level + 1) : b.left() - sideGap(level + 1), y + h / 2, level + 1);
        y += h + kSiblingGap;
    }
}

void Board::layoutMind(int anyId)
{
    const int rootId = mindRoot(anyId);
    const Element *root = find(rootId);
    if (!root) return;
    const QRectF rb = root->box;
    QList<int> left, right;
    for (int k : children(rootId)) {
        const Element *c = find(k);
        (c->box.center().x() < rb.center().x() ? left : right) << k;
    }
    // Each side stacked top to bottom in the order they were added (their place in the list)
    for (bool isRight : {true, false}) {
        const QList<int> &side = isRight ? right : left;
        qreal total = 0;
        for (int k : side) total += subtreeHeight(k, 1);
        total += kSiblingGap * 2 * std::max<qsizetype>(0, side.size() - 1);
        qreal y = rb.center().y() - total / 2;
        for (int k : side) {
            const qreal h = subtreeHeight(k, 1);
            layoutSide(k, isRight, isRight ? rb.right() + sideGap(1) : rb.left() - sideGap(1), y + h / 2, 1);
            y += h + kSiblingGap * 2;
        }
    }
}

QString Board::labelOf(int id) const
{
    const Element *e = find(id);
    if (!e) return {};
    if (e->type == Type::Frame && !e->name.isEmpty()) return e->name;
    QString words = e->text.section(QLatin1Char('\n'), 0, 0).simplified();
    if (words.size() > 32) words = words.left(30) + QStringLiteral("…");
    return words.isEmpty() ? typeLabel(e->type) : words;
}

// ---- the file --------------------------------------------------------------------------

QByteArray Board::toJson(const QSet<int> &only, bool compact) const
{
    QJsonArray list;
    QSet<QString> pictures;
    for (const Element &e : m_elements) {
        if (!only.isEmpty() && !only.contains(e.id)) continue;
        list.append(Wb::toJson(e));
        if (!e.picture.isEmpty()) pictures.insert(e.picture);
    }
    QJsonObject pics;
    for (const QString &id : pictures) {
        const Picture *p = picture(id);
        if (!p) continue;
        pics.insert(id, QJsonObject{{"type", p->mime}, {"data", QString::fromLatin1(p->data.toBase64())}});
    }
    QJsonObject root{{"app", "Zirah Whiteboard"}, {"name", m_name}, {"elements", list}, {"pictures", pics}};
    QVariantMap view = m_view;
    if (pageCount() > 1) view.insert("page", m_page);   // the page it was on
    if (only.isEmpty() && !view.isEmpty()) root.insert("view", QJsonObject::fromVariantMap(view));
    QByteArray json = QJsonDocument(root).toJson(compact ? QJsonDocument::Compact : QJsonDocument::Indented);
    // "format" first, so the file's type can be told from its first bytes
    // (QJsonObject sorts its keys). A board says the oldest Whiteboard that
    // shows all of it, and one older says some of it may not show:
    //   2  pages (before them, every page shows at once)
    //   3  parts (circuits, chips, waveforms) and right-angle wires
    bool newer = false;
    for (const Element &e : m_elements)
        if (e.elbow || (e.type == Type::Symbol && Parts::isPart(e.symbol))) {
            newer = true;
            break;
        }
    const QByteArray version = newer ? "3" : pageCount() > 1 ? "2" : "1";
    json.insert(1, compact ? "\"format\":\"zirah-board\",\"version\":" + version + ","
                           : "\n    \"format\": \"zirah-board\",\n    \"version\": " + version + ",");
    return json;
}

bool Board::fromJson(const QByteArray &json, QString *error)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (!doc.isObject()) {
        if (error) *error = tr("This isn't a board file (%1).").arg(pe.errorString());
        return false;
    }
    const QJsonObject root = doc.object();
    if (!isBoardFormat(root.value("format").toString())) {
        if (error) *error = tr("This isn't a Zirah board.");
        return false;
    }
    if (root.value("version").toInt(1) > kFileVersion && error)
        *error = tr("This board comes from a newer Whiteboard; some of it may not show.");
    QHash<QString, Picture> pictures;
    const QJsonObject pics = root.value("pictures").toObject();
    for (auto it = pics.begin(); it != pics.end(); ++it) {
        const QJsonObject p = it.value().toObject();
        Picture pic;
        pic.data = QByteArray::fromBase64(p.value("data").toString().toLatin1());
        pic.mime = p.value("type").toString();
        QBuffer buffer(&pic.data);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer);
        reader.setAutoTransform(true);
        pic.size = reader.size();
        if (!pic.size.isValid()) continue;
        if (reader.transformation() & QImageIOHandler::TransformationRotate90) pic.size.transpose();
        pictures.insert(it.key(), pic);
    }
    QList<Element> list;
    QSet<int> seen;
    int maxId = 0, maxGroup = 0;
    for (const QJsonValue &v : root.value("elements").toArray()) {
        Element e;
        if (!Wb::fromJson(v.toObject(), &e) || seen.contains(e.id)) continue;
        if (e.type == Type::Picture && !pictures.contains(e.picture)) continue;
        seen.insert(e.id);
        e.rev = ++m_rev;
        maxId = std::max(maxId, e.id);
        maxGroup = std::max(maxGroup, e.group);
        list << e;
    }
    m_elements = list;
    m_pictures = pictures;
    m_indexStale = true;
    m_nextId = maxId + 1;
    m_nextGroup = maxGroup + 1;
    m_undo.clear();
    m_redo.clear();
    m_depth = 0;
    m_view = root.value("view").toObject().toVariantMap();
    // The page it was on when saved, or the first
    const int page = m_view.take("page").toInt();
    const int wasPage = m_page;
    m_page = hasPage(page) ? page : pageKeys().first();
    m_pageAt = pageIndex();
    if (m_page != wasPage) emit pageChanged();
    const QString name = cleanName(root.value("name").toString());
    if (!name.isEmpty()) m_name = name;
    refresh();
    ++m_revision;
    emit undoChanged();
    emitChanged();
    emit loaded();
    return true;
}

QList<int> Board::paste(const QByteArray &json, QPointF offset, QPointF *centreOut, bool sameLook)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    const QJsonObject root = doc.object();
    if (!isBoardFormat(root.value("format").toString())) return {};
    QHash<QString, QString> pictureIds;
    const QJsonObject pics = root.value("pictures").toObject();
    for (auto it = pics.begin(); it != pics.end(); ++it) {
        const QString id = addPicture(QByteArray::fromBase64(it.value().toObject().value("data").toString().toLatin1()));
        if (!id.isEmpty()) pictureIds.insert(it.key(), id);
    }
    QList<Element> list;
    for (const QJsonValue &v : root.value("elements").toArray()) {
        Element e;
        if (!Wb::fromJson(v.toObject(), &e) || e.type == Type::Page) continue;
        e.page = m_page;
        if (e.type == Type::Picture) {
            if (!pictureIds.contains(e.picture)) continue;
            e.picture = pictureIds.value(e.picture);
        }
        list << e;
    }
    if (list.isEmpty()) return {};
    QHash<int, int> ids, groups;
    for (const Element &e : list) ids.insert(e.id, m_nextId++);
    for (const Element &e : list)
        if (e.group && !groups.contains(e.group)) groups.insert(e.group, newGroupId());
    const bool own = m_depth == 0;
    if (own) begin();
    QList<int> out;
    QRectF area;
    for (Element e : list) {
        e.id = ids.value(e.id);
        e.group = groups.value(e.group, 0);
        e.parent = ids.value(e.parent, 0);
        // A Mermaid diagram's shapes stay linked to it when it comes along; alone they're plain
        if (e.owner && ids.contains(e.owner)) e.owner = ids.value(e.owner);
        else if (e.owner) {
            e.owner = 0;
            e.key.clear();
        }
        if (e.type == Type::Mermaid) shiftDiagram(e, offset);
        if (e.start.id) e.start.id = ids.value(e.start.id, 0);
        if (e.end.id) e.end.id = ids.value(e.end.id, 0);
        e.box.translate(offset);
        for (QPointF &p : e.points)
            if (!isBoxType(e.type)) p += offset;
        if (!sameLook) e.seed = newSeed();
        e.rev = ++m_rev;
        if (!isBoxType(e.type)) fitBoxToPoints(e);
        area = area.isNull() ? e.box : area.united(e.box);
        // Frames go under everything
        if (e.type == Type::Frame) {
            int at = 0;
            while (at < m_elements.size() && m_elements[at].type == Type::Frame) ++at;
            m_elements.insert(at, e);
        } else {
            m_elements << e;
        }
        out << e.id;
    }
    m_indexStale = true;
    touched();
    refresh();
    if (own) commit();
    if (centreOut) *centreOut = area.center();
    return out;
}

QByteArray Board::boardInPng(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > kMaxBoardFile) return {};
    const QByteArray data = f.readAll();
    static const QByteArray signature("\x89PNG\r\n\x1a\n", 8);
    if (!data.startsWith(signature)) return {};
    // Saved by Whiteboard before Ferrix became Zirah, the board is under the old name
    const QList<QByteArray> keywords{pngKey().toLatin1() + '\0', QByteArray(OldNames::kBoardFormat) + '\0'};
    qsizetype at = 8;
    while (at + 12 <= data.size()) {
        const quint32 length = qFromBigEndian<quint32>(data.constData() + at);
        const QByteArray type = data.mid(at + 4, 4);
        if (qsizetype(length) > data.size() - at - 12) break;
        if (type == "tEXt") {
            const QByteArray body = data.mid(at + 8, length);
            const auto keyword = std::find_if(keywords.begin(), keywords.end(), [&](const QByteArray &k) { return body.startsWith(k); });
            if (keyword != keywords.end()) {
                const QByteArray packed = QByteArray::fromBase64(body.mid(keyword->size()));
                // qUncompress makes room for the size its first four bytes state, and those come
                // from the file: a board can't be bigger than a board file may be
                if (packed.size() <= 4 || qFromBigEndian<quint32>(packed.constData()) > kMaxBoardFile) return {};
                const QByteArray json = qUncompress(packed);
                if (!json.isEmpty()) return json;
            }
        }
        if (type == "IEND") break;
        at += 12 + length;
    }
    return {};
}

bool Board::open(const QString &path, QString *error)
{
    const QFileInfo info(path);
    if (!info.isFile()) {
        if (error) *error = tr("“%1” isn't there any more.").arg(info.fileName());
        return false;
    }
    if (info.size() > kMaxBoardFile) {
        if (error) *error = tr("“%1” is too big to open.").arg(info.fileName());
        return false;
    }
    const bool png = info.suffix().compare("png", Qt::CaseInsensitive) == 0;
    QByteArray json;
    if (png) {
        json = boardInPng(path);
        if (json.isEmpty()) {
            if (error) *error = tr("“%1” doesn't carry a board.").arg(info.fileName());
            return false;
        }
    } else {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            if (error) *error = tr("“%1” can't be read.").arg(info.fileName());
            return false;
        }
        json = f.readAll();
    }
    if (m_autoSave && m_dirty) save();
    m_saveTimer.stop();
    const QString oldName = m_name;
    m_name = info.completeBaseName();
    QString warning;
    if (!fromJson(json, &warning)) {
        m_name = oldName;
        if (error) *error = warning;
        return false;
    }
    if (error) *error = warning;
    // A picture's board becomes a board of its own in Boards; the picture stays as it is
    m_fromPicture = png;
    if (!png) m_name = info.completeBaseName();
    m_path = png ? QString() : info.absoluteFilePath();
    m_dirty = png;
    setSaveState(png ? QStringLiteral("edited") : QStringLiteral("saved"));
    if (png) scheduleSave();
    emit nameChanged();
    emit pathChanged();
    emit switched();
    return true;
}

void Board::startNew(const QString &name)
{
    if (m_autoSave && m_dirty) save();
    m_saveTimer.stop();
    m_elements.clear();
    m_pictures.clear();
    m_undo.clear();
    m_redo.clear();
    m_depth = 0;
    m_indexStale = true;
    m_nextId = 1;
    m_nextGroup = 1;
    m_view.clear();
    m_path.clear();
    if (std::exchange(m_page, 0) != 0) emit pageChanged();
    m_pageAt = 0;
    m_fromPicture = false;
    m_name = cleanName(name).isEmpty() ? tr("Untitled board") : cleanName(name);
    m_dirty = false;
    ++m_revision;
    setSaveState(QStringLiteral("new"));
    emit nameChanged();
    emit pathChanged();
    emit switched();
    emit undoChanged();
    emitChanged();
    emit loaded();
}

bool Board::save()
{
    m_saveTimer.stop();
    if (m_guest) return false;
    if (!m_dirty && !m_path.isEmpty()) return true;
    if (m_path.isEmpty() && m_elements.isEmpty()) {
        m_dirty = false;
        setSaveState(QStringLiteral("new"));
        return true;
    }
    if (m_path.isEmpty()) {
        QDir().mkpath(boardsFolder());
        m_path = uniquePath(boardsFolder(), m_name, extension());
        m_name = QFileInfo(m_path).completeBaseName();
        emit nameChanged();
        emit pathChanged();
    }
    setSaveState(QStringLiteral("saving"));
    if (m_depth == 0) dropUnusedPictures();
    QSaveFile f(m_path);
    if (!f.open(QIODevice::WriteOnly) || f.write(toJson()) < 0 || !f.commit()) {
        setSaveState(QStringLiteral("error"), f.errorString());
        return false;
    }
    m_dirty = false;
    m_fromPicture = false;
    setSaveState(QStringLiteral("saved"));
    return true;
}

bool Board::rename(const QString &wanted)
{
    if (m_guest) return false;
    const QString name = cleanName(wanted);
    if (name.isEmpty() || name == m_name) return !name.isEmpty();
    if (!m_path.isEmpty()) {
        const QFileInfo info(m_path);
        const QString target = uniquePath(info.absolutePath(), name, info.suffix().isEmpty() ? extension() : info.suffix());
        if (QFileInfo::exists(m_path) && !QFile::rename(m_path, target)) {
            setSaveState(m_saveState, tr("“%1” couldn't be renamed.").arg(info.fileName()));
            return false;
        }
        m_path = target;
        m_name = QFileInfo(target).completeBaseName();
        emit pathChanged();
    } else {
        m_name = name;
    }
    emit nameChanged();
    if (m_dirty) scheduleSave();
    return true;
}

void Board::scheduleSave()
{
    if (m_autoSave) m_saveTimer.start();
}

void Board::setSaveState(const QString &state, const QString &error)
{
    if (m_saveState == state && m_saveError == error) return;
    m_saveState = state;
    m_saveError = error;
    emit saveStateChanged();
}
}
