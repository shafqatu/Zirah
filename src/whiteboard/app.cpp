#include "app.h"
#include "printservice.h"
#ifdef QT_DBUS_LIB
#include "appactivation.h"
#endif

#include "export.h"

#include <QBuffer>
#include <QCoreApplication>
#ifdef QT_DBUS_LIB
#include <QDBusConnection>
#endif
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <algorithm>

namespace Wb
{
namespace
{
QString configPath()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (base.isEmpty()) base = QDir::homePath() + QStringLiteral("/.config");
    return base + QStringLiteral("/zirah/whiteboard.json");
}

QStringList pictureSuffixes()
{
    QStringList list{"png", "jpg", "jpeg", "webp", "gif", "bmp"};
    // Phones' photos, where this Qt reads them (on the Mac it does)
    if (QImageReader::supportedImageFormats().contains("heic")) list << "heic" << "heif";
    return list;
}
}

WhiteboardApp *WhiteboardApp::instance()
{
    static WhiteboardApp *app = new WhiteboardApp(qApp);
    return app;
}

WhiteboardApp *WhiteboardApp::create(QQmlEngine *, QJSEngine *)
{
    WhiteboardApp *app = instance();
    QJSEngine::setObjectOwnership(app, QJSEngine::CppOwnership);
    return app;
}

QString WhiteboardApp::settingsFile() { return configPath(); }

WhiteboardApp::WhiteboardApp(QObject *parent) : QObject(parent)
{
    m_settingsPath = configPath();
    m_board = new Board(this);
    m_board->setAutoSave(true);
    loadSettings();
    connect(m_board, &Board::saveStateChanged, this, [this] {
        if (m_board->saveState() == QLatin1String("saved")) remember(m_board->path());
        if (m_board->saveState() == QLatin1String("error"))
            emit toast(tr("“%1” couldn't be saved: %2").arg(m_board->name(), m_board->saveError()), QString());
    });
    connect(m_board, &Board::pathChanged, this, [this] {
        if (!m_board->path().isEmpty()) remember(m_board->path());
        emit recentChanged();
    });
    connect(qApp, &QCoreApplication::aboutToQuit, this, &WhiteboardApp::saveNow);
    // Sharing (share.h). A guest's own board is saved and set aside while they
    // are on someone else's, and comes back when that ends
    m_share = new Share(m_board, this);
    m_ai = new AiBridge(m_board, this);
    m_aiApps = new AiConnect(this);
    connect(m_ai, &AiBridge::openRequested, this, [this](const QString &path) { openBoard(path); });
    connect(m_ai, &AiBridge::activityChanged, this, [this] {
        if (m_canvas) m_canvas->setGlow(m_ai->glow());
        // Guests see the bot's sign too
        m_share->showBot(m_ai->editing() ? QVariantMap{{"name", m_ai->client()}, {"x", m_ai->x()}, {"y", m_ai->y()}, {"page", m_ai->page()}, {"ids", m_ai->glow()}}
                                         : QVariantMap{});
    });
    connect(m_share, &Share::joining, this, [this] {
        if (m_board->hasUnsavedChanges() || (m_board->path().isEmpty() && m_board->count() > 0)) m_board->save();
        m_ownBoard = m_board->path();
    });
    connect(m_share, &Share::left, this, [this] {
        QString error;
        if (!m_ownBoard.isEmpty() && QFileInfo(m_ownBoard).isFile()) m_board->open(m_ownBoard, &error);
        m_ownBoard.clear();
        if (m_canvas) m_canvas->clearSelection();
        emit recentChanged();
    });
    connect(qApp, &QCoreApplication::aboutToQuit, m_share, [this] {
        if (m_share->hosting()) m_share->stop();
        else if (m_share->active()) m_share->leave();
    });
    // The organization's settings again whenever Whiteboard comes to the front
    // (a profile or the file may have changed meanwhile)
    if (auto *gui = qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
        connect(gui, &QGuiApplication::applicationStateChanged, this, [](Qt::ApplicationState s) {
            if (s == Qt::ApplicationActive) Policy::instance()->reload();
        });
}

void WhiteboardApp::loadSettings()
{
    QFile f(m_settingsPath);
    if (f.open(QIODevice::ReadOnly) && f.size() < 4 * 1024 * 1024)
        m_settings = QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
    const QVariantMap defaults{{"detectShapes", true}, {"pressure", true}, {"smoothLines", true}, {"grid", true},
                               {"exportFormat", "png"}, {"exportWhat", "board"}, {"exportBackground", "paper"},
                               {"exportPaper", "light"}, {"exportSize", 2}, {"exportEmbed", true}};
    for (auto it = defaults.begin(); it != defaults.end(); ++it)
        if (!m_settings.contains(it.key())) m_settings.insert(it.key(), it.value());
    // New shapes start in the normal style with words in the normal type (13 Dec
    // 2026; they started sketchy and hand-drawn). The Style card is saved whole, so
    // a saved "sketchy" or "hand" may only be the old default: each becomes normal
    // once, and what's picked from now on stays.
    if (!m_settings.value("normalFirst").toBool()) {
        QVariantMap style = m_settings.value("defaults").toMap();
        if (style.value("style").toString() == QLatin1String("sketchy")) style.insert("style", "normal");
        if (style.value("text").toString() == QLatin1String("hand")) style.insert("text", "normal");
        if (!style.isEmpty()) m_settings.insert("defaults", style);
        m_settings.insert("normalFirst", true);
    }
}

void WhiteboardApp::writeSettings()
{
    QDir().mkpath(QFileInfo(m_settingsPath).absolutePath());
    QSaveFile f(m_settingsPath);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject::fromVariantMap(m_settings)).toJson(QJsonDocument::Indented));
    f.commit();
}

