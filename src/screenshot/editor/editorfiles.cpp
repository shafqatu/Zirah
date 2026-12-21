#include "editorfiles.h"

#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QLocale>
#include <QStandardPaths>
#include <QUrl>
#include <unistd.h>

QString EditorFiles::localPath(const QString &p)
{
    if (p.startsWith(QLatin1String("file:"))) return QUrl(p).toLocalFile();
    return p;
}

QString EditorFiles::fileName(const QString &path) { return QFileInfo(localPath(path)).fileName(); }
QString EditorFiles::baseName(const QString &path) { return QFileInfo(localPath(path)).completeBaseName(); }
QString EditorFiles::suffix(const QString &path) { return QFileInfo(localPath(path)).suffix().toLower(); }
QString EditorFiles::folderOf(const QString &path) { return QFileInfo(localPath(path)).absolutePath(); }
QString EditorFiles::join(const QString &folder, const QString &name) { return QDir(localPath(folder)).filePath(name); }
bool EditorFiles::exists(const QString &path) { return QFileInfo::exists(localPath(path)); }
bool EditorFiles::isFolder(const QString &path) { return QFileInfo(localPath(path)).isDir(); }

bool EditorFiles::canWriteIn(const QString &folder)
{
    const QFileInfo fi(localPath(folder));
    return fi.isDir() && access(QFile::encodeName(fi.absoluteFilePath()).constData(), W_OK) == 0;
}

qint64 EditorFiles::fileSize(const QString &path) { return QFileInfo(localPath(path)).size(); }

QString EditorFiles::sizeText(qint64 bytes)
{
    // Kilobytes of 1000, written as the design writes them ("318 KB")
    const QLocale locale;
    if (bytes < 1000) return QObject::tr("%1 bytes").arg(bytes);
    if (bytes < 1'000'000) return QObject::tr("%1 KB").arg(locale.toString(qRound(bytes / 1000.0)));
    if (bytes < 1'000'000'000) return QObject::tr("%1 MB").arg(locale.toString(bytes / 1e6, 'f', 1));
    return QObject::tr("%1 GB").arg(locale.toString(bytes / 1e9, 'f', 1));
}

QString EditorFiles::formatName(const QString &path)
{
    QImageReader reader(localPath(path));
    const QByteArray f = reader.format().isEmpty() ? QFileInfo(localPath(path)).suffix().toLower().toLatin1() : reader.format();
    if (f == "png") return QStringLiteral("PNG");
    if (f == "jpeg" || f == "jpg") return QStringLiteral("JPEG");
    if (f == "webp") return QStringLiteral("WebP");
    if (f == "gif") return QStringLiteral("GIF");
    if (f == "bmp") return QStringLiteral("BMP");
    return QString::fromLatin1(f).toUpper();
}

QString EditorFiles::homePath() { return QDir::homePath(); }

QString EditorFiles::displayPath(const QString &path)
{
    const QString p = QDir::cleanPath(localPath(path));
    const QString home = QDir::homePath();
    if (p == home) return QStringLiteral("~");
    if (p.startsWith(home + '/')) return QStringLiteral("~") + p.mid(home.size());
    return p;
}

QString EditorFiles::editedPathFor(const QString &source)
{
    const QFileInfo fi(localPath(source));
    QString ext = fi.suffix().toLower();
    if (ext == "jpeg") ext = "jpg";
    if (ext.isEmpty() || !QImageWriter::supportedImageFormats().contains(ext.toLatin1())) ext = QStringLiteral("png");
    const QString folder = fi.absolutePath();
    const QString base = fi.completeBaseName();
    for (int n = 1; n < 1000; ++n) {
        const QString name = n == 1 ? QStringLiteral("%1 (edited).%2").arg(base, ext)
                                    : QStringLiteral("%1 (edited %2).%3").arg(base).arg(n).arg(ext);
        const QString path = QDir(folder).filePath(name);
        if (!QFileInfo::exists(path)) return path;
    }
    return QDir(folder).filePath(QStringLiteral("%1 (edited).%2").arg(base, ext));
}

QString EditorFiles::tempPathFor(const QString &name)
{
    QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty()) runtime = QDir::tempPath();
    const QString dir = runtime + QStringLiteral("/zirah-screenshot");
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    return dir + '/' + cleanName(name);
}

QVariantList EditorFiles::places(const QString &source)
{
    QVariantList out;
    auto add = [&](const QString &label, const QString &path) {
        if (path.isEmpty() || !QFileInfo(path).isDir()) return;
        for (const QVariant &v : out)
            if (v.toMap().value("path").toString() == path) return;
        out << QVariantMap{{"label", label}, {"path", path}};
    };
    const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (!source.isEmpty()) add(QFileInfo(folderOf(source)).fileName(), folderOf(source));
    add(QObject::tr("Screenshots"), pictures + QStringLiteral("/Screenshots"));
    add(QObject::tr("Pictures"), pictures);
    add(QObject::tr("Desktop"), QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
    add(QObject::tr("Documents"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
    add(QObject::tr("Downloads"), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    add(QObject::tr("Home"), QDir::homePath());
    return out;
}

QString EditorFiles::cleanName(const QString &name)
{
    QString n = name.trimmed();
    n.replace(QLatin1Char('/'), QLatin1Char('-'));
    n.remove(QChar(0));
    if (n == QLatin1String(".") || n == QLatin1String("..")) n.clear();
    if (n.isEmpty()) n = QStringLiteral("Screenshot");
    return n.left(240);
}
