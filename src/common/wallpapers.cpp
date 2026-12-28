#include "wallpapers.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QStandardPaths>

#include <algorithm>

namespace zirah::wallpapers
{
namespace
{
const QStringList kSuffixes{"jpg", "jpeg", "png", "webp"};
constexpr qint64 kMaxBytes = 60 * 1024 * 1024;

QByteArray hashOf(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    h.addData(&f);
    return h.result();
}

QString tr(const char *text) { return QCoreApplication::translate("Wallpapers", text); }
}

QString collectionDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/zirah/wallpapers";
}

QString shelfDir() { return collectionDir() + "/more"; }

QStringList collection()
{
    QFileInfoList files = QDir(collectionDir()).entryInfoList(QDir::Files | QDir::Readable);
    files.erase(std::remove_if(files.begin(), files.end(),
                               [](const QFileInfo &fi) { return !kSuffixes.contains(fi.suffix().toLower()); }),
                files.end());
    std::sort(files.begin(), files.end(), [](const QFileInfo &a, const QFileInfo &b) {
        return a.birthTime().isValid() && b.birthTime().isValid() ? a.birthTime() < b.birthTime() : a.fileName() < b.fileName();
    });
    QStringList out;
    for (const QFileInfo &fi : files) out << fi.absoluteFilePath();
    return out;
}

bool inCollection(const QString &path)
{
    const QFileInfo fi(path);
    return fi.isFile() && fi.absolutePath() == QFileInfo(collectionDir()).absoluteFilePath();
}

QString add(const QString &path, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error) *error = why;
        return QString();
    };
    const QFileInfo fi(path);
    if (!fi.isFile() || !fi.isReadable()) return fail(tr("That picture can’t be read."));
    if (inCollection(path)) return fi.absoluteFilePath();
    if (fi.size() > kMaxBytes) return fail(tr("That picture is larger than 60 MB."));
    // A picture is what its contents say, not its name
    QImageReader reader(path);
    const QByteArray format = reader.format().toLower();
    if (!reader.canRead() || !QStringList{"jpeg", "jpg", "png", "webp"}.contains(QString::fromLatin1(format)))
        return fail(tr("Only JPEG, PNG and WebP pictures can be wallpapers."));
    const QSize size = reader.size();
    if (size.isValid() && (size.width() < 640 || size.height() < 400))
        return fail(tr("That picture is too small for a wallpaper (it needs at least 640 × 400)."));
    QDir().mkpath(collectionDir());
    // Already in the collection under another name?
    const QByteArray hash = hashOf(path);
    for (const QString &existing : collection())
        if (QFileInfo(existing).size() == fi.size() && hashOf(existing) == hash) return existing;
    const QString suffix = format == "jpeg" ? QStringLiteral("jpg") : QString::fromLatin1(format);
    QString base = fi.completeBaseName().simplified();
    base.replace('/', '-');
    if (base.isEmpty()) base = tr("Picture");
    QString target = collectionDir() + "/" + base + "." + suffix;
    for (int n = 2; QFileInfo::exists(target); ++n) target = collectionDir() + "/" + base + " " + QString::number(n) + "." + suffix;
    if (!QFile::copy(path, target)) return fail(tr("The picture couldn’t be copied."));
    QFile::setPermissions(target, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    return target;
}

bool remove(const QString &path)
{
    return inCollection(path) && QFile::moveToTrash(path);
}
}
