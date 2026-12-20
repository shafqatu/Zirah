#include "app.h"
#include "appactivation.h"

#include "canvas.h"
#include "clippicture.h"
#include "demo.h"
#include "ora.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeData>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>

namespace Paint
{
namespace
{
const QStringList kBrushTools{QStringLiteral("brush"), QStringLiteral("pencil"), QStringLiteral("spray"), QStringLiteral("eraser"), QStringLiteral("shapes")};
const char *kOriginMime = "application/x-ferrix-paint-origin";

QVariantMap defaults()
{
    return {
        {"tool", "brush"},
        {"brush.preset", "softround"}, {"brush.size", 24}, {"brush.opacity", 85}, {"brush.softness", 100},
        {"pencil.preset", "pencil"}, {"pencil.size", 3}, {"pencil.opacity", 90}, {"pencil.softness", 0},
        {"spray.preset", "spray"}, {"spray.size", 32}, {"spray.opacity", 100}, {"spray.softness", 0},
        {"eraser.preset", "softround"}, {"eraser.size", 24}, {"eraser.opacity", 100}, {"eraser.softness", 60},
        {"shapes.preset", "round"}, {"shapes.size", 6}, {"shapes.opacity", 100}, {"shapes.softness", 0},
        {"pressure.on", true}, {"pressure.size", true}, {"pressure.opacity", true}, {"pressure.softness", false}, {"pressure.firmness", 38},
        {"tidy.on", true}, {"tidy.fill", "both"},
        {"select.tolerance", 32}, {"select.feather", 4}, {"select.touching", true},
        {"fill.tolerance", 20}, {"fill.opacity", 100},
        {"shape.kind", "rectangle"}, {"shape.fill", "outline"},
        {"text.size", 32}, {"text.bold", false},
        {"picker.all", true},
        {"filter.kind", "blur"}, {"filter.blur", 8}, {"filter.sharpen", 80}, {"filter.pixelate", 20}, {"filter.grain", 40}, {"filter.preview", true},
        {"adjust.split", true}, {"adjust.preview", true},
        {"save.kind", "ora"},
        {"colour", "#1E1033"}, {"colour2", "#FFFFFF"},
        {"recent", QStringList{"#FBCFE8", "#FDE68A", "#F472B6", "#7C3AED", "#5B21B6", "#3B0764", "#1E1033", "#FFFFFF"}},
    };
}

// A setting from the settings file or a picture's ferrix/paint.json, kept to what its slider can
// set: a crafted file's huge blur, brush or text size would take minutes or all the memory to draw
// (and a blur's margin, three times its radius, would overflow)
QVariant inRange(const QString &key, const QVariant &value)
{
    struct Range { const char *key; int lo, hi; };
    static const Range ranges[] = {
        {"filter.blur", 1, 60}, {"filter.sharpen", 10, 300}, {"filter.pixelate", 2, 50}, {"filter.grain", 5, 100},
        {"brush.size", 1, 200}, {"pencil.size", 1, 200}, {"spray.size", 1, 200}, {"eraser.size", 1, 200}, {"shapes.size", 1, 200},
        {"text.size", 6, 400}, {"select.feather", 0, 25},
    };
    for (const Range &r : ranges) {
        if (key != QLatin1String(r.key)) continue;
        const double v = value.toDouble();
        if (!(v >= r.lo)) return r.lo;   // NaN too
        return v > r.hi ? r.hi : qRound(v);
    }
    if (key == QLatin1String("recent")) return value.toStringList().mid(0, 8);
    return value;
}

QVariantMap identityAdjust()
{
    return {{"brightness", 0}, {"contrast", 0}, {"hue", 0}, {"saturation", 0}, {"black", 0}, {"white", 255}, {"gamma", 1.0}};
}

Adjust adjustFrom(const QVariantMap &m)
{
    Adjust a;
    a.brightness = m.value(QStringLiteral("brightness")).toInt();
    a.contrast = m.value(QStringLiteral("contrast")).toInt();
    a.hue = m.value(QStringLiteral("hue")).toInt();
    a.saturation = m.value(QStringLiteral("saturation")).toInt();
    a.black = m.value(QStringLiteral("black"), 0).toInt();
    a.white = m.value(QStringLiteral("white"), 255).toInt();
    a.gamma = m.value(QStringLiteral("gamma"), 1.0).toDouble();
    return a;
}

QString blendName(Blend b)
{
    switch (b) {
    case Blend::Normal: return PaintApp::tr("Normal");
    case Blend::Multiply: return PaintApp::tr("Multiply");
    case Blend::Screen: return PaintApp::tr("Screen");
    case Blend::Overlay: return PaintApp::tr("Overlay");
    case Blend::Darken: return PaintApp::tr("Darken");
    case Blend::Lighten: return PaintApp::tr("Lighten");
    case Blend::Colour: return PaintApp::tr("Colour");
    case Blend::Add: return PaintApp::tr("Add", "sum");
    }
    return {};
}

QString blendNote(Blend b)
{
    switch (b) {
    case Blend::Normal: return PaintApp::tr("Normal covers what's below, as paint does on paper.");
    case Blend::Multiply: return PaintApp::tr("Multiply darkens what's below and never lightens it: good for shadows and ink lines.");
    case Blend::Screen: return PaintApp::tr("Screen lightens what's below and never darkens it: good for glow, light and mist.");
    case Blend::Overlay: return PaintApp::tr("Overlay makes the dark parts below darker and the light parts lighter: good for colour and depth.");
    case Blend::Darken: return PaintApp::tr("Darken keeps whichever is darker, this layer or what's below.");
    case Blend::Lighten: return PaintApp::tr("Lighten keeps whichever is lighter, this layer or what's below.");
    case Blend::Colour: return PaintApp::tr("Colour gives what's below this layer's colours and keeps its own light and dark: good for tinting.");
    case Blend::Add: return PaintApp::tr("Add adds the light of both together: bright, and quick to turn white.");
    }
    return {};
}

bool g_persist = true;
}

// ---- the app --------------------------------------------------------------------------------------

PaintApp *PaintApp::instance()
{
    static PaintApp *app = new PaintApp(qApp);
    return app;
}

PaintApp *PaintApp::create(QQmlEngine *, QJSEngine *)
{
    PaintApp *app = instance();
    QJSEngine::setObjectOwnership(app, QJSEngine::CppOwnership);
    return app;
}

PaintApp::PaintApp(QObject *parent) : QObject(parent), m_doc(new Document(this))
{
    m_settingsPath = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/ferrix/paint.json");
    loadSettings();
    m_adjust = identityAdjust();
    m_writeTimer.setSingleShot(true);
    m_writeTimer.setInterval(600);
    connect(&m_writeTimer, &QTimer::timeout, this, &PaintApp::writeSettings);
    // Previews follow the sliders a moment behind, so a drag never queues up work
    m_previewTimer.setSingleShot(true);
    m_previewTimer.setInterval(35);
    connect(&m_previewTimer, &QTimer::timeout, this, &PaintApp::updatePreview);

    connect(m_doc, &Document::layersChanged, this, [this] {
        emit layersChanged();
        if (m_adjusting || m_filtering) {
            updateHistogram();
            m_previewTimer.start();
        }
    });
    connect(m_doc, &Document::thumbnailsChanged, this, [this] {
        ++m_thumbRev;
        emit thumbRevChanged();
        if (!m_doc->previewing()) {
            ++m_filterRev;
            emit filterRevChanged();
        }
        if (m_adjusting) updateHistogram();
    });
    connect(m_doc, &Document::historyChanged, this, &PaintApp::historyChanged);
    connect(m_doc, &Document::selectionChanged, this, [this] {
        emit selectionChanged();
        if (m_adjusting) {
            updateHistogram();
            m_previewTimer.start();
        }
        if (m_filtering) {
            ++m_filterRev;
            emit filterRevChanged();
            if (m_filterPending) m_previewTimer.start();
        }
    });
    connect(m_doc, &Document::sizeChanged, this, &PaintApp::sizeChanged);
    connect(m_doc, &Document::modifiedChanged, this, &PaintApp::fileChanged);
    connect(m_doc, &Document::pathChanged, this, &PaintApp::fileChanged);

    if (QClipboard *cb = QGuiApplication::clipboard()) {
        auto check = [this, cb] {
            const QMimeData *m = cb->mimeData();
            const QSize s = m && m->hasImage() ? cb->image().size() : QSize();
            if (s != m_clipboardSize) {
                m_clipboardSize = s;
                emit clipboardChanged();
            }
        };
        connect(cb, &QClipboard::dataChanged, this, check);
        QTimer::singleShot(0, this, check);
    }
}

void PaintApp::loadSettings()
{
    m_settings = defaults();
    QFile f(m_settingsPath);
    if (f.open(QIODevice::ReadOnly)) {
        const QVariantMap saved = QJsonDocument::fromJson(f.read(256 * 1024)).object().toVariantMap();
        for (auto it = saved.begin(); it != saved.end(); ++it)
            if (m_settings.contains(it.key()) || it.key().startsWith(QLatin1String("window."))) m_settings[it.key()] = inRange(it.key(), it.value());
    }
}

void PaintApp::writeSettings()
{
    if (!g_persist || !m_demo.isEmpty()) return;
    QDir().mkpath(QFileInfo(m_settingsPath).path());
    QFile f(m_settingsPath);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(QJsonDocument(QJsonObject::fromVariantMap(m_settings)).toJson());
}

void PaintApp::scheduleWrite() { m_writeTimer.start(); }

void PaintApp::set(const QString &key, const QVariant &value)
{
    if (m_settings.value(key) == value) return;
    m_settings[key] = value;
    if (key == QLatin1String("select.feather")) m_doc->setFeather(value.toInt());
    if ((key == QLatin1String("adjust.preview") && m_adjusting) || (key == QLatin1String("filter.preview") && m_filtering)) m_previewTimer.start();
    if (key.startsWith(QLatin1String("filter."))) {
        ++m_filterRev;
        emit filterRevChanged();
    }
    emit settingsChanged();
    scheduleWrite();
}

// ---- the picture -----------------------------------------------------------------------------------

QString PaintApp::title() const
{
    return m_doc->path().isEmpty() ? tr("Untitled") : QFileInfo(m_doc->path()).fileName();
}

QString PaintApp::baseName() const
{
    return m_doc->path().isEmpty() ? tr("Untitled") : QFileInfo(m_doc->path()).completeBaseName();
}

QVariantList PaintApp::layers() const
{
    QVariantList out;
    const auto &list = m_doc->layers();
    for (int i = list.size() - 1; i >= 0; --i) {
        const Layer &l = list[i];
        QString sub = blendName(l.blend) + QStringLiteral(" · ") + QString::number(qRound(l.opacity * 100)) + QLatin1Char('%');
        if (!l.visible) sub = tr("Hidden") + QStringLiteral(" · ") + sub;
        out << QVariantMap{{"index", i}, {"id", l.id}, {"name", l.name}, {"visible", l.visible}, {"locked", l.locked},
                           {"opacity", l.opacity}, {"blend", blendId(l.blend)}, {"blendName", blendName(l.blend)},
                           {"sub", sub}, {"current", i == m_doc->currentIndex()}};
    }
    return out;
}

QString PaintApp::currentLayerName() const
{
    const Layer *l = m_doc->current();
    return l ? l->name : QString();
}

void PaintApp::start(const QStringList &paths)
{
    if (!paths.isEmpty() && openPath(paths.first())) {
        if (paths.size() > 1) addAsLayers(paths.mid(1));
        return;
    }
    newPicture(1920, 1080, QStringLiteral("white"));
}

// ---- tools -------------------------------------------------------------------------------------------

BrushSettings PaintApp::brushFor(const QString &tool) const
{
    const QString t = kBrushTools.contains(tool) ? tool : QStringLiteral("brush");
    BrushSettings b;
    b.preset = brushPreset(m_settings.value(t + QStringLiteral(".preset")).toString());
    b.size = std::max(1, m_settings.value(t + QStringLiteral(".size")).toInt());
    b.opacity = std::clamp(m_settings.value(t + QStringLiteral(".opacity")).toInt(), 1, 100) / 100.0;
    b.softness = std::clamp(m_settings.value(t + QStringLiteral(".softness")).toInt(), 0, 100) / 100.0;
    const bool on = m_settings.value(QStringLiteral("pressure.on")).toBool();
    b.pressureSize = on && m_settings.value(QStringLiteral("pressure.size")).toBool();
    b.pressureOpacity = on && m_settings.value(QStringLiteral("pressure.opacity")).toBool();
    b.pressureSoftness = on && m_settings.value(QStringLiteral("pressure.softness")).toBool();
    b.firmness = m_settings.value(QStringLiteral("pressure.firmness")).toInt() / 100.0;
    return b;
}

QString PaintApp::presetNameFor(const QString &tool) const
{
    const QString t = kBrushTools.contains(tool) ? tool : QStringLiteral("brush");
    return brushPreset(m_settings.value(t + QStringLiteral(".preset")).toString()).name;
}

int PaintApp::toolValue(const QString &tool, const QString &what) const
{
    return m_settings.value(tool + QLatin1Char('.') + what).toInt();
}

void PaintApp::setToolValue(const QString &tool, const QString &what, int value) { set(tool + QLatin1Char('.') + what, value); }

void PaintApp::setPreset(const QString &tool, const QString &presetId)
{
    const BrushPreset &p = brushPreset(presetId);
    const QString t = kBrushTools.contains(tool) ? tool : QStringLiteral("brush");
    const QString before = m_settings.value(t + QStringLiteral(".preset")).toString();
    m_settings[t + QStringLiteral(".preset")] = p.id;
    // A brush starts as it was made; Size stays where it was, unless to or from the pencil's few pixels
    if (p.id == QLatin1String("pencil") || before == QLatin1String("pencil"))
        m_settings[t + QStringLiteral(".size")] = p.size;
    m_settings[t + QStringLiteral(".opacity")] = p.opacity;
    m_settings[t + QStringLiteral(".softness")] = p.softness;
    emit settingsChanged();
    scheduleWrite();
}

QVariantList PaintApp::brushes() const
{
    QVariantList out;
    for (const BrushPreset &p : brushPresets())
        out << QVariantMap{{"id", p.id}, {"name", p.name}, {"tile", p.tileColour.name(QColor::HexRgb)}};
    return out;
}

// ---- colours -----------------------------------------------------------------------------------------

QColor PaintApp::colour() const { return QColor(m_settings.value(QStringLiteral("colour")).toString()); }
QColor PaintApp::colour2() const { return QColor(m_settings.value(QStringLiteral("colour2")).toString()); }

QVariantList PaintApp::recentColours() const
{
    QVariantList out;
    for (const QString &c : m_settings.value(QStringLiteral("recent")).toStringList()) out << c;
    return out;
}

void PaintApp::setColour(const QColor &c)
{
    if (!c.isValid()) return;
    set(QStringLiteral("colour"), c.name(QColor::HexRgb).toUpper());
}

void PaintApp::setColour2(const QColor &c)
{
    if (!c.isValid()) return;
    set(QStringLiteral("colour2"), c.name(QColor::HexRgb).toUpper());
}

void PaintApp::swapColours()
{
    const QVariant a = m_settings.value(QStringLiteral("colour")), b = m_settings.value(QStringLiteral("colour2"));
    m_settings[QStringLiteral("colour")] = b;
    m_settings[QStringLiteral("colour2")] = a;
    emit settingsChanged();
    scheduleWrite();
}

void PaintApp::useColour(const QColor &c)
{
    if (!c.isValid()) return;
    const QString name = c.name(QColor::HexRgb).toUpper();
    QStringList recent = m_settings.value(QStringLiteral("recent")).toStringList();
    if (!recent.isEmpty() && recent.first().compare(name, Qt::CaseInsensitive) == 0) return;
    recent.removeIf([&](const QString &s) { return s.compare(name, Qt::CaseInsensitive) == 0; });
    recent.prepend(name);
    while (recent.size() > 8) recent.removeLast();
    set(QStringLiteral("recent"), recent);
}

QColor PaintApp::parseColour(const QString &text) const
{
    QString t = text.trimmed();
    if (t.isEmpty()) return {};
    static const QRegularExpression hex(QStringLiteral("^#?([0-9a-fA-F]{3}|[0-9a-fA-F]{6})$"));
    if (hex.match(t).hasMatch()) {
        if (!t.startsWith(QLatin1Char('#'))) t.prepend(QLatin1Char('#'));
        return QColor(t);
    }
    const QColor named = QColor::fromString(t.toLower());
    return named;
}

// ---- files ---------------------------------------------------------------------------------------------

QString PaintApp::picturesFolder() const
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (dir.isEmpty()) dir = QDir::homePath() + QStringLiteral("/Pictures");
    return dir;
}