void WhiteboardApp::set(const QString &key, const QVariant &value)
{
    if (m_settings.value(key) == value) return;
    m_settings.insert(key, value);
    writeSettings();
    emit settingsChanged();
}

void WhiteboardApp::remember(const QString &path)
{
    if (path.isEmpty()) return;
    QStringList recent = m_settings.value("recent").toStringList();
    recent.removeAll(path);
    recent.prepend(path);
    while (recent.size() > 20) recent.removeLast();
    m_settings.insert("recent", recent);
    m_settings.insert("lastBoard", path);
    writeSettings();
    emit recentChanged();
}

void WhiteboardApp::setCanvas(Canvas *c)
{
    if (m_canvas == c) return;
    m_canvas = c;
    m_ai->setCanvas(c);
    if (m_canvas) {
        m_canvas->setDefaults(m_settings.value("defaults").toMap());
        m_canvas->setDetectShapes(m_settings.value("detectShapes").toBool());
        m_canvas->setPressure(m_settings.value("pressure").toBool());
        m_canvas->setSmoothLines(m_settings.value("smoothLines").toBool());
        m_canvas->setGrid(m_settings.value("grid").toBool());
        connect(m_canvas, &Canvas::defaultsChanged, this, [this] { set("defaults", m_canvas->defaults()); });
        connect(m_canvas, &Canvas::optionsChanged, this, [this] {
            set("detectShapes", m_canvas->detectShapes());
            set("pressure", m_canvas->pressure());
            set("smoothLines", m_canvas->smoothLines());
            set("grid", m_canvas->grid());
        });
        const QList<QByteArray> pending = m_pendingPictures;
        m_pendingPictures.clear();
        if (!pending.isEmpty())
            QTimer::singleShot(200, this, [this, pending] {
                for (const QByteArray &data : pending) {
                    if (!m_canvas || !m_canvas->addPictureBytes(data)) emit toast(tr("That isn't a picture Whiteboard can show."), QString());
                }
            });
    }
    emit canvasChanged();
}

void WhiteboardApp::start(const QString &openPath, const QStringList &pictures, bool fresh)
{
    m_ai->start();
    bool opened = false;
    // A shared board's link: one's own board opens as usual, and the window asks to join
    if (Share::isLink(openPath)) m_pendingLink = openPath.trimmed();
    else if (!openPath.isEmpty()) opened = openBoard(openPath);
    if (!opened && !fresh) {
        const QString last = m_settings.value("lastBoard").toString();
        if (!last.isEmpty() && QFileInfo(last).isFile()) {
            QString error;
            opened = m_board->open(last, &error);
        }
    }
    if (!opened) m_board->startNew();
    for (const QString &p : pictures) {
        QFile f(p);
        if (QFileInfo(p).size() <= 64LL * 1024 * 1024 && f.open(QIODevice::ReadOnly)) m_pendingPictures << f.readAll();
    }
}

QString WhiteboardApp::handFont() const
{
    const QStringList families = QFontDatabase::families();
    for (const QString &want : {QStringLiteral("Caveat"), QStringLiteral("Comic Neue")})
        for (const QString &f : families)
            if (f.compare(want, Qt::CaseInsensitive) == 0) return f;
    return QStringLiteral("DejaVu Sans");
}

