#include "app.h"
#include "appactivation.h"

#include "editengine.h"
#include "editsession.h"
#include "imagesave.h"
#include "loader.h"
#include "lossless.h"
#include "meta.h"
#include "askopener.h"
#include "opener.h"
#include "pictureview.h"
#include "printing.h"
#include "printservice.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QImageReader>
#include <QSet>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMimeData>
#include <QMimeDatabase>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <QtConcurrent>

namespace Pictures
{
namespace
{
bool g_persist = true;

QString settingsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/zirah/pictures.json";
}

QString bytesText(qint64 b)
{
    return QLocale().formattedDataSize(b, 1, QLocale::DataSizeTraditionalFormat);
}

QString coordText(double v, bool lat)
{
    const QChar hemi = lat ? (v >= 0 ? 'N' : 'S') : (v >= 0 ? 'E' : 'W');
    return QStringLiteral("%1° %2").arg(QString::number(std::abs(v), 'f', 2), hemi);
}

const QVariantMap kDefaults{
    {"sort", "taken"}, {"descending", false}, {"slideInterval", 5}, {"slideEffect", "pan"}, {"slideShuffle", false},
    {"slideRepeat", true}, {"showInfo", false}, {"exportKind", "jpeg"}, {"exportQuality", 85}, {"keepDetails", true},
    {"keepLocation", false}, {"sRGB", true}, {"printPaper", "A4"}, {"printLayout", "fit"}};
}

void PicturesApp::setPersist(bool on) { g_persist = on; }

PicturesApp *PicturesApp::instance()
{
    static PicturesApp *app = new PicturesApp(qApp);
    return app;
}

PicturesApp *PicturesApp::create(QQmlEngine *, QJSEngine *)
{
    PicturesApp *app = instance();
    QJSEngine::setObjectOwnership(app, QJSEngine::CppOwnership);
    return app;
}

PicturesApp::PicturesApp(QObject *parent) : QObject(parent), m_folder(new FolderModel(this)), m_editor(new EditSession(this))
{
    loadSettings();
    m_folder->setSortBy(m_settings.value("sort").toString());
    m_folder->setDescending(m_settings.value("descending").toBool());
    // The list sorted again (dates read, a rename): the same picture stays current
    connect(m_folder, &FolderModel::reordered, this, &PicturesApp::currentChanged);
    connect(m_folder, &FolderModel::countChanged, this, [this] {
        if (!m_path.isEmpty() && !QFileInfo::exists(m_path) && m_folder->count() > 0) {
            // Deleted elsewhere: show the one that took its place
            go(qMin(index() < 0 ? 0 : index(), m_folder->count() - 1));
        }
        emit currentChanged();
    });
    connect(m_editor, &EditSession::saved, this, [this](const QString &path) {
        PictureCache::instance()->forget(path);
        m_folder->added(path);
        emit pictureChanged(path);
        if (path != m_path) setCurrent(path);
        else readInfo();
    });
}

QString PicturesApp::name() const { return QFileInfo(m_path).fileName(); }
QString PicturesApp::suffix() const { return QFileInfo(m_path).suffix(); }
int PicturesApp::index() const { return m_folder->indexOf(m_path); }
bool PicturesApp::canTurn() const { return !m_path.isEmpty() && canTurnInPlace(m_path); }

QString PicturesApp::picturesFolder() const
{
    return QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
}

// ---- going through pictures ------------------------------------------------------------------

bool PicturesApp::open(const QString &path)
{
    const QFileInfo fi(path.startsWith(QLatin1String("file:")) ? QUrl(path).toLocalFile() : path);
    if (fi.isDir()) {
        m_folder->setFolder(fi.absoluteFilePath());
        if (m_folder->count() > 0) setCurrent(m_folder->pathAt(0));
        return m_folder->count() > 0;
    }
    if (!fi.isFile()) return false;
    m_folder->setFolder(fi.absolutePath());
    setCurrent(fi.absoluteFilePath());
    return true;
}

void PicturesApp::openList(const QString &title, const QStringList &paths, const QString &path)
{
    m_folder->setList(title, paths);
    if (m_folder->count() > 0) setCurrent(m_folder->indexOf(path) >= 0 ? path : m_folder->pathAt(0));
}