void PaintApp::newPicture(int width, int height, const QString &background)
{
    const QSize size(std::clamp(width, 1, kMaxSide), std::clamp(height, 1, kMaxSide));
    if (qint64(size.width()) * size.height() > kMaxPixels) {
        emit toast(tr("That's too large."), tr("Paint makes pictures up to 64 million pixels."));
        return;
    }
    endAdjust();
    cancelFilter();
    m_filtering = false;
    QColor bg;
    if (background == QLatin1String("white")) bg = Qt::white;
    else if (background == QLatin1String("colour")) bg = colour();
    m_doc->reset(size, bg, bg.isValid() ? tr("Background") : tr("Layer 1"));
    m_doc->setPath(QString());
    m_doc->setModified(false);
    emit fileChanged();
}

bool PaintApp::openPath(const QString &rawPath)
{
    const QString path = localPath(rawPath);
    const QString kind = fileKindOf(path);
    Picture pic;
    QString error;
    bool ok = false;
    if (kind == QLatin1String("ora")) ok = Ora::read(path, &pic, &error);
    else ok = readFlat(path, tr("Background"), &pic, &error);
    if (!ok) {
        emit toast(tr("“%1” couldn't be opened.").arg(QFileInfo(path).fileName()), error);
        return false;
    }
    endAdjust();
    cancelFilter();
    m_filtering = false;
    m_doc->load(pic.size, pic.layers, pic.current);
    m_doc->setPath(path);
    takeExtra(pic.extra);
    m_settings[QStringLiteral("lastFolder")] = QFileInfo(path).path();
    scheduleWrite();
    emit fileChanged();
    return true;
}

