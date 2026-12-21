#include "drawdocument.h"

#include <QClipboard>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPainter>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSet>
#include <QUrl>
#include <cmath>

using namespace ZirahDraw;

namespace
{
constexpr int undoLimit = 300;

QString localPath(const QString &pathOrUrl)
{
    if (pathOrUrl.startsWith(QLatin1String("file:"))) return QUrl(pathOrUrl).toLocalFile();
    return pathOrUrl;
}
}

DrawDocument::DrawDocument(QObject *parent) : QObject(parent) {}

// ---- properties -------------------------------------------------------------------------------

void DrawDocument::setSource(const QString &source)
{
    if (source == m_source) return;
    if (source.isEmpty()) {
        m_source.clear();
        setBackground(QImage());
        return;
    }
    load(source);
}

void DrawDocument::setPageSize(const QSizeF &size)
{
    if (size == m_scene.pageSize) return;
    m_scene.pageSize = size;
    emit pageChanged();
    emit sizeChanged();
    emit changed();
}

void DrawDocument::setPageColor(const QColor &color)
{
    if (color == m_scene.pageColor) return;
    m_scene.pageColor = color;
    emit pageChanged();
    emit changed();
}

QSizeF DrawDocument::size() const
{
    if (hasBackground()) return QSizeF(m_scene.background.size());
    return m_scene.pageSize;
}

void DrawDocument::setUnitScale(qreal scale)
{
    scale = std::clamp(scale, 0.25, 8.0);
    if (qFuzzyCompare(scale, m_unitScale)) return;
    m_unitScale = scale;
    emit unitScaleChanged();
}

void DrawDocument::setHalos(bool on)
{
    if (on == m_scene.halos) return;
    m_scene.halos = on;
    emit halosChanged();
    emit changed();
}

int DrawDocument::count() const
{
    int n = 0;
    for (const Mark &m : m_scene.marks)
        if (m.kind != Kind::Crop) ++n;
    return n;
}

bool DrawDocument::hasCrop() const
{
    for (const Mark &m : m_scene.marks)
        if (m.kind == Kind::Crop) return true;
    return false;
}

void DrawDocument::setError(const QString &e)
{
    if (e == m_error) return;
    m_error = e;
    emit errorChanged();
}

// ---- marks ------------------------------------------------------------------------------------

const Mark *DrawDocument::find(int id) const
{
    for (const Mark &m : m_scene.marks)
        if (m.id == id) return &m;
    return nullptr;
}

int DrawDocument::indexOf(int id) const
{
    for (int i = 0; i < m_scene.marks.size(); ++i)
        if (m_scene.marks[i].id == id) return i;
    return -1;
}

int DrawDocument::freshId() const
{
    int top = 0;
    for (const Mark &m : m_scene.marks) top = std::max(top, m.id);
    // Ids of marks that were undone away stay taken, so a redo can't clash
    for (const auto &list : m_redo)
        for (const Mark &m : list) top = std::max(top, m.id);
    return top + 1;
}

int DrawDocument::add(Mark m)
{
    beginChange();
    if (m.id <= 0 || find(m.id)) m.id = freshId();
    if (m.seed == 0) m.seed = QRandomGenerator::global()->generate() | 1u;
    QList<Mark> list = m_scene.marks;
    if (m.kind == Kind::Crop) {
        list.removeIf([](const Mark &x) { return x.kind == Kind::Crop; });
        list.append(m);
    } else if (isEffectKind(m.kind)) {
        // On top of the other effects, under every annotation
        int at = 0;
        while (at < list.size() && (isEffectKind(list[at].kind))) ++at;
        list.insert(at, m);
    } else {
        list.append(m);
    }
    setMarks(list);
    commitChange();
    return m.id;
}

bool DrawDocument::replace(const Mark &m)
{
    const int i = indexOf(m.id);
    if (i < 0) return false;
    if (m_scene.marks[i] == m) return true;
    beginChange();
    QList<Mark> list = m_scene.marks;
    list[i] = m;
    setMarks(list);
    commitChange();
    return true;
}

