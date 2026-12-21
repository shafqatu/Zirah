#include "pdfapp.h"
#include "folderdoc.h"
#include "askopener.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>
#include <QtMath>

#include <pwd.h>
#include <unistd.h>

namespace
{
QStringList s_startFiles;
QVariantMap s_startScan;
QVariantMap s_testOptions;

QString settingsFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/zirah/reader.conf";
}
}

PdfApp::PdfApp(QObject *parent) : QObject(parent), m_settings(settingsFile(), QSettings::IniFormat) {}

PdfApp *PdfApp::instance()
{
    static PdfApp *app = new PdfApp(qApp);
    return app;
}

PdfApp *PdfApp::create(QQmlEngine *, QJSEngine *)
{
    PdfApp *app = instance();
    QJSEngine::setObjectOwnership(app, QJSEngine::CppOwnership);
    return app;
}

void PdfApp::setStart(const QStringList &files, const QVariantMap &testOptions)
{
    s_startFiles = files;
    s_testOptions = testOptions;
}

QString PdfApp::lastFolder() const
{
    const QString f = m_settings.value("files/lastFolder").toString();
    if (QFileInfo(f).isDir()) return f;
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QFileInfo(docs).isDir() ? docs : QDir::homePath();
}

void PdfApp::setLastFolder(const QString &folder)
{
    if (!QFileInfo(folder).isDir() || folder == lastFolder()) return;
    m_settings.setValue("files/lastFolder", folder);
    emit settingsChanged();
}

int PdfApp::zoom() const { return qBound(50, m_settings.value("view/zoom", 100).toInt(), 400); }
void PdfApp::setZoom(int percent)
{
    if (percent == zoom()) return;
    m_settings.setValue("view/zoom", qBound(50, percent, 400));
    emit settingsChanged();
}

bool PdfApp::showInspector() const { return m_settings.value("view/inspector", true).toBool(); }
void PdfApp::setShowInspector(bool on)
{
    m_settings.setValue("view/inspector", on);
    emit settingsChanged();
}

QString PdfApp::authorName() const
{
    if (const passwd *pw = getpwuid(getuid())) {
        const QString gecos = QString::fromLocal8Bit(pw->pw_gecos).section(',', 0, 0).trimmed();
        if (!gecos.isEmpty()) return gecos;
        return QString::fromLocal8Bit(pw->pw_name);
    }
    return qEnvironmentVariable("USER");
}

QStringList PdfApp::startFiles() const { return s_startFiles; }
QVariantMap PdfApp::testOptions() const { return s_testOptions; }

void PdfApp::requestOpen(const QStringList &files) { emit openRequested(files); }
void PdfApp::requestScan(const QVariantMap &scan) { if (!scan.isEmpty()) emit scanArrived(scan); }
void PdfApp::setStartScan(const QVariantMap &scan) { s_startScan = scan; }
QVariantMap PdfApp::startScan() const { return s_startScan; }

QVariantMap PdfApp::scanFrom(const QStringList &args)
{
    QVariantMap scan;
    for (const QString &a : args) {
        for (const char *name : {"insert-scan", "into", "where", "at"}) {
            const QString prefix = QStringLiteral("--%1=").arg(QLatin1String(name));
            if (a.startsWith(prefix)) scan.insert(QLatin1String(name), a.mid(prefix.size()));
        }
    }
    // zirah-open checked them; here again, since anything that can start
    // zirah-reader can write these: a PDF in the hand-off folder, a number, a place
    static const QRegularExpression token(QStringLiteral("^[A-Za-z0-9]{16,64}$"));
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/zirah-scan-out");
    const QFileInfo file(scan.value("insert-scan").toString());
    const QString where = scan.value("where").toString();
    bool ok = false;
    const int at = scan.value("at").toString().toInt(&ok);
    if (!file.isFile() || file.isSymLink() || QDir::cleanPath(file.absolutePath()) != QDir::cleanPath(folder) || file.suffix().toLower() != QLatin1String("pdf")
        || !token.match(scan.value("into").toString()).hasMatch() || !QStringList{"after", "before", "instead"}.contains(where) || !ok || at < 1)
        return {};
    return {{"file", file.absoluteFilePath()}, {"token", scan.value("into")}, {"where", where}, {"at", at}};
}