bool PaintApp::addAsLayers(const QStringList &paths)
{
    bool any = false;
    for (const QString &raw : paths) {
        const QString path = localPath(raw);
        Picture pic;
        QString error;
        bool ok;
        QImage img;
        if (fileKindOf(path) == QLatin1String("ora")) {
            ok = Ora::read(path, &pic, &error);
            if (ok) {
                Document tmp;
                tmp.load(pic.size, pic.layers, 0);
                img = tmp.flattened();
            }
        } else {
            ok = readFlat(path, QString(), &pic, &error);
            if (ok) img = pic.layers.first().image;
        }
        if (!ok) {
            emit toast(tr("“%1” couldn't be opened.").arg(QFileInfo(path).fileName()), error);
            continue;
        }
        m_doc->pasteAsLayer(img, QPoint(), QFileInfo(path).completeBaseName());
        any = true;
    }
    return any;
}

QString PaintApp::savePathFor(const QString &name, const QString &kind) const
{
    QString clean = name.trimmed();
    clean.replace(QLatin1Char('/'), QLatin1Char('-'));
    if (clean.isEmpty()) clean = tr("Untitled");
    // A name already ending in its kind's letters keeps them once
    const QString suffix = suffixFor(kind);
    const QString kindOfName = fileKindOf(clean);
    if (!kindOfName.isEmpty()) clean = QFileInfo(clean).completeBaseName();
    QString folder = picturesFolder();
    // A picture opened from elsewhere is saved back beside itself
    if (!m_doc->path().isEmpty()) folder = QFileInfo(m_doc->path()).path();
    return QDir(folder).filePath(clean + QLatin1Char('.') + suffix);
}