bool DrawDocument::remove(int id)
{
    const int i = indexOf(id);
    if (i < 0) return false;
    beginChange();
    QList<Mark> list = m_scene.marks;
    list.removeAt(i);
    setMarks(list);
    commitChange();
    return true;
}

void DrawDocument::setMarks(const QList<Mark> &marks)
{
    const bool cropBefore = hasCrop();
    m_scene.marks = marks;
    emit changed();
    if (cropBefore != hasCrop() && !hasBackground() && m_scene.pageSize.isEmpty()) emit sizeChanged();
    if (m_depth == 0) updateModified();
}

void DrawDocument::updateModified()
{
    const bool now = m_scene.marks != m_saved;
    if (now == m_modified) return;
    m_modified = now;
    emit modifiedChanged();
}

// ---- undo -------------------------------------------------------------------------------------

void DrawDocument::beginChange()
{
    if (m_depth++ == 0) m_pending = m_scene.marks;
}

void DrawDocument::commitChange()
{
    if (m_depth == 0) return;
    if (--m_depth > 0) return;
    if (m_pending && *m_pending != m_scene.marks) {
        m_undo.append(*m_pending);
        if (m_undo.size() > undoLimit) m_undo.removeFirst();
        m_redo.clear();
        emit undoChanged();
    }
    m_pending.reset();
    updateModified();
}

void DrawDocument::cancelChange()
{
    if (m_depth == 0) return;
    m_depth = 0;
    if (m_pending && *m_pending != m_scene.marks) {
        m_scene.marks = *m_pending;
        emit changed();
    }
    m_pending.reset();
    updateModified();
}

void DrawDocument::undo()
{
    if (m_depth > 0) cancelChange();
    if (m_undo.isEmpty()) return;
    m_redo.append(m_scene.marks);
    m_scene.marks = m_undo.takeLast();
    emit changed();
    emit undoChanged();
    updateModified();
}

void DrawDocument::redo()
{
    if (m_depth > 0) cancelChange();
    if (m_redo.isEmpty()) return;
    m_undo.append(m_scene.marks);
    m_scene.marks = m_redo.takeLast();
    emit changed();
    emit undoChanged();
    updateModified();
}

void DrawDocument::markSaved()
{
    m_saved = m_scene.marks;
    updateModified();
}

// ---- the picture --------------------------------------------------------------------------------