void PicturesApp::setCurrent(const QString &path)
{
    if (path == m_path) return;
    m_path = path;
    m_info.clear();
    emit infoChanged();
    emit currentChanged();
    // Read the neighbours ahead, so the arrows don't wait
    PictureCache::instance()->prefetch({neighbour(1), neighbour(-1)});
    if (m_settings.value("showInfo").toBool()) readInfo();
}

void PicturesApp::go(int i)
{
    if (m_folder->count() == 0) return;
    setCurrent(m_folder->pathAt(qBound(0, i, m_folder->count() - 1)));
}

void PicturesApp::next()
{
    const int n = m_folder->count();
    if (n == 0) return;
    const int i = index();
    go(i < 0 ? 0 : (i + 1) % n);
}

void PicturesApp::previous()
{
    const int n = m_folder->count();
    if (n == 0) return;
    const int i = index();
    go(i < 0 ? 0 : (i - 1 + n) % n);
}

void PicturesApp::first() { go(0); }
void PicturesApp::last() { go(m_folder->count() - 1); }

QString PicturesApp::neighbour(int delta) const
{
    const int n = m_folder->count();
    const int i = index();
    if (n < 2 || i < 0) return {};
    return m_folder->pathAt(((i + delta) % n + n) % n);
}

void PicturesApp::setSort(const QString &by)
{
    if (by == m_folder->sortBy()) m_folder->setDescending(!m_folder->descending());
    else {
        m_folder->setSortBy(by);
        m_folder->setDescending(false);
    }
    set("sort", m_folder->sortBy());
    set("descending", m_folder->descending());
}

// ---- Info ------------------------------------------------------------------------------------

void PicturesApp::readInfo()
{
    if (m_path.isEmpty()) return;
    const quint64 ticket = ++m_infoTicket;
    const QString path = m_path;
    auto *w = new QFutureWatcher<QVariantMap>(this);
    connect(w, &QFutureWatcher<QVariantMap>::finished, this, [this, w, ticket] {
        const QVariantMap m = w->result();
        w->deleteLater();
        if (ticket != m_infoTicket) return;
        m_info = m;
        emit infoChanged();
    });
    w->setFuture(QtConcurrent::run([path] {
        QVariantMap m;
        const QFileInfo fi(path);
        const Details d = readDetails(path);
        QImageReader reader(path);
        reader.setAutoTransform(true);
        QSize size = reader.size();
        if (reader.transformation() & QImageIOHandler::TransformationRotate90) size.transpose();
        const QImage small = thumbnail(path, 512);
        if (!size.isValid() || isRaw(path) || isUnmarkedKind(path)) {
            const Loaded l = load(path, 0, 64);
            if (l.size.isValid()) size = l.size;
        }
        m["ok"] = true;
        m["name"] = fi.completeBaseName();
        m["suffix"] = fi.suffix().isEmpty() ? QString() : '.' + fi.suffix();
        m["kind"] = kindName(path);
        m["width"] = size.width();
        m["height"] = size.height();
        m["sizeText"] = size.isValid() ? QStringLiteral("%1 × %2").arg(size.width()).arg(size.height()) : QString();
        m["megapixels"] = size.isValid() ? QStringLiteral("%1 MP").arg(QString::number(size.width() * qreal(size.height()) / 1e6, 'f', 1)) : QString();
        m["bytesText"] = bytesText(fi.size());
        m["folderText"] = QDir(fi.absolutePath()) == QDir(QStandardPaths::writableLocation(QStandardPaths::HomeLocation))
                              ? QObject::tr("Home")
                              : QDir(fi.absolutePath()).dirName();
        const QDateTime when = d.taken.isValid() ? d.taken : fi.lastModified();
        m["taken"] = QLocale().toString(when, QStringLiteral("dddd d MMM yyyy, HH:mm"));
        m["takenLabel"] = d.taken.isValid() ? QObject::tr("taken") : QObject::tr("changed");
        m["camera"] = d.camera;
        m["lens"] = d.lens.isEmpty() ? d.focal : d.lens;
        m["focal"] = d.focal;
        QVariantList exif;
        if (!d.aperture.isEmpty()) exif << QVariantMap{{"v", d.aperture}, {"l", QObject::tr("aperture")}};
        if (!d.shutter.isEmpty()) exif << QVariantMap{{"v", d.shutter}, {"l", QObject::tr("seconds")}};
        if (!d.iso.isEmpty()) exif << QVariantMap{{"v", d.iso}, {"l", QStringLiteral("ISO")}};
        if (!d.exposureBias.isEmpty()) exif << QVariantMap{{"v", d.exposureBias}, {"l", QObject::tr("exposure")}};
        else if (!d.focal.isEmpty()) exif << QVariantMap{{"v", d.focal}, {"l", QObject::tr("lens")}};
        m["exif"] = exif;
        m["hasLocation"] = d.hasLocation;
        if (d.hasLocation) {
            m["latText"] = coordText(d.latitude, true);
            m["lonText"] = coordText(d.longitude, false);
            m["lat"] = d.latitude;
            m["lon"] = d.longitude;
            // On the world map drawn in QML (450 × 175, from 82° N to 58° S)
            m["mapX"] = (d.longitude + 180.0) / 360.0 * 450.0;
            m["mapY"] = 102.5 - 1.25 * d.latitude;
        }
        m["profile"] = d.colourProfile;
        m["detailCount"] = d.count;
        m["all"] = d.all;
        m["inPlace"] = canEditInPlace(path);
        if (!small.isNull()) {
            const QList<qreal> h = histogram(small, 40);
            QVariantList hv;
            for (qreal v : h) hv << v;
            m["histogram"] = hv;
            // Clipped highlights: the brightest bucket of light holds more than 2% of the picture
            int bright = 0, total = 0;
            const QImage g = small.convertToFormat(QImage::Format_Grayscale8);
            for (int y = 0; y < g.height(); ++y) {
                const uchar *s = g.constScanLine(y);
                for (int x = 0; x < g.width(); ++x, ++total) bright += s[x] >= 254;
            }
            m["clipped"] = total > 0 && bright > total / 50;
        }
        return m;
    }));
}