QVariantMap PaintApp::saveInfo(const QString &name, const QString &kind) const
{
    const QString path = savePathFor(name, kind);
    return {{"path", path}, {"fileName", QFileInfo(path).fileName()}, {"folder", QFileInfo(path).dir().dirName()},
            {"exists", QFileInfo::exists(path)}, {"same", path == m_doc->path()},
            {"joins", kind != QLatin1String("ora") && m_doc->layers().size() > 1}, {"writable", canWrite(kind)}};
}

QVariantMap PaintApp::pictureExtra() const
{
    // Comes back with the picture: its colours and the last brush
    QVariantMap extra;
    for (const QString &k : {QStringLiteral("colour"), QStringLiteral("colour2"), QStringLiteral("recent"), QStringLiteral("tool"),
                             QStringLiteral("brush.preset"), QStringLiteral("brush.size"), QStringLiteral("brush.opacity"), QStringLiteral("brush.softness")})
        extra[k] = m_settings.value(k);
    extra[QStringLiteral("app")] = QStringLiteral("Ferrix Paint");
    return extra;
}

void PaintApp::takeExtra(const QVariantMap &extra)
{
    bool any = false;
    for (auto it = extra.begin(); it != extra.end(); ++it) {
        if (!m_settings.contains(it.key()) || it.key() == QLatin1String("app")) continue;
        m_settings[it.key()] = inRange(it.key(), it.value());
        any = true;
    }
    if (any) {
        emit settingsChanged();
        scheduleWrite();
    }
}