void DrawDocument::setBackground(const QImage &image)
{
    QImage img = image;
    if (!img.isNull()) {
        img = img.convertToFormat(img.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
        img.setDevicePixelRatio(1);   // marks are placed in the picture's own pixels
    }
    const QSizeF before = size();
    m_scene.background = img;
    emit backgroundChanged();
    if (before != size()) emit sizeChanged();
    emit changed();
}

bool DrawDocument::load(const QString &pathOrUrl)
{
    const QString path = localPath(pathOrUrl);
    QImageReader reader(path);
    reader.setAutoTransform(true);
    reader.setAllocationLimit(1024);    // MB; a huge "picture" is refused, not swapped in
    const QSize sz = reader.size();
    if (sz.isValid() && (sz.width() > 32768 || sz.height() > 32768)) {
        setError(tr("“%1” is too large to open.").arg(QFileInfo(path).fileName()));
        return false;
    }
    QImage img = reader.read();
    if (img.isNull()) {
        setError(tr("“%1” couldn't be opened: %2").arg(QFileInfo(path).fileName(), reader.errorString()));
        return false;
    }
    // A picture of a 2× screen says so in its resolution (192 or 144 dpi)
    const qreal dpi = img.dotsPerMeterX() * 0.0254;
    const qreal scale = img.width() >= 400 ? std::clamp<qreal>(std::round(dpi / 96), 1, 4) : 1;
    m_source = path;
    setUnitScale(scale);
    setError(QString());
    setBackground(img);
    return true;
}

QImage DrawDocument::renderImage() const
{
    return Renderer::exportImage(m_scene);
}

QString DrawDocument::saveImage(const QString &pathOrUrl, int quality) const
{
    const QString path = localPath(pathOrUrl);
    QString error;
    QImage img = Renderer::exportImage(m_scene, &error);
    if (img.isNull()) return error.isEmpty() ? tr("The picture couldn't be made.") : error;
    QByteArray format = QFileInfo(path).suffix().toLower().toLatin1();
    if (format == "jpeg") format = "jpg";
    if (format.isEmpty()) format = "png";
    if (!QImageWriter::supportedImageFormats().contains(format)) return tr("Pictures can't be saved as .%1 files.").arg(QString::fromLatin1(format));
    // Keep saying how many pixels a screen pixel was (192 dpi for 2×), so the
    // copy opens at the same size and marks on it keep their sizes
    const int dpm = int(std::lround(m_unitScale * 96 / 0.0254));
    img.setDotsPerMeterX(dpm);
    img.setDotsPerMeterY(dpm);
    if (format == "jpg" && img.hasAlphaChannel()) {
        // JPEG has no transparency: lay the picture on white
        QImage flat(img.size(), QImage::Format_RGB32);
        flat.fill(Qt::white);
        QPainter p(&flat);
        p.drawImage(0, 0, img);
        p.end();
        img = flat;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return tr("“%1” couldn't be written: %2").arg(QFileInfo(path).fileName(), file.errorString());
    QImageWriter writer(&file, format);
    if (quality >= 0) writer.setQuality(quality);
    else if (format == "jpg" || format == "webp") writer.setQuality(92);
    if (!writer.write(img)) {
        file.cancelWriting();
        return tr("“%1” couldn't be written: %2").arg(QFileInfo(path).fileName(), writer.errorString());
    }
    if (!file.commit()) return tr("“%1” couldn't be written: %2").arg(QFileInfo(path).fileName(), file.errorString());
    return QString();
}

bool DrawDocument::copyImage() const
{
    const QImage img = renderImage();
    if (img.isNull()) return false;
    QGuiApplication::clipboard()->setImage(img);
    return true;
}

// ---- JSON -------------------------------------------------------------------------------------

QString DrawDocument::toJson() const
{
    QJsonObject o;
    o["format"] = "zirah-draw";
    o["version"] = 1;
    if (!m_source.isEmpty()) o["background"] = m_source;
    if (!m_scene.pageSize.isEmpty()) o["page"] = QJsonObject{{"width", m_scene.pageSize.width()}, {"height", m_scene.pageSize.height()}};
    if (m_scene.pageColor.isValid()) o["pageColor"] = m_scene.pageColor.name(QColor::HexArgb);
    o["halos"] = m_scene.halos;
    o["unitScale"] = m_unitScale;
    QJsonArray marks;
    for (const Mark &m : m_scene.marks) marks.append(ZirahDraw::toJson(m));
    o["marks"] = marks;
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Indented));
}

bool DrawDocument::fromJson(const QString &json)
{
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8(), &err);
    if (!doc.isObject() || doc.object().value("format").toString() != QLatin1String("zirah-draw")) {
        setError(tr("This isn't a Zirah drawing."));
        return false;
    }
    const QJsonObject o = doc.object();
    if (o.value("version").toInt() > 1) {
        setError(tr("This drawing was made by a newer version of Zirah."));
        return false;
    }
    QList<Mark> list;
    QSet<int> ids;
    int top = 0;
    for (const QJsonValue &v : o.value("marks").toArray()) {
        Mark m;
        if (!ZirahDraw::fromJson(v.toObject(), &m)) continue;   // unknown kinds from later versions are left out
        top = std::max(top, m.id);
        list << m;
    }
    for (Mark &m : list) {
        if (m.id <= 0 || ids.contains(m.id)) m.id = ++top;
        ids.insert(m.id);
    }
    const QJsonObject page = o.value("page").toObject();
    if (!page.isEmpty()) setPageSize(QSizeF(page.value("width").toDouble(), page.value("height").toDouble()));
    if (o.contains("pageColor")) setPageColor(QColor::fromString(o.value("pageColor").toString()));
    setHalos(o.value("halos").toBool(true));
    if (o.contains("unitScale")) setUnitScale(o.value("unitScale").toDouble(1));
    beginChange();
    setMarks(list);
    commitChange();
    setError(QString());
    return true;
}

bool DrawDocument::saveJson(const QString &pathOrUrl) const
{
    QSaveFile f(localPath(pathOrUrl));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(toJson().toUtf8());
    return f.commit();
}