QString PdfApp::openScan() const { return zirah::askOpener({QStringLiteral("scan")}); }

QString PdfApp::scanInto(const QString &title, int pages, int page, bool isSigned) const
{
    static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
    QString token;
    for (int i = 0; i < 24; ++i) token += QLatin1Char(letters[QRandomGenerator::system()->bounded(62)]);
    // A title zirah-open takes: one line, at most 300 characters
    QString shown = title.simplified().left(300);
    if (shown.isEmpty()) shown = tr("Untitled");
    const QString why = zirah::askOpener({QStringLiteral("scan-into"), token, QString::number(qMax(1, pages)),
                                          QString::number(qBound(1, page, qMax(1, pages))), isSigned ? QStringLiteral("1") : QStringLiteral("0"), shown});
    return why.isEmpty() ? token : QString();
}

QString PdfApp::kindOf(const QString &path) const
{
    if (QFileInfo(path).isDir()) return folderdoc::isFolderDocument(path) ? QStringLiteral("folder") : QString();
    const QString s = QFileInfo(path).suffix().toLower();
    if (s == "pdf") return "pdf";
    if (s == "md" || s == "markdown" || s == "mdown" || s == "mkd") return "markdown";
    if (s == "epub") return "book";
    static const QStringList images{"png", "jpg", "jpeg", "webp", "bmp", "gif", "tif", "tiff"};
    if (images.contains(s)) return "image";
    return {};
}

QString PdfApp::displayPath(const QString &path) const
{
    const QString home = QDir::homePath();
    if (path == home) return QStringLiteral("~");
    if (path.startsWith(home + "/")) return "~" + path.mid(home.size());
    return path;
}

QString PdfApp::folderOf(const QString &path) const { return QFileInfo(path).path(); }
QString PdfApp::fileName(const QString &path) const { return QFileInfo(path).fileName(); }
QString PdfApp::baseName(const QString &path) const { return QFileInfo(path).completeBaseName(); }
bool PdfApp::exists(const QString &path) const { return QFileInfo::exists(path); }
QString PdfApp::join(const QString &folder, const QString &name) const { return QDir(folder).filePath(name); }

QString PdfApp::freeName(const QString &folder, const QString &name) const
{
    const QDir dir(folder);
    if (!dir.exists(name)) return name;
    const QFileInfo info(name);
    QString base = info.completeBaseName();
    const QString suffix = info.suffix().isEmpty() ? QString() : "." + info.suffix();
    // "Report (shared)" → "Report (shared 2)"; "Report" → "Report 2"
    const bool bracket = base.endsWith(')');
    if (bracket) base.chop(1);
    for (int n = 2; n < 1000; ++n) {
        const QString candidate = base + " " + QString::number(n) + (bracket ? ")" : "") + suffix;
        if (!dir.exists(candidate)) return candidate;
    }
    return name;
}

// Other apps start through zirah-open (askopener.h): Zirah Reader's profile
// lets it run that and nothing else, and it checks what's asked.
bool PdfApp::editInNotes(const QString &path) const
{
    return QFileInfo(path).isFile() && zirah::askOpener({QStringLiteral("edit"), QFileInfo(path).absoluteFilePath()}).isEmpty();
}

void PdfApp::showInFiles(const QString &path) const
{
    const QFileInfo info(path);
    if (info.isDir()) zirah::askOpener({QStringLiteral("folder"), info.absoluteFilePath()});
    else zirah::askOpener({QStringLiteral("folder"), info.absolutePath(), info.fileName()});   // selected in its folder
}

QString PdfApp::olderVersions(const QString &path) const { return zirah::askOlderVersions(QFileInfo(path).absoluteFilePath()); }

QString PdfApp::openUrl(const QString &url) const
{
    const QUrl u(url);
    if (u.scheme() != "http" && u.scheme() != "https" && u.scheme() != "mailto") return tr("Zirah Reader only opens web and email links.");
    return zirah::askOpener({QStringLiteral("url"), url});
}

QString PdfApp::openLanguages() const
{
    return zirah::askOpener({QStringLiteral("language")});
}

QString PdfApp::localPath(const QString &urlOrPath) const
{
    return urlOrPath.startsWith("file:") ? QUrl(urlOrPath).toLocalFile() : urlOrPath;
}