QVariantMap PaintApp::save(const QString &name, const QString &kind)
{
    const QString path = savePathFor(name, kind);
    QDir().mkpath(QFileInfo(path).path());
    QString error;
    bool ok;
    const QImage merged = m_doc->flattened();
    if (kind == QLatin1String("ora")) {
        Picture pic;
        pic.size = m_doc->size();
        pic.layers = m_doc->layers();
        pic.current = m_doc->currentIndex();
        pic.extra = pictureExtra();
        ok = Ora::write(path, pic, merged, &error);
    } else {
        ok = writeFlat(path, kind, merged, &error);
    }
    if (!ok) {
        emit toast(tr("“%1” couldn't be saved.").arg(QFileInfo(path).fileName()), error);
        return {{"ok", false}, {"error", error}};
    }
    m_doc->setPath(path);
    m_doc->setModified(false);
    set(QStringLiteral("save.kind"), kind);
    emit fileChanged();
    emit toast(tr("Saved."), tr("“%1” is in %2.").arg(QFileInfo(path).fileName(), QFileInfo(path).dir().dirName()));
    return {{"ok", true}, {"path", path}};
}

bool PaintApp::saveAgain()
{
    if (m_doc->path().isEmpty()) return false;
    const QString kind = fileKindOf(m_doc->path());
    if (kind.isEmpty() || !canWrite(kind)) return false;
    // Layers into a flat picture are joined: Saving asks first
    if (kind != QLatin1String("ora") && m_doc->layers().size() > 1) return false;
    return save(QFileInfo(m_doc->path()).completeBaseName(), kind).value(QStringLiteral("ok")).toBool();
}

bool PaintApp::canWriteWebp() const { return canWrite(QStringLiteral("webp")); }

QVariantList PaintApp::places() const
{
    QVariantList out;
    auto add = [&](const QString &name, QStandardPaths::StandardLocation loc) {
        const QString p = QStandardPaths::writableLocation(loc);
        if (!p.isEmpty() && QFileInfo(p).isDir()) out << QVariantMap{{"name", name}, {"path", p}};
    };
    add(tr("Pictures"), QStandardPaths::PicturesLocation);
    add(tr("Desktop"), QStandardPaths::DesktopLocation);
    add(tr("Documents"), QStandardPaths::DocumentsLocation);
    add(tr("Downloads"), QStandardPaths::DownloadLocation);
    out << QVariantMap{{"name", tr("Home")}, {"path", QDir::homePath()}};
    return out;
}

QVariantList PaintApp::listFolder(const QString &folder) const
{
    QVariantList dirs, pics;
    const QDir dir(folder);
    const QFileInfoList list = dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase);
    QFileInfoList files;
    for (const QFileInfo &fi : list) {
        if (fi.fileName().startsWith(QLatin1Char('.'))) continue;
        if (fi.isDir()) dirs << QVariantMap{{"name", fi.fileName()}, {"path", fi.absoluteFilePath()}, {"folder", true}};
        else if (!fileKindOf(fi.fileName()).isEmpty()) files << fi;
    }
    // Pictures newest first: what was just made or saved is at the top
    std::sort(files.begin(), files.end(), [](const QFileInfo &a, const QFileInfo &b) { return a.lastModified() > b.lastModified(); });
    for (const QFileInfo &fi : files) pics << QVariantMap{{"name", fi.fileName()}, {"path", fi.absoluteFilePath()}, {"folder", false}};
    return dirs + pics;
}

QString PaintApp::folderOf(const QString &path) const { return QFileInfo(path).path(); }
QString PaintApp::fileName(const QString &path) const { return QFileInfo(path).fileName(); }

QString PaintApp::localPath(const QString &urlOrPath) const
{
    if (urlOrPath.startsWith(QLatin1String("file:"))) return QUrl(urlOrPath).toLocalFile();
    return QFileInfo(urlOrPath).absoluteFilePath();
}

bool PaintApp::isPicture(const QString &path) const { return !fileKindOf(path).isEmpty(); }

// ---- history ---------------------------------------------------------------------------------------------

void PaintApp::undo()
{
    if (m_canvas && m_canvas->transforming()) { m_canvas->finishTransform(false); return; }
    m_doc->undo();
}

void PaintApp::redo() { m_doc->redo(); }

// ---- layers ----------------------------------------------------------------------------------------------

void PaintApp::selectLayer(int index) { m_doc->setCurrent(index); }
void PaintApp::addLayer() { m_doc->addLayer(tr("Layer %1").arg(m_doc->layers().size() + 1)); }

void PaintApp::copyLayer()
{
    const Layer *l = m_doc->current();
    if (l) m_doc->copyLayer(tr("%1 copy").arg(l->name));
}

void PaintApp::joinDown()
{
    if (!m_doc->joinDown()) emit toast(tr("There's no layer below to join with."), QString());
}

void PaintApp::deleteLayer()
{
    if (!m_doc->deleteLayer()) emit toast(tr("A picture keeps at least one layer."), QString());
}

void PaintApp::moveLayer(int from, int to) { m_doc->moveLayer(from, to); }

void PaintApp::setLayerVisible(int index, bool on)
{
    if (index < 0 || index >= m_doc->layers().size()) return;
    LayerProps p = Document::propsOf(m_doc->layers()[index]);
    p.visible = on;
    m_doc->setProps(index, p, on ? tr("Show the layer") : tr("Hide the layer"));
}

void PaintApp::setLayerLocked(int index, bool on)
{
    if (index < 0 || index >= m_doc->layers().size()) return;
    LayerProps p = Document::propsOf(m_doc->layers()[index]);
    p.locked = on;
    m_doc->setProps(index, p, on ? tr("Lock the layer") : tr("Unlock the layer"));
}