// ---- boards --------------------------------------------------------------------------------

// Another board ends sharing: the host stops, a guest leaves
void WhiteboardApp::endSharing()
{
    if (m_share->hosting()) m_share->stop();
    else if (m_share->active()) m_share->leave();
}

bool WhiteboardApp::newBoard(const QString &templateName)
{
    endSharing();
    m_board->startNew();
    if (m_canvas && !templateName.isEmpty() && templateName != QLatin1String("blank")) m_canvas->applyTemplate(templateName);
    else if (m_canvas) m_canvas->showEverything();
    if (m_canvas) m_canvas->clearSelection();
    emit recentChanged();
    return true;
}

bool WhiteboardApp::openBoard(const QString &pathOrUrl)
{
    if (Share::isLink(pathOrUrl)) {
        emit joinRequested(pathOrUrl.trimmed());
        return true;
    }
    const QString path = pathOrUrl.startsWith("file:") ? QUrl(pathOrUrl).toLocalFile() : QFileInfo(pathOrUrl).absoluteFilePath();
    if (path == m_board->path() && !path.isEmpty()) return true;
    endSharing();
    QString error;
    if (!m_board->open(path, &error)) {
        emit toast(error, QString());
        return false;
    }
    if (!error.isEmpty()) emit toast(error, QString());
    if (m_board->fromPicture())
        emit toast(tr("Opened the board inside “%1”. It's saved as a board of its own; the picture stays as it was.")
                       .arg(QFileInfo(path).fileName()), QString());
    if (m_canvas) m_canvas->clearSelection();
    emit recentChanged();
    return true;
}

QString WhiteboardApp::when(const QString &path) const
{
    const QDateTime t = QFileInfo(path).lastModified();
    if (!t.isValid()) return {};
    const QDate today = QDate::currentDate();
    const QLocale loc;
    if (t.date() == today) return tr("Today, %1").arg(loc.toString(t.time(), QStringLiteral("HH:mm")));
    if (t.date() == today.addDays(-1)) return tr("Yesterday");
    if (t.date() > today.addDays(-7)) return loc.dayName(t.date().dayOfWeek());
    if (t.date().year() == today.year()) return loc.toString(t.date(), QStringLiteral("d MMMM"));
    return loc.toString(t.date(), QStringLiteral("d MMMM yyyy"));
}

QVariantList WhiteboardApp::allBoards() const
{
    QList<QFileInfo> files;
    QSet<QString> seen;
    QDirIterator it(Board::boardsFolder(), {QStringLiteral("*.") + Board::extension()}, QDir::Files);
    while (it.hasNext()) {
        const QFileInfo info(it.next());
        files << info;
        seen.insert(info.absoluteFilePath());
    }
    for (const QString &p : m_settings.value("recent").toStringList()) {
        const QFileInfo info(p);
        if (info.isFile() && !seen.contains(info.absoluteFilePath())) {
            files << info;
            seen.insert(info.absoluteFilePath());
        }
    }
    std::sort(files.begin(), files.end(), [](const QFileInfo &a, const QFileInfo &b) { return a.lastModified() > b.lastModified(); });
    QVariantList out;
    for (const QFileInfo &f : files)
        out << QVariantMap{{"name", f.completeBaseName()}, {"path", f.absoluteFilePath()}, {"when", when(f.absoluteFilePath())},
                           {"current", f.absoluteFilePath() == m_board->path()}};
    return out;
}

QVariantList WhiteboardApp::recentBoards() const
{
    QVariantList out;
    for (const QVariant &v : allBoards()) {
        if (v.toMap().value("current").toBool()) continue;
        out << v;
        if (out.size() >= 6) break;
    }
    return out;
}

void WhiteboardApp::saveNow()
{
    if (m_board->hasUnsavedChanges()) m_board->save();
}

// ---- pictures --------------------------------------------------------------------------------