bool DrawDocument::loadJson(const QString &pathOrUrl)
{
    QFile f(localPath(pathOrUrl));
    if (!f.open(QIODevice::ReadOnly) || f.size() > 64 * 1024 * 1024) {
        setError(tr("The drawing couldn't be read."));
        return false;
    }
    return fromJson(QString::fromUtf8(f.readAll()));
}

// ---- marks for QML ------------------------------------------------------------------------------

QVariantList DrawDocument::markList() const
{
    QVariantList list;
    for (const Mark &m : m_scene.marks) list << mark(m.id);
    return list;
}

QVariantMap DrawDocument::mark(int id) const
{
    const Mark *m = find(id);
    if (!m) return {};
    QVariantMap v = ZirahDraw::toJson(*m).toVariantMap();
    const QRectF b = visualBounds(*m);
    v["bounds"] = QVariantMap{{"x", b.x()}, {"y", b.y()}, {"width", b.width()}, {"height", b.height()}};
    return v;
}

int DrawDocument::addMark(const QVariantMap &v)
{
    Mark m;
    QJsonObject o = QJsonObject::fromVariantMap(v);
    if (!o.contains("seed")) o["seed"] = 0;
    if (!ZirahDraw::fromJson(o, &m)) return 0;
    if (!v.contains("seed")) m.seed = 0;
    if (!v.contains("id")) m.id = 0;
    if (m.kind == Kind::Step && !v.contains("number")) m.number = nextStepNumber();
    return add(m);
}

bool DrawDocument::updateMark(int id, const QVariantMap &changes)
{
    const Mark *m = find(id);
    if (!m) return false;
    QJsonObject o = ZirahDraw::toJson(*m);
    for (auto it = changes.begin(); it != changes.end(); ++it) o[it.key()] = QJsonValue::fromVariant(it.value());
    o["id"] = id;
    Mark changed;
    if (!ZirahDraw::fromJson(o, &changed)) return false;
    return replace(changed);
}

bool DrawDocument::removeMark(int id) { return remove(id); }

int DrawDocument::duplicateMark(int id, qreal dx, qreal dy)
{
    const Mark *m = find(id);
    if (!m || m->kind == Kind::Crop) return 0;
    Mark copy = *m;
    copy.id = 0;
    copy.seed = 0;
    for (QPointF &p : copy.points) p += QPointF(dx, dy);
    if (copy.kind == Kind::Step) copy.number = nextStepNumber();
    beginChange();
    // Right above the original's place for annotations; add() files effects
    const int newId = add(copy);
    if (!isEffectKind(copy.kind)) {
        QList<Mark> list = m_scene.marks;
        const int from = indexOf(newId), to = indexOf(id) + 1;
        if (from >= 0 && to > 0 && from != to) list.move(from, std::min<int>(to, list.size() - 1));
        setMarks(list);
    }
    commitChange();
    return newId;
}

void DrawDocument::bringToFront(int id)
{
    const int i = indexOf(id);
    if (i < 0 || i == m_scene.marks.size() - 1) return;
    beginChange();
    QList<Mark> list = m_scene.marks;
    list.move(i, list.size() - 1);
    setMarks(list);
    commitChange();
}

void DrawDocument::sendToBack(int id)
{
    const int i = indexOf(id);
    if (i <= 0) return;
    beginChange();
    QList<Mark> list = m_scene.marks;
    list.move(i, 0);
    setMarks(list);
    commitChange();
}

void DrawDocument::clear()
{
    if (m_scene.marks.isEmpty()) return;
    beginChange();
    setMarks({});
    commitChange();
}

int DrawDocument::countOf(const QString &kind) const
{
    bool ok = false;
    const Kind k = kindFromName(kind, &ok);
    if (!ok) return 0;
    int n = 0;
    for (const Mark &m : m_scene.marks)
        if (m.kind == k) ++n;
    return n;
}

int DrawDocument::nextStepNumber() const
{
    int top = 0;
    for (const Mark &m : m_scene.marks)
        if (m.kind == Kind::Step) top = std::max(top, m.number);
    return top + 1;
}