void PaintApp::setLayerOpacity(int index, qreal opacity, bool done) { m_doc->dragOpacity(index, opacity, done); }

void PaintApp::setLayerBlend(int index, const QString &blend)
{
    if (index < 0 || index >= m_doc->layers().size()) return;
    LayerProps p = Document::propsOf(m_doc->layers()[index]);
    p.blend = blendFromId(blend);
    m_doc->setProps(index, p, tr("Blend mode"));
}

void PaintApp::renameLayer(int index, const QString &name)
{
    if (index < 0 || index >= m_doc->layers().size() || name.trimmed().isEmpty()) return;
    LayerProps p = Document::propsOf(m_doc->layers()[index]);
    p.name = name.trimmed();
    m_doc->setProps(index, p, tr("Rename the layer"));
}

QVariantList PaintApp::blendModes() const
{
    QVariantList out;
    for (Blend b : allBlends()) out << QVariantMap{{"id", blendId(b)}, {"name", blendName(b)}, {"note", blendNote(b)}};
    return out;
}

// ---- selection -------------------------------------------------------------------------------------------

void PaintApp::selectAll() { m_doc->selectAll(); }
void PaintApp::deselect() { m_doc->deselect(); }
void PaintApp::invertSelection() { m_doc->invertSelection(); }

void PaintApp::copy()
{
    const QImage img = m_doc->copySelection();
    if (img.isNull()) return;
    auto *mime = new QMimeData;
    mime->setImageData(img);
    const QPoint o = m_doc->copyOrigin();
    mime->setData(QString::fromLatin1(kOriginMime), QStringLiteral("%1,%2,%3,%4").arg(o.x()).arg(o.y()).arg(m_doc->size().width()).arg(m_doc->size().height()).toLatin1());
    QGuiApplication::clipboard()->setMimeData(mime);
}

void PaintApp::cut()
{
    if (!m_doc->hasSelection()) {
        emit toast(tr("Select something to cut first."), QString());
        return;
    }
    const QString why = m_doc->paintBlocker();
    if (!why.isEmpty()) {
        emit toast(why == QLatin1String("locked") ? tr("“%1” is locked.").arg(currentLayerName()) : tr("“%1” is hidden.").arg(currentLayerName()), QString());
        return;
    }
    copy();
    m_doc->clearSelection();
}

void PaintApp::paste(const QPoint &visibleCentre)
{
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    if (!mime || !mime->hasImage()) {
        emit toast(tr("There's no picture to paste."), tr("Copy a picture first, here or in another app."));
        return;
    }
    const QImage img = ferrix::clipboardPicture(mime);
    if (img.isNull()) return;
    QPoint at;
    const QList<QByteArray> origin = mime->data(QString::fromLatin1(kOriginMime)).split(',');
    if (origin.size() == 4 && origin[2].toInt() == m_doc->size().width() && origin[3].toInt() == m_doc->size().height()) {
        // From this picture: back where it came from, on a layer of its own
        at = QPoint(origin[0].toInt(), origin[1].toInt());
    } else {
        at = visibleCentre - QPoint(img.width() / 2, img.height() / 2);
        at.setX(std::clamp(at.x(), std::min(0, m_doc->size().width() - img.width()), std::max(0, m_doc->size().width() - img.width())));
        at.setY(std::clamp(at.y(), std::min(0, m_doc->size().height() - img.height()), std::max(0, m_doc->size().height() - img.height())));
    }
    m_doc->pasteAsLayer(img, at, tr("Pasted"));
}

void PaintApp::fillSelection()
{
    if (!m_doc->fillSelection(colour())) {
        const QString why = m_doc->paintBlocker();
        if (!why.isEmpty()) emit toast(why == QLatin1String("locked") ? tr("“%1” is locked.").arg(currentLayerName()) : tr("“%1” is hidden.").arg(currentLayerName()), QString());
        return;
    }
    useColour(colour());
}

void PaintApp::clearSelection()
{
    if (!m_doc->clearSelection()) {
        const QString why = m_doc->paintBlocker();
        if (!why.isEmpty()) emit toast(why == QLatin1String("locked") ? tr("“%1” is locked.").arg(currentLayerName()) : tr("“%1” is hidden.").arg(currentLayerName()), QString());
    }
}

QString PaintApp::selectionNote() const
{
    if (!m_doc->hasSelection()) return tr("Nothing is selected yet. Click the picture, or drag across it.");
    const QRect r = m_doc->selectionHardBounds();
    const int soft = m_doc->feather();
    return soft > 0 ? tr("Selected: %1 × %2 px, with a %3 px soft edge.").arg(r.width()).arg(r.height()).arg(soft)
                    : tr("Selected: %1 × %2 px.").arg(r.width()).arg(r.height());
}

bool PaintApp::drawText(qreal x, qreal y, const QString &text, const QString &family)
{
    const QString why = m_doc->paintBlocker();
    if (!why.isEmpty()) {
        emit toast(why == QLatin1String("locked") ? tr("“%1” is locked.").arg(currentLayerName()) : tr("“%1” is hidden.").arg(currentLayerName()), QString());
        return false;
    }
    QFont font(family);
    font.setPixelSize(std::max(4, m_settings.value(QStringLiteral("text.size")).toInt()));
    font.setBold(m_settings.value(QStringLiteral("text.bold")).toBool());
    if (!m_doc->drawText(QPointF(x, y), text, font, colour())) return false;
    useColour(colour());
    return true;
}