// ---- signatures ---------------------------------------------------------------------------

QString PdfApp::signatureFolder() const
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/zirah/reader/signatures";
    QDir().mkpath(dir);
    return dir;
}

QVariantList PdfApp::signatures() const
{
    QVariantList list;
    QDir dir(signatureFolder());
    for (const QFileInfo &info : dir.entryInfoList({"*.png"}, QDir::Files, QDir::Time | QDir::Reversed))
        list << QVariantMap{{"path", info.absoluteFilePath()}, {"url", QUrl::fromLocalFile(info.absoluteFilePath()).toString()}};
    return list;
}

QString PdfApp::scriptFont() const
{
    // Signature-like type when one is installed (fonts-urw-base35 has Z003).
    const QStringList families = QFontDatabase::families();
    for (const QString &want : {QStringLiteral("Z003"), QStringLiteral("Dancing Script"), QStringLiteral("Caveat"),
                                QStringLiteral("Great Vibes"), QStringLiteral("Allura"), QStringLiteral("URW Chancery L"),
                                QStringLiteral("TeX Gyre Chorus"), QStringLiteral("Pacifico")})
        for (const QString &f : families)
            if (f.compare(want, Qt::CaseInsensitive) == 0) return f;
    for (const QString &f : families)
        if (f.contains("Script", Qt::CaseInsensitive) || f.contains("Hand", Qt::CaseInsensitive)) return f;
    return QStringLiteral("DejaVu Serif");
}

QString PdfApp::saveSignature(const QImage &image)
{
    // Trim to the ink, with a little room.
    QRect box;
    for (int y = 0; y < image.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x)
            if (qAlpha(line[x]) > 8) box = box.isNull() ? QRect(x, y, 1, 1) : box.united(QRect(x, y, 1, 1));
    }
    if (box.isNull()) return {};
    const QImage trimmed = image.copy(box.adjusted(-8, -8, 8, 8).intersected(image.rect()));
    const QString path = signatureFolder() + "/" + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".png";
    if (!trimmed.save(path, "PNG")) return {};
    emit signaturesChanged();
    return path;
}

QString PdfApp::saveDrawnSignature(const QVariantList &strokes, qreal w, qreal h, const QString &color)
{
    const qreal scale = 3;   // sharp when placed and printed
    QImage image(QSize(qCeil(w * scale), qCeil(h * scale)), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(color), 2.6 * scale, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    for (const QVariant &s : strokes) {
        const QVariantList pts = s.toList();
        if (pts.size() < 2) continue;
        QPainterPath path(QPointF(pts[0].toReal() * scale, pts[1].toReal() * scale));
        if (pts.size() == 2) path.lineTo(pts[0].toReal() * scale + 0.5, pts[1].toReal() * scale);
        // Smooth: through the midpoints, with the samples as control points
        for (int i = 2; i + 3 < pts.size(); i += 2) {
            const QPointF c(pts[i].toReal() * scale, pts[i + 1].toReal() * scale);
            const QPointF n(pts[i + 2].toReal() * scale, pts[i + 3].toReal() * scale);
            path.quadTo(c, (c + n) / 2);
        }
        if (pts.size() >= 4) path.lineTo(pts[pts.size() - 2].toReal() * scale, pts.last().toReal() * scale);
        p.drawPath(path);
    }
    p.end();
    return saveSignature(image);
}

QString PdfApp::saveTypedSignature(const QString &text, const QString &color)
{
    if (text.trimmed().isEmpty()) return {};
    QFont font(scriptFont());
    font.setPixelSize(120);
    if (font.family().startsWith("DejaVu")) font.setItalic(true);
    const QFontMetrics fm(font);
    QImage image(QSize(fm.horizontalAdvance(text.trimmed()) + 80, fm.height() + 60), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.setFont(font);
    p.setPen(QColor(color));
    p.drawText(QPointF(40, 30 + fm.ascent()), text.trimmed());
    p.end();
    return saveSignature(image);
}

void PdfApp::removeSignature(const QString &path)
{
    if (QFileInfo(path).path() != signatureFolder()) return;
    QFile::remove(path);
    emit signaturesChanged();
}