QString PicturesApp::removeLocation(bool copy)
{
    if (m_path.isEmpty()) return {};
    const QFileInfo fi(m_path);
    const QString target = copy || !canEditInPlace(m_path) ? fi.absolutePath() + '/' + fi.completeBaseName() + tr(" (no location)") + '.' + fi.suffix() : QString();
    const QString err = Pictures::removeLocation(m_path, target);
    if (!err.isEmpty()) return err;
    PictureCache::instance()->forget(m_path);
    if (!target.isEmpty()) {
        m_folder->added(target);
        emit toast(tr("A copy without the location"), QFileInfo(target).fileName(), QString());
    } else {
        emit toast(tr("Location removed"), tr("“%1” no longer says where it was taken.").arg(fi.fileName()), QString());
    }
    readInfo();
    return {};
}

QString PicturesApp::removeAllDetails(bool copy)
{
    if (m_path.isEmpty()) return {};
    const QFileInfo fi(m_path);
    const QString target = copy || !canEditInPlace(m_path) ? fi.absolutePath() + '/' + fi.completeBaseName() + tr(" (no details)") + '.' + fi.suffix() : QString();
    const QString err = Pictures::removeAllDetails(m_path, target);
    if (!err.isEmpty()) return err;
    PictureCache::instance()->forget(m_path);
    if (!target.isEmpty()) {
        m_folder->added(target);
        emit toast(tr("A copy without details"), QFileInfo(target).fileName(), QString());
    } else {
        emit toast(tr("Details removed"), tr("Camera, time and location are gone from “%1”.").arg(fi.fileName()), QString());
    }
    readInfo();
    return {};
}

QString PicturesApp::mapLink() const
{
    if (!m_info.value("hasLocation").toBool()) return {};
    const double lat = m_info.value("lat").toDouble(), lon = m_info.value("lon").toDouble();
    return QStringLiteral("https://www.openstreetmap.org/?mlat=%1&mlon=%2#map=14/%1/%2").arg(lat, 0, 'f', 5).arg(lon, 0, 'f', 5);
}

QString PicturesApp::showOnMap()
{
    const QString link = mapLink();
    if (link.isEmpty()) return {};
    // The web browser, started by zirah-open (Pictures' walls let it run nothing else
    // for links)
    return zirah::askOpener({QStringLiteral("url"), link});
}