// ---- adjust ----------------------------------------------------------------------------------------------

bool PaintApp::adjustPending() const { return !adjustFrom(m_adjust).isIdentity(); }

void PaintApp::startAdjust()
{
    m_adjusting = true;
    m_adjust = identityAdjust();
    m_doc->clearPreview();
    updateHistogram();
    emit adjustChanged();
}

void PaintApp::endAdjust()
{
    if (!m_adjusting) return;
    m_adjusting = false;
    m_adjust = identityAdjust();
    m_doc->clearPreview();
    emit adjustChanged();
}

void PaintApp::setAdjust(const QString &key, qreal value)
{
    if (!m_adjusting) startAdjust();
    m_adjust[key] = value;
    emit adjustChanged();
    m_previewTimer.start();
}

void PaintApp::resetAdjust()
{
    m_adjust = identityAdjust();
    m_doc->clearPreview();
    emit adjustChanged();
}

void PaintApp::keepAdjust()
{
    const Adjust a = adjustFrom(m_adjust);
    if (a.isIdentity()) return;
    m_previewTimer.stop();
    const QString why = m_doc->paintBlocker();
    if (why == QLatin1String("locked")) {
        emit toast(tr("“%1” is locked.").arg(currentLayerName()), tr("Unlock it to change it."));
        return;
    }
    m_doc->setPreview(m_doc->adjustedLayer(a));
    m_doc->applyPreview(tr("Adjust"));
    m_adjust = identityAdjust();
    emit adjustChanged();
    updateHistogram();
}

void PaintApp::updateHistogram()
{
    const Layer *l = m_doc->current();
    QVariantList h;
    if (l) {
        const QList<qreal> bins = Paint::histogram(l->image, m_doc->selectionMask(), 51);
        const qreal top = bins.isEmpty() ? 0 : *std::max_element(bins.begin(), bins.end());
        for (qreal v : bins) h << (top > 0 ? v / top : 0.0);
    }
    m_histogram = h;
    emit histogramChanged();
}

void PaintApp::updatePreview()
{
    if (m_adjusting) {
        const Adjust a = adjustFrom(m_adjust);
        if (a.isIdentity() || !m_settings.value(QStringLiteral("adjust.preview")).toBool()) m_doc->clearPreview();
        else m_doc->setPreview(m_doc->adjustedLayer(a));
        return;
    }
    if (m_filtering && m_filterPending) {
        if (!m_settings.value(QStringLiteral("filter.preview")).toBool()) {
            m_doc->clearPreview();
            return;
        }
        const QString kind = m_settings.value(QStringLiteral("filter.kind")).toString();
        m_doc->setPreview(m_doc->filteredLayer(filterFromId(kind), m_settings.value(QStringLiteral("filter.") + kind).toInt()));
    }
}

// ---- filters ---------------------------------------------------------------------------------------------

void PaintApp::startFilters()
{
    m_filtering = true;
    m_filterPending = true;
    ++m_filterRev;
    emit filterRevChanged();
    emit filterChanged();
    m_previewTimer.start();
}

void PaintApp::setFilter(const QString &kind)
{
    set(QStringLiteral("filter.kind"), kind);
    m_filtering = true;
    m_filterPending = true;
    emit filterChanged();
    m_previewTimer.start();
}

void PaintApp::setFilterStrength(int value)
{
    const QString kind = m_settings.value(QStringLiteral("filter.kind")).toString();
    m_settings[QStringLiteral("filter.") + kind] = value;
    emit settingsChanged();
    scheduleWrite();
    m_filterPending = true;
    emit filterChanged();
    m_previewTimer.start();
}

void PaintApp::applyFilter()
{
    const QString kind = m_settings.value(QStringLiteral("filter.kind")).toString();
    const QString why = m_doc->paintBlocker();
    if (why == QLatin1String("locked")) {
        emit toast(tr("“%1” is locked.").arg(currentLayerName()), tr("Unlock it to change it."));
        return;
    }
    m_previewTimer.stop();
    m_doc->setPreview(m_doc->filteredLayer(filterFromId(kind), m_settings.value(QStringLiteral("filter.") + kind).toInt()));
    const QString names[] = {tr("Blur"), tr("Sharpen"), tr("Pixelate"), tr("Grain")};
    m_doc->applyPreview(names[int(filterFromId(kind))]);
    m_filterPending = false;
    emit filterChanged();
}

void PaintApp::cancelFilter()
{
    m_previewTimer.stop();
    if (m_filtering) m_doc->clearPreview();
    m_filterPending = false;
    emit filterChanged();
}

QString PaintApp::filterNote() const
{
    const QString kind = m_settings.value(QStringLiteral("filter.kind")).toString();
    const bool sel = m_doc->hasSelection();
    if (kind == QLatin1String("pixelate"))
        return sel ? tr("The picture shows the selection pixelated as you change the block size; nothing changes until you press Apply.")
                   : tr("The picture shows the layer pixelated as you change the block size; nothing changes until you press Apply.");
    if (kind == QLatin1String("sharpen"))
        return sel ? tr("The picture shows the selection sharpened as you change the strength; nothing changes until you press Apply.")
                   : tr("The picture shows the layer sharpened as you change the strength; nothing changes until you press Apply.");
    if (kind == QLatin1String("grain"))
        return sel ? tr("The picture shows grain on the selection as you change the strength; nothing changes until you press Apply.")
                   : tr("The picture shows grain on the layer as you change the strength; nothing changes until you press Apply.");
    return sel ? tr("The picture shows the selection softened as you change the strength; nothing changes until you press Apply.")
               : tr("The picture shows the layer softened as you change the strength; nothing changes until you press Apply.");
}