bool WhiteboardApp::addPicture(const QString &pathOrUrl)
{
    const QString path = pathOrUrl.startsWith("file:") ? QUrl(pathOrUrl).toLocalFile() : pathOrUrl;
    if (!QFileInfo(path).isFile()) {
        emit toast(tr("“%1” isn't there any more.").arg(QFileInfo(path).fileName()), QString());
        return false;
    }
    emit raiseRequested();
    if (!m_canvas) {
        QFile f(path);
        if (QFileInfo(path).size() > 64LL * 1024 * 1024 || !f.open(QIODevice::ReadOnly)) return false;
        m_pendingPictures << f.readAll();
        return true;
    }
    if (!m_canvas->addPictureFile(path)) {
        emit toast(tr("“%1” isn't a picture Whiteboard can show.").arg(QFileInfo(path).fileName()), QString());
        return false;
    }
    emit toast(tr("Added from Screenshot · kept inside the board"), QString());
    return true;
}

bool WhiteboardApp::pictureHasBoard(const QString &pathOrUrl) const
{
    const QString path = pathOrUrl.startsWith("file:") ? QUrl(pathOrUrl).toLocalFile() : pathOrUrl;
    return path.endsWith(".png", Qt::CaseInsensitive) && !Board::boardInPng(path).isEmpty();
}

void WhiteboardApp::showInFiles(const QString &path) const
{
#ifdef Q_OS_MACOS
    // The Finder, with a file selected; the Boards folder is made by the first save
    if (QFileInfo(path).isDir()) QProcess::startDetached(QStringLiteral("/usr/bin/open"), {path});
    else if (QFileInfo::exists(path)) QProcess::startDetached(QStringLiteral("/usr/bin/open"), {QStringLiteral("-R"), path});
    return;
#endif
    const QString folder = QFileInfo(path).isDir() ? path : QFileInfo(path).absolutePath();
    const QString files = QStandardPaths::findExecutable("zirah-files");
    if (!files.isEmpty()) QProcess::startDetached(files, {folder});
}

void WhiteboardApp::olderVersions(const QString &path) const
{
    const QString files = QStandardPaths::findExecutable("zirah-files");
    if (!files.isEmpty()) QProcess::startDetached(files, {QStringLiteral("--older-versions"), path});
}

QVariantList WhiteboardApp::pictureFolders() const
{
    auto loc = [](QStandardPaths::StandardLocation l) { return QStandardPaths::writableLocation(l); };
    const QString pictures = loc(QStandardPaths::PicturesLocation);
    const QList<QPair<QString, QString>> folders = {
        {tr("Screenshots"), pictures + QStringLiteral("/Screenshots")}, {tr("Pictures"), pictures},
        {tr("Desktop"), loc(QStandardPaths::DesktopLocation)}, {tr("Downloads"), loc(QStandardPaths::DownloadLocation)},
        {tr("Documents"), loc(QStandardPaths::DocumentsLocation)}, {tr("Home"), QDir::homePath()}};
    QVariantList out;
    QSet<QString> seen;
    for (const auto &f : folders) {
        if (f.second.isEmpty() || seen.contains(f.second) || !QFileInfo(f.second).isDir()) continue;
        seen.insert(f.second);
        out << QVariantMap{{"name", f.first}, {"path", f.second}};
    }
    return out;
}

QVariantList WhiteboardApp::picturesIn(const QString &folder) const
{
    QDir dir(folder);
    QStringList filters;
    for (const QString &s : pictureSuffixes()) filters << QStringLiteral("*.") + s << QStringLiteral("*.") + s.toUpper();
    const QFileInfoList list = dir.entryInfoList(filters, QDir::Files | QDir::Readable, QDir::Time);
    QVariantList out;
    for (const QFileInfo &f : list) {
        if (f.size() > 64LL * 1024 * 1024) continue;
        out << QVariantMap{{"name", f.fileName()}, {"path", f.absoluteFilePath()}, {"url", QUrl::fromLocalFile(f.absoluteFilePath()).toString()}};
        if (out.size() >= 240) break;
    }
    return out;
}

// ---- export -------------------------------------------------------------------------------------

namespace
{
Export::Options optionsFrom(const QVariantMap &m, Canvas *canvas)
{
    Export::Options o;
    o.format = m.value("format", "png").toString();
    o.what = m.value("what", "board").toString();
    o.transparent = m.value("background").toString() == "clear";
    o.dark = m.value("paper").toString() == "dark";
    o.scale = std::clamp(m.value("size", 2).toInt(), 1, 3);
    o.embed = m.value("embed", true).toBool();
    if (canvas) {
        o.selection = canvas->selectedIds();
        o.look = canvas->look();
    }
    if (o.what == "selection" && o.selection.isEmpty()) o.what = "board";
    if (o.what == "frames" && o.format != "pdf") o.what = "board";
    if (o.what == "pages" && o.format != "pdf") o.what = "board";
    return o;
}
}