// ---- the ⋯ menu ------------------------------------------------------------------------------

QString PicturesApp::rename(const QString &newBaseName)
{
    const QString base = newBaseName.trimmed();
    if (m_path.isEmpty() || base.isEmpty()) return {};
    if (base.contains('/') || base == "." || base == "..") return tr("A name can't have a / in it.");
    const QFileInfo fi(m_path);
    const QString to = fi.absolutePath() + '/' + base + (fi.suffix().isEmpty() ? QString() : '.' + fi.suffix());
    if (to == m_path) return {};
    if (QFileInfo::exists(to)) return tr("There's already a picture called “%1” here.").arg(QFileInfo(to).fileName());
    if (!QFile::rename(m_path, to)) return tr("Couldn't rename it (is the folder read-only?).");
    PictureCache::instance()->forget(m_path);
    m_folder->renamed(m_path, to);
    m_path = to;
    emit currentChanged();
    readInfo();
    return {};
}

QString PicturesApp::trash()
{
    if (m_path.isEmpty()) return {};
    const QString from = m_path;
    const int i = index();
    QString inTrash;
    if (!QFile::moveToTrash(from, &inTrash)) return tr("Couldn't move it to Trash (is it on a drive without a Trash?).");
    m_lastTrashedFrom = from;
    m_lastTrashedTo = inTrash;
    m_lastTrashedName = QFileInfo(from).fileName();
    emit trashChanged();
    PictureCache::instance()->forget(from);
    m_folder->removed(from);
    m_path.clear();
    if (m_folder->count() > 0) go(qMin(i, m_folder->count() - 1));
    else emit currentChanged();
    emit toast(tr("“%1” moved to Trash").arg(m_lastTrashedName), QString(), QStringLiteral("undo"));
    return {};
}

QString PicturesApp::undoTrash()
{
    if (m_lastTrashedTo.isEmpty()) return {};
    if (QFileInfo::exists(m_lastTrashedFrom)) return tr("Something new is called “%1” now.").arg(m_lastTrashedName);
    if (!QFile::rename(m_lastTrashedTo, m_lastTrashedFrom)) return tr("Couldn't put it back.");
    // The Trash's note about it goes too
    const QFileInfo t(m_lastTrashedTo);
    QFile::remove(t.absolutePath() + "/../info/" + t.fileName() + ".trashinfo");
    const QString back = m_lastTrashedFrom;
    m_lastTrashedFrom.clear();
    m_lastTrashedTo.clear();
    m_lastTrashedName.clear();
    emit trashChanged();
    m_folder->added(back);
    setCurrent(back);
    return {};
}

void PicturesApp::copyPicture(const QImage &shown)
{
    QImage img = shown;
    // The real thing, not the shown frame's preview, when it's quick to read
    if (!m_path.isEmpty()) {
        const Loaded l = load(m_path, 0, 0);
        if (l.error.isEmpty() && !l.frames.isEmpty() && !l.animated) img = l.frames.first().image;
    }
    if (img.isNull()) return;
    auto *mime = new QMimeData;
    mime->setImageData(img);
    mime->setUrls({QUrl::fromLocalFile(m_path)});
    QGuiApplication::clipboard()->setMimeData(mime);
    emit toast(tr("Picture copied"), tr("Paste it into another app."), QString());
}

void PicturesApp::copyPath()
{
    if (m_path.isEmpty()) return;
    QGuiApplication::clipboard()->setText(m_path);
    emit toast(tr("Path copied"), m_path, QString());
}

QString PicturesApp::setWallpaper()
{
    if (m_path.isEmpty()) return {};
    // Through zirah-open, which hands the picture to the shell (Pictures runs
    // sealed, without the session bus: src/seal)
    if (const QString why = zirah::askOpener({QStringLiteral("wallpaper"), m_path}); !why.isEmpty()) return why;
    emit toast(tr("Wallpaper set"), tr("“%1” is on your desktop.").arg(name()), QString());
    return {};
}