// ---- the design's demo, for --screenshot -------------------------------------------------------------------

void PaintApp::setUpDemo(const QString &step)
{
    g_persist = false;
    const Picture pic = eveningLake();
    m_doc->load(pic.size, pic.layers, pic.current);
    m_doc->setPath(QDir(picturesFolder()).filePath(QStringLiteral("Evening lake.ora")));
    m_settings[QStringLiteral("colour")] = QStringLiteral("#FBCFE8");
    m_settings[QStringLiteral("colour2")] = QStringLiteral("#FFFFFF");
    m_settings[QStringLiteral("recent")] = QStringList{"#FBCFE8", "#FDE68A", "#F472B6", "#7C3AED", "#5B21B6", "#3B0764", "#1E1033", "#FFFFFF"};
    m_settings[QStringLiteral("tool")] = QStringLiteral("brush");
    m_settings[QStringLiteral("brush.preset")] = QStringLiteral("softround");
    m_settings[QStringLiteral("brush.size")] = 24;
    m_settings[QStringLiteral("brush.opacity")] = 85;
    m_settings[QStringLiteral("brush.softness")] = 100;
    m_settings[QStringLiteral("select.tolerance")] = 32;
    m_settings[QStringLiteral("select.feather")] = 4;
    m_settings[QStringLiteral("select.touching")] = true;
    auto layerNamed = [&](const char *name) {
        const QString n = QCoreApplication::translate("Paint::Demo", name);
        for (int i = 0; i < m_doc->layers().size(); ++i) if (m_doc->layers()[i].name == n) return i;
        return m_doc->currentIndex();
    };
    if (step == QLatin1String("Layers")) {
        m_doc->setCurrent(layerNamed("Glow"));
    } else if (step == QLatin1String("Tidy shapes")) {
        m_settings[QStringLiteral("brush.preset")] = QStringLiteral("round");
        m_settings[QStringLiteral("brush.size")] = 8;
        m_settings[QStringLiteral("brush.opacity")] = 100;
        m_settings[QStringLiteral("brush.softness")] = 0;
        m_settings[QStringLiteral("tidy.on")] = true;
        m_settings[QStringLiteral("tidy.fill")] = QStringLiteral("both");
    } else if (step == QLatin1String("Selections")) {
        m_settings[QStringLiteral("tool")] = QStringLiteral("wand");
        m_doc->setCurrent(layerNamed("Sky and lake"));
        m_doc->setFeather(4);
        m_doc->selectMask(floodMask(m_doc->composite(), QPoint(300, 120), 32, Reach::Spread), tr("Magic wand"));
    } else if (step == QLatin1String("Adjust")) {
        m_settings[QStringLiteral("tool")] = QStringLiteral("adjust");
        m_doc->setCurrent(layerNamed("Sky and lake"));
    } else if (step == QLatin1String("Filters")) {
        m_settings[QStringLiteral("tool")] = QStringLiteral("filters");
        m_settings[QStringLiteral("filter.kind")] = QStringLiteral("pixelate");
        m_settings[QStringLiteral("filter.pixelate")] = 20;
        m_settings[QStringLiteral("filter.preview")] = true;
        m_doc->setCurrent(layerNamed("Hills"));
        m_doc->setFeather(0);
        m_settings[QStringLiteral("select.feather")] = 0;
        m_doc->selectRect(QRect(180, 170, 160, 120));
    } else if (step == QLatin1String("New and save")) {
        m_doc->setPath(QString());
    } else if (step.startsWith(QLatin1String("tool:"))) {
        // Developers: a tool's own bar and panel (--step tool:shapes)
        m_settings[QStringLiteral("tool")] = step.mid(5);
    }
    m_doc->setModified(false);
    emit settingsChanged();
    emit fileChanged();
}

QVariantList PaintApp::demoStroke() const
{
    QVariantList out;
    for (const QPointF &p : wobblyCircle(QPointF(200, 92), 36)) out << p;
    return out;
}

void PaintApp::setPersist(bool on) { g_persist = on; }

// ---- D-Bus -----------------------------------------------------------------------------------------------

Service::Service(PaintApp *app) : QObject(app), m_app(app) {}

bool Service::registerOnBus()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return false;
    // org.freedesktop.Application too: a second start hands over its activation token
    new ferrix::AppActivation(this);
    if (!bus.registerObject(QStringLiteral("/org/ferrix/Paint"), this, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportAdaptors)) return false;
    if (!bus.registerService(QStringLiteral("org.ferrix.Paint"))) {
        bus.unregisterObject(QStringLiteral("/org/ferrix/Paint"));
        return false;
    }
    return true;
}

bool Service::Open(const QStringList &paths)
{
    QStringList usable;
    for (const QString &p : paths) {
        const QFileInfo fi(p.startsWith(QLatin1String("file:")) ? QUrl(p).toLocalFile() : p);
        if (fi.isAbsolute() && fi.isFile() && !fileKindOf(fi.fileName()).isEmpty()) usable << fi.absoluteFilePath();
    }
    if (usable.isEmpty()) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Open needs the full paths of .ora, PNG, JPEG or WebP pictures"));
        return false;
    }
    emit m_app->raiseRequested();
    // The window asks about unsaved changes first
    emit m_app->openRequested(usable);
    return true;
}

void Service::Activate() { emit m_app->raiseRequested(); }
}