QVariantMap WhiteboardApp::exportInfo(const QVariantMap &options) const
{
    const Export::Options o = optionsFrom(options, m_canvas);
    const QSize size = Export::pixelSize(*m_board, o);
    qint64 bytes = 0;
    const qint64 pixels = qint64(size.width()) * size.height();
    if (o.format == "png") {
        if (pixels <= 6LL * 1000 * 1000) {
            const QImage img = Export::render(*m_board, o, o.scale);
            QByteArray data;
            QBuffer buffer(&data);
            buffer.open(QIODevice::WriteOnly);
            img.save(&buffer, "PNG");
            bytes = data.size();
        } else {
            bytes = pixels / 4;
        }
        if (o.embed) bytes += qCompress(m_board->toJson()).size() * 4 / 3;
    } else {
        bytes = m_board->toJson().size() / 2 + 20000;
    }
    const int pages = o.format != "pdf" ? 1 : o.what == "frames" ? int(m_board->slides().size()) : o.what == "pages" ? m_board->pageCount() : 1;
    return {{"width", size.width()}, {"height", size.height()}, {"bytes", bytes}, {"pages", pages},
            {"frames", int(m_board->slides().size())}, {"hasSelection", m_canvas && !m_canvas->selectedIds().isEmpty()}};
}

QVariantMap WhiteboardApp::exportBoard(const QVariantMap &options)
{
    if (!m_board->mayCopy()) return {{"ok", false}, {"error", tr("The person sharing this board hasn't let guests export it.")}};
    const Export::Options o = optionsFrom(options, m_canvas);
    QString folder = QStandardPaths::writableLocation(o.format == "pdf" ? QStandardPaths::DocumentsLocation : QStandardPaths::PicturesLocation);
    if (folder.isEmpty()) folder = QDir::homePath();
    QDir().mkpath(folder);
    QString name = m_board->name();
    if (o.what == "selection") name += tr(" (part)");
    const QString path = Board::uniquePath(folder, name, o.format);
    const QString error = Export::write(*m_board, o, path);
    if (!error.isEmpty()) {
        emit toast(tr("Couldn't export: %1").arg(error), QString());
        return {{"ok", false}, {"error", error}};
    }
    const QString where = o.format == "pdf" ? tr("Documents") : tr("Pictures");
    emit toast(tr("Saved to %1 › %2").arg(where, QFileInfo(path).fileName()), path);
    return {{"ok", true}, {"path", path}};
}

QString WhiteboardApp::printPdf(const QVariantMap &options)
{
    if (!m_board->mayCopy()) return {};
    Export::Options o = optionsFrom({{"format", "pdf"}}, m_canvas);
    const QString path = PrintService::newWorkFile();
    if (path.isEmpty()) return {};
    const QString error = Export::writePrint(*m_board, o, path, PrintService::pageLayout(options, 12));
    return error.isEmpty() ? path : QString();
}

#ifdef QT_DBUS_LIB
// ---- D-Bus ------------------------------------------------------------------------------------

Service::Service(WhiteboardApp *app) : QObject(app), m_app(app) {}

bool Service::registerOnBus()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return false;
    // org.freedesktop.Application too: a second start hands over its activation token
    new zirah::AppActivation(this);
    if (!bus.registerObject(QStringLiteral("/org/zirah/Whiteboard"), this, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportAdaptors)) return false;
    if (!bus.registerService(QStringLiteral("org.zirah.Whiteboard"))) {
        bus.unregisterObject(QStringLiteral("/org/zirah/Whiteboard"));
        return false;
    }
    return true;
}

bool Service::AddPicture(const QString &path)
{
    const QFileInfo info(path);
    if (!info.isAbsolute() || !info.isFile()) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("AddPicture needs the full path of a picture"));
        return false;
    }
    // The file is read now, so the caller may delete it once this returns
    return m_app->addPicture(path);
}

bool Service::Open(const QString &path)
{
    if (Share::isLink(path)) return m_app->openBoard(path);   // a shared board's link: the window asks to join
    const QFileInfo info(path);
    if (!info.isAbsolute() || !info.isFile()) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Open needs the full path of a board"));
        return false;
    }
    emit m_app->raiseRequested();
    return m_app->openBoard(path);
}

void Service::NewBoard()
{
    emit m_app->raiseRequested();
    m_app->newBoard();
}

void Service::Activate() { emit m_app->raiseRequested(); }
#endif
}