void PicturesApp::showInFiles(const QString &path)
{
    const QString p = path.isEmpty() ? m_path : path;
    if (p.isEmpty()) return;
    // Files at the folder with the picture picked, started by zirah-open
    const QFileInfo info(p);
    const QString why = info.isDir() ? zirah::askOpener({QStringLiteral("folder"), info.absoluteFilePath()})
                                     : zirah::askOpener({QStringLiteral("folder"), info.absolutePath(), info.fileName()});
    if (!why.isEmpty()) emit toast(tr("Files didn't open"), why, QString());
}

void PicturesApp::olderVersions()
{
    if (m_path.isEmpty()) return;
    if (const QString why = zirah::askOlderVersions(m_path); !why.isEmpty()) emit toast(tr("Files didn't open"), why, QString());
}

QVariantList PicturesApp::openWithApps() const
{
    QVariantList out;
    if (m_path.isEmpty()) return out;
    const QString mime = QMimeDatabase().mimeTypeForFile(m_path).name();
    QStringList ids = zirah::appsForType(mime);
    for (const QString &extra : {QStringLiteral("org.zirah.Paint"), QStringLiteral("org.zirah.Whiteboard")})
        if (!ids.contains(extra) && !zirah::appName(extra).isEmpty() && zirah::appName(extra) != extra) ids << extra;
    for (const QString &id : std::as_const(ids)) {
        if (id == QLatin1String("org.zirah.Pictures")) continue;
        out.append(QVariantMap{{"id", id}, {"name", zirah::appName(id)}, {"icon", zirah::appIcon(id)}});
    }
    return out;
}

QString PicturesApp::openWith(const QString &appId)
{
    if (m_path.isEmpty()) return {};
    // Started by zirah-open, which checks the app opens this kind of file (Pictures' walls
    // let it start nothing itself)
    return zirah::askOpener({QStringLiteral("with"), appId, m_path});
}

QString PicturesApp::openInPaint()
{
    return openWith(QStringLiteral("org.zirah.Paint"));
}

QString PicturesApp::saveFrame(const QImage &frame, int index)
{
    if (m_path.isEmpty() || frame.isNull()) return {};
    const QFileInfo fi(m_path);
    QString target = fi.absolutePath() + '/' + tr("%1 frame %2").arg(fi.completeBaseName()).arg(index + 1) + QStringLiteral(".png");
    if (!QFileInfo(fi.absolutePath()).isWritable()) target = picturesFolder() + '/' + QFileInfo(target).fileName();
    for (int n = 2; QFileInfo::exists(target) && n < 1000; ++n) target = QFileInfo(target).absolutePath() + '/' + tr("%1 frame %2 (%3)").arg(fi.completeBaseName()).arg(index + 1).arg(n) + QStringLiteral(".png");
    if (!frame.save(target, "PNG")) return tr("The frame couldn't be saved.");
    m_folder->added(target);
    emit toast(tr("Frame saved"), QFileInfo(target).fileName(), QString());
    return {};
}

QString PicturesApp::turn(const QString &how)
{
    if (m_path.isEmpty()) return {};
    const Turn t = how == QLatin1String("left") ? Turn::Left : how == QLatin1String("half") ? Turn::Half
                 : how == QLatin1String("across") ? Turn::FlipAcross : how == QLatin1String("updown") ? Turn::FlipUpDown : Turn::Right;
    const QString err = turnFile(m_path, t);
    if (!err.isEmpty()) return err;
    PictureCache::instance()->forget(m_path);
    emit pictureChanged(m_path);
    return {};
}

void PicturesApp::makePrintPdf(const QStringList &paths, const QVariantMap &options, bool full)
{
    const QStringList list = paths.isEmpty() ? QStringList{m_path} : paths;
    const QString out = PrintService::newWorkFile();
    const quint64 ticket = ++m_printTicket;
    auto *w = new QFutureWatcher<QString>(this);
    connect(w, &QFutureWatcher<QString>::finished, this, [this, w, out, full, ticket] {
        const QString err = w->result();
        w->deleteLater();
        // A newer preview was asked for meanwhile: this one is stale (the printed one never is)
        if (!full && ticket != m_printTicket) return;
        emit printPdfReady(err.isEmpty() ? out : QString(), full, err);
    });
    w->setFuture(QtConcurrent::run([list, options, full, out] { return writePrintPdf(list, options, full, out); }));
}

void PicturesApp::printed(const QVariantMap &options)
{
    set("printPaper", options.value("paper"));
    set("printLayout", options.value("layout"));
}

int PicturesApp::printPages(int pictures, const QString &layout) const
{
    return pagesFor(pictures, layout);
}

QVariantList PicturesApp::formats() const
{
    QSet<QString> saves;
    for (const SaveKind &k : saveKinds())
        if (k.available) saves << k.name;
    auto group = [&](const QString &title, const QString &note, const QString &icon, const QString &hue, const QStringList &kinds) {
        QVariantList ks;
        for (const QString &k : kinds) ks << QVariantMap{{"name", k}, {"saves", saves.contains(k)}};
        return QVariantMap{{"title", title}, {"note", note}, {"icon", icon}, {"hue", hue}, {"kinds", ks}};
    };
    return {
        group(tr("Everyday"), tr("from the web, mail and other computers"), "image", "#2563EB", {"JPEG", "PNG", "GIF", "WebP", "BMP", "ICO", "TGA"}),
        group(tr("From phones"), tr("iPhone and Android"), "camera", "#7C3AED", {"HEIC", "HEIF", "AVIF", "JPEG XL"}),
        group(tr("Camera raw"), tr("LibRaw: over 1,000 cameras; edits save as JPEG, TIFF …"), "camera", "#B45309", {"DNG", "CR2", "CR3", "NEF", "ARW", "RAF", "ORF", "RW2", "PEF", "SRW"}),
        group(tr("Print and design"), tr("layered files show their flattened picture"), "layers", "#0F766E", {"TIFF", "PSD", "XCF", "Krita", "OpenRaster", "JPEG 2000", "OpenEXR", "Radiance HDR", "PCX"}),
        group(tr("Moving pictures"), tr("play, pause, frame by frame"), "play", "#DB2777", {"GIF", "WebP", "APNG", "AVIF", "JPEG XL", "Animated cursor"}),
        group(tr("Drawings and the rest"), tr("SVG drawn by librsvg, sharp at any zoom"), "pen", "#475569", {"SVG", "QOI", "PPM", "DDS", "XPM", "ICNS", "WBMP", "SGI", "Softimage PIC"})};
}

// ---- settings --------------------------------------------------------------------------------

void PicturesApp::loadSettings()
{
    m_settings = kDefaults;
    QFile f(settingsPath());
    if (g_persist && f.open(QIODevice::ReadOnly)) {
        const QVariantMap saved = QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
        for (auto it = saved.begin(); it != saved.end(); ++it) m_settings.insert(it.key(), it.value());
    }
}

void PicturesApp::saveSettings()
{
    if (!g_persist) return;
    QDir().mkpath(QFileInfo(settingsPath()).path());
    QSaveFile f(settingsPath());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject::fromVariantMap(m_settings)).toJson());
    f.commit();
}

void PicturesApp::set(const QString &key, const QVariant &value)
{
    if (m_settings.value(key) == value) return;
    m_settings.insert(key, value);
    saveSettings();
    emit settingsChanged();
    if (key == QLatin1String("showInfo") && value.toBool()) readInfo();
}

// ---- D-Bus -----------------------------------------------------------------------------------

Service::Service(PicturesApp *app) : QObject(app), m_app(app) {}

bool Service::registerOnBus()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return false;
    // org.freedesktop.Application too: a second start hands over its activation token
    new zirah::AppActivation(this);
    if (!bus.registerObject(QStringLiteral("/org/zirah/Pictures"), this, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportAdaptors)) return false;
    if (!bus.registerService(QStringLiteral("org.zirah.Pictures"))) {
        bus.unregisterObject(QStringLiteral("/org/zirah/Pictures"));
        return false;
    }
    return true;
}

bool Service::Open(const QStringList &paths)
{
    QStringList usable;
    for (const QString &p : paths) {
        const QFileInfo fi(p.startsWith(QLatin1String("file:")) ? QUrl(p).toLocalFile() : p);
        if (fi.isAbsolute() && (fi.isDir() || (fi.isFile() && isPicture(fi.filePath())))) usable << fi.absoluteFilePath();
    }
    if (usable.isEmpty()) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Open needs the full paths of pictures or a folder"));
        return false;
    }
    emit m_app->openRequested(usable);
    return true;
}

void Service::Activate() { emit m_app->raiseRequested(); }
}
